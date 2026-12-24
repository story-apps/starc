#include <business_layer/document/text/text_document.h>
#include <business_layer/model/characters/characters_model.h>
#include <business_layer/templates/text_template.h>
#include <domain/document_object.h>
#include <domain/objects_builder.h>

#include <QAbstractTextDocumentLayout>
#include <QTextTable>
#include <QtTest>

#include <memory>

using namespace BusinessLayer;

#if defined(TEST_SCREENPLAY_TEXT) || defined(TEST_SCREENPLAY_TREATMENT)
#include <business_layer/model/screenplay/screenplay_dictionaries_model.h>
#include <business_layer/model/screenplay/screenplay_information_model.h>
#include <business_layer/model/screenplay/text/screenplay_text_block_parser.h>
#include <business_layer/model/screenplay/text/screenplay_text_model.h>
using Model = ScreenplayTextModel;
using Information = ScreenplayInformationModel;
using Dictionaries = ScreenplayDictionariesModel;
constexpr auto documentType = Domain::DocumentObjectType::ScreenplayText;
#elif defined(TEST_NOVEL_TEXT) || defined(TEST_NOVEL_OUTLINE)
#include <business_layer/model/novel/novel_dictionaries_model.h>
#include <business_layer/model/novel/novel_information_model.h>
#include <business_layer/model/novel/text/novel_text_model.h>
using Model = NovelTextModel;
using Information = NovelInformationModel;
using Dictionaries = NovelDictionariesModel;
constexpr auto documentType = Domain::DocumentObjectType::NovelText;
#else
#include <business_layer/model/simple_text/simple_text_model.h>
using Model = SimpleTextModel;
constexpr auto documentType = Domain::DocumentObjectType::SimpleText;
#endif

#if defined(TEST_SCREENPLAY_TEXT)
#include <management_layer/plugins/screenplay_text/text/screenplay_text_edit.h>
using Editor = Ui::ScreenplayTextEdit;
#elif defined(TEST_SCREENPLAY_TREATMENT)
#include <management_layer/plugins/screenplay_treatment/text/screenplay_treatment_edit.h>
using Editor = Ui::ScreenplayTreatmentEdit;
#elif defined(TEST_NOVEL_TEXT)
#include <management_layer/plugins/novel_text/text/novel_text_edit.h>
using Editor = Ui::NovelTextEdit;
#elif defined(TEST_NOVEL_OUTLINE)
#include <management_layer/plugins/novel_outline/text/novel_outline_edit.h>
using Editor = Ui::NovelOutlineEdit;
#else
#include <management_layer/plugins/simple_text/text/simple_text_edit.h>
using Editor = Ui::SimpleTextEdit;
#endif

class TestEditor : public Editor
{
public:
    using Editor::blocksForPainting;
    using Editor::moveBackToVisibleBlock;
    using Editor::movePastHiddenBlocks;
};

class TestModel : public Model
{
public:
    using Model::toXml;
};

static QByteArray sampleDocument(int beats = 80, bool withTable = true)
{
    Q_UNUSED(withTable)
    QByteArray xml = "<document mime-type=\"" + Domain::mimeTypeFor(documentType)
        + "\" version=\"1.0\">\n";
#ifndef TEST_SIMPLE_TEXT
    xml += R"(<scene uuid="{8840c180-d371-4ec3-b11f-b1b92129d88b}" plots="">
<color>#ee6600</color><content><scene_heading><v>INT. ROOM - DAY</v></scene_heading>
)";
#endif
#ifdef TEST_SCREENPLAY_TEXT
    if (withTable) {
        xml += R"(<scene_characters><v>ANN, BOB</v></scene_characters>
<splitter type="start"/>
<character><params ifc="true"/><v>ALEX</v></character>
<dialogue><params ifc="true"/><v>Hello</v></dialogue>
<character><params ifc="false"/><v>KIM</v></character>
<dialogue><params ifc="false"/><v>Hi</v></dialogue>
<splitter type="end"/>
)";
    }
#elif defined(TEST_SCREENPLAY_TREATMENT)
    xml += "<action><v>Before beats.</v></action>";
