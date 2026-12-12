#include <business_layer/model/characters/character_model.h>
#include <business_layer/model/characters/characters_model.h>
#include <domain/objects_builder.h>

#include <QtTest>

#include <memory>

using namespace BusinessLayer;

namespace {
const QByteArray layout = R"(<?xml version="1.0"?>
<document mime-type="application/x-starc/document/characters" version="1.0">
<group id="{cab9ba38-1749-4bf1-948d-f29d072eee01}" name="Team" description="" rect="-200,30,500,250" line="1" color="#336699"/>
<character name="ANNA" position="-120.5;80"/>
<character name="BORIS" position="320;-400"/>
</document>)";

std::unique_ptr<Domain::DocumentObject> makeDocument(const QByteArray& _content = {})
{
    return std::unique_ptr<Domain::DocumentObject>(Domain::ObjectsBuilder::createDocument(
        {}, QUuid::createUuid(), Domain::DocumentObjectType::Characters, _content, {}));
}
} // namespace

class CharactersLayoutTest : public QObject
{
    Q_OBJECT

private slots:
    void reopenAfterSyncWithoutCharacterDocuments()
    {
        auto document = makeDocument();
        {
            CharactersModel viewer;
            viewer.setDocument(document.get());
            QVERIFY(viewer.mergeDocumentChanges(layout, {}));
            viewer.saveChanges();
        }

        CharacterModel anna, boris;
        anna.setName("ANNA");
        boris.setName("BORIS");
        CharactersModel reopened;
        reopened.attachCharacterModel(&anna);
        reopened.attachCharacterModel(&boris);
        reopened.setDocument(document.get());
        QCOMPARE(reopened.characterPosition("ANNA"), QPointF(-120.5, 80));
        QCOMPARE(reopened.characterPosition("BORIS"), QPointF(320, -400));
        reopened.saveChanges();
        QCOMPARE(document->content(), layout);
    }

    void lateCharacterDoesNotProduceLocalChanges()
    {
        auto document = makeDocument(layout);
        CharacterModel anna, boris;
        anna.setName("ANNA");
        boris.setName("BORIS");
        CharactersModel viewer;
        viewer.attachCharacterModel(&boris);
        viewer.setDocument(document.get());
        QSignalSpy changes(&viewer, &CharactersModel::contentsChanged);
        viewer.saveChanges();
        viewer.attachCharacterModel(&anna);
        viewer.saveChanges();
        QCOMPARE(changes.count(), 0);
        QCOMPARE(document->content(), layout);
    }

    void scenePlacementDuringLoadIsNotAnEdit()
    {
        auto document = makeDocument(layout);
        CharacterModel anna, extra;
        anna.setName("ANNA");
        extra.setName("EXTRA");
        CharactersModel viewer;
        viewer.setDocument(document.get());
        QSignalSpy changes(&viewer, &CharactersModel::contentsChanged);

        // Creating a card in the scene can emit characterMoved even in read-only mode.
        connect(&viewer, &CharactersModel::rowsInserted, &viewer,
                [&viewer](const QModelIndex&, int row, int) {
                    viewer.setCharacterPosition(viewer.character(row)->name(), { 75, 25 });
                });
        viewer.attachCharacterModel(&anna);
        viewer.attachCharacterModel(&extra);
        viewer.saveChanges();
        QCOMPARE(changes.count(), 0);
        QCOMPARE(document->content(), layout);
        QCOMPARE(viewer.characterPosition("EXTRA", { 1, 2 }), QPointF(1, 2));

        viewer.setCharacterPosition("EXTRA", { 0, 0 });
        viewer.saveChanges();
        QCOMPARE(changes.count(), 1);
        QVERIFY(document->content().contains("name=\"EXTRA\" position=\"0;0\""));
    }

    void remoteMoveBeforeCharacterLoads()
    {
        auto source = makeDocument(layout);
        CharacterModel anna, boris;
        anna.setName("ANNA");
        boris.setName("BORIS");
        CharactersModel editor;
        editor.attachCharacterModel(&anna);
        editor.attachCharacterModel(&boris);
        editor.setDocument(source.get());
        QSignalSpy changes(&editor, &CharactersModel::contentsChanged);
        editor.setCharacterPosition("BORIS", { 0, 0 });
        editor.saveChanges();
        QCOMPARE(changes.count(), 1);

        auto copy = makeDocument(layout);
        CharactersModel viewer;
        viewer.setDocument(copy.get());
        viewer.applyDocumentChanges({ changes.first().at(1).toByteArray() });
        QCOMPARE(copy->content(), source->content());
        QCOMPARE(viewer.characterPosition("BORIS", { 1, 1 }), QPointF(0, 0));
        QCOMPARE(viewer.characterPosition("ANNA"), QPointF(-120.5, 80));
    }

    void addAndReorderCharacters()
    {
        auto document = makeDocument(layout);
        CharacterModel anna, boris, extra;
        anna.setName("ANNA");
        boris.setName("BORIS");
        extra.setName("EXTRA");
        CharactersModel editor;
        editor.attachCharacterModel(&anna);
        editor.attachCharacterModel(&boris);
        editor.setDocument(document.get());
        editor.addCharacterModel(&extra);
        editor.moveCharacter("EXTRA", 0);
        editor.saveChanges();
        const auto xml = document->content();
        QVERIFY(xml.contains("EXTRA"));
        QVERIFY(xml.indexOf("EXTRA") < xml.indexOf("ANNA"));
        CharactersModel reopened;
        reopened.setDocument(document.get());
        QCOMPARE(reopened.characterPosition("EXTRA", { 1, 2 }), QPointF(1, 2));
        QCOMPARE(reopened.characterPosition("ANNA"), QPointF(-120.5, 80));
    }

    void mergeKeepsTargetPosition()
    {
        auto document = makeDocument(layout);
        CharacterModel anna, boris;
        anna.setName("ANNA");
        boris.setName("BORIS");
        CharactersModel editor;
        // ProjectManager removes the duplicate as soon as the name changes.
        connect(&anna, &CharacterModel::nameChanged, &editor,
                [&](const QString&, const QString& oldName) {
                    editor.removeCharacterModel(&anna, oldName);
                });
        editor.attachCharacterModel(&anna);
        editor.attachCharacterModel(&boris);
        editor.setDocument(document.get());
        anna.setName("BORIS");
        editor.saveChanges();
        QVERIFY(!document->content().contains("ANNA"));
        QCOMPARE(document->content().count("BORIS"), 1);
        QVERIFY(document->content().contains("name=\"BORIS\" position=\"320;-400\""));
    }

    void explicitChangesAreSaved()
    {
        auto document = makeDocument(layout);
        CharacterModel anna, boris;
        anna.setName("ANNA");
        boris.setName("BORIS");
        CharactersModel editor;
        editor.attachCharacterModel(&anna);
        editor.attachCharacterModel(&boris);
        editor.setDocument(document.get());
        editor.removeCharacterModel(&boris);
        anna.setName("ANYA");
        editor.saveChanges();
        QVERIFY(!document->content().contains("BORIS"));
        QVERIFY(!document->content().contains("ANNA"));
        QVERIFY(document->content().contains("name=\"ANYA\" position=\"-120.5;80\""));
    }
};

QTEST_GUILESS_MAIN(CharactersLayoutTest)
#include "tst_characters_layout.moc"
