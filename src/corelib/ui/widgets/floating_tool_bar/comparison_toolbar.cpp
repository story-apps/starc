#include "comparison_toolbar.h"

#include "floating_toolbar_animator.h"

#include <ui/design_system/design_system.h>
#include <utils/helpers/color_helper.h>

#include <QAction>
#include <QEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QTimer>
#include <QVariantAnimation>

namespace Ui {

ComparisonToolbar::ComparisonToolbar(FloatingToolBar* _toolbar, FloatingToolbarAnimator* _animator,
                                     const QString& _title, const std::function<void()>& _close)
    : FloatingToolBar(_toolbar->parentWidget())
    , m_toolbar(_toolbar)
    , m_back(new QAction(this))
    , m_title(new QAction(this))
    , m_save(new QAction(this))
    , m_loading(new QAction(this))
    , m_spinner(new QVariantAnimation(this))
    , m_fullTitle(_title)
{
    setObjectName(QStringLiteral("comparisonToolbar"));
    setCurtain(true);
    m_back->setIconText(u8"\U000F004D");
    addAction(m_back);
    addAction(m_title);
    m_save->setIconText(u8"\U000F0193");
    m_loading->setObjectName(QStringLiteral("versionLoadingIndicator"));
    m_loading->setEnabled(false);
    m_loading->setVisible(false);
    addAction(m_save);
    m_spinner->setStartValue(0);
    m_spinner->setEndValue(360);
    m_spinner->setDuration(850);
    m_spinner->setLoopCount(-1);
    connect(m_spinner, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(m_save, &QAction::triggered, this, &ComparisonToolbar::saveRequested);
    connect(m_back, &QAction::triggered, this, _close);
    m_toolbar->installEventFilter(this);
    parentWidget()->installEventFilter(this);
    hide();
    updateTranslations();

    // Дождёмся компоновки редактора перед тем же переходом, который используется для поиска.
    QTimer::singleShot(0, this, [this, _animator] {
        if (_animator == nullptr || !m_save->isVisible()) {
            return;
        }
        updateGeometryAndTitle();
        setBackgroundColor(ColorHelper::nearby(DesignSystem::color().background()));
        setTextColor(DesignSystem::color().onBackground());
        _animator->switchToolbars(u8"\U000F1492", {}, m_toolbar, this);
    });
}

void ComparisonToolbar::setSavingEnabled(bool _enabled)
{
    m_save->setEnabled(_enabled);
}

void ComparisonToolbar::setHistoryMode()
{
    m_save->setVisible(false);
    m_toolbar->hide();
    updateTranslations();
    designSystemChangeEvent(nullptr);
    show();
    raise();
}

void ComparisonToolbar::setTitle(const QString& _title)
{
    m_fullTitle = _title;
    updateGeometryAndTitle();
}

void ComparisonToolbar::setLoading(bool _loading)
{
    if (m_loading->isVisible() == _loading) {
        return;
    }
    m_loading->setVisible(_loading);
    if (_loading) {
        insertAction(m_title, m_loading);
        m_spinner->start();
    } else {
        removeAction(m_loading);
        m_spinner->stop();
    }
    updateGeometryAndTitle();
    update();
}

void ComparisonToolbar::paintEventPostprocess(QPainter& _painter)
{
    if (!m_loading->isVisible()) {
        return;
    }
    const auto& style = DesignSystem::floatingToolBar();
    const auto iconSize = style.iconSize();
    const qreal left = style.shadowMargins().left() + style.margins().left();
    const qreal right = width() - style.shadowMargins().right() - style.margins().right();
    const qreal offset = iconSize.width() * 1.5 + style.spacing();
    const QPointF center(isLeftToRight() ? left + offset : right - offset,
                         style.shadowMargins().top() + style.margins().top() + iconSize.height() / 2);
    const qreal radius = iconSize.width() * 0.3;
    _painter.setPen(QPen(textColor(), 2 * DesignSystem::scaleFactor(), Qt::SolidLine, Qt::RoundCap));
    _painter.drawArc(QRectF(center - QPointF(radius, radius), QSizeF(radius * 2, radius * 2)),
                     -m_spinner->currentValue().toInt() * 16, 260 * 16);
}

bool ComparisonToolbar::eventFilter(QObject* _watched, QEvent* _event)
{
    if (_event->type() == QEvent::Resize || _event->type() == QEvent::Move) {
        updateGeometryAndTitle();
    } else if (_watched == m_toolbar && _event->type() == QEvent::Show) {
        m_toolbar->hide();
    }
    return FloatingToolBar::eventFilter(_watched, _event);
}

void ComparisonToolbar::updateGeometryAndTitle()
{
    const auto& style = DesignSystem::floatingToolBar();
    const int availableWidth = qMax(0, parentWidget()->width());
    const QFontMetrics metrics(DesignSystem::font().subtitle2());
    const int iconCount = 1 + m_save->isVisible() + m_loading->isVisible();
    const int padding = style.shadowMargins().left() + style.shadowMargins().right()
        + style.margins().left() + style.margins().right() + style.iconSize().width() * iconCount
        + style.spacing() * (iconCount + 1);
    const int textWidth
        = qMax(0, qMin(metrics.horizontalAdvance(m_fullTitle), availableWidth - padding));
    m_title->setText(metrics.elidedText(m_fullTitle, Qt::ElideMiddle, textWidth));
    m_title->setToolTip(m_fullTitle);
    setActionCustomWidth(m_title, textWidth);
    resize(qMin(sizeHint().width(), availableWidth), sizeHint().height());
    move(qMax(0, m_toolbar->geometry().center().x() - width() / 2), m_toolbar->y());
}

void ComparisonToolbar::updateTranslations()
{
    m_back->setText(m_save->isVisible() ? tr("Back to draft") : tr("Close version preview"));
    m_save->setText(tr("Save comparison as a new draft"));
    m_loading->setToolTip(tr("Loading version…"));
}

void ComparisonToolbar::designSystemChangeEvent(DesignSystemChangeEvent* _event)
{
    FloatingToolBar::designSystemChangeEvent(_event);
    setBackgroundColor(ColorHelper::nearby(DesignSystem::color().background()));
    setTextColor(DesignSystem::color().onBackground());
    updateGeometryAndTitle();
}

} // namespace Ui
