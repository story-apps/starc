#include <business_layer/document/audioplay/text/audioplay_text_document.h>
#include <business_layer/model/audioplay/audioplay_information_model.h>
#include <business_layer/model/audioplay/text/audioplay_text_model.h>
#include <business_layer/model/characters/characters_model.h>
#include <business_layer/templates/text_template.h>
#include <domain/document_object.h>
#include <domain/objects_builder.h>
#include <management_layer/plugins/audioplay_text/text/audioplay_text_edit.h>

#include <QAbstractTextDocumentLayout>
#include <QTextTable>
#include <QtTest>

#include <memory>

using namespace BusinessLayer;

class TestAudioplayModel : public AudioplayTextModel
{
public:
    using AudioplayTextModel::toXml;
};

class AudioplayTextTest : public QObject
{
    Q_OBJECT

private slots:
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
