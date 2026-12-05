#include "screenplay_text_manager.h"

#include "screenplay_text_view.h"
#include "ui/compliance_check_result_view.h"
#include "ui/dictionaries_view.h"

#include <business_layer/compliance/compliance_checker.h>
#include <business_layer/model/screenplay/screenplay_dictionaries_model.h>
#include <business_layer/model/screenplay/screenplay_information_model.h>
#include <business_layer/model/screenplay/text/screenplay_text_model.h>
#include <business_layer/model/screenplay/text/screenplay_text_model_scene_item.h>
#include <business_layer/model/text/text_model_text_item.h>
#include <business_layer/templates/text_template.h>
#include <data_layer/storage/settings_storage.h>
#include <data_layer/storage/storage_facade.h>
#include <domain/document_object.h>
#include <ui/modules/bookmarks/bookmark_dialog.h>
#include <utils/logging.h>
#include <utils/shugar.h>

#include <QApplication>
#include <QFileDialog>
#include <QStringListModel>


namespace ManagementLayer {

namespace {

const int kSceneIntrosIndex = 0;
const int kSceneTimesIndex = 1;
const int kCharacterExtensionsIndex = 2;
const int kTransitionIndex = 3;

const QLatin1String kSettingsKey("screenplay-text");
QString cursorPositionFor(Domain::DocumentObject* _item)
{
    return QString("%1/%2/last-cursor").arg(kSettingsKey, _item->uuid().toString());
}
QString verticalScrollFor(Domain::DocumentObject* _item)
{
    return QString("%1/%2/vertical-scroll").arg(kSettingsKey, _item->uuid().toString());
}

} // namespace

class ScreenplayTextManager::Implementation
{
public:
    explicit Implementation(ScreenplayTextManager* _q);

    /**
     * @brief Создать представление
     */
    Ui::ScreenplayTextView* createView(BusinessLayer::AbstractModel* _model);

    /**
     * @brief Связать заданную модель и представление
     */
    void setModelForView(BusinessLayer::AbstractModel* _model, Ui::ScreenplayTextView* _view);


    /**
     * @brief Получить модель связанную с заданным представлением
     */
    QPointer<BusinessLayer::ScreenplayTextModel> modelForView(Ui::ScreenplayTextView* _view) const;


    /**
     * @brief Работа с параметрами отображения представления
     */
    void loadModelAndViewSettings(BusinessLayer::AbstractModel* _model,
                                  Ui::ScreenplayTextView* _view);
    void saveModelAndViewSettings(BusinessLayer::AbstractModel* _model,
                                  Ui::ScreenplayTextView* _view);

    /**
     * @brief Обновить переводы
     */
    void updateTranslations();

    /**
     * @brief Обновить список элементов словаря в редакторе словарей
     */
    void updateDictionaryItemsList(int _dictionaryType, Ui::ScreenplayTextView* _view);


    ScreenplayTextManager* q = nullptr;

    /**
     * @brief Модель типов справочников
     */
    QStringListModel* dictionariesTypesModel = nullptr;

    /**
     * @brief Элементы выбранного пользователем справочника
     */
    QStringListModel* dictionaryItemsModel = nullptr;

    /**
     * @brief Проверяльщик требований к сценариям в проекте
     */
    BusinessLayer::ComplianceChecker* complianceChecker = nullptr;

    /**
     * @brief Предаставление для основного окна
     */
    Ui::ScreenplayTextView* view = nullptr;
    Ui::ScreenplayTextView* secondaryView = nullptr;

