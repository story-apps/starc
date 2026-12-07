#include "tab_bar.h"

#include <ui/design_system/design_system.h>
#include <ui/widgets/animations/click_animation.h>
#include <utils/helpers/scroller_helper.h>
#include <utils/helpers/text_helper.h>

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QResizeEvent>
#include <QScroller>
#include <QTimer>
#include <QVariantAnimation>

namespace {

struct Tab {
    int id = 0;
    //
    QString name;
    QString icon;
    QColor color;
    QString optionIcon;
    bool visible = true;

    bool isValid() const
    {
        return !name.isEmpty() && visible;
    }

    bool operator==(const Tab& _other) const
    {
        return id == _other.id && name == _other.name && icon == _other.icon
            && optionIcon == _other.optionIcon && visible == _other.visible;
    }
};

} // namespace

class TabBar::Implementation
{
public:
    explicit Implementation(TabBar* _q);

    /**
     * @brief Ширина контента вкладки
     */
    qreal tabContentWidth(const Tab& _tab) const;

    /**
     * @brief Иделаьная ширина вкладки
     */
    qreal tabWidthHint(const Tab& _tab) const;
    qreal tabWidthHintForScrollable(const Tab& _tab) const;
    qreal tabWidthHintForFixed() const;

    /**
     * @brief Идеальная высота вкладки
     */
    qreal tabHeightHint(const Tab& _tab) const;

    /**
     * @brief Идеальный размер вкладки
     */
    QSizeF tabSizeHint(const Tab& _tab) const;

    /**
     * @brief Области вкладки
     */
    QRectF tabRect(const Tab& _tab) const;
    QRectF optionRect(const Tab& _tab, const QRectF& _tabRect) const;

    /**
     * @brief Ширина контента
     */
    qreal contentWidth() const;

    /**
     * @brief Список видимых табов
     */
    const QVector<Tab> visibleTabs() const;

    /**
     * @brief Получить таб в заданной позиции
     */
    Tab tabAt(const QPointF& _position) const;

    /**
     * @brief Обновить диапазон и состояние горизонтальной прокрутки
     */
    void updateScrollState();

    /**
     * @brief Отменить жест мыши, который потенциально мог стать началом переноса вкладки
     */
    void cancelMouseGesture();


    TabBar* q = nullptr;

    bool isFixed = false;
    bool isMovable = false;
    MoveMode moveMode = MoveMode::Immediate;

    QVector<Tab> tabs;
    int currentTabIndex = 0;
    int hoverTabIndex = -1;

    struct {
        /**
         * @brief Нажат ли таб в данный момент
         */
        bool isPressed = false;

        /**
         * @brief Необходимо ли подавить клик, т.к. пользователь начал скролить таббар
         */
        bool suppressClick = false;

        int pressedIndex = -1;
        int draggedIndex = -1;
        QPoint pressPosition;
        QPoint dragPosition;
        QPoint dragOrigin;
        QPixmap draggedTab;
        QTimer holdTimer;
    } dragState;

    struct ScrollState {
        qreal maximum = 0.0;
        qreal current = 0.0;
    } scrollState;
    QVariantAnimation scrollingAnimation;

    /**
     * @brief Декорация подчёркивания активной вкладки
     */
    QVariantAnimation activeTabIndicatorAnimation;

    /**
     * @brief  Декорации таба при клике
     */
    ClickAnimation decorationAnimation;
};

TabBar::Implementation::Implementation(TabBar* _q)
    : q(_q)
{
    scrollingAnimation.setDuration(160);
    scrollingAnimation.setEasingCurve(QEasingCurve::OutQuad);
    activeTabIndicatorAnimation.setDuration(160);
    activeTabIndicatorAnimation.setEasingCurve(QEasingCurve::OutQuad);

    decorationAnimation.setFast(false);
}

qreal TabBar::Implementation::tabContentWidth(const Tab& _tab) const
{
    return (_tab.icon.isEmpty()
                ? 0.0
                : (Ui::DesignSystem::tab().iconSize().width() + Ui::DesignSystem::tab().spacing()))
        + TextHelper::fineTextWidthF(_tab.name, Ui::DesignSystem::font().button())
        + (_tab.optionIcon.isEmpty()
               ? 0.0
               : Ui::DesignSystem::tab().iconSize().width() + Ui::DesignSystem::tab().spacing());
}

qreal TabBar::Implementation::tabWidthHint(const Tab& _tab) const
{
    return isFixed ? tabWidthHintForFixed() : tabWidthHintForScrollable(_tab);
}

