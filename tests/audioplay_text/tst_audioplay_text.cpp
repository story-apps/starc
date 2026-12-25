#include <business_layer/document/audioplay/text/audioplay_text_document.h>
#include <business_layer/model/audioplay/audioplay_information_model.h>
#include <business_layer/model/audioplay/text/audioplay_text_model.h>
#include <business_layer/model/characters/characters_model.h>
#include <business_layer/templates/text_template.h>
#include <domain/document_object.h>
#include <domain/objects_builder.h>
#include <management_layer/plugins/audioplay_text/text/audioplay_text_edit.h>

#include <utils/diff_match_patch/diff_match_patch_controller.h>

#include <QAbstractTextDocumentLayout>
#include <QTextTable>
#include <QtTest>

#include <memory>

using namespace BusinessLayer;

class TestAudioplayModel : public AudioplayTextModel
{
public:
    using AudioplayTextModel::toXml;
    using AudioplayTextModel::dmpController;
};

class AudioplayTextTest : public QObject
{
    Q_OBJECT

private slots:
    void ambiguousDialogueTables()
    {
        // The extra right-hand paragraph makes the end of the first row
        // ambiguous. Keep the model intact, but never nest the next table.
        const QByteArray xml = R"(<document mime-type="application/x-starc/document/audioplay/text" version="1.0">
<scene uuid="{8840c180-d371-4ec3-b11f-b1b92129d88b}" plots=""><content>
<scene_heading><v>STUDIO</v></scene_heading>
<splitter type="start"/>
<character><params ifc="true"/><v>ALEX:</v></character>
<dialogue><params ifc="false"/><v>First</v></dialogue>
<dialogue><params ifc="false"/><v>Second</v></dialogue>
<splitter type="start"/>
<character><params ifc="true"/><v>PAT:</v></character>
<dialogue><params ifc="false"/><v>Third</v></dialogue>
<splitter type="end"/>
</content></scene></document>)";
        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::AudioplayText, xml, {}));
        AudioplayInformationModel information;
        information.setOverrideCommonSettings(true);
        information.setTemplateId("bbc_scene");
        CharactersModel characters;
        TestAudioplayModel model;
        model.setCharactersModel(&characters);
        model.setInformationModel(&information);
        model.setDocument(data.get());
        const auto before = model.toXml();
        QCOMPARE(before.count("<splitter type=\"end\""), 1);

        Ui::AudioplayTextEdit editor;
        editor.setUsePageMode(true);
        editor.setCorrectionOptions(false);
        editor.initWithModel(&model);
        auto* doc = editor.document();
        QCOMPARE(doc->rootFrame()->childFrames().size(), 2);
        auto* first = doc->find("First").currentTable();
        auto* last = doc->find("Third").currentTable();
        QVERIFY(first && last && first != last);
        QCOMPARE(doc->find("Second").currentTable(), first);
        QCOMPARE(model.toXml(), before);
    }

    void legacyDialogueTables()
    {
        const QByteArray start = R"(<splitter type="start"/>)";
        const QByteArray end = R"(<splitter type="end"/>)";
        const QByteArray row = start + R"(<character><params ifc="true"/><v>PAT:</v></character>
<dialogue><params ifc="false"/><v>Words</v></dialogue>)";
        const QByteArray xml = QByteArray(R"(<document mime-type="application/x-starc/document/audioplay/text" version="1.0">
<scene uuid="{8840c180-d371-4ec3-b11f-b1b92129d88b}" plots=""><content>
<scene_heading><v>STUDIO</v></scene_heading>
<cue><v>START</v></cue>)")
            + row + row + row + end + row + "</content></scene></document>";
        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::AudioplayText, xml, {}));
        AudioplayInformationModel information;
        information.setOverrideCommonSettings(true);
        information.setTemplateId("bbc_scene");
        CharactersModel characters;
        TestAudioplayModel model;
        model.setCharactersModel(&characters);
        model.setInformationModel(&information);
        model.setDocument(data.get());
        const auto repaired = model.toXml();
        QCOMPARE(repaired.count(start), 4);
        QCOMPARE(repaired.count(end), 4);
        QCOMPARE(repaired.count("Words"), 4);
        model.reassignContent();

        Ui::AudioplayTextEdit editor;
        editor.setUsePageMode(true);
        editor.setCorrectionOptions(false);
        editor.initWithModel(&model);
        auto* doc = qobject_cast<AudioplayTextDocument*>(editor.document());
        QVERIFY(doc);
        auto checkTables = [doc] {
            const auto tables = doc->rootFrame()->childFrames();
            QCOMPARE(tables.size(), 4);
            for (auto* frame : tables) {
                auto* table = qobject_cast<QTextTable*>(frame);
                QVERIFY(table && table->childFrames().isEmpty());
                QCOMPARE(table->columns(), 2);
                for (int i = 0; i < 2; ++i) {
                    const auto block = table->cellAt(0, i).firstCursorPosition().block();
                    QCOMPARE(doc->itemStartPosition(doc->itemIndex(block)), block.position());
                }
            }
        };
        checkTables();
        const auto from = doc->itemIndex(doc->find("STUDIO").block());
        const auto line = doc->find("Words");
        const auto to = doc->itemIndex(line.block());
        const auto mime = model.mimeFromSelection(from, 0, to, 5, false).toUtf8();
        QCOMPARE(mime.count(start), 1);
        QCOMPARE(mime.count(end), 1);
        const auto cue = doc->itemIndex(doc->find("START").block());
        const auto flat = model.mimeFromSelection(cue, 0, to, 5, false).toUtf8();
        QCOMPARE(flat.count(start), 1);
        QCOMPARE(flat.count(end), 1);
        // Copying from the right cell skips its orphan trailing separator.
        const auto nextLine = doc->find("Words", line);
        QVERIFY(!nextLine.isNull());
        const auto next = doc->itemIndex(nextLine.block());
        const auto across = model.mimeFromSelection(to, 1, next, 4, false).toUtf8();
        QCOMPARE(across.count(start), 1);
        QCOMPARE(across.count(end), 1);
        QVERIFY(across.indexOf(start) < across.indexOf(end));

        // A structural remote change, then an ordinary edit and undo/redo.
        auto remote = repaired;
        remote.replace("Words", "Sent");
        remote.remove(remote.indexOf(end), end.size());
        const auto& patches = model.dmpController();
        const auto patch = patches.makeUndoRedoPatches(repaired, remote).second;
        model.applyDocumentChanges({ patch });
        checkTables();
        auto expected = repaired;
        expected.replace("Words", "Sent");
        QCOMPARE(model.toXml(), expected);
        QCOMPARE(data->content(), expected);

        QByteArray undo, redo;
        connect(&model, &TestAudioplayModel::contentsChanged, &editor,
                [&](const QByteArray& u, const QByteArray& r) {
                    if (!model.isUndoInProcess() && !model.isRedoInProcess()) {
                        undo = u;
                        redo = r;
                    }
                });
        auto cursor = doc->find("Sent");
        QVERIFY(!cursor.isNull());
        cursor.setPosition(cursor.selectionEnd());
        editor.setTextCursor(cursor);
        QTest::keyClicks(&editor, "x");
        model.saveChanges();
        QVERIFY(!undo.isEmpty());
        const auto edited = model.toXml();
        model.undoChange(undo, redo);
        QCOMPARE(model.toXml(), expected);
        checkTables();
        model.redo();
        QCOMPARE(model.toXml(), edited);
        checkTables();
        model.setDocumentContent(edited);
        QCOMPARE(model.toXml(), edited);
        checkTables();

        // A fragment copied by an older editor can itself lack the last end.
        auto partial = flat;
        partial.remove(partial.indexOf(end), end.size());
        const auto target = doc->find("START");
        QVERIFY(!target.isNull());
        QVERIFY(doc->insertFromMime(target.selectionEnd(), QString::fromUtf8(partial)) > 0);
        const auto pasted = model.toXml();
        QCOMPARE(pasted.count(start), 5);
        QCOMPARE(pasted.count(end), 5);
        QCOMPARE(doc->rootFrame()->childFrames().size(), 5);
        model.setDocumentContent(pasted);
        QCOMPARE(model.toXml(), pasted);
        QCOMPARE(doc->rootFrame()->childFrames().size(), 5);
    }

    void insertDialogue_data()
    {
        QTest::addColumn<bool>("pageMode");
        QTest::addColumn<bool>("atEnd");
        for (bool pageMode : { false, true }) {
            for (bool atEnd : { false, true }) {
                const auto name = QString("%1-%2").arg(pageMode ? "paged" : "continuous",
                                                      atEnd ? "end" : "middle");
                QTest::newRow(qPrintable(name)) << pageMode << atEnd;
            }
        }
    }

    void insertDialogue()
    {
        QFETCH(bool, pageMode);
        QFETCH(bool, atEnd);
        QByteArray xml = R"(<document mime-type="application/x-starc/document/audioplay/text" version="1.0">
<scene uuid="{8840c180-d371-4ec3-b11f-b1b92129d88b}" plots=""><content>
<scene_heading><v>STUDIO</v></scene_heading>
)";
        for (int i = 0; i < 80; ++i) {
            xml += R"(<splitter type="start"/>
<character><params ifc="true"/><v>ALEX:</v></character>
<dialogue><params ifc="false"/><v>Line )" + QByteArray::number(i) + R"(.</v></dialogue>
<splitter type="end"/>
)";
        }
        xml += "</content></scene></document>";
        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::AudioplayText, xml, {}));
        AudioplayInformationModel information;
        information.setOverrideCommonSettings(true);
        information.setTemplateId("bbc_scene");
        CharactersModel characters;
        TestAudioplayModel model;
        model.setCharactersModel(&characters);
        model.setInformationModel(&information);
        model.setDocument(data.get());

        Ui::AudioplayTextEdit editor;
        editor.resize(950, 800);
        editor.setUsePageMode(pageMode);
        editor.setCorrectionOptions(false);
        editor.setShowSuggestionsInEmptyBlocks(false);
        editor.initWithModel(&model);
        editor.show();
        QCoreApplication::processEvents();

        auto document = qobject_cast<AudioplayTextDocument*>(editor.document());
        QVERIFY(document);
        QCOMPARE(document->documentLayout()->inherits("Starc::PagedTextLayout"),
                 !qEnvironmentVariableIsSet("STARC_DISABLE_INCREMENTAL_LAYOUT"));
        auto cursor = document->find(atEnd ? "Line 79." : "Line 40.");
        QVERIFY(!cursor.isNull());
        cursor.setPosition(cursor.selectionEnd());
        editor.setTextCursor(cursor);
        editor.ensureCursorVisible();
        const auto original = document->toPlainText();
        const auto originalXml = model.toXml();
        const int blockCount = document->blockCount();
        model.reassignContent();

        QByteArray undoPatch, redoPatch;
        connect(&model, &TestAudioplayModel::contentsChanged, &editor,
                [&](const QByteArray& undo, const QByteArray& redo) {
                    if (!model.isUndoInProcess() && !model.isRedoInProcess()) {
                        undoPatch = undo;
                        redoPatch = redo;
                    }
                });
        connect(&model, &TestAudioplayModel::undoRequested, &editor,
                [&](int) { model.undoChange(undoPatch, redoPatch); });

        QSignalSpy changes(document, &QTextDocument::contentsChange);
        QTest::keyClick(&editor, Qt::Key_Return);
        QCOMPARE(changes.count(), 1);
        QCOMPARE(document->blockCount(), blockCount + 4);
        QVERIFY(editor.currentParagraphType() == TextParagraphType::Character);
        auto table = editor.textCursor().currentTable();
        QVERIFY(table);
        QCOMPARE(table->columns(), 2);
        QCOMPARE(table->cellAt(editor.textCursor()).column(), 0);
        const auto dialogue = table->cellAt(0, 1).firstCursorPosition();
        QVERIFY(TextBlockStyle::forBlock(dialogue.block()) == TextParagraphType::Dialogue);
        const auto firstCell = table->firstCursorPosition().block();
        QCOMPARE(firstCell.blockNumber(), cursor.blockNumber() + 3);
        QCOMPARE(document->blockNumber(firstCell), document->blockNumber(dialogue.block()));
        QCOMPARE(document->blockNumber(dialogue.block()), atEnd ? QString("81.") : QString("42."));
        if (!atEnd) {
            const auto nextLine = document->findBlockByNumber(dialogue.blockNumber() + 4);
            QCOMPARE(nextLine.text(), QString("Line 41."));
            QCOMPARE(document->blockNumber(nextLine), QString("43."));
        }
        QTest::keyClicks(&editor, "ZOE");
        QCoreApplication::processEvents();
        QTest::keyClick(&editor, Qt::Key_Return);
        QCOMPARE(editor.textCursor().block(), dialogue.block());
        changes.clear();
        QTest::keyClicks(&editor, "hello");
        QCoreApplication::processEvents();
        QCOMPARE(editor.textCursor().block().text(), QString("Hello"));
        QVERIFY(changes.count() <= 6); // One change per key plus initial capitalisation.
        const auto edited = document->toPlainText();
        const auto editedXml = model.toXml();
        QCOMPARE(editedXml.count("<splitter type=\"start\""), 81);
        QCOMPARE(editedXml.count("<splitter type=\"end\""), 81);
        QCOMPARE(editedXml.count("ifc=\"true\""), 81);
        QCOMPARE(editedXml.count("ifc=\"false\""), 81);
        QVERIFY(editedXml.contains("Hello"));
        QVERIFY(editedXml.contains("ZOE:"));

        editor.undo();
        QVERIFY(!undoPatch.isEmpty());
        QCOMPARE(model.toXml(), originalXml);
        QCOMPARE(document->toPlainText(), original);
        editor.redo();
        QCOMPARE(model.toXml(), editedXml);
        QCOMPARE(document->toPlainText(), edited);

        // Enter inside a line transfers the suffix into the new right-hand cell.
        auto split = document->find("Hello");
        QVERIFY(!split.isNull());
        split.setPosition(split.selectionStart() + 2);
        editor.setTextCursor(split);
        QTest::keyClick(&editor, Qt::Key_Return);
        QCoreApplication::processEvents();
        QVERIFY(editor.currentParagraphType() == TextParagraphType::Dialogue);
        QCOMPARE(split.block().text(), QString("He"));
        QCOMPARE(editor.textCursor().block().text(), QString("llo"));
        QCOMPARE(model.toXml().count("<splitter type=\"start\""), 82);
    }
};

QTEST_MAIN(AudioplayTextTest)
#include "tst_audioplay_text.moc"
