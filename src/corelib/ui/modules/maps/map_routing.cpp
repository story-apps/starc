#include "map_routing.h"

#include <libavoid/connector.h>
#include <libavoid/router.h>
#include <ui/design_system/design_system.h>
#include <utils/helpers/libavoid_helper.h>
#include <utils/helpers/text_helper.h>

#include <QGraphicsSceneMouseEvent>
#include <QThread>


namespace Ui {

RoutedMapScene::RoutedMapScene(QObject* _parent)
    : QGraphicsScene(_parent)
    , m_router(new Avoid::Router(Avoid::PolyLineRouting))
{
    m_router->setRoutingParameter(Avoid::shapeBufferDistance, 10.0);
    m_router->setRoutingOption(Avoid::nudgeOrthogonalSegmentsConnectedToShapes, true);

    m_dragPause.setSingleShot(true);
    m_dragPause.setInterval(120);
    connect(&m_dragPause, &QTimer::timeout, this, &RoutedMapScene::startRouting);
}

RoutedMapScene::~RoutedMapScene()
{
    blockSignals(true);
    clear();
}

void RoutedMapScene::clear()
{
    m_dragging = false;
    m_dragPause.stop();
    m_pendingMoves.clear();
    waitForRouting();
    // Деструкторы элементов ещё используют роутер.
    QGraphicsScene::clear();
}

Avoid::Router* RoutedMapScene::router()
{
    // Перед изменением состава сцены возвращаем роутер в основной поток.
    if (isRouting() || !m_pendingMoves.isEmpty()) {
        if (m_transactionDepth == 0) {
            processTransaction();
        } else {
            applyPendingMoves();
        }
    }
    return m_router.data();
}

void RoutedMapScene::moveShape(Avoid::ShapeRef* _shape, const QRectF& _rect)
{
    if (m_dragging) {
        m_pendingMoves.insert(_shape, _rect);
        m_dragPause.start();
        return;
    }

    auto rect = LibavoidHelper::convertRectangle(_rect);
    router()->moveShape(_shape, rect);
    processTransaction();
}

void RoutedMapScene::startTransaction()
{
    router();
    ++m_transactionDepth;
}

void RoutedMapScene::finishTransaction()
{
    Q_ASSERT(m_transactionDepth > 0);
    --m_transactionDepth;
    processTransaction();
}

void RoutedMapScene::processTransaction()
{
    if (m_transactionDepth != 0) {
        return;
    }
    const bool wasRouting = isRouting();
    waitForRouting();
    applyPendingMoves();
    prepareRouting();
    if (m_router->processTransaction() || wasRouting) {
        updatePaths();
    }
}

bool RoutedMapScene::isDragging() const
{
    return m_dragging;
}

bool RoutedMapScene::isRouting() const
{
    return m_worker != nullptr;
}

void RoutedMapScene::mouseMoveEvent(QGraphicsSceneMouseEvent* _event)
{
    if (_event->buttons().testFlag(Qt::LeftButton)
        && dynamic_cast<RoutedMapItem*>(mouseGrabberItem())) {
        m_dragging = true;
    }
    QGraphicsScene::mouseMoveEvent(_event);
}

void RoutedMapScene::finishDrag()
{
    m_dragging = false;
    m_dragPause.stop();
    startRouting();
}

void RoutedMapScene::applyPendingMoves()
{
    for (auto it = m_pendingMoves.cbegin(); it != m_pendingMoves.cend(); ++it) {
        auto rect = LibavoidHelper::convertRectangle(it.value());
        m_router->moveShape(it.key(), rect);
    }
    m_pendingMoves.clear();
}

void RoutedMapScene::startRouting()
{
    if (isRouting() || m_dragPause.isActive() || m_pendingMoves.isEmpty()
        || m_transactionDepth != 0) {
        return;
    }

    applyPendingMoves();
    prepareRouting();
    // Только libavoid работает в фоне. Новые перемещения попадут в следующую транзакцию.
    auto worker = QThread::create([router = m_router.data()] { router->processTransaction(); });
    worker->setParent(this);
    m_worker = worker;
    connect(worker, &QThread::finished, this, [this, worker] {
        if (m_worker != worker) {
            return;
        }
        waitForRouting();
        if (m_pendingMoves.isEmpty()) {
            updatePaths();
        } else {
            startRouting();
        }
    });
    worker->start();
}

void RoutedMapScene::waitForRouting()
{
    if (m_worker) {
        m_worker->wait();
        m_worker->deleteLater();
        m_worker = nullptr;
    }
}

void RoutedMapScene::updatePaths()
{
    const auto sceneItems = items();
    for (auto item : sceneItems) {
        if (auto connection = dynamic_cast<RoutedMapConnection*>(item)) {
            connection->updatePath();
        }
    }
}

bool RoutedMapItem::sceneEvent(QEvent* _event)
{
    if (_event->type() == QEvent::UngrabMouse) {
        if (auto owner = qobject_cast<RoutedMapScene*>(scene())) {
            owner->finishDrag();
        }
    }
    return QGraphicsRectItem::sceneEvent(_event);
}

RoutedMapConnection::RoutedMapConnection(Avoid::Router* _router, QGraphicsItem* _parent)
    : QGraphicsPathItem(_parent)
    , m_router(_router)
{
    setFlag(ItemIsSelectable);
    updateStyle();
}

RoutedMapConnection::~RoutedMapConnection()
{
    if (m_connector) {
        m_router->deleteConnector(m_connector);
    }
}

void RoutedMapConnection::clearEndpoints()
{
    if (m_connector) {
        m_router->deleteConnector(m_connector);
        m_connector = nullptr;
    }
    m_routedPath = {};
    setPos({});
    setPath({});
}

void RoutedMapConnection::setEndpoints(const Avoid::ConnEnd& _from, const Avoid::ConnEnd& _to)
{
    if (m_connector) {
        m_connector->setEndpoints(_from, _to);
    } else {
        m_connector = new Avoid::ConnRef(m_router, _from, _to);
    }
}

void RoutedMapConnection::updatePath()
{
    if (m_connector) {
        m_routedPath = LibavoidHelper::makePainterPath(m_connector);
        setPos({});
        setPath(m_routedPath);
    }
}

void RoutedMapConnection::showPreview(const QPointF& _from, const QPointF& _to)
{
    auto preview = m_routedPath;
    QPointF offset;
    if (preview.elementCount() < 2) {
        preview = QPainterPath(_from);
        preview.lineTo(_to);
    } else {
        const auto delta = _from - QPointF(preview.elementAt(0));
        if (delta == _to - preview.currentPosition()) {
            // При переносе обоих концов сохраняем форму всей линии.
            offset = delta;
        } else {
            preview.setElementPositionAt(0, _from.x(), _from.y());
            preview.setElementPositionAt(preview.elementCount() - 1, _to.x(), _to.y());
        }
    }
    setPos(offset);
    setPath(preview);
}

void RoutedMapConnection::updateStyle()
{
    const auto margin = TextHelper::fineLineSpacing(DesignSystem::font().body1()) * 1.2
        + DesignSystem::layout().px(10);
    if (m_margin != margin) {
        prepareGeometryChange();
        m_margin = margin;
    }
    update();
}

QRectF RoutedMapConnection::boundingRect() const
{
    return path().controlPointRect().adjusted(-m_margin, -m_margin, m_margin, m_margin);
}

QPainterPath RoutedMapConnection::shape() const
{
    auto line = path();
    line.addPath(line.toReversed());

    QPainterPathStroker stroker;
    stroker.setWidth(DesignSystem::layout().px(5));
    stroker.setJoinStyle(Qt::MiterJoin);
    return (stroker.createStroke(line) + line).simplified();
}

} // namespace Ui