qreal TabBar::Implementation::tabWidthHintForScrollable(const Tab& _tab) const
{
    return qMax(Ui::DesignSystem::tab().minimumWidth(),
                tabContentWidth(_tab) + Ui::DesignSystem::tab().margins().left()
                    + Ui::DesignSystem::tab().margins().right());
}

qreal TabBar::Implementation::tabWidthHintForFixed() const
{
    const auto count = visibleTabs().size();
    return count > 0 ? q->width() / count : 0;
}

qreal TabBar::Implementation::tabHeightHint(const Tab& _tab) const
{
    return !_tab.name.isEmpty() && !_tab.icon.isNull()
        ? Ui::DesignSystem::tab().heightWithTextAndIcon()
        : !_tab.name.isEmpty() ? Ui::DesignSystem::tab().heightWithText()
                               : Ui::DesignSystem::tab().heightWithIcon();
}

QSizeF TabBar::Implementation::tabSizeHint(const Tab& _tab) const
{
    return QSizeF(tabWidthHint(_tab), tabHeightHint(_tab));
}

QRectF TabBar::Implementation::tabRect(const Tab& _tab) const
{
    qreal tabX
        = q->isLeftToRight() ? 0.0 : std::max(static_cast<qreal>(q->width()), contentWidth());
    tabX -= scrollState.current;
    for (const auto& tab : visibleTabs()) {
        const auto tabWidth = tabWidthHint(tab);
        const QRectF tabBoundingRect
            = QRectF(QPointF(q->isLeftToRight() ? tabX : tabX - tabWidth, 0.0),
                     QSizeF(tabWidth, q->height()));
        if (tab.id == _tab.id) {
            return tabBoundingRect;
        }

        tabX += (q->isLeftToRight() ? 1 : -1) * tabWidth;
    }

    return {};
}

QRectF TabBar::Implementation::optionRect(const Tab& _tab, const QRectF& _tabRect) const
{
    if (_tab.optionIcon.isEmpty() || _tabRect.isEmpty()) {
        return {};
    }

    const auto optionWidth = Ui::DesignSystem::tab().iconSize().width();
    const auto xDelta = std::max(0.0, (_tabRect.width() - tabContentWidth(_tab)) / 2.0);
    const auto optionHeight = std::min(_tabRect.height(), tabHeightHint(_tab));
    return QRectF(_tabRect.right() - xDelta - optionWidth, _tabRect.bottom() - optionHeight,
                  optionWidth, optionHeight)
        .intersected(_tabRect);
}

qreal TabBar::Implementation::contentWidth() const
{
    qreal contentWidth = 0.0;
    for (const Tab& tab : tabs) {
        if (!tab.visible) {
            continue;
        }
        contentWidth += tabWidthHint(tab);
    }

    return contentWidth;
}

const QVector<Tab> TabBar::Implementation::visibleTabs() const
{
    QVector<Tab> visibleTabs;
    std::copy_if(tabs.begin(), tabs.end(), std::back_inserter(visibleTabs),
                 [](const Tab& _tab) { return _tab.visible; });
    return visibleTabs;
}

Tab TabBar::Implementation::tabAt(const QPointF& _position) const
{
    if (!q->rect().contains(_position.toPoint())) {
        return {};
    }

    qreal tabX
        = q->isLeftToRight() ? 0.0 : std::max(static_cast<qreal>(q->width()), contentWidth());
    tabX -= scrollState.current;
    for (const auto& tab : visibleTabs()) {
        const auto tabWidth = tabWidthHint(tab);
        const QRectF tabBoundingRect
            = QRectF(QPointF(q->isLeftToRight() ? tabX : tabX - tabWidth, 0.0),
                     QSizeF(tabWidth, q->height()));
        if (tabBoundingRect.left() < _position.x() && _position.x() < tabBoundingRect.right()) {
            return tab;
        }

        tabX += (q->isLeftToRight() ? 1 : -1) * tabWidth;
    }

    return {};
}

void TabBar::Implementation::updateScrollState()
{

    scrollState.maximum = std::max(contentWidth() - q->width(), 0.0);
    scrollState.current = std::min(scrollState.current, scrollState.maximum);
}


void TabBar::Implementation::cancelMouseGesture()
{
    if (!dragState.isPressed) {
        return;
    }

    dragState.holdTimer.stop();
    dragState.isPressed = false;
    dragState.suppressClick = true;
    dragState.draggedIndex = -1;
    dragState.draggedTab = {};

    QScroller::scroller(q)->stop();

    q->update();
}


