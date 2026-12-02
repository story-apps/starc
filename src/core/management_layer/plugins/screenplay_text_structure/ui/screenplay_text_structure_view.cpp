#include "screenplay_text_structure_view.h"

#include "screenplay_text_structure_delegate.h"

#include <business_layer/document/screenplay/text/screenplay_text_document.h>
#include <business_layer/model/screenplay/screenplay_information_model.h>
#include <business_layer/model/screenplay/text/screenplay_text_model.h>
#include <business_layer/model/text/text_model_group_item.h>
#include <business_layer/templates/screenplay_template.h>
#include <business_layer/templates/templates_facade.h>
#include <data_layer/storage/settings_storage.h>
#include <data_layer/storage/storage_facade.h>
#include <interfaces/management_layer/i_document_manager.h>
#include <ui/design_system/design_system.h>
#include <ui/modules/counters_info/counters_info_widget.h>
#include <ui/widgets/label/label.h>
#include <ui/widgets/scroll_bar/scroll_bar.h>
#include <ui/widgets/shadow/shadow.h>
#include <ui/widgets/text_edit/page/page_text_edit.h>
#include <ui/widgets/tree/tree.h>
#include <utils/helpers/time_helper.h>

#include <QAction>
#include <QSortFilterProxyModel>
#include <QStringListModel>
#include <QVBoxLayout>


namespace Ui {

class ScreenplayTextStructureView::Implementation
{
public:
    explicit Implementation(QWidget* _parent);

    /**
     * @brief Обновить счётчики
     */
    void updateCounters();


    QSortFilterProxyModel* model = nullptr;

    IconsMidLabel* backIcon = nullptr;
    Subtitle2Label* backText = nullptr;
    Tree* content = nullptr;
    ScreenplayTextStructureDelegate* contentDelegate = nullptr;
    CountersInfoWidget* countersWidget = nullptr;

