#include <business_layer/document/text/text_cursor.h>
#include <business_layer/templates/text_template.h>
#include <business_layer/model/audioplay/audioplay_information_model.h>
#include <business_layer/model/audioplay/text/audioplay_text_model.h>
#include <business_layer/model/characters/characters_model.h>
#include <business_layer/model/comic_book/comic_book_dictionaries_model.h>
#include <business_layer/model/comic_book/comic_book_information_model.h>
#include <business_layer/model/comic_book/text/comic_book_text_model.h>
#include <business_layer/model/novel/novel_dictionaries_model.h>
#include <business_layer/model/novel/novel_information_model.h>
#include <business_layer/model/novel/text/novel_text_model.h>
#include <business_layer/model/screenplay/screenplay_dictionaries_model.h>
#include <business_layer/model/screenplay/screenplay_information_model.h>
#include <business_layer/model/screenplay/screenplay_synopsis_model.h>
#include <business_layer/model/screenplay/screenplay_title_page_model.h>
#include <business_layer/model/screenplay/text/screenplay_text_model.h>
#include <business_layer/model/simple_text/simple_text_model.h>
#include <business_layer/model/stageplay/stageplay_information_model.h>
#include <business_layer/model/stageplay/text/stageplay_text_model.h>
#include <domain/document_object.h>
#include <domain/objects_builder.h>
#include <management_layer/plugins/audioplay_text/text/audioplay_text_edit.h>
#include <management_layer/plugins/comic_book_text/text/comic_book_text_edit.h>
#include <management_layer/plugins/novel_outline/text/novel_outline_edit.h>
#include <management_layer/plugins/novel_text/text/novel_text_edit.h>
#include <management_layer/plugins/screenplay_text/text/screenplay_text_edit.h>
#include <management_layer/plugins/screenplay_treatment/text/screenplay_treatment_edit.h>
#include <management_layer/plugins/simple_text/text/simple_text_edit.h>
#include <management_layer/plugins/stageplay_text/text/stageplay_text_edit.h>
#include <management_layer/plugins/title_page/text/title_page_edit.h>

#include <QClipboard>
#include <QTextTable>
#include <QtTest>

#include <memory>
#include <type_traits>

using namespace BusinessLayer;
using Domain::DocumentObjectType;

namespace {
const QByteArray start = "<splitter type=\"start\"/>\n";
const QByteArray end = "<splitter type=\"end\"/>\n";

QByteArray paragraph(const QByteArray& tag, const QByteArray& value, const QByteArray& column = {})
{
    const auto params = column.isEmpty() ? QByteArray() : "<params ifc=\"" + column + "\"/>";
    return "<" + tag + ">" + params + "<v><![CDATA[" + value + "]]></v></" + tag + ">\n";
}

enum class Operation { Delete, Backspace, Cut, MenuDelete, RepeatedSpeaker, Repair, Plain };

// Храним те же пары патчей, что и ProjectManager, включая записи об отмене.
class History : public QObject
{
public:
    explicit History(AbstractModel& model)
    {
        QObject::connect(&model, &AbstractModel::contentsChanged, this,
                         [this](const QByteArray& undo, const QByteArray& redo) {
                             changes.prepend({ undo, redo });
                         });
        QObject::connect(&model, &AbstractModel::undoRequested, this, [this, &model](int step) {
            QVERIFY(step >= 0 && step < changes.size());
            const auto change = changes.at(step);
            model.undoChange(change.first, change.second);
        });
    }