#elif defined(TEST_NOVEL_OUTLINE)
    xml += "<text><v>Before beats.</v></text>";
#endif
    for (int i = 0; i < beats; ++i) {
#ifndef TEST_SIMPLE_TEXT
        xml += "<beat uuid=\"" + QUuid::createUuid().toByteArray() + "\" plots=\"\">"
            + "<color>#44bb00</color><content><beat_heading><v>Beat " + QByteArray::number(i)
            + ".</v></beat_heading>\n";
#endif
        for (int j = 0; j < 3; ++j) {
            const QByteArray tag = documentType == Domain::DocumentObjectType::ScreenplayText
                ? "action" : "text";
            xml += "<" + tag + "><v>Line " + QByteArray::number(3 * i + j) + ".</v></" + tag
                + ">\n";
        }
#ifndef TEST_SIMPLE_TEXT
        xml += "</content></beat>\n";
#endif
    }
#ifndef TEST_SIMPLE_TEXT
    xml += "</content></scene>\n";
#endif
    return xml + "</document>";
}

class EditorViewportTest : public QObject
{
    Q_OBJECT

private slots:
    void structuralEdits_data()
    {
        QTest::addColumn<bool>("correctBreaks");
        QTest::addColumn<bool>("withTable");
        QTest::newRow("plain") << false << false;
        QTest::newRow("corrected") << true << false;
#ifdef TEST_SCREENPLAY_TEXT
        QTest::newRow("double-dialogue") << true << true;
#endif
    }

    void structuralEdits()
    {
        QFETCH(bool, correctBreaks);
        QFETCH(bool, withTable);
        const auto xml = sampleDocument(300, withTable);
        auto edit = [&](bool forceLayout, QByteArray& geometry) {
            std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
                {}, QUuid::createUuid(), documentType, xml, {}));
#ifndef TEST_SIMPLE_TEXT
            CharactersModel characters;
            Dictionaries dictionaries;
            Information information;
#endif
            TestModel model;
#ifndef TEST_SIMPLE_TEXT
            model.setDictionariesModel(&dictionaries);
            model.setCharactersModel(&characters);
            model.setInformationModel(&information);
#endif
            model.setDocument(data.get());
            TestEditor editor;
            editor.resize(950, 550);
            editor.setUsePageMode(true);
#if defined(TEST_SCREENPLAY_TEXT) || defined(TEST_SCREENPLAY_TREATMENT)
            editor.setCorrectionOptions(false, false, correctBreaks);
#else
            editor.setCorrectionOptions(correctBreaks);
#endif
            editor.setShowSuggestionsInEmptyBlocks(false);
            editor.initWithModel(&model);
#if defined(TEST_SCREENPLAY_TEXT) || defined(TEST_NOVEL_TEXT)
            editor.setBeatsVisible(false);
#endif
            editor.show();
            QCoreApplication::processEvents();
            auto* doc = editor.document();
            auto* layout = doc->documentLayout();
            layout->documentSize();
#ifdef TEST_SCREENPLAY_TEXT
            auto styled = doc->find("Line 321.");
            QVERIFY(!styled.isNull());
            styled.setPosition(styled.selectionStart());
            styled.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, 4);
            QTextCharFormat format;
            format.setFontItalic(true);
            styled.mergeCharFormat(format);
#endif
            for (int i : { 3, 151 }) {
#if defined(TEST_NOVEL_OUTLINE) || defined(TEST_SCREENPLAY_TREATMENT)
                auto cursor = doc->find(QString("Beat %1.").arg(i));
#else
                auto cursor = doc->find(QString("Line %1.").arg(3 * i));
#endif
                QVERIFY(!cursor.isNull());
                cursor.movePosition(QTextCursor::EndOfBlock);
                editor.setTextCursor(cursor);
                editor.ensureCursorVisible();
                for (auto key : { Qt::Key_Return, Qt::Key_A, Qt::Key_B, Qt::Key_C,
                                  Qt::Key_Return, Qt::Key_Backspace }) {
                    QTest::keyClick(&editor, key);
                    if (forceLayout) {
                        layout->documentSize();
                    }
                }
                QCoreApplication::processEvents();
                const auto visible = editor.blocksForPainting();
                QVERIFY(visible.first.position() <= editor.textCursor().position());
                QVERIFY(!visible.end.isValid()
                        || visible.end.position() > editor.textCursor().position());
            }
            QTest::qWait(150);
            const auto pages = doc->pageCount();