    /**
     * @brief Редактор текста, который будет использоваться для подсчёта кол-ва страниц, если в
     *        приложении ещё не был открыт редактор текста модели, структуру которого отображаем
     */
    QScopedPointer<PageTextEdit> textEdit;
};

ScreenplayTextStructureView::Implementation::Implementation(QWidget* _parent)
    : backIcon(new IconsMidLabel(_parent))
    , backText(new Subtitle2Label(_parent))
    , content(new Tree(_parent))
    , contentDelegate(new ScreenplayTextStructureDelegate(content))
    , countersWidget(new CountersInfoWidget(_parent))
{
    backIcon->setIcon(u8"\U000F0141");

    content->setContextMenuPolicy(Qt::CustomContextMenu);
    content->setDragDropEnabled(true);
    content->setSelectionMode(QAbstractItemView::ExtendedSelection);
    content->setItemDelegate(contentDelegate);

    countersWidget->setSettingsCounterModuleKey(QLatin1String("screenplay"));

    new Shadow(Qt::TopEdge, content);
    new Shadow(Qt::BottomEdge, content);
}

void ScreenplayTextStructureView::Implementation::updateCounters()
{
    if (model == nullptr || model->sourceModel() == nullptr) {
        return;
    }

    auto screenplayModel = qobject_cast<BusinessLayer::ScreenplayTextModel*>(model->sourceModel());
    if (screenplayModel == nullptr) {
        return;
    }

    const auto pageCount = [this, screenplayModel] {
        //
        // Если в модели уже задано количество страниц, то используем его
        //
        if (screenplayModel->scriptPageCount() > 0) {
            textEdit.reset();
            return screenplayModel->scriptPageCount();
        }

        //
        // А если не задано, то придётся считать вручную
        // NOTE: это возможно, когда не был активирован редактор текста сценария
        //
        if (textEdit.isNull()) {
            const auto& screenplayTemplate = BusinessLayer::TemplatesFacade::screenplayTemplate(
                screenplayModel->informationModel()->templateId());

            textEdit.reset(new PageTextEdit);
            textEdit->setUsePageMode(true);
            textEdit->setPageSpacing(0);
            textEdit->setPageFormat(screenplayTemplate.pageSizeId());
            textEdit->setPageMarginsMm(screenplayTemplate.pageMargins());
            auto novelDocument = new BusinessLayer::ScreenplayTextDocument(textEdit.data());
            textEdit->setDocument(novelDocument);

            const bool canChangeModel = false;
            novelDocument->setModel(screenplayModel, canChangeModel);
        }

        return textEdit->document()->pageCount();
    }();

    countersWidget->setCounters({
        QString("%1: %2").arg(tr("Duration"), TimeHelper::toString(screenplayModel->duration())),
        tr("%n page(s)", "", pageCount),
        tr("%n scene(s)", "", screenplayModel->scenesCount()),
        tr("%n word(s)", "", screenplayModel->wordsCount()),
        tr("%n character(s)", "", screenplayModel->charactersCount().first),
        tr("%n character(s) with spaces", "", screenplayModel->charactersCount().second),
    });
}


// ****


ScreenplayTextStructureView::ScreenplayTextStructureView(QWidget* _parent)
    : AbstractNavigator(_parent)
    , d(new Implementation(this))
{
    QHBoxLayout* topLayout = new QHBoxLayout;
    topLayout->setContentsMargins({});
    topLayout->setSpacing(0);
    topLayout->addWidget(d->backIcon);
    topLayout->addWidget(d->backText, 1);

    QVBoxLayout* layout = new QVBoxLayout;
    layout->setContentsMargins({});
    layout->setSpacing(0);
    layout->addLayout(topLayout);
    layout->addWidget(d->content);
    layout->addWidget(d->countersWidget);
    setLayout(layout);


    connect(d->backIcon, &AbstractLabel::clicked, this, &ScreenplayTextStructureView::backPressed);
    connect(d->backText, &AbstractLabel::clicked, this, &ScreenplayTextStructureView::backPressed);
    connect(d->content, &Tree::clicked, this,
            &ScreenplayTextStructureView::currentModelIndexChanged);
    connect(d->content, &Tree::doubleClicked, this,
            &ScreenplayTextStructureView::currentModelIndexChanged);
    connect(this, &ScreenplayTextStructureView::currentModelIndexChanged, this,
            [this](const QModelIndex& _index) {
                if (auto model = qobject_cast<QSortFilterProxyModel*>(d->content->model())) {
                    emit sourceIndexSelected(model->mapToSource(_index));
                }
            });
    connect(d->content, &Tree::customContextMenuRequested, this, [this](const QPoint& _pos) {
        emit customContextMenuRequested(d->content->mapToParent(_pos));
    });
}

ScreenplayTextStructureView::~ScreenplayTextStructureView() = default;

QWidget* ScreenplayTextStructureView::asQWidget()
{
    return this;
}

void ScreenplayTextStructureView::setEditingMode(ManagementLayer::DocumentEditingMode _mode)
{
    const auto readOnly = _mode != ManagementLayer::DocumentEditingMode::Edit;
    d->content->setContextMenuPolicy(readOnly ? Qt::NoContextMenu : Qt::CustomContextMenu);
    d->content->setDragDropEnabled(!readOnly);
}

void ScreenplayTextStructureView::setCurrentModelIndex(const QModelIndex& _mappedIndex)
{
    d->content->setCurrentIndex(_mappedIndex);
}

void ScreenplayTextStructureView::setSourceModelIndex(const QModelIndex& _index)
{
    auto model = qobject_cast<QSortFilterProxyModel*>(d->content->model());
    if (!_index.isValid() || model == nullptr || _index.model() != model->sourceModel()) {
        return;
    }

    auto index = _index;
    while (index.isValid()) {
        const auto mapped = model->mapFromSource(index);
        if (mapped.isValid()) {
            setCurrentModelIndex(mapped);
            return;
        }
        index = index.parent();
    }
}

void ScreenplayTextStructureView::reconfigure()
{
    const bool showSceneEighths
        = settingsValue(DataStorageLayer::kComponentsScreenplayDurationUseEighthsKey).toBool();
    d->contentDelegate->setUseEighths(showSceneEighths);

    const bool showSceneNumber
        = settingsValue(DataStorageLayer::kComponentsScreenplayNavigatorShowSceneNumberKey)
              .toBool();
    d->contentDelegate->showSceneNumber(showSceneNumber);

    const bool showSceneText
        = settingsValue(DataStorageLayer::kComponentsScreenplayNavigatorShowSceneTextKey).toBool();
    if (showSceneText == false) {
        d->contentDelegate->setTextLinesSize(0);
    } else {
        const int sceneTextLines
            = settingsValue(DataStorageLayer::kComponentsScreenplayNavigatorSceneTextLinesKey)
                  .toInt();
        d->contentDelegate->setTextLinesSize(sceneTextLines);
    }

    d->content->setItemDelegate(nullptr);
    d->content->setItemDelegate(d->contentDelegate);
}

void ScreenplayTextStructureView::setTitle(const QString& _title)
{
    d->backText->setText(_title);
}

void ScreenplayTextStructureView::setModel(QAbstractItemModel* _model)
{
    if (d->model != nullptr) {
        d->model->disconnect(this);
        d->textEdit.reset();
    }

    d->content->setModel(_model);

    d->model = qobject_cast<QSortFilterProxyModel*>(_model);
    if (d->model != nullptr) {
        connect(d->model, &QSortFilterProxyModel::modelReset, this,
                [this] { d->updateCounters(); });
        connect(d->model, &QSortFilterProxyModel::dataChanged, this,
                [this] { d->updateCounters(); });
        connect(d->model, &QSortFilterProxyModel::rowsInserted, this,
                [this] { d->updateCounters(); });
        connect(d->model, &QSortFilterProxyModel::rowsMoved, this, [this] { d->updateCounters(); });
        connect(d->model, &QSortFilterProxyModel::rowsRemoved, this,
                [this] { d->updateCounters(); });
    }
}

QModelIndexList ScreenplayTextStructureView::selectedIndexes() const
{
    return d->content->selectedIndexes();
}

void ScreenplayTextStructureView::expandAll()
{
    d->content->expandAll();
}

void ScreenplayTextStructureView::collapseAll()
{
    d->content->collapseAll();
}

void ScreenplayTextStructureView::updateTranslations()
{
    d->updateCounters();
}

void ScreenplayTextStructureView::designSystemChangeEvent(DesignSystemChangeEvent* _event)
{
    Widget::designSystemChangeEvent(_event);

    setBackgroundColor(DesignSystem::color().primary());
    auto backTextColor = DesignSystem::color().onPrimary();
    backTextColor.setAlphaF(Ui::DesignSystem::inactiveTextOpacity());
    for (auto widget : std::vector<Widget*>{
             d->backIcon,
             d->backText,
         }) {
        widget->setBackgroundColor(DesignSystem::color().primary());
        widget->setTextColor(backTextColor);
    }
    d->content->setBackgroundColor(DesignSystem::color().primary());
    d->content->setTextColor(DesignSystem::color().onPrimary());

    d->backIcon->setContentsMargins(QMarginsF(isLeftToRight() ? Ui::DesignSystem::layout().px12()
                                                              : Ui::DesignSystem::layout().px4(),
                                              Ui::DesignSystem::compactLayout().px8(),
                                              isLeftToRight() ? Ui::DesignSystem::layout().px4()
                                                              : Ui::DesignSystem::layout().px12(),
                                              Ui::DesignSystem::compactLayout().px8())
                                        .toMargins());
    d->backText->setContentsMargins(
        QMarginsF(isLeftToRight() ? 0.0 : Ui::DesignSystem::layout().px16(),
                  Ui::DesignSystem::compactLayout().px12(),
                  isLeftToRight() ? Ui::DesignSystem::layout().px16() : 0.0,
                  Ui::DesignSystem::compactLayout().px12())
            .toMargins());
}

} // namespace Ui
