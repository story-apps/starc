#include "text_document_view.h"

#include <business_layer/model/text/text_model.h>
#include <domain/document_object.h>
#include <interfaces/management_layer/i_document_manager.h>
#include <interfaces/ui/i_document_view.h>
#include <ui/design_system/design_system.h>
#include <ui/widgets/context_menu/context_menu.h>
#include <ui/widgets/floating_tool_bar/comparison_toolbar.h>
#include <ui/widgets/splitter/splitter.h>
#include <ui/widgets/stack_widget/stack_widget.h>
#include <ui/widgets/tab_bar/tab_bar.h>
#include <ui/widgets/text_edit/scalable_wrapper/scalable_wrapper.h>
#include <ui/widgets/tree/tree.h>

#include <QAction>
#include <QCursor>
#include <QLabel>
#include <QLocale>
#include <QPointer>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace Ui {

class TextDocumentView::Implementation
{
public:
    QPointer<BusinessLayer::TextModel> model;
    CreateVersionModel createModel;
    bool available = false;
    bool isHistoricalEditor = false;
    bool loadingList = false;
    qint64 pendingVersion = 0;
    ManagementLayer::DocumentEditingMode editingMode = ManagementLayer::DocumentEditingMode::Edit;

    QAction* action = nullptr;
    QAction* options = nullptr;
    QStackedWidget* editors = nullptr;
    ScalableWrapper* wrapper = nullptr;
    FloatingToolBar* toolbar = nullptr;
    Splitter* splitter = nullptr;
    TabBar* tabs = nullptr;
    StackWidget* sidebar = nullptr;
    int tab = -1;
    Widget* panel = nullptr;
    QLabel* status = nullptr;
    Tree* list = nullptr;
    QStandardItemModel* versions = nullptr;

    TextDocumentView* preview = nullptr;
    ComparisonToolbar* previewToolbar = nullptr;
};

TextDocumentView::TextDocumentView(QWidget* _parent)
    : Widget(_parent)
    , d(new Implementation)
{
    d->action = new QAction(this);
    d->action->setObjectName(QStringLiteral("showDocumentVersions"));
    d->action->setCheckable(true);
    d->action->setVisible(false);
    d->action->setIconText(u8"\U000F02DA");
}

TextDocumentView::~TextDocumentView() = default;

QAction* TextDocumentView::showDocumentVersionsAction() const
{
    return d->action;
}

bool TextDocumentView::documentVersionsVisible() const
{
    return d->action->isChecked();
}

int TextDocumentView::documentVersionsTabIndex() const
{
    return d->tab;
}

QWidget* TextDocumentView::initializeDocumentVersions(ScalableWrapper* _wrapper,
                                                      FloatingToolBar* _toolbar,
                                                      Splitter* _splitter, TabBar* _tabs,
                                                      StackWidget* _sidebar)
{
    d->wrapper = _wrapper;
    d->toolbar = _toolbar;
    d->splitter = _splitter;
    d->tabs = _tabs;
    d->sidebar = _sidebar;
    if (_splitter == nullptr) {
        auto pane = new Widget(this);
        auto paneLayout = new QVBoxLayout(pane);
        paneLayout->setContentsMargins({});
        paneLayout->setSpacing(0);
        d->tabs = new TabBar(pane);
        d->tabs->setFixed(false);
        d->sidebar = new StackWidget(pane);
        paneLayout->addWidget(d->tabs);
        paneLayout->addWidget(d->sidebar, 1);
        pane->hide();
        d->splitter = new Splitter(this);
        d->splitter->setWidgets(_wrapper, pane);
        d->splitter->setSizes({ 1, 0 });
        connect(d->action, &QAction::toggled, pane, [this, pane](bool _visible) {
            pane->setVisible(_visible);
            if (_visible && d->splitter->sizes().constLast() <= 1) {
                d->splitter->setSizes({ 3, 1 });
            }
        });

        d->options = new QAction(_toolbar);
        d->options->setIconText(u8"\U000F01D9");
        d->options->setVisible(false);
        _toolbar->addAction(d->options);
        connect(d->options, &QAction::triggered, this, [this] {
            auto menu = new ContextMenu(d->toolbar);
            menu->setBackgroundColor(DesignSystem::color().background());
            menu->setTextColor(DesignSystem::color().onBackground());
            menu->setActions({ d->action });
            connect(menu, &ContextMenu::disappeared, menu, &QObject::deleteLater);
            menu->showContextMenu(QCursor::pos());
        });
    }

    d->editors = new QStackedWidget(this);
    d->editors->addWidget(d->splitter);
    d->tab = d->tabs->count();
    d->tabs->addTab(tr("Versions"));
    d->tabs->setTabVisible(d->tab, false);
    d->panel = new Widget;
    d->sidebar->addWidget(d->panel);
    auto layout = new QVBoxLayout(d->panel);
    layout->setContentsMargins({});
    layout->setSpacing(0);
    d->status = new QLabel(d->panel);
    d->status->setWordWrap(true);
    d->status->hide();
    layout->addWidget(d->status);
    d->list = new Tree(d->panel);
    d->list->setObjectName(QStringLiteral("documentVersionsList"));
    d->list->setRootIsDecorated(false);
    d->list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    d->versions = new QStandardItemModel(d->panel);
    d->list->setModel(d->versions);
    layout->addWidget(d->list, 1);

    connect(d->tabs, &TabBar::currentIndexChanged, this, [this](int _index) {
        if (_index == d->tab) {
            d->sidebar->setCurrentWidget(d->panel);
        }
    });
    connect(d->action, &QAction::toggled, this, [this](bool _checked) {
        updateTranslations();
        d->tabs->setTabVisible(d->tab, _checked);
        if (_checked) {
            d->tabs->setCurrentTab(d->tab);
            d->sidebar->setCurrentWidget(d->panel);
            if (d->available && d->model != nullptr) {
                d->loadingList = true;
                d->status->setText(tr("Loading versions…"));
                d->status->show();
                emit documentVersionsRequested(d->model->document()->uuid());
            }
        } else {
            d->loadingList = false;
            closeHistoricalVersion();
            d->versions->clear();
        }
        emit documentVersionsVisibilityChanged();
    });
    connect(d->list, &Tree::currentIndexChanged, this, &TextDocumentView::selectVersion);
    updateTranslations();
    return d->editors;
}