// ****


TabBar::TabBar(QWidget* _parent)
    : Widget(_parent)
    , d(new Implementation(this))
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);

    ScrollerHelper::addScroller(this);

    //
    // При достаточном удержании курсора над вкладкой, открепляем её и готовим к перестаовке
    //
    d->dragState.holdTimer.setSingleShot(true);
    d->dragState.holdTimer.setInterval(400);
    connect(&d->dragState.holdTimer, &QTimer::timeout, this, [this] {
        const auto tab = d->tabAt(d->dragState.dragPosition);
        if (!d->dragState.isPressed || !tab.isValid()
            || d->tabs.indexOf(tab) != d->dragState.pressedIndex) {
            return;
        }

        QScroller::scroller(this)->stop();
        d->decorationAnimation.stop();
        const auto bounds = d->tabRect(tab).toAlignedRect();
        d->dragState.dragOrigin = bounds.topLeft();
        d->dragState.draggedTab = grab(bounds);
        d->dragState.draggedIndex = d->dragState.pressedIndex;
        update();
    });

    //
    // Анимируем прокручивание вьюпорта при смене текущей вкладки
    //
    connect(&d->scrollingAnimation, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& _value) {
                const qreal scrollValue = _value.toReal();
                if (scrollValue < 0.0) {
                    d->scrollState.current = 0.0;
                } else if (scrollValue > d->scrollState.maximum) {
                    d->scrollState.current = d->scrollState.maximum;
                } else {
                    d->scrollState.current = scrollValue;
                }
                update();
            });

    //
    // При обновлении положения декорации обновим отрисовку
    //
    connect(&d->activeTabIndicatorAnimation, &QVariantAnimation::valueChanged, this,
            qOverload<>(&TabBar::update));
    connect(&d->decorationAnimation, &ClickAnimation::valueChanged, this,
            qOverload<>(&TabBar::update));
}

TabBar::~TabBar() = default;

void TabBar::setFixed(bool fixed)
{
    if (d->isFixed == fixed) {
        return;
    }

    d->isFixed = fixed;

    d->updateScrollState();
    updateGeometry();
    update();
}

void TabBar::setMovable(bool _movable)
{
    setMovable(_movable, MoveMode::Immediate);
}

void TabBar::setMovable(bool _movable, MoveMode _mode)
{
    if (d->isMovable == _movable && d->moveMode == _mode) {
        return;
    }

    d->isMovable = _movable;
    d->moveMode = _mode;
    d->cancelMouseGesture();
    QScroller::scroller(this)->stop();

    //
    // При включении возможности перетаскивания вкладок, будем передавать события скроллеру вручную
    // до начала переноса
    if (_movable) {
        QScroller::ungrabGesture(this);
    } else {
        ScrollerHelper::addScroller(this);
    }

    update();
}

int TabBar::count() const
{
    return d->tabs.size();
}

void TabBar::addTab(const QString& _tabName, const QString& _tabIcon, const QColor& _color)
{
    const bool visible = true;
    const auto tabId = [this] {
        int id = 0;
        for (const auto& tab : std::as_const(d->tabs)) {
            id = std::max(id, tab.id + 1);
        }
        return id;
    }();
    d->tabs.append({ tabId, _tabName, _tabIcon, _color, {}, visible });

    d->updateScrollState();
    updateGeometry();
    update();
}

void TabBar::setTabName(int _tabIndex, const QString& _tabName)
{
    if (0 > _tabIndex || _tabIndex >= d->tabs.size()) {
        return;
    }

    if (d->tabs[_tabIndex].name == _tabName) {
        return;
    }

    d->tabs[_tabIndex].name = _tabName;

    d->updateScrollState();
    updateGeometry();
    update();
}

void TabBar::setTabOption(int _tabIndex, const QString& _icon)
{
    if (_tabIndex < 0 || _tabIndex >= d->tabs.size()) {
        return;
    }

    auto& tab = d->tabs[_tabIndex];
    if (tab.optionIcon == _icon) {
        return;
    }

    tab.optionIcon = _icon;
    d->updateScrollState();
    updateGeometry();
    update();
}

