#pragma once

#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QTimer>

#include <corelib_global.h>

namespace Avoid {
class ConnEnd;
class ConnRef;
class Router;
class ShapeRef;
} // namespace Avoid


namespace Ui {

/**
 * @brief Во время перемещения сцена хранит только последнее положение каждой фигуры.
 * Точный маршрут рассчитывается после паузы или отпускания мыши.
 */
class CORE_LIBRARY_EXPORT RoutedMapScene : public QGraphicsScene
{
    Q_OBJECT

public:
    explicit RoutedMapScene(QObject* _parent);
    ~RoutedMapScene() override;

    Avoid::Router* router();
    void moveShape(Avoid::ShapeRef* _shape, const QRectF& _rect);
    void startTransaction();
    void finishTransaction();
    void processTransaction();

    bool isDragging() const;
    bool isRouting() const;
    virtual void finishDrag();
    virtual void clear();

protected:
    void mouseMoveEvent(QGraphicsSceneMouseEvent* _event) override;
    virtual void prepareRouting()
    {
    }

private:
    void applyPendingMoves();
    void startRouting();
    void waitForRouting();
    void updatePaths();

    QScopedPointer<Avoid::Router> m_router;
    QHash<Avoid::ShapeRef*, QRectF> m_pendingMoves;
    QThread* m_worker = nullptr;
    QTimer m_dragPause;
    bool m_dragging = false;
    int m_transactionDepth = 0;
};


class CORE_LIBRARY_EXPORT RoutedMapItem : public QGraphicsRectItem
{
public:
    using QGraphicsRectItem::QGraphicsRectItem;

protected:
    bool sceneEvent(QEvent* _event) override;
};


class CORE_LIBRARY_EXPORT RoutedMapConnection : public QGraphicsPathItem
{
public:
    RoutedMapConnection(Avoid::Router* _router, QGraphicsItem* _parent);
    ~RoutedMapConnection() override;

    void updateStyle();
    QRectF boundingRect() const override;
    QPainterPath shape() const override;

protected:
    void clearEndpoints();
    void setEndpoints(const Avoid::ConnEnd& _from, const Avoid::ConnEnd& _to);
    void showPreview(const QPointF& _from, const QPointF& _to);

private:
    friend class RoutedMapScene;
    void updatePath();

    Avoid::Router* m_router = nullptr;
    Avoid::ConnRef* m_connector = nullptr;
    QPainterPath m_routedPath;
    qreal m_margin = 0;
};

} // namespace Ui