void TextDocumentView::configureDocumentVersions(bool _available,
                                                 const CreateVersionModel& _createModel)
{
    d->available = _available && static_cast<bool>(_createModel);
    d->createModel = _createModel;
    if (!d->available) {
        d->action->setChecked(false);
    }
    const bool visible = d->available && d->model != nullptr && d->model->document() != nullptr;
    d->action->setVisible(visible);
    if (d->options != nullptr) {
        d->options->setVisible(visible);
    }
}

void TextDocumentView::setDocumentVersionsModel(BusinessLayer::TextModel* _model)
{
    if (d->model != _model && !d->isHistoricalEditor) {
        d->action->setChecked(false);
    }
    d->model = _model;
}

ManagementLayer::DocumentEditingMode TextDocumentView::versionAwareEditingMode(
    ManagementLayer::DocumentEditingMode _mode)
{
    d->editingMode = _mode;
    return d->preview != nullptr || d->isHistoricalEditor ? ManagementLayer::DocumentEditingMode::Read
                                                        : _mode;
}

HistoricalDocumentView TextDocumentView::historicalDocumentView() const
{
    if (d->preview == nullptr || d->preview->d->model == nullptr) {
        return {};
    }
    return { d->preview->d->model, dynamic_cast<IDocumentView*>(d->preview),
             d->preview->historicalCursorIndex() };
}

QModelIndex TextDocumentView::historicalCursorIndex() const
{
    return {};
}

void TextDocumentView::setDocumentVersions(
    const QUuid& _documentUuid, const QVector<Domain::DocumentVersionInfo>& _versions, bool _success)
{
    if (!d->loadingList || d->model == nullptr || d->model->document()->uuid() != _documentUuid) {
        return;
    }
    d->loadingList = false;
    if (!_success || _versions.isEmpty()) {
        d->status->setText(_success ? tr("No saved versions") : tr("Could not load versions"));
        return;
    }

    auto versions = _versions;
    std::sort(versions.begin(), versions.end(), [](const auto& _lhs, const auto& _rhs) {
        return _lhs.changedAt == _rhs.changedAt ? _lhs.id > _rhs.id : _lhs.changedAt > _rhs.changedAt;
    });
    for (const auto& version : std::as_const(versions)) {
        const auto date = QLocale().toString(version.changedAt, QLocale::ShortFormat);
        const auto title = version.author.isEmpty()
            ? date
            : QStringLiteral("%1 · %2").arg(date, version.author);
        auto item = new QStandardItem(title);
        item->setToolTip(title);
        item->setData(version.id, Qt::UserRole);
        d->versions->appendRow(item);
    }
    d->status->hide();
}