void TabBar::setTabVisible(int _tabIndex, bool _visible)
{
    if (0 > _tabIndex || _tabIndex >= d->tabs.size()) {
        return;
    }

    if (d->tabs[_tabIndex].visible == _visible) {
        return;
    }

    d->cancelMouseGesture();
    d->tabs[_tabIndex].visible = _visible;

    //
    // Если скрывается выделенная вкладка, ищем, какую можно сделать текущей
    //
    if (d->currentTabIndex == _tabIndex && _visible == false) {
        //
        // Спарва ищем назад
        //
        int visibleTab = d->currentTabIndex - 1;
        while (visibleTab >= 0) {
            if (d->tabs[visibleTab].visible == true) {
                setCurrentTab(visibleTab);
                break;
            }

            --visibleTab;
        }

        //
        // Если там не нашлось, ищем вперёд
        //
        if (visibleTab < 0) {
            visibleTab = d->currentTabIndex + 1;
            while (visibleTab < d->tabs.size()) {
                if (d->tabs[visibleTab].visible == true) {
                    setCurrentTab(visibleTab);
                    break;
                }

                ++visibleTab;
            }
        }
    }

    //
    // Если все вкладки были скрыты, а эта становится видимой, то сделаем её текущей
    //
    if (_visible == true && d->tabs.value(d->currentTabIndex).visible == false) {
        setCurrentTab(_tabIndex);
    }

    d->updateScrollState();
    updateGeometry();
    update();
}

void TabBar::setCurrentTab(int _index)
{
    if (0 > _index || _index >= d->tabs.size() || d->currentTabIndex == _index) {
        //
        // ... запомним текущее положение прокрутки, чтобы декорация корректно отображалась
        //
        d->scrollingAnimation.setStartValue(d->scrollState.current);
        return;
    }

    //
    // Обновим текущий индекс вкладки
    //
    const int previousIndex = d->currentTabIndex;
    d->currentTabIndex = _index;

    //
    // Если вкладки не растянуты на всю ширину, смещаем выбранную вкладку, чтобы она была видна
    //
    if (!d->isFixed) {
        //
        // Определим текущее положение центра таба
        //
        qreal tabX
            = isLeftToRight() ? 0.0 : std::max(static_cast<qreal>(width()), d->contentWidth());
        tabX -= d->scrollState.current;
        for (int tabIndex = 0; tabIndex < _index; ++tabIndex) {
            const Tab& tab = d->tabs.at(tabIndex);
            if (!tab.visible) {
                continue;
            }
            const qreal tabWidth = d->tabWidthHintForScrollable(tab);
            tabX += (isLeftToRight() ? 1 : -1) * tabWidth;
        }
        const qreal tabWidth = d->tabWidthHintForScrollable(d->tabs.at(_index));
        const qreal currentTabCenter = tabX + (isLeftToRight() ? 1 : -1) * tabWidth / 2.0;
        //
        // ... таб должен быть расположен внутри видимой области
        //
        qreal targetTabCenter = 0.0;
        if (isLeftToRight()) {
            if (tabX < Ui::DesignSystem::layout().px48()) {
                targetTabCenter = Ui::DesignSystem::layout().px48() + tabWidth / 2.0;
            } else if (tabX + tabWidth > width() - Ui::DesignSystem::layout().px48()) {
                targetTabCenter = width() - Ui::DesignSystem::layout().px48() - tabWidth / 2.0;
            } else {
                targetTabCenter = currentTabCenter;
            }
        } else {
            if (tabX > width() - Ui::DesignSystem::layout().px48()) {
                targetTabCenter = width() - Ui::DesignSystem::layout().px48() - tabWidth / 2.0;
            } else if (tabX - tabWidth < Ui::DesignSystem::layout().px48()) {
                targetTabCenter = Ui::DesignSystem::layout().px48() + tabWidth / 2.0;
            } else {
                targetTabCenter = currentTabCenter;
            }
        }
        //
        // ... рассчитаем на сколько нужно сместить вьюпорт
        //
        const qreal delta = currentTabCenter - targetTabCenter;
        d->scrollingAnimation.setStartValue(d->scrollState.current);
        d->scrollingAnimation.setEndValue(d->scrollState.current + delta);
        //
        // ... и запустим анимацию смещения
        //
        d->scrollingAnimation.start();
    }

    //
    // Запустим анимацию декорации
    //
    if (isVisible()) {
        d->activeTabIndicatorAnimation.start();
    } else {
        d->activeTabIndicatorAnimation.setCurrentTime(d->activeTabIndicatorAnimation.duration());
    }

    //
    // Надо бы перерисоваться
    //
    update();

    emit currentIndexChanged(d->currentTabIndex, previousIndex);
}

int TabBar::currentTab() const
{
    return d->currentTabIndex;
}