    QVector<QPair<QByteArray, QByteArray>> changes;
};

QStringList layout(QTextDocument* doc)
{
    QStringList result;
    for (auto block = doc->begin(); block.isValid(); block = block.next()) {
        const QTextCursor cursor(block);
        const auto table = cursor.currentTable();
        const int column = table ? table->cellAt(cursor).column() : -1;
        result.append(QString("%1 %2 %3").arg(column).arg(toString(TextBlockStyle::forBlock(block)),
                                                         block.text()));
    }
    return result;
}

template<typename Model>
struct TestModel : Model {
    using Model::toXml;
};

template<typename Editor>
struct TestEditor : Editor {
    using Editor::removeSelection;
};

template<typename Editor, typename Model, typename Information = void, typename Dictionaries = void>
void checkEditor(DocumentObjectType type, const QByteArray& tag = {})
{
    QFETCH(Operation, operation);
    QFETCH(int, first);
    QFETCH(int, last);
    std::unique_ptr<Domain::DocumentObject> data(
        Domain::ObjectsBuilder::createDocument({}, QUuid::createUuid(), type, {}, {}));
    TestModel<Model> model;
    History history(model);
    if constexpr (std::is_base_of_v<ScriptTextModel, Model>) {
        model.setCharactersModel(new CharactersModel(&model));
    }
    if constexpr (!std::is_void_v<Information>) {
        model.setInformationModel(new Information(&model));
    }
    if constexpr (!std::is_void_v<Dictionaries>) {
        model.setDictionariesModel(new Dictionaries(&model));
    }
    model.setDocument(data.get());

    const bool outline = std::is_same_v<Editor, Ui::ScreenplayTreatmentEdit>
        || std::is_same_v<Editor, Ui::NovelOutlineEdit>;
    const bool plain = operation == Operation::Plain;
    auto xml = model.toXml();
    auto position = xml.indexOf("</content>");
    if (position == -1 || outline) {
        position = xml.indexOf("</document>");
    }
    const QByteArray names[] = { "ALPHA", "BRAVO", "CHARLIE", "DELTA" };
    QByteArray content;
    QByteArray removed;
    for (int i = 0; i < 4; ++i) {
        const auto name = names[i];
        QByteArray part;
        if (plain) {
            part = paragraph(tag.isEmpty() ? "inline_note" : tag, name);
        } else {
            const auto speaker = operation == Operation::RepeatedSpeaker && i == 3 ? names[1] : name;
            part = start + paragraph(tag.isEmpty() ? "character" : tag, speaker, "true")
                + paragraph(tag.isEmpty() ? "dialogue" : tag, "Line from " + name, "false") + end;
        }
        if (outline) {
            // В планах выделяют видимые сцены, а не скрытые абзацы внутри них.
            part = "<scene uuid=\"" + QUuid::createUuid().toString().toUtf8()
                + "\" plots=\"\" >\n<content>\n" + paragraph("scene_heading", name)
                + (plain ? QByteArray() : part) + "</content>\n</scene>\n";
        }
        content += part;
        if (i >= first && i <= last) {
            removed += part;
        }
    }
    xml.insert(position, content);

    if (operation == Operation::Repair) {
        // Закрывающие разделители сместились в конец документа, а следующий
        // обычный абзац оказался размечен как часть правой колонки.
        const QByteArray trailingTag = tag.isEmpty() ? "inline_note" : tag;
        const auto trailing = paragraph(trailingTag, "After");
        xml.insert(position + content.size(), trailing);
        auto damaged = xml;
        damaged.replace(end + start, start);
        damaged.replace(trailing, paragraph(trailingTag, "After", "false") + end.repeated(3)
                            + start + end);
        model.setDocumentContent(damaged);
    } else {
        model.setDocumentContent(xml);
    }
    TestEditor<Editor> editor;
    editor.initWithModel(&model);
    QCOMPARE(model.toXml(), xml);
    auto doc = editor.document();
    if (operation == Operation::Repair) {
        const auto after = doc->find("After");
        QVERIFY(!after.isNull() && !after.currentTable());
        const auto repaired = layout(doc);
        model.saveChanges();
        QCOMPARE(history.changes.size(), 1);
        editor.undo();
        QCOMPARE(model.toXml(), xml);
        QCOMPARE(layout(doc), repaired);
        editor.redo();
        QCOMPARE(data->content(), xml);
        QCOMPARE(model.toXml(), xml);
        QCOMPARE(layout(doc), repaired);
        QCOMPARE(history.changes.size(), 1);

        // Пропуск неизменившейся разметки не должен пропустить правку перед ней.
        auto previousXml = xml;
        previousXml.replace("Line from ALPHA", "Earlier line");
        history.changes.append(model.adoptDocumentChanges(previousXml));
        editor.undo();
        QCOMPARE(data->content(), previousXml);
        QVERIFY(!doc->find("Earlier line").isNull());
        editor.redo();
        QCOMPARE(data->content(), xml);
        QCOMPARE(layout(doc), repaired);
        model.setDocumentContent(data->content());
        QCOMPARE(layout(doc), repaired);
    } else {
        const auto before = layout(doc);
        const auto originalXml = xml;
        const auto from = doc->find(QString::fromLatin1(names[first]));
        const auto to = plain || outline
            ? doc->find(QString::fromLatin1(names[last + 1]))
            : doc->find("Line from " + QString::fromLatin1(names[last]));
        QVERIFY(!from.isNull() && !to.isNull());
        QVERIFY(from.block().isVisible() && to.block().isVisible());
        const int left = from.selectionStart();
        const int right = plain || outline ? to.selectionStart() : to.selectionEnd();
        const bool reverse = operation == Operation::Backspace;
        TextCursor cursor(doc);
        cursor.setPosition(reverse ? right : left);
        cursor.setPosition(reverse ? left : right, QTextCursor::KeepAnchor);
        editor.setTextCursor(cursor);
        if (operation == Operation::Cut) {
            editor.cut();
            const auto copied = QApplication::clipboard()->text();
            QVERIFY(copied.contains("BRAVO") && copied.contains("CHARLIE"));
        } else if (operation == Operation::MenuDelete) {
            editor.removeSelection(false);
        } else {
            cursor.removeCharacters(reverse, &editor);
        }
        xml.replace(removed, "");
        QCOMPARE(model.toXml(), xml);
        QVERIFY(!editor.textCursor().hasSelection());
        model.saveChanges();
        const auto after = layout(doc);
        QCOMPARE(data->content(), xml);
        QCOMPARE(history.changes.size(), 1);
        for (int i = 0; i < 2; ++i) {
            editor.undo();
            QCoreApplication::processEvents();
            QCOMPARE(data->content(), originalXml);
            QCOMPARE(model.toXml(), originalXml);
            QCOMPARE(layout(doc), before);
            QCOMPARE(doc->rootFrame()->childFrames().size(), originalXml.count(start));
            editor.redo();
            QCoreApplication::processEvents();
            QCOMPARE(data->content(), xml);
            QCOMPARE(model.toXml(), xml);
            QCOMPARE(layout(doc), after);
            QCOMPARE(doc->rootFrame()->childFrames().size(), xml.count(start));
        }
        model.setDocumentContent(data->content());
        QCOMPARE(model.toXml(), xml);
        QCOMPARE(layout(doc), after);
    }
    QCOMPARE(doc->rootFrame()->childFrames().size(), xml.count(start));
    for (auto frame : doc->rootFrame()->childFrames()) {
        auto table = qobject_cast<QTextTable*>(frame);
        QVERIFY(table);
        QCOMPARE(table->columns(), 2);
        QVERIFY(table->childFrames().isEmpty());
    }
}

} // namespace