void TextDocumentView::selectVersion(const QModelIndex& _index)
{
    if (!_index.isValid() || !d->available || d->model == nullptr) {
        return;
    }

    d->pendingVersion = _index.data(Qt::UserRole).toLongLong();
    const auto title = tr("Version %1").arg(_index.data().toString());
    if (d->preview == nullptr) {
        const auto sidebarState = d->splitter->saveState();
        auto preview = createVersionEditor();
        d->preview = preview;
        preview->d->isHistoricalEditor = true;
        preview->setVersionEditorModel(nullptr);
        preview->d->list->setModel(d->versions);
        connect(preview->d->list, &Tree::currentIndexChanged, this, [this](const QModelIndex& _current) {
            if (_current.isValid()) {
                d->list->setCurrentIndex(_current);
            }
        });
        preview->d->action->setChecked(true);
        preview->d->wrapper->setZoomRange(d->wrapper->zoomRange());
        d->previewToolbar = new ComparisonToolbar(preview->d->toolbar, nullptr, title,
                                                  [this] { closeHistoricalVersion(); });
        d->previewToolbar->setHistoryMode();
        dynamic_cast<IDocumentView*>(preview)->setEditingMode(ManagementLayer::DocumentEditingMode::Read);
        dynamic_cast<IDocumentView*>(this)->setEditingMode(d->editingMode);
        d->editors->addWidget(preview);
        d->editors->setCurrentWidget(preview);
        preview->d->splitter->restoreState(sidebarState);
        setFocusProxy(preview);
        preview->setFocus();
    }

    auto preview = d->preview;
    const auto previousModel = preview->d->model;
    preview->setVersionEditorModel(nullptr);
    preview->d->tabs->setCurrentTab(preview->d->tab);
    {
        const QSignalBlocker blocker(preview->d->list);
        preview->d->list->setCurrentIndex(_index);
    }
    d->previewToolbar->setTitle(title);
    d->previewToolbar->setLoading(true);
    if (previousModel != nullptr) {
        emit historicalViewChanged();
        previousModel->deleteLater();
    }
    emit documentVersionRequested(d->pendingVersion, d->model->document()->uuid());
}

void TextDocumentView::setDocumentVersion(qint64 _versionId, const QUuid& _documentUuid,
                                          const QByteArray& _content, bool _success)
{
    if (d->preview == nullptr || _versionId != d->pendingVersion || d->model == nullptr
        || d->model->document()->uuid() != _documentUuid) {
        return;
    }
    d->pendingVersion = 0;
    auto model = _success ? d->createModel(d->model, _content) : nullptr;
    if (model == nullptr) {
        closeHistoricalVersion();
        d->status->setText(tr("Could not load this version"));
        d->status->show();
        return;
    }

    auto preview = d->preview;
    preview->setVersionEditorModel(model.get());
    model->setParent(preview);
    model.release();
    preview->d->tabs->setCurrentTab(preview->d->tab);
    d->previewToolbar->setLoading(false);
    emit historicalViewChanged();
}

void TextDocumentView::closeHistoricalVersion()
{
    d->pendingVersion = 0;
    d->list->setCurrentIndex({});
    d->status->hide();
    if (d->preview == nullptr) {
        return;
    }

    auto preview = std::exchange(d->preview, nullptr);
    d->previewToolbar = nullptr;
    emit historicalViewChanged();
    d->editors->setCurrentWidget(d->splitter);
    d->editors->removeWidget(preview);
    preview->d->list->setModel(nullptr);
    preview->setVersionEditorModel(nullptr);
    preview->deleteLater();
    setFocusProxy(d->wrapper);
    dynamic_cast<IDocumentView*>(this)->setEditingMode(d->editingMode);
    d->wrapper->setFocus();
}

void TextDocumentView::updateTranslations()
{
    d->action->setText(documentVersionsVisible() ? tr("Hide versions") : tr("Show versions"));
    if (d->tabs != nullptr) {
        d->tabs->setTabName(d->tab, tr("Versions"));
    }
    if (d->options != nullptr) {
        d->options->setToolTip(tr("Additional options"));
    }
}

void TextDocumentView::designSystemChangeEvent(DesignSystemChangeEvent* _event)
{
    Widget::designSystemChangeEvent(_event);
    if (d->panel == nullptr) {
        return;
    }
    d->panel->setBackgroundColor(DesignSystem::color().primary());
    d->tabs->setTextColor(DesignSystem::color().onPrimary());
    d->tabs->setBackgroundColor(DesignSystem::color().primary());
    d->list->setBackgroundColor(DesignSystem::color().primary());
    d->list->setTextColor(DesignSystem::color().onPrimary());
    auto palette = d->status->palette();
    palette.setColor(QPalette::WindowText, DesignSystem::color().onPrimary());
    d->status->setPalette(palette);
    d->status->setContentsMargins(DesignSystem::layout().px16(), DesignSystem::layout().px12(),
                                  DesignSystem::layout().px16(), DesignSystem::layout().px12());
}

} // namespace Ui