int TabBar::tabAt(const QPointF& _position) const
{
    return d->tabs.indexOf(d->tabAt(_position));
}

void TabBar::removeTab(int _tabIndex)
{
    if (_tabIndex < 0 || _tabIndex >= count()) {
        return;
    }

    d->cancelMouseGesture();
    const int previousIndex = currentTab();
    d->tabs.remove(_tabIndex);
    //
    // Если была удалена вкладка слева от текущей, смещаем текущий на одну назад
    //
    if (_tabIndex < previousIndex) {
        --d->currentTabIndex;
    }
    //
    // Если была удалена текущая
    //
    else if (_tabIndex == previousIndex) {
        //
        // ... предпочтение отдаём следующей видимой вкладке
        //
        int next = _tabIndex;
        while (next < count() && !d->tabs.at(next).visible) {
            ++next;
        }
        //
        // ... следующей вкладки нет, то ищем среди предыдущих
        //
        if (next == count()) {
            next = _tabIndex - 1;
            while (next >= 0 && !d->tabs.at(next).visible) {
                --next;
            }
        }
        //
        // ... на крайняк просто делаем индекс нулевым
        //
        d->currentTabIndex = std::max(0, next);
    }

    d->updateScrollState();
    updateGeometry();
    update();

    //
    // Уведомим клиентов о смене текущей вкладки, если она изменилась
    //
    if (currentTab() != previousIndex || _tabIndex == previousIndex) {
        emit currentIndexChanged(currentTab(), previousIndex);
    }
}

void TabBar::removeAllTabs()
{
    d->cancelMouseGesture();
    d->tabs.clear();
    d->updateScrollState();
    updateGeometry();
    update();

    const auto lastIndex = d->currentTabIndex;
    d->currentTabIndex = 0;
    emit currentIndexChanged(0, lastIndex);
}

QSize TabBar::minimumSizeHint() const
{
    QSizeF sizeHint;
    for (const Tab& tab : std::as_const(d->tabs)) {
        if (!tab.visible) {
            continue;
        }

        const QSizeF tabSizeHint = d->tabSizeHint(tab);
        if (sizeHint.height() < tabSizeHint.height()) {
            sizeHint.setHeight(tabSizeHint.height());
        }
        if (sizeHint.width() < tabSizeHint.width()) {
            sizeHint.setWidth(tabSizeHint.width());
        }
    }

    if (!d->isFixed) {
        sizeHint.setWidth(sizeHint.width());
    }

    return sizeHint.toSize();
}

QSize TabBar::sizeHint() const
{
    return minimumSizeHint();
}

bool TabBar::event(QEvent* _event)
{
    switch (static_cast<int>(_event->type())) {
    case QEvent::Scroll: {
        QScrollEvent* event = static_cast<QScrollEvent*>(_event);
        d->scrollState.current = event->contentPos().x();
        update();
        event->accept();
        return true;
    }

    case QEvent::ScrollPrepare: {
        QScrollPrepareEvent* event = static_cast<QScrollPrepareEvent*>(_event);
        event->setViewportSize(QSizeF(d->contentWidth(), height()));
        event->setContentPosRange(QRectF(0, 0, d->scrollState.maximum, 0));
        event->setContentPos(QPointF(d->scrollState.current, 0));
        event->accept();
        return true;
    }

    case QEvent::Hide:
    case QEvent::WindowDeactivate:
    case QEvent::UngrabMouse: {
        d->cancelMouseGesture();
        Q_FALLTHROUGH();
    }

    default: {
        return Widget::event(_event);
    }
    }
}

void TabBar::resizeEvent(QResizeEvent* _event)
{
    Widget::resizeEvent(_event);

    d->updateScrollState();
}

