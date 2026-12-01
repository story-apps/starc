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
#include <ui/widgets/floating_tool_bar/comparison_toolbar.h>
#include <ui/widgets/text_edit/scalable_wrapper/scalable_wrapper.h>
#include <ui/widgets/tree/tree.h>

#include <QAction>
#include <QGraphicsProxyWidget>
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

        QList<Ui::DocumentVersionLoaders::VersionsLoaded> listRequests;
        QHash<qint64, Ui::DocumentVersionLoaders::VersionLoaded> snapshotRequests;
        const Ui::DocumentVersionLoaders loaders{
            [&](const auto& _uuid, auto _finished) {
                QCOMPARE(_uuid, document->uuid());
                listRequests.append(std::move(_finished));
            },
            [&](qint64 _id, const auto& _uuid, auto _finished) {
                QCOMPARE(_uuid, document->uuid());
                snapshotRequests.insert(_id, std::move(_finished));
            },
        };
        view.setDocumentVersionLoaders(loaders, [&](auto _source, const auto& _content) {
            return std::unique_ptr<TextModel>(facade.createTemporaryTextModel(_source, _content));
        });
        QVERIFY(action->isVisible());
        const auto now = QDateTime::currentDateTime();
        const QVector<Domain::DocumentVersionInfo> versions{
            { 10, now.addDays(-1), "Author" },
            { 20, now, "Author" },
        };

        action->trigger();
        action->trigger();
        action->trigger();
        QCOMPARE(listRequests.size(), 2);
        listRequests.takeFirst()(versions);
        QCOMPARE(list->model()->rowCount(), 0);
        listRequests.takeFirst()(versions);
        QCOMPARE(list->model()->rowCount(), 2);
        QTRY_VERIFY(list->isVisible());

        list->setCurrentIndex(list->model()->index(0, 0));
        list->setCurrentIndex(list->model()->index(1, 0));
        QVERIFY(snapshotRequests.contains(20));
        QVERIFY(snapshotRequests.contains(10));
        const auto historicalContent
            = QByteArray(currentContent).replace("Current screenplay", "Historical screenplay");
        const auto discardedContent
            = QByteArray(currentContent).replace("Current screenplay", "Discarded screenplay");
        snapshotRequests.take(10)(historicalContent);
        snapshotRequests.take(20)(discardedContent);

        const auto previews = view.findChildren<Ui::ScreenplayTextView*>();
        QCOMPARE(previews.size(), 1);
        auto preview = previews.constFirst();
        auto previewEditor = textEdit(*preview);
        QVERIFY(previewEditor != nullptr);
        QVERIFY(previewEditor->toPlainText().contains("Historical screenplay"));
        QVERIFY(previewEditor->isReadOnly());
        QVERIFY(editor->isReadOnly());
        view.setEditingMode(DocumentEditingMode::Edit);
        QVERIFY(editor->isReadOnly());
        QTest::keyClicks(previewEditor, "Do not edit");
        QVERIFY(!previewEditor->toPlainText().contains("Do not edit"));

        auto toolbar = preview->findChild<Ui::ComparisonToolbar*>();
        QVERIFY(toolbar != nullptr);
        QTRY_VERIFY(toolbar->isVisible());
        QVERIFY(!toolbar->actions().constLast()->isVisible());
        toolbar->actions().constFirst()->trigger();
        QTRY_VERIFY(view.findChildren<Ui::ScreenplayTextView*>().isEmpty());
        QVERIFY(!editor->isReadOnly());
        QVERIFY(list->isVisible());
        QCOMPARE(view.cursorPosition(), cursor);
        QCOMPARE(document->content(), currentContent);
        QVERIFY(facade.loadedDocuments().isEmpty());

        list->setCurrentIndex(list->model()->index(0, 0));
        QVERIFY(snapshotRequests.contains(20));
        snapshotRequests.take(20)(QByteArray{});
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
        view.setModel(nullptr);
        snapshotRequests.take(20)(discardedContent);
        QVERIFY(!action->isChecked());
        QVERIFY(view.findChildren<Ui::ScreenplayTextView*>().isEmpty());
    }
};

QTEST_MAIN(ScreenplayVersionsTest)
#include "tst_screenplay_versions.moc"