#if defined(TEST_SCREENPLAY_TREATMENT)
            QTRY_COMPARE(model.treatmentPageCount(), pages);
#elif defined(TEST_SCREENPLAY_TEXT)
            QTRY_COMPARE(model.scriptPageCount(), pages);
#elif defined(TEST_NOVEL_OUTLINE)
            QTRY_COMPARE(model.outlinePageCount(), pages);
#else
            QTRY_COMPARE(model.textPageCount(), pages);
#endif
            QDataStream out(&geometry, QIODevice::WriteOnly);
#ifdef TEST_SCREENPLAY_TEXT
            auto* text = qobject_cast<TextDocument*>(doc);
            QVERIFY(text);
            for (const int index : { 60, 321, 602, 899 }) {
                const auto block = doc->find(QString("Line %1.").arg(index)).block();
                QVERIFY(block.isValid());
                const auto item = text->itemIndex(block);
                QVERIFY(item.isValid());
                QCOMPARE(text->itemStartPosition(item), block.position());
            }
            QVERIFY(styled.charFormat().fontItalic());
            if (withTable) {
                QVERIFY(doc->find("Hi").currentTable());
            }
            out << model.toXml();
#endif
            out << pages << layout->documentSize() << doc->blockCount();
            for (auto block = doc->begin(); block.isValid(); block = block.next()) {
                out << block.text() << block.isVisible() << layout->blockBoundingRect(block)
                    << block.layout()->lineCount();
            }
            QVERIFY(model.toXml().contains("Line 899."));
        };
        QByteArray deferred, immediate;
        edit(false, deferred);
        edit(true, immediate);
        QVERIFY(!deferred.isEmpty());
        QVERIFY(deferred == immediate);
    }

    void editLongSection_data()
    {
        QTest::addColumn<bool>("paged");
        QTest::newRow("paged") << true;
        QTest::newRow("continuous") << false;
    }

    void editLongSection()
    {
        QFETCH(bool, paged);
        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), documentType, sampleDocument(), {}));
#ifndef TEST_SIMPLE_TEXT
        CharactersModel characters;
        Dictionaries dictionaries;
        Information information;
#endif
        TestModel model;
#ifndef TEST_SIMPLE_TEXT
        model.setDictionariesModel(&dictionaries);
        model.setCharactersModel(&characters);
        model.setInformationModel(&information);
#endif
        model.setDocument(data.get());
        TestEditor editor;
        editor.resize(950, 550);
        editor.setUsePageMode(paged);
#if defined(TEST_SCREENPLAY_TEXT) || defined(TEST_SCREENPLAY_TREATMENT)
        editor.setCorrectionOptions(false, false, false);
#else
        editor.setCorrectionOptions(false);
#endif
        editor.setShowSuggestionsInEmptyBlocks(false);
        editor.initWithModel(&model);
#if defined(TEST_SCREENPLAY_TEXT) || defined(TEST_NOVEL_TEXT)
        editor.setBeatsVisible(false);
#endif
        editor.show();
        QCoreApplication::processEvents();
        auto document = qobject_cast<TextDocument*>(editor.document());
        QVERIFY(document);
        QCOMPARE(document->documentLayout()->inherits("Starc::PagedTextLayout"),
                 !qEnvironmentVariableIsSet("STARC_DISABLE_INCREMENTAL_LAYOUT"));

#if defined(TEST_NOVEL_OUTLINE) || defined(TEST_SCREENPLAY_TREATMENT)
        auto cursor = document->find("Beat 78.");
#else
        auto cursor = document->find("Line 234.");
