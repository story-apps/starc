#include <business_layer/model/characters/characters_model.h>
#include <business_layer/model/locations/locations_model.h>
#include <business_layer/model/screenplay/screenplay_dictionaries_model.h>
#include <business_layer/model/screenplay/screenplay_information_model.h>
#include <business_layer/model/screenplay/text/screenplay_text_model.h>
#include <business_layer/model/structure/structure_model.h>
#include <business_layer/model/text/text_model_text_item.h>
#include <business_layer/templates/text_template.h>
#include <domain/document_object.h>
#include <domain/objects_builder.h>
#include <interfaces/management_layer/i_document_manager.h>
#include <management_layer/content/project/project_models_facade.h>
#include <management_layer/plugins/screenplay_text/screenplay_text_view.h>
#include <management_layer/plugins/screenplay_text/text/screenplay_text_edit.h>
#include <management_layer/plugins/screenplay_text_structure/screenplay_text_structure_manager.h>
#include <ui/modules/bookmarks/bookmarks_model.h>
#include <ui/modules/comments/comments_model.h>
#include <ui/modules/comments/comments_view.h>
#include <ui/widgets/floating_tool_bar/comparison_toolbar.h>
#include <ui/widgets/text_edit/scalable_wrapper/scalable_wrapper.h>
#include <ui/widgets/tree/tree.h>

#include <QAction>
#include <QAbstractProxyModel>
#include <QGraphicsProxyWidget>
#include <QSet>
#include <QtTest>

using namespace BusinessLayer;
using ManagementLayer::DocumentEditingMode;

namespace {

std::unique_ptr<Domain::DocumentObject> makeDocument(Domain::DocumentObjectType _type)
{
    return std::unique_ptr<Domain::DocumentObject>(
        Domain::ObjectsBuilder::createDocument({}, QUuid::createUuid(), _type, QByteArray(""), {}));
}

Ui::ScreenplayTextEdit* textEdit(Ui::ScreenplayTextView& _view)
{
    auto wrapper = _view.findChild<ScalableWrapper*>();
    if (wrapper == nullptr) {
        return nullptr;
    }
    for (auto item : wrapper->scene()->items()) {
        if (auto proxy = qgraphicsitem_cast<QGraphicsProxyWidget*>(item)) {
            if (auto editor = qobject_cast<Ui::ScreenplayTextEdit*>(proxy->widget())) {
                return editor;
            }
        }
    }
    return nullptr;
}

} // namespace