void TabBar::paintEvent(QPaintEvent* _event)
{
    Q_UNUSED(_event);

    QPainter painter(this);

    //
    // Заливаем фон
    //
    painter.fillRect(rect(), backgroundColor());

    //
    // Рисуем вкладки
    //
    const auto tabs = d->visibleTabs();
    if (tabs.isEmpty()) {
        return;
    }
    //
    qreal tabX = isLeftToRight() ? 0.0 : std::max(static_cast<qreal>(width()), d->contentWidth());
    tabX -= d->scrollState.current;
    for (const auto& tab : tabs) {
        const bool isTabCurrent = tab == d->tabs.value(d->currentTabIndex);

        //
        // Определим область для отрисовки таба
        //
        const qreal tabWidth = d->tabWidthHint(tab);
        const QRectF tabBoundingRect = QRectF(
            QPointF(isLeftToRight() ? tabX : tabX - tabWidth, 0.0), QSizeF(tabWidth, height()));

        //
        // Пропускаем отрисовку перетаскиваемой вкладки
        //
        if (d->dragState.draggedIndex >= 0 && tab == d->tabs.value(d->dragState.draggedIndex)) {
            tabX += (isLeftToRight() ? 1 : -1) * tabBoundingRect.width();
            continue;
        }

        //
        // Ховер
        //
        if (isTabCurrent && hasFocus()) {
            painter.setOpacity(Ui::DesignSystem::focusBackgroundOpacity());
            painter.fillRect(tabBoundingRect, Ui::DesignSystem::color().accent());
        } else if (underMouse() && tabBoundingRect.contains(mapFromGlobal(QCursor::pos()))) {
            painter.setOpacity(Ui::DesignSystem::hoverBackgroundOpacity());
            painter.fillRect(tabBoundingRect, Ui::DesignSystem::color().accent());
        }

        //
        // Декорация
        //
        // ... смещаем центр декорации в кейсе, когда табы могут прокручиваться
        //
        if (tabBoundingRect.contains(d->decorationAnimation.clickPosition())
            && d->decorationAnimation.state() == ClickAnimation::Running) {
            painter.save();
            painter.setPen(Qt::NoPen);
            painter.setBrush(Ui::DesignSystem::color().accent());
            painter.setClipRect(tabBoundingRect);
            painter.setOpacity(d->decorationAnimation.opacity());
            const auto decorationCenterPosition = d->decorationAnimation.clickPosition()
                - (!d->isFixed ? QPointF(d->scrollState.current
                                             - d->scrollingAnimation.startValue().toReal(),
                                         0)
                               : QPointF());
            painter.drawEllipse(decorationCenterPosition, d->decorationAnimation.radius(),
                                d->decorationAnimation.radius());
            painter.restore();
        }

        //
        // Иконка, текст и опция
        //
        painter.setPen(tab.color.isValid()
                           ? tab.color
                           : (isTabCurrent ? Ui::DesignSystem::color().accent() : textColor()));
        painter.setOpacity(isTabCurrent ? 1.0 : Ui::DesignSystem::inactiveTextOpacity());
        const qreal xDelta = (tabBoundingRect.width() - d->tabContentWidth(tab)) / 2.0;
        const qreal heightDelta = height() - d->tabHeightHint(tab);
        //
        // ... иконка
        //
        QRectF tabIconRect;
        if (!tab.icon.isEmpty()) {
            painter.setFont(Ui::DesignSystem::font().iconsMid());
            tabIconRect
                = QRectF(QPointF(tabBoundingRect.x() + xDelta, tabBoundingRect.y() + heightDelta),
                         QSizeF(Ui::DesignSystem::tab().iconSize().width(),
                                tabBoundingRect.height() - heightDelta));
            painter.drawText(tabIconRect, Qt::AlignCenter, tab.icon);
        }
        //
        // ... текст и опция
        //
        painter.setPen(isTabCurrent ? Ui::DesignSystem::color().accent() : textColor());
        painter.setFont(Ui::DesignSystem::font().button());
        QRectF tabTextRect;
        if (!tabIconRect.isNull()) {
            tabTextRect = QRectF(
                QPointF(tabIconRect.right() + Ui::DesignSystem::tab().spacing(), tabIconRect.y()),
                QSizeF(tabBoundingRect.width() - tabIconRect.width()
                           - Ui::DesignSystem::tab().spacing() - xDelta * 2,
                       tabIconRect.height()));
        } else {
            tabTextRect = QRectF(QPointF(tabBoundingRect.x(), tabBoundingRect.y() + heightDelta),
                                 tabBoundingRect.adjusted(0, 0, 0, -heightDelta).size());
        }
        const auto optionRect = d->optionRect(tab, tabBoundingRect);
        if (!optionRect.isEmpty()) {
            tabTextRect.setLeft(tabIconRect.isNull() ? tabBoundingRect.left() + xDelta
                                                     : tabTextRect.left());
            tabTextRect.setRight(optionRect.left() - Ui::DesignSystem::tab().spacing());
        }
        painter.drawText(tabTextRect, Qt::AlignCenter, tab.name);
        if (!optionRect.isEmpty()) {
            painter.setFont(Ui::DesignSystem::font().iconsMid());
            painter.drawText(optionRect, Qt::AlignCenter, tab.optionIcon);
        }
        //
        painter.setOpacity(1.0);

        //
        // Подчёркивание
        //
        if (isTabCurrent) {
            const QRectF decorationRect = QRectF(
                QPointF(tabBoundingRect.left(),
                        tabBoundingRect.bottom() - Ui::DesignSystem::tabBar().underlineHeight()),
                tabBoundingRect.bottomRight());

            if (d->activeTabIndicatorAnimation.state() != QAbstractAnimation::Running) {
                d->activeTabIndicatorAnimation.setStartValue(decorationRect);
            } else {
                d->activeTabIndicatorAnimation.setEndValue(decorationRect);
            }

            const QRectF currentDecorationRect
                = d->activeTabIndicatorAnimation.state() == QAbstractAnimation::Running
                    && d->activeTabIndicatorAnimation.currentValue().isValid()
                ? d->activeTabIndicatorAnimation.currentValue().toRectF()
                : decorationRect;
            painter.fillRect(currentDecorationRect, painter.pen().color());
        }

        tabX += (isLeftToRight() ? 1 : -1) * tabBoundingRect.width();
    }

    //
    // При необходимости отрисовывем перетаскиваемую вкладку
    //
    if (!d->dragState.draggedTab.isNull()) {
        QPoint position = d->dragState.dragOrigin + d->dragState.dragPosition
            - d->dragState.pressPosition - QPoint(0, 3);
        position.setY(0);
        painter.setOpacity(1.0);
        painter.drawPixmap(position, d->dragState.draggedTab);
        painter.setPen(Ui::DesignSystem::color().accent());
        const QSize size
            = d->dragState.draggedTab.size() / d->dragState.draggedTab.devicePixelRatio();
        painter.drawRect(QRect(position, size).adjusted(0, 0, -1, -1));
    }

    painter.setOpacity(Ui::DesignSystem::disabledTextOpacity());
    painter.setPen(Ui::DesignSystem::color().shadow());
    painter.drawLine(rect().bottomLeft(), rect().bottomRight());
}