    /**
     * @brief Все созданные представления с моделями, которые в них отображаются
     */
    struct ViewAndModel {
        QPointer<Ui::ScreenplayTextView> view;
        QPointer<BusinessLayer::ScreenplayTextModel> model;
    };
    QVector<ViewAndModel> allViews;
};

ScreenplayTextManager::Implementation::Implementation(ScreenplayTextManager* _q)
    : q(_q)
    , dictionariesTypesModel(new QStringListModel(q))
    , dictionaryItemsModel(new QStringListModel(q))
    , complianceChecker(new BusinessLayer::ComplianceChecker(q))
{
}

Ui::ScreenplayTextView* ScreenplayTextManager::Implementation::createView(
    BusinessLayer::AbstractModel* _model)
{
    Log::info("Create screenplay text view for model");
    auto view = new Ui::ScreenplayTextView;
    view->installEventFilter(q);
    view->dictionariesView()->setTypes(dictionariesTypesModel);
    view->dictionariesView()->setDictionaryItems(dictionaryItemsModel);
    setModelForView(_model, view);

    connect(view, &Ui::ScreenplayTextView::currentModelIndexChanged, q,
            &ScreenplayTextManager::currentModelIndexChanged);
    //
    auto showBookmarkDialog = [this, view](Ui::BookmarkDialog::DialogType _type) {
        auto item = modelForView(view)->itemForIndex(view->currentModelIndex());
        if (item->type() != BusinessLayer::TextModelItemType::Text) {
            return;
        }

        auto dialog = new Ui::BookmarkDialog(view->topLevelWidget());
        dialog->setDialogType(_type);
        if (_type == Ui::BookmarkDialog::DialogType::Edit) {
            const auto textItem = static_cast<BusinessLayer::TextModelTextItem*>(item);
            dialog->setBookmarkName(textItem->bookmark()->name);
            dialog->setBookmarkColor(textItem->bookmark()->color);
        }
        connect(dialog, &Ui::BookmarkDialog::savePressed, q, [this, view, item, dialog] {
            auto textItem = static_cast<BusinessLayer::TextModelTextItem*>(item);
            textItem->setBookmark({ dialog->bookmarkColor(), dialog->bookmarkName() });
            modelForView(view)->updateItem(textItem);

            dialog->hideDialog();
        });
        connect(dialog, &Ui::BookmarkDialog::disappeared, dialog, &Ui::BookmarkDialog::deleteLater);

        //
        // Отображаем диалог
        //
        dialog->showDialog();
    };
    connect(view, &Ui::ScreenplayTextView::addBookmarkRequested, q, [showBookmarkDialog] {
        showBookmarkDialog(Ui::BookmarkDialog::DialogType::CreateNew);
    });
    connect(view, &Ui::ScreenplayTextView::editBookmarkRequested, q,
            [showBookmarkDialog] { showBookmarkDialog(Ui::BookmarkDialog::DialogType::Edit); });
    connect(view, &Ui::ScreenplayTextView::createBookmarkRequested, q,
            [this, view](const QString& _text, const QColor& _color) {
                auto item = modelForView(view)->itemForIndex(view->currentModelIndex());
                if (item->type() != BusinessLayer::TextModelItemType::Text) {
                    return;
                }

                auto textItem = static_cast<BusinessLayer::TextModelTextItem*>(item);
                textItem->setBookmark({ _color, _text });
                modelForView(view)->updateItem(textItem);
            });
    connect(view, &Ui::ScreenplayTextView::changeBookmarkRequested, q,
            [this, view](const QModelIndex& _index, const QString& _text, const QColor& _color) {
                auto item = modelForView(view)->itemForIndex(_index);
                if (item->type() != BusinessLayer::TextModelItemType::Text) {
                    return;
                }

                auto textItem = static_cast<BusinessLayer::TextModelTextItem*>(item);
                textItem->setBookmark({ _color, _text });
                modelForView(view)->updateItem(textItem);
            });
    connect(view, &Ui::ScreenplayTextView::removeBookmarkRequested, q, [this, view] {
        auto item = modelForView(view)->itemForIndex(view->currentModelIndex());
        if (item->type() != BusinessLayer::TextModelItemType::Text) {
            return;
        }

        auto textItem = static_cast<BusinessLayer::TextModelTextItem*>(item);
        textItem->clearBookmark();
        modelForView(view)->updateItem(textItem);
    });
    //
    connect(view, &Ui::ScreenplayTextView::rephraseTextRequested, q,
            &ScreenplayTextManager::rephraseTextRequested);
    connect(view, &Ui::ScreenplayTextView::expandTextRequested, q,
            &ScreenplayTextManager::expandTextRequested);
    connect(view, &Ui::ScreenplayTextView::shortenTextRequested, q,
            &ScreenplayTextManager::shortenTextRequested);
    connect(view, &Ui::ScreenplayTextView::insertTextRequested, q,
            &ScreenplayTextManager::insertTextRequested);
    connect(view, &Ui::ScreenplayTextView::summarizeTextRequested, q,
            &ScreenplayTextManager::summarizeTextRequested);
    connect(view, &Ui::ScreenplayTextView::translateTextRequested, q,
            &ScreenplayTextManager::translateTextRequested);
    connect(view, &Ui::ScreenplayTextView::translateDocumentRequested, q,
            [this, view](const QString& _languageCode) {
                const auto model = modelForView(view);
                QVector<QString> groups;
                QString group;
                std::function<void(const QModelIndex&)> findGroups;
                findGroups
                    = [&findGroups, model, &groups, &group](const QModelIndex& _parentItemIndex) {
                          for (int row = 0; row < model->rowCount(_parentItemIndex); ++row) {
                              const auto itemIndex = model->index(row, 0, _parentItemIndex);
                              const auto item = model->itemForIndex(itemIndex);
                              switch (item->type()) {
                              case BusinessLayer::TextModelItemType::Folder: {
                                  findGroups(itemIndex);
                                  break;
                              }

                              case BusinessLayer::TextModelItemType::Group: {
                                  if (!group.isEmpty()) {
                                      groups.append(group);
                                      group.clear();
                                  }

                                  findGroups(itemIndex);
                                  break;
                              }

                              case BusinessLayer::TextModelItemType::Text: {
                                  const auto textItem
                                      = static_cast<const BusinessLayer::TextModelTextItem*>(item);
                                  if (!textItem->text().isEmpty()) {
                                      if (!group.isEmpty()) {
                                          group.append("\n");
                                      }
                                      group.append(textItem->text());
                                  }
                                  break;
                              }

                              default: {
                                  break;
                              }
                              }
                          }
                      };
                findGroups({});
                if (!group.isEmpty()) {
                    groups.append(group);
                }
                emit q->translateDocumentRequested(groups, _languageCode,
                                                   Domain::DocumentObjectType::ScreenplayText,
                                                   model->wordsCount());
            });
    connect(
        view, &Ui::ScreenplayTextView::generateSynopsisRequested, q,
        [this, view](int _maxWordsPerScene) {
            //
            // TODO: вырезать строку со списком персонажей
            //
            const auto model = modelForView(view);
            QVector<QString> scenes;
            std::function<void(const QModelIndex&)> findScenes;
            findScenes = [&findScenes, model, &scenes](const QModelIndex& _parentItemIndex) {
                for (int row = 0; row < model->rowCount(_parentItemIndex); ++row) {
                    const auto itemIndex = model->index(row, 0, _parentItemIndex);
                    const auto item = model->itemForIndex(itemIndex);
                    switch (item->type()) {
                    case BusinessLayer::TextModelItemType::Folder: {
                        findScenes(itemIndex);
                        break;
                    }

                    case BusinessLayer::TextModelItemType::Group: {
                        if (item->subtype()
                            == static_cast<int>(BusinessLayer::TextGroupType::Scene)) {
                            const auto sceneItem
                                = static_cast<const BusinessLayer::ScreenplayTextModelSceneItem*>(
                                    item);
                            scenes.append(sceneItem->text());
                        }
                        break;
                    }

                    default: {
                        break;
                    }
                    }
                }
            };
            findScenes({});
            emit q->generateSynopsisRequested(scenes, _maxWordsPerScene, model->wordsCount());
        });
    connect(view, &Ui::ScreenplayTextView::generateNovelRequested, q, [this, view] {
        //
        // TODO: вырезать строку со списком персонажей
        //
        const auto model = modelForView(view);
        QVector<QString> scenes;
        std::function<void(const QModelIndex&)> findScenes;
        findScenes = [&findScenes, model, &scenes](const QModelIndex& _parentItemIndex) {
            for (int row = 0; row < model->rowCount(_parentItemIndex); ++row) {
                const auto itemIndex = model->index(row, 0, _parentItemIndex);
                const auto item = model->itemForIndex(itemIndex);
                switch (item->type()) {
                case BusinessLayer::TextModelItemType::Folder: {
                    findScenes(itemIndex);
                    break;
                }

                case BusinessLayer::TextModelItemType::Group: {
                    if (item->subtype() == static_cast<int>(BusinessLayer::TextGroupType::Scene)) {
                        const auto sceneItem
                            = static_cast<const BusinessLayer::ScreenplayTextModelSceneItem*>(item);
                        scenes.append(sceneItem->text());
                    }
                    break;
                }

                default: {
                    break;
                }
                }
            }
        };
        findScenes({});
        emit q->generateNovelRequested(scenes, model->wordsCount());
    });
    connect(view, &Ui::ScreenplayTextView::generateTextRequested, q, [this](const QString& _text) {
        emit q->generateTextRequested({}, _text, "\n\nWrite result in fountain format.");
    });
    connect(view, &Ui::ScreenplayTextView::buyCreditsRequested, q,
            &ScreenplayTextManager::buyCreditsRequested);
    //
    connect(
        view->dictionariesView(), &Ui::DictionariesView::typeChanged, q,
        [this, view](const QModelIndex& _index) { updateDictionaryItemsList(_index.row(), view); });
    connect(view->dictionariesView(), &Ui::DictionariesView::addItemRequested, q,
            [this, view](const QModelIndex& _typeIndex) {
                auto model = modelForView(view);
                if (model == nullptr) {
                    return;
                }

                auto dictionaries = model->dictionariesModel();
                Q_ASSERT(dictionaries);
                switch (_typeIndex.row()) {
                case kSceneIntrosIndex: {
                    dictionaries->addSceneIntro("");
                    break;
                }

                case kSceneTimesIndex: {
                    dictionaries->addSceneTime("");
                    break;
                }

                case kCharacterExtensionsIndex: {
                    dictionaries->addCharacterExtension("");
                    break;
                }

                case kTransitionIndex: {
                    dictionaries->addTransition("");
                    break;
                }
                }

                view->dictionariesView()->editLastItem();
            });
    connect(view->dictionariesView(), &Ui::DictionariesView::editItemRequested, q,
            [this, view](const QModelIndex& _typeIndex, const QModelIndex& _itemIndex,
                         const QString& _item) {
                auto model = modelForView(view);
                if (modelForView(view) == nullptr) {
                    return;
                }

                auto dictionaries = model->dictionariesModel();
                Q_ASSERT(dictionaries);
                switch (_typeIndex.row()) {
                case kSceneIntrosIndex: {
                    dictionaries->setSceneIntro(_itemIndex.row(), _item);
                    break;
                }

                case kSceneTimesIndex: {
                    dictionaries->setSceneTime(_itemIndex.row(), _item);
                    break;
                }

                case kCharacterExtensionsIndex: {
                    dictionaries->setCharacterExtension(_itemIndex.row(), _item);
                    break;
                }

                case kTransitionIndex: {
                    dictionaries->setTransition(_itemIndex.row(), _item);
                    break;
                }
                }
            });
    connect(view->dictionariesView(), &Ui::DictionariesView::removeItemRequested, q,
            [this, view](const QModelIndex& _typeIndex, const QModelIndex& _itemIndex) {
                auto model = modelForView(view);
                if (modelForView(view) == nullptr) {
                    return;
                }

                auto dictionaries = model->dictionariesModel();
                Q_ASSERT(dictionaries);
                switch (_typeIndex.row()) {
                case kSceneIntrosIndex: {
                    dictionaries->removeSceneIntro(_itemIndex.row());
                    break;
                }

                case kSceneTimesIndex: {
                    dictionaries->removeSceneTime(_itemIndex.row());
                    break;
                }

                case kCharacterExtensionsIndex: {
                    dictionaries->removeCharacterExtension(_itemIndex.row());
                    break;
                }

                case kTransitionIndex: {
                    dictionaries->removeTransition(_itemIndex.row());
                    break;
                }
                }
            });
    //
    connect(complianceChecker, &BusinessLayer::ComplianceChecker::checkingFinished,
            view->complianceCheckResultView(), &Ui::ComplianceCheckResultView::setCheckResults);


    updateTranslations();

    Log::info("Screenplay text view created");

    return view;
}

void ScreenplayTextManager::Implementation::setModelForView(BusinessLayer::AbstractModel* _model,
                                                            Ui::ScreenplayTextView* _view)
{
    Log::info("[ScreenplayTextManager] Set model for view");

    constexpr int invalidIndex = -1;
    int viewIndex = invalidIndex;
    for (int index = 0; index < allViews.size(); ++index) {
        if (allViews[index].view == _view) {
            if (allViews[index].model == _model) {
                return;
            }

            viewIndex = index;
            break;
        }
    }

    //
    // Если модель была задана
    //
    if (viewIndex != invalidIndex && allViews[viewIndex].model != nullptr) {
        Log::debug("[ScreenplayTextManager] Disconnect old model");
        auto model = allViews[viewIndex].model;
        //
        // ... сохраняем параметры
        //
        saveModelAndViewSettings(model, _view);
        //
        // ... разрываем соединения
        //
        _view->disconnect(model);
        _view->disconnect(model->dictionariesModel());
        model->disconnect(_view);
        model->disconnect(complianceChecker);
        model->dictionariesModel()->disconnect(_view);
        model->informationModel()->disconnect(complianceChecker);
    }

    //
    // Определяем новую модель
    //
    Log::debug("[ScreenplayTextManager] Init new model");
    auto model = qobject_cast<BusinessLayer::ScreenplayTextModel*>(_model);
    if (_model != nullptr) {
        if (model == nullptr) {
            Log::critical("[ScreenplayTextManager] Can't init model: unexpected model type");
        } else {
            bool isModelComplete = false;
            do {
                Log::trace("[ScreenplayTextManager] Check model document");
                if (model->document() == nullptr) {
                    Log::critical("[ScreenplayTextManager] Model document is null");
                    break;
                }

                Log::trace("[ScreenplayTextManager] Check model information model");
                if (model->informationModel() == nullptr) {
                    Log::critical("[ScreenplayTextManager] Model information model is null");
                    break;
                }

                Log::trace("[ScreenplayTextManager] Check model information model document");
                if (model->informationModel()->document() == nullptr) {
                    Log::critical(
                        "[ScreenplayTextManager] Model information model document is null");
                    break;
                }

                Log::trace("[ScreenplayTextManager] Check model dictionaries model");
                if (model->dictionariesModel() == nullptr) {
                    Log::critical("[ScreenplayTextManager] Model dictionaries model is null");
                    break;
                }

                isModelComplete = true;
            }
            once;

            if (!isModelComplete) {
                Log::critical("[ScreenplayTextManager] Can't init model: incomplete model data");
                model = nullptr;
            }
        }
    }

    Log::debug("[ScreenplayTextManager] Set model for view");
    _view->setModel(model);

    Log::debug("[ScreenplayTextManager] Add model and view to views list");

    //
    // Обновляем связь представления с моделью
    //
    if (viewIndex != invalidIndex) {
        allViews[viewIndex].model = model;
    }
    //
    // Или сохраняем связь представления с моделью
    //
    else {
        allViews.append({ _view, model });
    }

    //
    // Если новая модель задана
    //
    if (model != nullptr) {
        Log::debug("[ScreenplayTextManager] Setup new model");
        //
        // ... загрузим параметры
        //
        loadModelAndViewSettings(model, _view);
        updateDictionaryItemsList(kSceneIntrosIndex, _view);
        //
        // ... выполним проверку требований
        //
        auto restartComplianceCheck = [this, model] {
            complianceChecker->setScreenplay(model->informationModel()->document()->content(),
                                             model->document()->content());
        };
        restartComplianceCheck();
        //
        // ... настраиваем соединения
        //
        connect(model->dictionariesModel(),
                &BusinessLayer::ScreenplayDictionariesModel::sceneIntrosChanged, _view,
                [this, _view] {
                    if (_view->dictionariesView()->currentTypeIndex().row() == kSceneIntrosIndex) {
                        updateDictionaryItemsList(kSceneIntrosIndex, _view);
                    }
                });
        connect(model->dictionariesModel(),
                &BusinessLayer::ScreenplayDictionariesModel::sceneTimesChanged, _view,
                [this, _view] {
                    if (_view->dictionariesView()->currentTypeIndex().row() == kSceneTimesIndex) {
                        updateDictionaryItemsList(kSceneTimesIndex, _view);
                    }
                });
        connect(model->dictionariesModel(),
                &BusinessLayer::ScreenplayDictionariesModel::charactersExtensionsChanged, _view,
                [this, _view] {
                    if (_view->dictionariesView()->currentTypeIndex().row()
                        == kCharacterExtensionsIndex) {
                        updateDictionaryItemsList(kCharacterExtensionsIndex, _view);
                    }
                });
        connect(model->dictionariesModel(),
                &BusinessLayer::ScreenplayDictionariesModel::transitionsChanged, _view,
                [this, _view] {
                    if (_view->dictionariesView()->currentTypeIndex().row() == kTransitionIndex) {
                        updateDictionaryItemsList(kTransitionIndex, _view);
                    }
                });
        //
        connect(model->informationModel(),
                &BusinessLayer::ScreenplayInformationModel::contentsChanged, complianceChecker,
                restartComplianceCheck);
        connect(model, &BusinessLayer::ScreenplayTextModel::contentsChanged, complianceChecker,
                restartComplianceCheck);
    }

    Log::info("Model for view set");
}

QPointer<BusinessLayer::ScreenplayTextModel> ScreenplayTextManager::Implementation::modelForView(
    Ui::ScreenplayTextView* _view) const
{
    for (auto& viewAndModel : allViews) {
        if (viewAndModel.view == _view) {
            return viewAndModel.model;
        }
    }
    return {};
}

void ScreenplayTextManager::Implementation::loadModelAndViewSettings(
    BusinessLayer::AbstractModel* _model, Ui::ScreenplayTextView* _view)
{
    const auto cursorPosition = settingsValue(cursorPositionFor(_model->document()), 0).toInt();
    _view->setCursorPosition(cursorPosition);
    const auto verticalScroll = settingsValue(verticalScrollFor(_model->document()), 0).toInt();
    _view->setVerticalScroll(verticalScroll);

    _view->loadViewSettings();
}

void ScreenplayTextManager::Implementation::saveModelAndViewSettings(
    BusinessLayer::AbstractModel* _model, Ui::ScreenplayTextView* _view)
{
    if (_view->isTemporaryDocument()) {
        return;
    }

    setSettingsValue(cursorPositionFor(_model->document()), _view->cursorPosition());
    setSettingsValue(verticalScrollFor(_model->document()), _view->verticalScroll());

    _view->saveViewSettings();
}

void ScreenplayTextManager::Implementation::updateTranslations()
{
    dictionariesTypesModel->setStringList({
        tr("Scene intro"),
        tr("Scene time"),
        tr("Character extension"),
        tr("Transition"),
    });
}

void ScreenplayTextManager::Implementation::updateDictionaryItemsList(int _dictionaryType,
                                                                      Ui::ScreenplayTextView* _view)
{
    auto model = modelForView(_view);
    if (model == nullptr) {
        return;
    }

    switch (_dictionaryType) {
    case kSceneIntrosIndex: {
        dictionaryItemsModel->setStringList(model->dictionariesModel()->sceneIntros().toList());
        break;
    }

    case kSceneTimesIndex: {
        dictionaryItemsModel->setStringList(model->dictionariesModel()->sceneTimes().toList());
        break;
    }

    case kCharacterExtensionsIndex: {
        dictionaryItemsModel->setStringList(
            model->dictionariesModel()->characterExtensions().toList());
        break;
    }

    case kTransitionIndex: {
        dictionaryItemsModel->setStringList(model->dictionariesModel()->transitions().toList());
        break;
    }

    default: {
        dictionaryItemsModel->setStringList({});
        break;
    }
    }
}


// ****


ScreenplayTextManager::ScreenplayTextManager(QObject* _parent)
    : QObject(_parent)
    , d(new Implementation(this))
{
    Log::info("Init screenplay text manager");
}

ScreenplayTextManager::~ScreenplayTextManager() = default;

QObject* ScreenplayTextManager::asQObject()
{
    return this;
}

Ui::IDocumentView* ScreenplayTextManager::view()
{
    return d->view;
}

Ui::IDocumentView* ScreenplayTextManager::view(BusinessLayer::AbstractModel* _model)
{
    if (d->view == nullptr) {
        d->view = d->createView(_model);

        connect(d->view, &Ui::ScreenplayTextView::currentModelIndexChanged, this,
                &ScreenplayTextManager::viewCurrentModelIndexChanged);
    } else {
        d->setModelForView(_model, d->view);
    }

    return d->view;
}

Ui::IDocumentView* ScreenplayTextManager::secondaryView()
{
    return d->secondaryView;
}

Ui::IDocumentView* ScreenplayTextManager::secondaryView(BusinessLayer::AbstractModel* _model)
{
    if (d->secondaryView == nullptr) {
        d->secondaryView = d->createView(_model);
    } else {
        d->setModelForView(_model, d->secondaryView);
    }

    return d->secondaryView;
}

Ui::IDocumentView* ScreenplayTextManager::createView(BusinessLayer::AbstractModel* _model)
{
    return d->createView(_model);
}

void ScreenplayTextManager::resetModels()
{
    for (auto& viewAndModel : d->allViews) {
        if (viewAndModel.view.isNull()) {
            continue;
        }

        d->setModelForView(nullptr, viewAndModel.view);
    }
}

void ScreenplayTextManager::reconfigure(const QStringList& _changedSettingsKeys)
{
    for (const auto& view : std::as_const(d->allViews)) {
        if (!view.view.isNull()) {
            view.view->reconfigure(_changedSettingsKeys);
        }
    }
}

void ScreenplayTextManager::bind(IDocumentManager* _manager)
{
    Q_ASSERT(_manager);
    if (_manager == nullptr || _manager == this) {
        return;
    }

    //
    // Т.к. навигатор соединяется только с главным инстансом редактора, проверяем создан ли он
    //
    if (_manager->isNavigationManager()) {
        const auto isConnectedFirstTime
            = connect(_manager->asQObject(), SIGNAL(currentModelIndexChanged(QModelIndex)), this,
                      SLOT(setViewCurrentModelIndex(QModelIndex)), Qt::UniqueConnection);

        //
        // Ставим в очередь событие нотификацию о смене текущей сцены,
        // чтобы навигатор отобразил её при первом открытии
        //
        if (isConnectedFirstTime && d->view != nullptr) {
            QMetaObject::invokeMethod(
                this, [this] { emit viewCurrentModelIndexChanged(d->view->currentModelIndex()); },
                Qt::QueuedConnection);
        }
    }
    //
    // Между собой можно соединить любые менеджеры редакторов
    //
    else {
        connect(_manager->asQObject(), SIGNAL(currentModelIndexChanged(QModelIndex)), this,
                SLOT(setCurrentModelIndex(QModelIndex)), Qt::UniqueConnection);
    }
}

void ScreenplayTextManager::saveSettings()
{
    for (auto& viewAndModel : d->allViews) {
        if (viewAndModel.model.isNull() || viewAndModel.view.isNull()) {
            continue;
        }

        d->saveModelAndViewSettings(viewAndModel.model, viewAndModel.view);
    }
}

void ScreenplayTextManager::setProjectInfo(
    bool _isRemote, bool _isOwner, bool _allowGrantAccessToProject, bool _canBeSentForChecking,
    const QVector<BusinessLayer::ComplianceRule>& _complianceRules)
{
    Q_UNUSED(_isRemote)
    Q_UNUSED(_isOwner)
    Q_UNUSED(_allowGrantAccessToProject)
    Q_UNUSED(_canBeSentForChecking)

    d->complianceChecker->setRules(_complianceRules);

    for (auto& viewAndModel : d->allViews) {
        if (viewAndModel.view.isNull()) {
            continue;
        }

        viewAndModel.view->setComplianceCheckResultAvailable(!_complianceRules.isEmpty());
    }
}

void ScreenplayTextManager::setEditingMode(DocumentEditingMode _mode)
{
    for (auto& viewAndModel : d->allViews) {
        if (viewAndModel.view.isNull()) {
            continue;
        }

        viewAndModel.view->setEditingMode(_mode);
    }
}

void ScreenplayTextManager::setAvailableCredits(int _credits)
{
    for (auto& viewAndModel : d->allViews) {
        if (viewAndModel.view.isNull()) {
            continue;
        }

        viewAndModel.view->setAvailableCredits(_credits);
    }
}

bool ScreenplayTextManager::eventFilter(QObject* _watched, QEvent* _event)
{
    if (_event->type() == QEvent::LanguageChange && _watched == d->view) {
        d->updateTranslations();
    }

    return QObject::eventFilter(_watched, _event);
}

void ScreenplayTextManager::setViewCurrentModelIndex(const QModelIndex& _index)
{
    QSignalBlocker blocker(this);

    if (!_index.isValid() || d->view == nullptr) {
        return;
    }

    d->view->setCurrentModelIndex(_index);
    d->view->setFocus();
}

void ScreenplayTextManager::setCurrentModelIndex(const QModelIndex& _index)
{
    QSignalBlocker blocker(this);

    if (!_index.isValid()) {
        return;
    }

    for (const auto& viewAndModel : std::as_const(d->allViews)) {
        if (!viewAndModel.view.isNull()) {
            viewAndModel.view->setCurrentModelIndex(_index);
        }
    }
}

} // namespace ManagementLayer