#endif
        QVERIFY(!cursor.isNull());
        QVERIFY(cursor.block().isVisible());
        cursor.setPosition(cursor.selectionEnd());
        editor.setTextCursor(cursor);
        editor.ensureCursorVisible();
        QCoreApplication::processEvents();
        const auto range = editor.blocksForPainting();
        QVERIFY(range.first.isValid());
        QVERIFY(range.first.blockNumber() > document->blockCount() / 2);
        QVERIFY(range.first.position() <= cursor.position());
        QVERIFY(!range.end.isValid() || range.end.position() > cursor.position());

#ifndef TEST_SIMPLE_TEXT
        const auto sections = document->sectionColors(cursor.block());
        const auto colors = document->itemColors(cursor.block());
        QVERIFY(!sections.isEmpty() && !colors.isEmpty());
        QCOMPARE(sections.constLast(), QColor("#ee6600"));
        QCOMPARE(colors.constLast(), QColor("#44bb00"));
#endif
#ifdef TEST_SCREENPLAY_TEXT
        QStringListModel others({ "BOB", "SAM" });
        QCOMPARE(editor.characterSuggestions(&others, TextParagraphType::SceneHeading,
                                             ScreenplayCharacterParser::name, {},
                                             ScreenplaySceneCharactersParser::characters),
                 QStringList({ "ALEX", "KIM", "ANN", "BOB", "SAM" }));
#endif
        QSignalSpy changes(document, &QTextDocument::contentsChange);
        QTest::keyClicks(&editor, "xyz");
        QCOMPARE(changes.count(), 3);
        QVERIFY(editor.textCursor().block().text().endsWith("xyz"));
        const auto oldCount = document->blockCount();
        QTest::keyClick(&editor, Qt::Key_Return);
        QCoreApplication::processEvents();
        QCOMPARE(document->blockCount(), oldCount + 1);
        QVERIFY(model.toXml().contains("xyz"));
        QVERIFY(model.toXml().contains("Line 239."));

#if defined(TEST_NOVEL_OUTLINE) || defined(TEST_SCREENPLAY_TREATMENT)
        // Each beat is followed by three hidden body paragraphs.
        auto first = document->find("Beat 0.");
        QVERIFY(!first.isNull());
        editor.setTextCursor(first);
        QSignalSpy moves(&editor, &Editor::cursorPositionChanged);
        editor.movePastHiddenBlocks();
        QCOMPARE(editor.textCursor().block().text(), QString("Line 2."));
        QVERIFY(editor.textCursor().atBlockEnd());
        QCOMPARE(moves.count(), 1);
        editor.moveBackToVisibleBlock();
        QCOMPARE(editor.textCursor().block(), first.block());
        QCOMPARE(moves.count(), 2);

        // Creating the first beat must leave the preceding body text outside it.
        auto scene = document->find("INT. ROOM");
        QVERIFY(!scene.isNull());
        scene.movePosition(QTextCursor::EndOfBlock);
        editor.setTextCursor(scene);
        editor.addParagraph(TextParagraphType::BeatHeading);
        QVERIFY(editor.currentParagraphType() == TextParagraphType::BeatHeading);
        QCOMPARE(editor.textCursor().block().previous().text(), QString("Before beats."));
        QCOMPARE(editor.textCursor().block().next().text(), QString("Beat 0."));
        const auto xml = model.toXml();
        QVERIFY(xml.contains("Before beats."));
        QVERIFY(xml.indexOf("Before beats.") < xml.indexOf("<beat "));
#elif defined(TEST_SCREENPLAY_TEXT)
        auto right = document->find("Hi");
        QVERIFY(right.currentTable());
        editor.setTextCursor(right);
        editor.ensureCursorVisible();
        QCoreApplication::processEvents();
        const auto visible = editor.blocksForPainting();
        QVERIFY(visible.first.position() <= right.currentTable()->firstPosition());
        QVERIFY(!visible.end.isValid()
                || visible.end.position() > right.currentTable()->lastPosition());
#endif
    }
};

QTEST_MAIN(EditorViewportTest)
#include "tst_editor_viewport.moc"