class ScreenplayVersionsTest : public QObject
{
    Q_OBJECT

signals:
    void documentVersionsReceived(const QUuid& _uuid,
                                  const QVector<Domain::DocumentVersionInfo>& _versions,
                                  bool _success);
    void documentVersionReceived(qint64 _id, const QUuid& _uuid, const QByteArray& _content,
                                 bool _success);

private slots:
    void previewsOnlyTheSelectedVersion()
    {
        auto informationDocument = makeDocument(Domain::DocumentObjectType::Screenplay);
        ScreenplayInformationModel information;
        information.setDocument(informationDocument.get());
        auto dictionariesDocument = makeDocument(Domain::DocumentObjectType::ScreenplayDictionaries);
        ScreenplayDictionariesModel dictionaries;
        dictionaries.setDocument(dictionariesDocument.get());
        auto charactersDocument = makeDocument(Domain::DocumentObjectType::Characters);
        CharactersModel characters;
        characters.setDocument(charactersDocument.get());
        auto locationsDocument = makeDocument(Domain::DocumentObjectType::Locations);
        LocationsModel locations;
        locations.setDocument(locationsDocument.get());
        auto document = makeDocument(Domain::DocumentObjectType::ScreenplayText);
        ScreenplayTextModel source;
        source.setInformationModel(&information);
        source.setDictionariesModel(&dictionaries);
        source.setCharactersModel(&characters);
        source.setLocationsModel(&locations);
        source.setDocument(document.get());
        auto item = source.createTextItem();
        item->setParagraphType(TextParagraphType::Action);
        item->setText("Current screenplay");
        source.appendItem(item, source.itemForIndex(source.index(0, 0)));
        source.saveChanges();
        const auto currentContent = document->content();
        QVERIFY(currentContent.contains("Current screenplay"));

        StructureModel structure;
        ManagementLayer::ProjectModelsFacade facade(&structure, nullptr, nullptr);
        Ui::ScreenplayTextView view;
        view.setModel(&source);
        view.setEditingMode(DocumentEditingMode::Edit);
        view.resize(1050, 750);
        view.show();
        auto action = view.findChild<QAction*>("showDocumentVersions");
        auto list = view.findChild<Tree*>("documentVersionsList");
        auto editor = textEdit(view);
        QVERIFY(action != nullptr);
        QVERIFY(list != nullptr);
        QVERIFY(editor != nullptr);
        QVERIFY(!action->isVisible());
        view.setCursorPosition(3);
        const auto cursor = view.cursorPosition();

        QSignalSpy listRequests(&view, &Ui::ScreenplayTextView::documentVersionsRequested);
        QSet<qint64> snapshotRequests;
        connect(&view, &Ui::ScreenplayTextView::documentVersionRequested, this,
                [&](qint64 _id, const QUuid& _uuid) {
                    QCOMPARE(_uuid, document->uuid());
                    snapshotRequests.insert(_id);
                });
        QVERIFY(connect(
            this, SIGNAL(documentVersionsReceived(QUuid, QVector<Domain::DocumentVersionInfo>, bool)),
            &view, SLOT(setDocumentVersions(QUuid, QVector<Domain::DocumentVersionInfo>, bool))));
        QVERIFY(connect(this, SIGNAL(documentVersionReceived(qint64, QUuid, QByteArray, bool)),
                        &view, SLOT(setDocumentVersion(qint64, QUuid, QByteArray, bool))));
        QSignalSpy modelChanges(&view, &Ui::ScreenplayTextView::historicalViewChanged);
        view.configureDocumentVersions(true, [&](auto _source, const auto& _content) {
            return std::unique_ptr<TextModel>(facade.createTemporaryTextModel(_source, _content));
        });
        QVERIFY(action->isVisible());
        const auto now = QDateTime::currentDateTime();
        const QVector<Domain::DocumentVersionInfo> versions{
            { 10, now.addDays(-1), "Author" },
            { 20, now, "Author" },
        };

        const auto uuid = document->uuid();
        const auto otherUuid = QUuid::createUuid();
        action->trigger();
        QCOMPARE(listRequests.size(), 1);
        QCOMPARE(listRequests.constFirst().constFirst().toUuid(), uuid);
        action->trigger();
        emit documentVersionsReceived(uuid, versions, true);
        QCOMPARE(list->model()->rowCount(), 0);

        action->trigger();
        QCOMPARE(listRequests.size(), 2);
        emit documentVersionsReceived(otherUuid, versions, true);
        QCOMPARE(list->model()->rowCount(), 0);
        emit documentVersionsReceived(uuid, versions, true);
        QCOMPARE(list->model()->rowCount(), 2);
        QTRY_VERIFY(list->isVisible());

        list->setCurrentIndex(list->model()->index(0, 0));
        auto toolbar = view.findChild<Ui::ComparisonToolbar*>();
        QVERIFY(toolbar != nullptr);
        auto spinner = toolbar->findChild<QAction*>("versionLoadingIndicator");
        QVERIFY(spinner != nullptr);
        QVERIFY(spinner->isVisible());
        const auto firstTitle = toolbar->actions().at(2)->toolTip();
        QVERIFY(!firstTitle.isEmpty());
        QTRY_VERIFY(toolbar->isVisible());
        QVERIFY(view.historicalDocumentView().model == nullptr);

        auto preview = view.findChild<Ui::ScreenplayTextView*>();
        QVERIFY(preview != nullptr);
        auto snapshotVersions = preview->findChild<Tree*>("documentVersionsList");
        QVERIFY(snapshotVersions != nullptr);
        QTRY_VERIFY(snapshotVersions->isVisible());
        snapshotVersions->setCurrentIndex(snapshotVersions->model()->index(1, 0));
        QVERIFY(spinner->isVisible());
        QVERIFY(toolbar->actions().at(2)->toolTip() != firstTitle);
        QVERIFY(snapshotRequests.contains(20));
        QVERIFY(snapshotRequests.contains(10));

        const auto originalHistoryContent
            = QByteArray(currentContent).replace("Current screenplay", "Historical screenplay");
        const auto discardedContent
            = QByteArray(currentContent).replace("Current screenplay", "Discarded screenplay");
        std::unique_ptr<TextModel> historicalFixture(
            facade.createTemporaryTextModel(&source, originalHistoryContent));
        const auto scene = historicalFixture->index(0, 0);
        auto paragraph = static_cast<TextModelTextItem*>(
            historicalFixture->itemForIndex(historicalFixture->index(1, 0, scene)));
        paragraph->setBookmark({ Qt::yellow, "Historical bookmark" });
        TextModelTextItem::ReviewMark mark;
        mark.from = 0;
        mark.length = 5;
        mark.backgroundColor = Qt::yellow;
        mark.comments.append({ "Author", {}, now.toString(Qt::ISODate), "Historical comment" });
        paragraph->setReviewMarks(QVector<TextModelTextItem::ReviewMark>{ mark });
        historicalFixture->updateItem(paragraph);
        historicalFixture->saveChanges();
        emit documentVersionReceived(10, otherUuid, discardedContent, true);
        QVERIFY(view.historicalDocumentView().model == nullptr);
        QVERIFY(spinner->isVisible());
        emit documentVersionReceived(10, uuid, historicalFixture->document()->content(), true);
        emit documentVersionReceived(20, uuid, discardedContent, true);
        snapshotRequests.clear();

        const auto previews = view.findChildren<Ui::ScreenplayTextView*>();
        QCOMPARE(previews.size(), 1);
        QCOMPARE(previews.constFirst(), preview);
        QCOMPARE(modelChanges.size(), 1);
        QVERIFY(!spinner->isVisible());
        auto previewEditor = textEdit(*preview);
        QVERIFY(previewEditor != nullptr);
        QVERIFY(previewEditor->toPlainText().contains("Historical screenplay"));
        QVERIFY(previewEditor->isReadOnly());
        QVERIFY(editor->isReadOnly());
        view.setEditingMode(DocumentEditingMode::Edit);
        QVERIFY(editor->isReadOnly());
        QTest::keyClicks(previewEditor, "Do not edit");
        QVERIFY(!previewEditor->toPlainText().contains("Do not edit"));

        auto comments = preview->findChild<CommentsModel*>();
        auto bookmarks = preview->findChild<BookmarksModel*>();
        QVERIFY(comments != nullptr);
        QVERIFY(bookmarks != nullptr);
        QCOMPARE(comments->rowCount(), 1);
        QCOMPARE(bookmarks->rowCount(), 1);
        QVERIFY(preview->findChild<Ui::CommentsView*>()->isReadOnly());
        QCOMPARE(view.findChild<CommentsModel*>()->rowCount(), 0);
        QCOMPARE(view.findChild<BookmarksModel*>()->rowCount(), 0);

        const auto historical = view.historicalDocumentView();
        QCOMPARE(historical.editor->asQWidget(), preview);
        ManagementLayer::ScreenplayTextStructureManager navigatorManager;
        auto navigatorView = navigatorManager.createView(historical.model);
        QVERIFY(navigatorView != nullptr);
        std::unique_ptr<QWidget> navigator(navigatorView->asQWidget());
        auto tree = navigator->findChild<Tree*>();
        QVERIFY(tree != nullptr);
        auto proxy = qobject_cast<QAbstractProxyModel*>(tree->model());
        QVERIFY(proxy != nullptr);
        QCOMPARE(proxy->sourceModel(), historical.model);
        QCOMPARE(proxy->rowCount(), 1);
        QVERIFY(connect(navigator.get(), SIGNAL(sourceIndexSelected(QModelIndex)), preview,
                        SLOT(setCurrentModelIndex(QModelIndex))));
        QVERIFY(QMetaObject::invokeMethod(navigator.get(), "sourceIndexSelected", Qt::DirectConnection,
                                          Q_ARG(QModelIndex, historical.model->index(0, 0))));
        QCOMPARE(preview->currentModelIndex().model(), historical.model);
        QVERIFY(connect(preview, SIGNAL(currentModelIndexChanged(QModelIndex)), navigator.get(),
                        SLOT(setSourceModelIndex(QModelIndex))));
        const auto historicalScene = historical.model->index(0, 0);
        const auto historicalParagraph = historical.model->index(1, 0, historicalScene);
        QVERIFY(QMetaObject::invokeMethod(preview, "currentModelIndexChanged", Qt::DirectConnection,
                                          Q_ARG(QModelIndex, historicalParagraph)));
        QCOMPARE(tree->currentIndex(), proxy->index(0, 0));
        navigator.reset();
        QTRY_VERIFY(toolbar->isVisible());
        QVERIFY(!toolbar->actions().constLast()->isVisible());
        toolbar->actions().constFirst()->trigger();
        QTRY_VERIFY(view.findChildren<Ui::ScreenplayTextView*>().isEmpty());
        QVERIFY(!editor->isReadOnly());
        QCOMPARE(modelChanges.size(), 2);
        QVERIFY(view.historicalDocumentView().model == nullptr);
        QVERIFY(list->isVisible());
        QCOMPARE(view.cursorPosition(), cursor);
        QCOMPARE(document->content(), currentContent);
        QVERIFY(facade.loadedDocuments().isEmpty());

        list->setCurrentIndex(list->model()->index(0, 0));
        QVERIFY(snapshotRequests.remove(20));
        emit documentVersionReceived(20, uuid, {}, false);
        QTRY_VERIFY(view.findChildren<Ui::ScreenplayTextView*>().isEmpty());
        QVERIFY(!editor->isReadOnly());

        list->setCurrentIndex(list->model()->index(0, 0));
        QVERIFY(snapshotRequests.remove(20));
        emit documentVersionReceived(20, uuid, {}, true);
        auto emptyPreview = view.findChild<Ui::ScreenplayTextView*>();
        QVERIFY(emptyPreview != nullptr);
        auto emptyEditor = textEdit(*emptyPreview);
        QVERIFY(emptyEditor != nullptr);
        QVERIFY(emptyEditor->toPlainText().trimmed().isEmpty());
        auto emptyToolbar = emptyPreview->findChild<Ui::ComparisonToolbar*>();
        QVERIFY(emptyToolbar != nullptr);
        emptyToolbar->actions().constFirst()->trigger();
        QTRY_VERIFY(view.findChildren<Ui::ScreenplayTextView*>().isEmpty());

        list->setCurrentIndex(list->model()->index(0, 0));
        QVERIFY(snapshotRequests.contains(20));
        auto loadingToolbar = view.findChild<Ui::ComparisonToolbar*>();
        QVERIFY(loadingToolbar != nullptr);
        loadingToolbar->actions().constFirst()->trigger();
        QVERIFY(snapshotRequests.remove(20));
        emit documentVersionReceived(20, uuid, discardedContent, true);
        QTRY_VERIFY(view.findChildren<Ui::ScreenplayTextView*>().isEmpty());
        QVERIFY(action->isChecked());

        list->setCurrentIndex(list->model()->index(0, 0));
        QVERIFY(snapshotRequests.contains(20));
        view.setModel(nullptr);
        QVERIFY(snapshotRequests.remove(20));
        emit documentVersionReceived(20, uuid, discardedContent, true);
        QVERIFY(!action->isChecked());
        QTRY_VERIFY(view.findChildren<Ui::ScreenplayTextView*>().isEmpty());
    }
};

QTEST_MAIN(ScreenplayVersionsTest)
#include "tst_screenplay_versions.moc"