#if (QT_VERSION > QT_VERSION_CHECK(6, 0, 0))
void TabBar::enterEvent(QEnterEvent* _event)
#else
void TabBar::enterEvent(QEvent* _event)
#endif
{
    Q_UNUSED(_event);
    update();
}

void TabBar::leaveEvent(QEvent* _event)
{
    Q_UNUSED(_event)
    d->hoverTabIndex = -1;
    update();
}

void TabBar::mouseMoveEvent(QMouseEvent* _event)
{
    if (d->dragState.isPressed && _event->buttons().testFlag(Qt::LeftButton)) {
        const auto previousPosition = d->dragState.dragPosition;
        d->dragState.dragPosition = _event->pos();
        if (d->dragState.draggedIndex < 0) {
            auto* scroller = QScroller::scroller(this);
            scroller->handleInput(QScroller::InputMove, _event->pos(), _event->timestamp());
            const int distance = (_event->pos() - d->dragState.pressPosition).manhattanLength();
            if (scroller->state() == QScroller::Dragging
                || distance >= QApplication::startDragDistance()) {
                d->dragState.suppressClick = true;
                d->dragState.holdTimer.stop();
            }
            return;
        }

        update();

        if (d->moveMode == MoveMode::RequestOnDrop) {
            return;
        }
        const int from = d->dragState.draggedIndex;
        const auto target = d->tabAt(_event->pos());
        if (!target.isValid()) {
            return;
        }

        const int to = d->tabs.indexOf(target);
        const qreal center = d->tabRect(target).center().x();
        const bool pastCenter
            = isLeftToRight() ? _event->pos().x() > center : _event->pos().x() < center;
        const int dx = _event->pos().x() - previousPosition.x();
        const int movement = isLeftToRight() ? dx : -dx;
        if ((to > from && movement > 0 && pastCenter)
            || (to < from && movement < 0 && !pastCenter)) {
            const int previousIndex = d->currentTabIndex;

            d->tabs.move(from, to);
            d->dragState.draggedIndex = to;
            if (previousIndex == from) {
                d->currentTabIndex = to;
            } else if (from < previousIndex && previousIndex <= to) {
                --d->currentTabIndex;
            } else if (to <= previousIndex && previousIndex < from) {
                ++d->currentTabIndex;
            }
            const int newIndex = d->currentTabIndex;
            QPointer<TabBar> guard(this);
            emit tabMoved(from, to);
            if (guard && newIndex != previousIndex && d->currentTabIndex == newIndex) {
                emit currentIndexChanged(d->currentTabIndex, previousIndex);
            }
        }
        return;
    }

    const auto tab = d->tabAt(_event->pos());
    if (tab.isValid()) {
        const auto tabIndex = d->tabs.indexOf(tab);
        if (d->hoverTabIndex != tabIndex) {
            d->hoverTabIndex = tabIndex;
            update();
        }
        return;
    }

    if (d->hoverTabIndex != -1) {
        d->hoverTabIndex = -1;
        update();
    }
}

