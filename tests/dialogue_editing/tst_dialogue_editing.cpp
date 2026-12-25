#include <business_layer/model/characters/characters_model.h>
#include <business_layer/templates/text_template.h>
#include <domain/document_object.h>
#include <domain/objects_builder.h>

#ifdef TEST_COMIC_BOOK
#include <business_layer/model/comic_book/comic_book_dictionaries_model.h>
#include <business_layer/model/comic_book/comic_book_information_model.h>
#include <business_layer/model/comic_book/text/comic_book_text_block_parser.h>
#include <business_layer/model/comic_book/text/comic_book_text_model.h>
#include <management_layer/plugins/comic_book_text/text/comic_book_text_edit.h>
#else
#include <business_layer/model/stageplay/stageplay_information_model.h>
#include <business_layer/model/stageplay/text/stageplay_text_block_parser.h>
#include <business_layer/model/stageplay/text/stageplay_text_model.h>
#include <management_layer/plugins/stageplay_text/text/stageplay_text_edit.h>
#endif

#include <QAbstractTextDocumentLayout>
#include <QTextTable>
#include <QtTest>

#include <memory>

using namespace BusinessLayer;

#ifdef TEST_COMIC_BOOK
using Editor = Ui::ComicBookTextEdit;
using Information = ComicBookInformationModel;
using Model = ComicBookTextModel;
using Parser = ComicBookCharacterParser;
constexpr auto documentType = Domain::DocumentObjectType::ComicBookText;
constexpr auto boundary = TextParagraphType::PageHeading;
#else
using Editor = Ui::StageplayTextEdit;
using Information = StageplayInformationModel;
using Model = StageplayTextModel;
using Parser = StageplayCharacterParser;
constexpr auto documentType = Domain::DocumentObjectType::StageplayText;
constexpr auto boundary = TextParagraphType::SceneHeading;
#endif

class TestModel : public Model
{
public:
    using Model::toXml;
};

static QByteArray sampleDocument(bool table)
{
#ifdef TEST_COMIC_BOOK
    QByteArray xml = R"(<document mime-type="application/x-starc/document/comicbook/text" version="1.0">)";
#else
    QByteArray xml = R"(<document mime-type="application/x-starc/document/stageplay/text" version="1.0">)";
#endif
    for (int section = 1; section <= 2; ++section) {
#ifdef TEST_COMIC_BOOK
        xml += "<page uuid=\"" + QUuid::createUuid().toByteArray() + "\"><content>"
            + "<page_heading><v>PAGE " + QByteArray::number(section) + "</v></page_heading>"
            + "<panel uuid=\"" + QUuid::createUuid().toByteArray() + "\"><content>"
            + "<panel_heading><v>PANEL 1: A scene.</v></panel_heading>";
#else
        xml += "<scene uuid=\"" + QUuid::createUuid().toByteArray() + "\"><content>"
            + "<scene_heading><v>STUDIO</v></scene_heading>";
#endif
        for (int i = 0; i < 10; ++i) {
            const QByteArray name = section == 1 ? "PAT" : (i % 2 == 0 ? "ALEX" : "DR. KIM");
            const auto line = "Line " + QByteArray::number(10 * section + i) + ".";
            if (table) {
                xml += R"(<splitter type="start"/><character><params ifc="true"/><v>)" + name
                    + R"(:</v></character><dialogue><params ifc="false"/><v>)" + line
                    + R"(</v></dialogue><splitter type="end"/>)";
            } else {
                xml += "<character><v>" + name + "</v></character><dialogue><v>" + line
                    + "</v></dialogue>";
            }
        }
#ifdef TEST_COMIC_BOOK
        xml += "</content></panel></content></page>";
#else
        xml += "</content></scene>";
#endif
    }
    return xml + "</document>";
}

class DialogueEditingTest : public QObject
{
    Q_OBJECT

private slots:
    void recoverDialogueTables()
    {
        const auto xml = sampleDocument(true);
        auto broken = xml;
        const QByteArray end = R"(<splitter type="end"/>)";
        broken.remove(broken.indexOf(end), end.size());
        broken.remove(broken.indexOf(end), end.size());
        broken.remove(broken.lastIndexOf(end), end.size());

        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), documentType, xml, {}));
        Information information;
        information.setOverrideCommonSettings(true);
#ifdef TEST_COMIC_BOOK
        information.setTemplateId("world");
        ComicBookDictionariesModel dictionaries;
#else
        information.setTemplateId("bbc");
#endif
        CharactersModel characters;
        TestModel model;
#ifdef TEST_COMIC_BOOK
        model.setDictionariesModel(&dictionaries);
#endif
        model.setCharactersModel(&characters);
        model.setInformationModel(&information);
        model.setDocument(data.get());
        const auto expected = model.toXml();
        model.setDocumentContent(broken);
        QCOMPARE(model.toXml(), expected);

        Editor editor;
        editor.setUsePageMode(true);
        editor.initWithModel(&model);
        const auto frames = editor.document()->rootFrame()->childFrames();
        QCOMPARE(frames.size(), 20);
        for (auto* frame : frames) {
            QVERIFY(frame->childFrames().isEmpty());
        }
    }

    void insertDialogue_data()
    {
        QTest::addColumn<QString>("templateId");
        QTest::addColumn<bool>("table");
        QTest::addColumn<bool>("pageMode");
        QTest::addColumn<bool>("numbers");
#ifdef TEST_COMIC_BOOK
        QTest::newRow("world") << QString("world") << true << true << true;
        QTest::newRow("us") << QString("us") << true << false << false;
        QTest::newRow("script_world") << QString("script_world") << false << false << true;
        QTest::newRow("script_us") << QString("script_us") << false << true << false;
#else
        QTest::newRow("bbc-paged") << QString("bbc") << true << true << false;
        QTest::newRow("bbc-continuous") << QString("bbc") << true << false << false;
        QTest::newRow("us") << QString("us") << false << true << false;
#endif
    }

    void insertDialogue()
    {
        QFETCH(QString, templateId);
        QFETCH(bool, table);
        QFETCH(bool, pageMode);
        QFETCH(bool, numbers);
        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), documentType, sampleDocument(table), {}));
        Information information;
        information.setOverrideCommonSettings(true);
        information.setTemplateId(templateId);
        CharactersModel characters;