Q_DECLARE_METATYPE(Operation)

class DialogueTablesTest : public QObject
{
    Q_OBJECT

private slots:
    void edits_data()
    {
        QTest::addColumn<Operation>("operation");
        QTest::addColumn<int>("first");
        QTest::addColumn<int>("last");
        QTest::newRow("middle") << Operation::Delete << 1 << 2;
        QTest::newRow("repeated-speaker") << Operation::RepeatedSpeaker << 1 << 2;
        QTest::newRow("reverse") << Operation::Backspace << 1 << 2;
        QTest::newRow("cut") << Operation::Cut << 1 << 2;
        QTest::newRow("menu") << Operation::MenuDelete << 1 << 2;
        QTest::newRow("plain") << Operation::Plain << 1 << 2;
        QTest::newRow("first") << Operation::Delete << 0 << 1;
        QTest::newRow("last") << Operation::Backspace << 2 << 3;
        QTest::newRow("single") << Operation::Backspace << 1 << 1;
        QTest::newRow("all-after-heading") << Operation::Delete << 0 << 3;
        QTest::newRow("repair") << Operation::Repair << 1 << 2;
    }

    void edits()
    {
        checkEditor<Ui::AudioplayTextEdit, AudioplayTextModel, AudioplayInformationModel>(
            DocumentObjectType::AudioplayText);
        checkEditor<Ui::StageplayTextEdit, StageplayTextModel, StageplayInformationModel>(
            DocumentObjectType::StageplayText);
        checkEditor<Ui::ComicBookTextEdit, ComicBookTextModel, ComicBookInformationModel,
                    ComicBookDictionariesModel>(DocumentObjectType::ComicBookText);
        checkEditor<Ui::ScreenplayTextEdit, ScreenplayTextModel, ScreenplayInformationModel,
                    ScreenplayDictionariesModel>(DocumentObjectType::ScreenplayText, "action");
        checkEditor<Ui::NovelTextEdit, NovelTextModel, NovelInformationModel, NovelDictionariesModel>(
            DocumentObjectType::NovelText, "text");
        checkEditor<Ui::SimpleTextEdit, SimpleTextModel>(DocumentObjectType::SimpleText, "text");
        checkEditor<Ui::SimpleTextEdit, ScreenplaySynopsisModel, ScreenplayInformationModel>(
            DocumentObjectType::ScreenplaySynopsis, "text");
        checkEditor<Ui::TitlePageEdit, ScreenplayTitlePageModel, ScreenplayInformationModel>(
            DocumentObjectType::ScreenplayTitlePage, "text");

        QFETCH(int, first);
        QFETCH(int, last);
        QFETCH(Operation, operation);
        if (first == 1 && last == 2 && operation != Operation::Repair) {
            checkEditor<Ui::ScreenplayTreatmentEdit, ScreenplayTextModel, ScreenplayInformationModel,
                        ScreenplayDictionariesModel>(DocumentObjectType::ScreenplayText, "action");
            checkEditor<Ui::NovelOutlineEdit, NovelTextModel, NovelInformationModel,
                        NovelDictionariesModel>(DocumentObjectType::NovelText, "text");
        }
    }
};

QTEST_MAIN(DialogueTablesTest)
#include "tst_dialogue_tables.moc"