void TabBar::mousePressEvent(QMouseEvent* _event)
{
    if (_event->button() != Qt::LeftButton) {
        return;
    }

    d->dragState.suppressClick = false;
    if (d->isMovable) {
        d->dragState.isPressed = true;
        d->dragState.suppressClick = QScroller::scroller(this)->state() == QScroller::Scrolling;
        d->dragState.pressPosition = d->dragState.dragPosition = _event->pos();
        d->scrollingAnimation.stop();
        QScroller::scroller(this)->handleInput(QScroller::InputPress, _event->pos(),
                                               _event->timestamp());
    }

    const auto tab = d->tabAt(_event->pos());
    if (!tab.isValid()) {
        return;
    }

    const auto tabRect = d->tabRect(tab);
    const auto buttonRect = d->optionRect(tab, tabRect);
    const auto isButtonPressed
        = d->tabs.indexOf(tab) == currentTab() && buttonRect.contains(_event->pos());

    if (d->dragState.isPressed && !d->dragState.suppressClick && !isButtonPressed) {
        d->dragState.pressedIndex = d->tabs.indexOf(tab);
        d->dragState.holdTimer.start();
    }

    d->decorationAnimation.stop();
    d->decorationAnimation.setClickPosition(isButtonPressed ? buttonRect.center() : _event->pos());
    d->decorationAnimation.setClipRect(tabRect);
    d->decorationAnimation.setRadiusInterval(
        isButtonPressed ? std::max(buttonRect.width(), buttonRect.height()) / 4.0 : 1.0,
        isButtonPressed ? std::max(buttonRect.width(), buttonRect.height()) / 2.5
                        : tabRect.width());
    d->decorationAnimation.setFast(isButtonPressed);
    d->decorationAnimation.start();
}

void TabBar::mouseReleaseEvent(QMouseEvent* _event)
{
    if (_event->button() != Qt::LeftButton) {
        return;
    }

    if (d->dragState.isPressed) {
        const bool wasDragging = d->dragState.draggedIndex >= 0;
        d->dragState.isPressed = false;
        d->dragState.holdTimer.stop();
        d->dragState.draggedIndex = -1;
        d->dragState.draggedTab = {};
        if (wasDragging) {
            update();
            if (d->moveMode == MoveMode::RequestOnDrop) {
                const int to = tabAt(_event->pos());
                const int from = d->dragState.pressedIndex;
                if (to >= 0 && to != from) {
                    emit tabMoveRequested(from, to);
                }
            }
            return;
        }

        QScroller::scroller(this)->handleInput(QScroller::InputRelease, _event->pos(),
                                               _event->timestamp());
    }
    if (d->dragState.suppressClick) {
        return;
    }

    const auto tab = d->tabAt(_event->pos());
    if (!tab.isValid()) {
        return;
    }

    const auto tabIndex = d->tabs.indexOf(tab);
    const auto wasCurrent = tabIndex == d->currentTabIndex;
    setCurrentTab(tabIndex);
    if (!wasCurrent) {
        return;
    }

    const auto buttonRect = d->optionRect(tab, d->tabRect(tab));
    if (buttonRect.contains(_event->pos())) {
        emit tabOptionClicked(tabIndex);
    }
}

void TabBar::wheelEvent(QWheelEvent* _event)
{
    //
    // TODO: Игнорировать вертикальную прокрутку трэкпадом
    //

    _event->accept();

    const auto divider = _event->buttons().testFlag(Qt::MouseButton::MiddleButton) ? 10 : 20;
    if (_event->angleDelta().x() < 0 || _event->angleDelta().y() < 0) {
        d->scrollState.current
            = std::min(d->scrollState.maximum,
                       d->scrollState.current
                           + std::max(_event->position().x(), _event->position().y()) / divider);
    } else {
        d->scrollState.current
            = std::max(0.0,
                       d->scrollState.current
                           - std::max(_event->position().x(), _event->position().y()) / divider);
    }
    update();
}