#ifdef TEST_COMIC_BOOK
        ComicBookDictionariesModel dictionaries;
#endif
        TestModel model;
#ifdef TEST_COMIC_BOOK
        model.setDictionariesModel(&dictionaries);
#endif
        model.setCharactersModel(&characters);
        model.setInformationModel(&information);
        model.setDocument(data.get());

        Editor editor;
        editor.resize(950, 800);
        editor.setUsePageMode(pageMode);
#ifdef TEST_COMIC_BOOK
        editor.setCorrectionOptions(true, numbers, false);
#else
        editor.setCorrectionOptions(false);
#endif
        editor.setShowSuggestionsInEmptyBlocks(false);
        editor.initWithModel(&model);
        editor.show();
        QCoreApplication::processEvents();

        auto document = editor.document();
        QCOMPARE(document->documentLayout()->inherits("Starc::PagedTextLayout"),
                 !qEnvironmentVariableIsSet("STARC_DISABLE_INCREMENTAL_LAYOUT"));
        auto cursor = document->find("Line 23.");
        QVERIFY(!cursor.isNull());
        cursor.setPosition(cursor.selectionEnd());
        editor.setTextCursor(cursor);
        editor.ensureCursorVisible();
        QSignalSpy changes(document, &QTextDocument::contentsChange);
        QTest::keyClicks(&editor, "x");
        QCOMPARE(changes.count(), 1);
        changes.clear();
        editor.addParagraph(TextParagraphType::Character);
        if (table && !numbers) {
            QCOMPARE(changes.count(), 1);
        }
        QVERIFY(editor.currentParagraphType() == TextParagraphType::Character);
        const auto speaker = editor.textCursor().block();
        auto newTable = editor.textCursor().currentTable();
        QCOMPARE(newTable != nullptr, table);
        if (table) {
            QCOMPARE(newTable->columns(), 2);
            QCOMPARE(newTable->cellAt(editor.textCursor()).column(), 0);
        }

        QStringListModel others({ "ALEX", "BOB" });
        QCOMPARE(editor.characterSuggestions(&others, boundary, Parser::name, { "SFX", "BOB" }),
                 QStringList({ "ALEX", "DR. KIM", "BOB", "SFX" }));

        QTest::keyClicks(&editor, "ZOE");
        QCoreApplication::processEvents();
        QTest::keyClick(&editor, Qt::Key_Return);
        QVERIFY(editor.currentParagraphType() == TextParagraphType::Dialogue);
        QCOMPARE(editor.textCursor().currentTable(), newTable);
        if (table) {
            QCOMPARE(newTable->cellAt(editor.textCursor()).column(), 1);
        }
        QTest::keyClicks(&editor, "Hello");
        QCoreApplication::processEvents();
        QCOMPARE(editor.textCursor().block().text(), QString("Hello"));
        const auto suffix = table ? QString(":") : QString();
        QCOMPARE(speaker.text(), (numbers ? "5. ZOE" : "ZOE") + suffix);
        const auto next = document->find("Line 24.");
        QVERIFY(!next.isNull());
        QCOMPARE(next.block().previous().text(), (numbers ? "6. ALEX" : "ALEX") + suffix);
        const auto xml = model.toXml();
        QCOMPARE(xml.count("<splitter type=\"start\""), table ? 21 : 0);
        QCOMPARE(xml.count("<splitter type=\"end\""), table ? 21 : 0);
        QVERIFY(xml.contains("DR. KIM"));
        QVERIFY(xml.contains("ZOE"));
        QVERIFY(!xml.contains("5. ZOE"));
        QVERIFY(xml.contains("Hello"));

#ifdef TEST_COMIC_BOOK
        editor.setCorrectionOptions(true, !numbers, false);
        QCOMPARE(speaker.text(), (numbers ? "ZOE" : "5. ZOE") + suffix);
        QVERIFY(document->toPlainText().contains("DR. KIM"));
        editor.setCorrectionOptions(true, numbers, false);
        QCOMPARE(model.toXml(), xml);
#endif

        if (table) {
            auto split = document->find("Hello");
            QVERIFY(!split.isNull());
            split.setPosition(split.selectionStart() + 2);
            editor.setTextCursor(split);
            editor.addParagraph(TextParagraphType::Dialogue);
            QCoreApplication::processEvents();
            QCOMPARE(split.block().text(), QString("He"));
            QCOMPARE(editor.textCursor().block().text(), QString("llo"));
            QVERIFY(editor.currentParagraphType() == TextParagraphType::Dialogue);
            auto splitTable = editor.textCursor().currentTable();
            QVERIFY(splitTable);
            QCOMPARE(splitTable->cellAt(editor.textCursor()).column(), 1);
            QCOMPARE(model.toXml().count("<splitter type=\"start\""), 22);
        }
    }
};

QTEST_MAIN(DialogueEditingTest)
#include "tst_dialogue_editing.moc"
