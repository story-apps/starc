#include <business_layer/chronometry/chronometer.h>
#include <business_layer/document/screenplay/text/screenplay_text_document.h>
#include <business_layer/model/characters/characters_model.h>
#include <business_layer/model/screenplay/screenplay_dictionaries_model.h>
#include <business_layer/model/screenplay/screenplay_information_model.h>
#include <business_layer/model/screenplay/text/screenplay_text_model.h>
#include <business_layer/model/screenplay/text/screenplay_text_model_text_item.h>
#include <business_layer/model/simple_text/simple_text_model.h>
#include <business_layer/model/stageplay/stageplay_information_model.h>
#include <business_layer/model/stageplay/text/stageplay_text_model.h>
#include <business_layer/model/text/text_model_group_item.h>
#include <business_layer/model/text/text_model_text_item.h>
#include <business_layer/templates/screenplay_template.h>
#include <business_layer/templates/templates_facade.h>
#include <business_layer/templates/text_template.h>
#include <domain/document_object.h>
#include <domain/objects_builder.h>
#include <management_layer/plugins/screenplay_text/screenplay_text_view.h>
#include <management_layer/plugins/screenplay_text/text/screenplay_text_edit.h>
#include <ui/widgets/text_edit/scalable_wrapper/scalable_wrapper.h>
#include <utils/diff_match_patch/diff_match_patch_controller.h>

#include <QGraphicsProxyWidget>
#include <QLoggingCategory>
#include <QScopeGuard>
#include <QTextBlock>
#include <QTextFrame>
#include <QtTest>

#include <memory>

using namespace BusinessLayer;

class TestModel : public ScreenplayTextModel
{
public:
    using ScreenplayTextModel::toXml;
    QByteArray makePatch(const QByteArray& before, const QByteArray& after) const
    {
        return dmpController().makePatch(QString::fromUtf8(before), QString::fromUtf8(after));
    }
};

class RemoteTextChangesTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QLoggingCategory::setFilterRules("*.debug=false");
    }

    void largeDocumentEditHistory()
    {
        DiffMatchPatchController patches({ "action", "v" });
        const QByteArray line = u8"<action><v>Строка 🎬 с пометкой</v></action>\n";
        const QByteArray section = line.repeated(12000);
        const QByteArray before = section + "<v>First edit here</v>\n<v>Second edit here</v>\n"
            + section;
        QVERIFY(before.size() > 1024 * 1024);
        const auto verify = [&](const QByteArray& after) {
            const auto [undo, redo] = patches.makeUndoRedoPatches(before, after);
            QVERIFY(!undo.isEmpty());
            QVERIFY(!redo.isEmpty());
            QCOMPARE(patches.applyPatch(before, redo), after);
            QCOMPARE(patches.applyPatch(after, undo), before);
        };
        verify(before.mid(5));
        verify(before + line);
        QByteArray edited = before;
        edited.replace("First edit here", u8"Правка 🎬").replace("Second edit here", "");
        verify(edited);
        edited = before;
        edited.insert(section.size() / 2 + line.indexOf("<v>"), "123");
        verify(edited);
        const auto unchanged = patches.makeUndoRedoPatches(before, before);
        QVERIFY(unchanged.first.isEmpty());
        QVERIFY(unchanged.second.isEmpty());
    }

    void disjointUnicodePatchOffsets()
    {
        const auto tag = QStringLiteral("абзац");
        DiffMatchPatchController patches({ tag, "note", tag });
        const auto paragraph = [&](const QString& text) {
            return "<" + tag + ">" + text + "</" + tag + ">";
        };
        // U+E000 больше не назначен после повтора имени тега. U+F8FF также свободен.
        const auto prefix = QStringLiteral("<note>🎬 前 e\u0301 \uE000 \uF8FF</note>");
        const auto gap = QStringLiteral("<note>Неизменённый текст между правками 🎥</note>");
        const auto left = QStringLiteral("Достаточно длинный контекст перед правкой: ");
        const auto right = QStringLiteral(" — и длинный контекст после неё.");
        const QStringList original = {
            paragraph(left + "первая" + right),
            paragraph(left + "вторая" + right),
            paragraph(left + "третья" + right),
        };
        const QStringList edited = {
            paragraph(left + QStringLiteral("добавили 🎬🎬") + right),
            paragraph(left + right),
            paragraph(left + QStringLiteral("e\u0301 漢字") + right),
        };
        const auto verify = [&](const QStringList& oldBlocks, const QStringList& newBlocks) {
            const auto before = prefix + oldBlocks.join(gap);
            const auto after = prefix + newBlocks.join(gap);
            const auto patch = patches.makePatch(before, after);
            QCOMPARE(patches.applyPatch(before.toUtf8(), patch), after.toUtf8());

            const auto range = patches.changedXml(before, patch);
            QCOMPARE(range.first.from, prefix.size());
            QCOMPARE(range.second.from, prefix.size());
            QCOMPARE(range.first.xml, oldBlocks.join(gap).toUtf8());
            QCOMPARE(range.second.xml, newBlocks.join(gap).toUtf8());

            const auto changes = patches.changedXmlList(before, patch);
            QCOMPARE(changes.size(), oldBlocks.size());
            for (int i = 0; i < changes.size(); ++i) {
                QCOMPARE(changes[i].first.from, before.indexOf(oldBlocks[i]));
                QCOMPARE(changes[i].second.from, after.indexOf(newBlocks[i]));
                QCOMPARE(changes[i].first.xml, oldBlocks[i].toUtf8());
                QCOMPARE(changes[i].second.xml, newBlocks[i].toUtf8());
            }
        };
        verify(original, edited);
        verify(edited, original);
    }

    void screenplayTimingAfterTemplateChange()
    {
        ScreenplayInformationModel information;
        const auto initialTemplate = information.templateId();
        const auto restoreTemplate = qScopeGuard([&] {
            TemplatesFacade::setDefaultScreenplayTemplate(initialTemplate);
        });
        TemplatesFacade::setDefaultScreenplayTemplate("world_cp");

        std::unique_ptr<Domain::DocumentObject> document(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::ScreenplayText, {}, {}));
        ScreenplayTextModel model;
        model.setInformationModel(&information);
        model.setDocument(document.get());
        auto scene = model.itemForIndex(model.index(0, 0));
        auto action = static_cast<ScreenplayTextModelTextItem*>(model.createTextItem());
        action->setParagraphType(TextParagraphType::Action);
        action->setText(QString("A line of action. ").repeated(20));
        model.appendItem(action, scene);

        const auto initialEighths = action->eighths();
        TemplatesFacade::setDefaultScreenplayTemplate("us");
        const auto expected = [&] {
            return ScreenplayChronometer::counters(action->paragraphType(), action->text(),
                                                   information.templateId(),
                                                   information.chronometerOptions());
        };
        QVERIFY(!qFuzzyCompare(initialEighths, expected().eighths));

        action->setAlignment(Qt::AlignRight);
        QCOMPARE(action->eighths(), initialEighths);

        model.recalculateCounters();
        QCOMPARE(action->eighths(), expected().eighths);
        QCOMPARE(action->duration().count(), expected().duration.count());

        const auto longActionEighths = action->eighths();
        action->setText(QString("A shorter line. ").repeated(9));
        QVERIFY(!qFuzzyCompare(expected().eighths, longActionEighths));
        QCOMPARE(action->eighths(), expected().eighths);

        const auto shortActionEighths = action->eighths();
        action->setParagraphType(TextParagraphType::Dialogue);
        QVERIFY(!qFuzzyCompare(expected().eighths, shortActionEighths));
        QCOMPARE(action->eighths(), expected().eighths);
    }

    void sequentialNumbersSurviveCorrectionRows_data()
    {
        QTest::addColumn<bool>("stageplay");
        QTest::newRow("chapters") << false;
        QTest::newRow("scenes") << true;
    }

    void sequentialNumbersSurviveCorrectionRows()
    {
        QFETCH(bool, stageplay);
        const auto documentType = stageplay ? Domain::DocumentObjectType::StageplayText
                                            : Domain::DocumentObjectType::SimpleText;
        std::unique_ptr<Domain::DocumentObject> document(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), documentType, "<document/>", {}));
        StageplayInformationModel information;
        StageplayTextModel play;
        play.setInformationModel(&information);
        SimpleTextModel plain;
        TextModel& model = stageplay ? static_cast<TextModel&>(play) : static_cast<TextModel&>(plain);
        model.setDocument(document.get());

        const auto groupType = stageplay ? TextGroupType::Scene : TextGroupType::Chapter1;
        const auto headingType = stageplay ? TextParagraphType::SceneHeading
                                           : TextParagraphType::ChapterHeading1;
        QVector<TextModelGroupItem*> groups;
        for (int i = 0; i < 3; ++i) {
            auto group = model.createGroupItem(groupType);
            auto heading = model.createTextItem();
            heading->setParagraphType(headingType);
            group->appendItem(heading);
            groups.append(group);
        }
        auto middleGroup = model.createGroupItem(groupType);
        model.appendItems({ groups[0], middleGroup, groups[1], groups[2] });

        const auto numbers = [&] {
            QStringList result;
            for (const auto group : groups) {
                result.append(group->number() ? group->number()->value : QString());
            }
            return result;
        };
        const QStringList expected{ "1", "3", "4" };
        QVERIFY(!middleGroup->number().has_value());
        QCOMPARE(numbers(), expected);

        auto correction = model.createTextItem();
        correction->setParagraphType(headingType);
        correction->setCorrection(true);
        model.appendItem(correction, middleGroup);
        QCOMPARE(numbers(), expected);
        QVERIFY(!middleGroup->number().has_value());
        model.removeItem(correction);
        QCOMPARE(numbers(), expected);

        model.removeItem(middleGroup);
        QCOMPARE(numbers(), (QStringList{ "1", "2", "3" }));
    }

    void undoBeforeSplitDialogue_data()
    {
        QTest::addColumn<QString>("paragraph");
        QTest::addColumn<bool>("sceneCharacters");
        QTest::newRow("parenthetical") << "quietly" << false;
        QTest::newRow("action") << "A pause." << false;
        QTest::newRow("scene-characters") << "quietly" << true;
    }

    void undoBeforeSplitDialogue()
    {
        QFETCH(QString, paragraph);
        QFETCH(bool, sceneCharacters);
        const QByteArray xml = R"(<document mime-type="application/x-starc/document/screenplay/text" version="1.0">
<scene uuid="{8840c180-d371-4ec3-b11f-b1b92129d88b}" plots=""><content>
<scene_heading><v>INT. ROOM</v></scene_heading>
<action><v>One.</v></action>
<action><v>Two.</v></action>
<action><v>Three.</v></action>
<action><v>A pause.</v></action>
<character><v>ALEX</v></character>
<parenthetical><v>quietly</v></parenthetical>
<dialogue><v>First line
Second line
Third line. Fourth line
Fifth line
Last line</v></dialogue>
<action><v>Silence.</v></action>
</content></scene></document>)";
        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::ScreenplayText, xml, {}));
        ScreenplayInformationModel information;
        ScreenplayDictionariesModel dictionaries;
        CharactersModel characters;
        TestModel model;
        model.setCharactersModel(&characters);
        model.setInformationModel(&information);
        model.setDictionariesModel(&dictionaries);
        model.setDocument(data.get());

        QByteArray undoPatch, redoPatch;
        Ui::ScreenplayTextEdit editor;
        editor.setUsePageMode(true);
        editor.setCorrectionOptions(false, false, false);
        editor.initWithModel(&model);
        auto document = editor.document();
        // Leave four lines for a five-line dialogue, plus half a line for rounding.
        const auto lineHeight = document->find("First line").blockFormat().lineHeight();
        auto frameFormat = document->rootFrame()->frameFormat();
        frameFormat.setMargin(0);
        document->rootFrame()->setFrameFormat(frameFormat);
        document->setPageSize({ 800, lineHeight * (sceneCharacters ? 17.5 : 16.5) });
        editor.setCorrectionOptions(sceneCharacters, false, true);
        model.reassignContent();

        // Supply the editor's undo request with the actual change recorded by the model.
        connect(&model, &TestModel::contentsChanged, &editor,
                [&](const QByteArray& undo, const QByteArray& redo) {
                    if (!model.isUndoInProcess() && !model.isRedoInProcess()) {
                        undoPatch = undo;
                        redoPatch = redo;
                    }
                });
        connect(&model, &TestModel::undoRequested, &editor,
                [&](int) { model.undoChange(undoPatch, redoPatch); });

        const auto split = [&] {
            return document->find("First line").blockFormat().boolProperty(
                       TextBlockStyle::PropertyIsBreakCorrectionStart)
                   && document->find("Last line").blockFormat().boolProperty(
                       TextBlockStyle::PropertyIsBreakCorrectionEnd);
        };
        QVERIFY(split());
        const auto firstHalf = document->find("First line").block();
        QVERIFY(firstHalf.next().blockFormat().boolProperty(
            TextBlockStyle::PropertyIsCorrectionContinued));
        QVERIFY(firstHalf.next().next().blockFormat().boolProperty(
            TextBlockStyle::PropertyIsCorrectionCharacter));
        const auto originalXml = model.toXml();
        const auto original = document->toPlainText();
        auto cursor = document->find(paragraph);
        QVERIFY(!cursor.isNull());
        cursor.movePosition(QTextCursor::StartOfBlock);
        cursor.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
        editor.setTextCursor(cursor);
        QTest::keyClick(&editor, Qt::Key_Delete);
        QVERIFY(document->find(paragraph).isNull());
        QVERIFY(!split());
        const auto shortened = document->toPlainText();

        editor.undo();
        QVERIFY(!undoPatch.isEmpty());
        QCOMPARE(model.toXml(), originalXml);
        QVERIFY(split());
        QCOMPARE(document->toPlainText(), original);
        QCoreApplication::processEvents();
        QCOMPARE(document->toPlainText(), original);
        editor.redo();
        QCOMPARE(document->toPlainText(), shortened);
        editor.undo();
        QCOMPARE(document->toPlainText(), original);
    }

    void deleteWordAtDialogueContinuation()
    {
        const QByteArray xml = R"(<document mime-type="application/x-starc/document/screenplay/text" version="1.0">
<scene uuid="{8840c180-d371-4ec3-b11f-b1b92129d88b}" plots=""><content>
<scene_heading><v>INT. ROOM</v></scene_heading>
<action><v>One.</v></action>
<action><v>Two.</v></action>
<action><v>Three.</v></action>
<action><v>A pause.</v></action>
<character><v>ALEX</v></character>
<parenthetical><v>quietly</v></parenthetical>
<dialogue><v>First line
Second line
Third line. Fourth line
Fifth line
Last line</v></dialogue>
<action><v>Silence.</v></action>
</content></scene></document>)";
        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::ScreenplayText, xml, {}));
        ScreenplayInformationModel information;
        ScreenplayDictionariesModel dictionaries;
        TestModel model;
        model.setInformationModel(&information);
        model.setDictionariesModel(&dictionaries);
        model.setDocument(data.get());

        Ui::ScreenplayTextEdit editor;
        editor.setUsePageMode(true);
        editor.setCorrectionOptions(false, false, false);
        editor.initWithModel(&model);
        auto document = editor.document();
        const auto lineHeight = document->find("First line").blockFormat().lineHeight();
        auto frameFormat = document->rootFrame()->frameFormat();
        frameFormat.setMargin(0);
        document->rootFrame()->setFrameFormat(frameFormat);
        document->setPageSize({ 800, lineHeight * 16.5 });
        editor.setCorrectionOptions(false, false, true);
        model.reassignContent();

        QByteArray undoPatch, redoPatch;
        connect(&model, &TestModel::contentsChanged, &editor,
                [&](const QByteArray& undo, const QByteArray& redo) {
                    if (!model.isUndoInProcess() && !model.isRedoInProcess()) {
                        undoPatch = undo;
                        redoPatch = redo;
                    }
                });
        connect(&model, &TestModel::undoRequested, &editor,
                [&](int) { model.undoChange(undoPatch, redoPatch); });
        const auto original = model.toXml();
        const auto continuation = document->find("Fourth line").block();
        QVERIFY(continuation.blockFormat().boolProperty(
            TextBlockStyle::PropertyIsBreakCorrectionEnd));
        QVERIFY(continuation.previous().blockFormat().boolProperty(
            TextBlockStyle::PropertyIsCorrectionCharacter));
        editor.setTextCursor(QTextCursor(continuation));
        QTest::keySequence(&editor, QKeySequence(QKeySequence::DeleteStartOfWord));
        model.saveChanges();
        const auto saved = data->content();
        QVERIFY(saved.contains("Fourth line"));
        QVERIFY(saved.contains("Last line"));
        QVERIFY(!saved.contains("Third line."));
        editor.undo();
        QCOMPARE(model.toXml(), original);
        editor.redo();
        QCOMPARE(model.toXml(), saved);
        model.setDocumentContent(saved);
        const auto lastLine = document->find("Last line").block();
        QVERIFY(lastLine.isValid());
        QVERIFY(TextBlockStyle::forBlock(lastLine) == TextParagraphType::Dialogue);
        QCOMPARE(lastLine.next().text(), QString("Silence."));
        QVERIFY(TextBlockStyle::forBlock(lastLine.next()) == TextParagraphType::Action);
    }

    void toggleLastDualDialogue()
    {
        const QByteArray xml = R"(<document mime-type="application/x-starc/document/screenplay/text" version="1.0">
<scene uuid="{8840c180-d371-4ec3-b11f-b1b92129d88b}" plots=""><content>
<scene_heading><v>INT. ROOM</v></scene_heading>
<character><v>JOHN</v></character>
<dialogue><v>Last words.</v></dialogue>
</content></scene></document>)";
        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::ScreenplayText, xml, {}));
        ScreenplayInformationModel information;
        ScreenplayDictionariesModel dictionaries;
        TestModel model;
        model.setInformationModel(&information);
        model.setDictionariesModel(&dictionaries);
        model.setDocument(data.get());
        Ui::ScreenplayTextEdit editor;
        editor.initWithModel(&model);
        const auto original = model.toXml();
        editor.setTextCursor(QTextCursor(editor.document()->lastBlock()));
        QTest::keyClick(&editor, Qt::Key_D, Qt::ControlModifier);
        QVERIFY(editor.textCursor().currentTable());
        model.saveChanges();
        QTest::keyClick(&editor, Qt::Key_D, Qt::ControlModifier);
        QVERIFY(!editor.textCursor().currentTable());
        model.saveChanges();
        QCOMPARE(data->content(), original);
        model.setDocumentContent(data->content());
        const auto lastBlock = editor.document()->lastBlock();
        QCOMPARE(lastBlock.text(), QString("Last words."));
        QVERIFY(TextBlockStyle::forBlock(lastBlock) == TextParagraphType::Dialogue);
    }

    void mergeDualDialogueColumns_data()
    {
        QTest::addColumn<bool>("trailingParagraph");
        QTest::newRow("at-end") << false;
        QTest::newRow("before-action") << true;
    }

    void mergeDualDialogueColumns()
    {
        QFETCH(bool, trailingParagraph);
        QByteArray xml = R"(<document mime-type="application/x-starc/document/screenplay/text" version="1.0">
<scene uuid="{8840c180-d371-4ec3-b11f-b1b92129d88b}" plots=""><content>
<scene_heading><v>INT. ROOM</v></scene_heading>
<splitter type="start"/>
<dialogue><params ifc="true"/><v>Left words.</v></dialogue>
<parenthetical><params ifc="false"/><v>quietly</v></parenthetical>
<splitter type="end"/>)";
        if (trailingParagraph) {
            xml += "<action><v>Afterwards.</v></action>";
        }
        xml += "</content></scene></document>";
        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::ScreenplayText, xml, {}));
        ScreenplayInformationModel information;
        ScreenplayDictionariesModel dictionaries;
        TestModel model;
        model.setInformationModel(&information);
        model.setDictionariesModel(&dictionaries);
        model.setDocument(data.get());
        Ui::ScreenplayTextEdit editor;
        editor.initWithModel(&model);
        auto document = editor.document();
        editor.setTextCursor(document->find("Left words."));
        QVERIFY(editor.textCursor().currentTable());
        QTest::keyClick(&editor, Qt::Key_D, Qt::ControlModifier);
        model.saveChanges();
        const auto saved = data->content();
        QVERIFY(!saved.contains("<splitter"));
        model.setDocumentContent(saved);
        const auto left = document->find("Left words.").block();
        const auto right = document->find("quietly").block();
        QVERIFY(left.isValid());
        QVERIFY(right.isValid());
        QCOMPARE(left.next(), right);
        QVERIFY(TextBlockStyle::forBlock(left) == TextParagraphType::Dialogue);
        QVERIFY(TextBlockStyle::forBlock(right) == TextParagraphType::Parenthetical);
        if (trailingParagraph) {
            QCOMPARE(right.next().text(), QString("Afterwards."));
            QVERIFY(TextBlockStyle::forBlock(right.next()) == TextParagraphType::Action);
        }
    }

    void dualDialoguePagination_data()
    {
        QTest::addColumn<QString>("column");
        QTest::addColumn<bool>("atBreak");
        QTest::newRow("left") << "Left" << false;
        QTest::newRow("right") << "Right" << false;
        QTest::newRow("left-across-break") << "Left" << true;
        QTest::newRow("right-across-break") << "Right" << true;
    }

    void dualDialoguePagination()
    {
        QFETCH(QString, column);
        QFETCH(bool, atBreak);
        // Nine lines before the table. On a short page the longer column must
        // move to the next page, while the other one fits on the first page.
        QByteArray xml = R"(<document mime-type="application/x-starc/document/screenplay/text" version="1.0">
<scene uuid="{baddd0f9-15df-41ec-a3e0-ebc0ca742e24}" plots=""><content>
<scene_heading><v>INT. ROOM</v></scene_heading>)";
        xml += QByteArray("<action><v>A pause.</v></action>").repeated(4);
        xml += R"(<splitter type="start"/>)";
        for (const auto& name : { QString("Left"), QString("Right") }) {
            const QByteArray params = name == "Left" ? "<params ifc=\"true\"/>"
                                                     : "<params ifc=\"false\"/>";
            xml += "<character>" + params + "<v>VOICE</v></character>";
            if (name == column) {
                xml += "<parenthetical>" + params + "<v>quietly</v></parenthetical>";
            }
            xml += "<dialogue>" + params + "<v>" + name.toUtf8();
            if (name == column) {
                xml += "\nSecond line\nThird line";
            }
            xml += "</v></dialogue>";
        }
        xml += R"(<splitter type="end"/>)";
        xml += QByteArray("<character><v>ALEX</v></character><dialogue><v>Hello!</v></dialogue>")
                   .repeated(30);
        xml += "</content></scene></document>";

        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::ScreenplayText, xml, {}));
        ScreenplayInformationModel information;
        ScreenplayDictionariesModel dictionaries;
        TestModel model;
        model.setInformationModel(&information);
        model.setDictionariesModel(&dictionaries);
        model.setDocument(data.get());

        const auto lineHeight = TemplatesFacade::screenplayTemplate()
                                    .paragraphStyle(TextParagraphType::Dialogue)
                                    .blockFormat()
                                    .lineHeight();
        ScreenplayTextDocument document;
        document.setDocumentMargin(0);
        document.setPageSize({ 800, lineHeight * (atBreak ? 14.5 : 32.5) });
        document.documentLayout();
        document.setCorrectionOptions(false, false, true);
        document.setModel(&model);

        auto first = document.find("ALEX").block();
        QVERIFY(first.isValid());
        QVERIFY(TextBlockStyle::forBlock(first.previous()) == TextParagraphType::PageSplitter);
        auto cursor = document.find(column);
        QVERIFY(cursor.currentTable());
        QCOMPARE(cursor.block().layout()->lineCount(), 3);
        const auto original = document.toPlainText();
        const auto originalXml = model.toXml();
        const auto extra = QString(" more").repeated(32);
        cursor.clearSelection();
        cursor.insertText(extra);
        document.finishDelayedCorrections();

        // The incremental pass must match a fresh layout of the same model.
        const auto edited = document.toPlainText();
        document.setModel(&model);
        QCOMPARE(edited, document.toPlainText());

        auto inserted = document.find(extra);
        QVERIFY(!inserted.isNull());
        inserted.removeSelectedText();
        document.finishDelayedCorrections();
        QCOMPARE(model.toXml(), originalXml);
        QCOMPARE(document.toPlainText(), original);

        // Delete a speaker and their line. A page spacer can now occupy the
        // cached position of a real character cue with identical dimensions.
        auto remove = document.find("ALEX");
        remove.setPosition(remove.selectionStart());
        const auto nextCue = document.find("ALEX", remove.block().next().position());
        QVERIFY(!nextCue.isNull());
        remove.setPosition(nextCue.selectionStart(), QTextCursor::KeepAnchor);
        remove.removeSelectedText();
        document.finishDelayedCorrections();
        const auto shortened = document.toPlainText();
        document.setModel(&model);
        QCOMPARE(shortened, document.toPlainText());
    }

    void queuedResetDoesNotOverridePosition_data()
    {
        QTest::addColumn<qreal>("zoom");
        QTest::addColumn<bool>("correctBreaks");
        for (bool correctBreaks : { false, true }) {
            for (qreal zoom : { 0.75, 1.0, 1.5 }) {
                const auto name = QString("zoom-%1-correct-breaks-%2").arg(zoom).arg(correctBreaks);
                QTest::newRow(qPrintable(name)) << zoom << correctBreaks;
            }
        }
    }

    void queuedResetDoesNotOverridePosition()
    {
        QFETCH(qreal, zoom);
        QFETCH(bool, correctBreaks);
        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::ScreenplayText, {}, {}));
        ScreenplayInformationModel information;
        ScreenplayDictionariesModel dictionaries;
        TestModel model;
        model.setInformationModel(&information);
        model.setDictionariesModel(&dictionaries);
        model.setDocument(data.get());
        auto scene = model.itemForIndex(model.index(0, 0));
        for (int i = 0; i < 70; ++i) {
            auto item = model.createTextItem();
            item->setParagraphType(TextParagraphType::Action);
            const auto action = QString("Some screenplay action for the regression test. ")
                                    .repeated(4)
                                    .trimmed();
            item->setText(QString("Paragraph %1: ").arg(i) + action
                          + (i == 40 ? QString(" TARGET-END") : QString()));
            model.appendItem(item, scene);
        }

        Ui::ScreenplayTextView view;
        view.resize(1000, 800);
        view.setModel(&model);
        auto wrapper = view.findChild<ScalableWrapper*>();
        QVERIFY(wrapper != nullptr);
        Ui::ScreenplayTextEdit* editor = nullptr;
        for (auto item : wrapper->scene()->items()) {
            if (auto proxy = qgraphicsitem_cast<QGraphicsProxyWidget*>(item)) {
                editor = qobject_cast<Ui::ScreenplayTextEdit*>(proxy->widget());
                if (editor != nullptr) {
                    break;
                }
            }
        }
        QVERIFY(editor != nullptr);
        editor->setUsePageMode(true);
        editor->setCorrectionOptions(false, false, correctBreaks);
        wrapper->setZoomRange(zoom);
        view.show();
        QTest::qWait(50);
        auto cursor = editor->document()->find("TARGET-END");
        QVERIFY(!cursor.isNull());
        cursor.setPosition(cursor.selectionEnd());
        editor->setTextCursor(cursor);
        const int lowerViewportPosition = editor->viewport()->height() - 100;
        editor->setVerticalScroll(editor->verticalScroll() + editor->cursorRect().top()
                                  - lowerViewportPosition);
        QTest::qWait(50);
        const auto oldTop = editor->cursorRect().top();
        QVERIFY(oldTop > editor->viewport()->height() / 2);

        // An empty paragraph is the only text change. Distant formatting changes make
        // TextModel rebuild the document, as in a large incoming collaboration patch.
        const auto before = model.toXml();
        std::unique_ptr<Domain::DocumentObject> remoteData(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::ScreenplayText, before, {}));
        TestModel remote;
        remote.setInformationModel(&information);
        remote.setDocument(remoteData.get());
        auto remoteScene = remote.itemForIndex(remote.index(0, 0));
        auto empty = remote.createTextItem();
        empty->setParagraphType(TextParagraphType::Action);
        remote.insertItem(empty, remoteScene->childAt(2));
        auto last = static_cast<TextModelTextItem*>(
            remoteScene->childAt(remoteScene->childCount() - 1));
        QTextLayout::FormatRange format;
        format.start = 0;
        format.length = 10;
        format.format.setFontWeight(QFont::Bold);
        last->setFormats({ format });
        remote.updateItem(last);
        const auto after = remote.toXml();
        QSignalSpy resets(&model, &ScreenplayTextModel::modelReset);
        const auto revisionBeforePatch = model.contentRevision();
        model.applyDocumentChanges({ model.makePatch(before, after) });
        QCOMPARE(resets.count(), 1);
        QCOMPARE(model.toXml(), after);
        QVERIFY(model.contentRevision() != revisionBeforePatch);
        QCOMPARE(editor->textCursor().position(),
                 editor->document()->find("TARGET-END").selectionEnd());
        QCOMPARE(editor->cursorRect().top(), oldTop);

        // ScreenplayTextView has a queued modelReset handler in addition to the editor.
        // It must not overwrite the position restored at the end of the cloud batch.
        QTest::qWait(100);
        QCOMPARE(editor->textCursor().position(),
                 editor->document()->find("TARGET-END").selectionEnd());
        QCOMPARE(editor->cursorRect().top(), oldTop);
    }

    void remoteSceneCharactersSurviveAutofill()
    {
        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::ScreenplayText, {}, {}));
        ScreenplayInformationModel information;
        ScreenplayDictionariesModel dictionaries;
        TestModel model;
        model.setInformationModel(&information);
        model.setDictionariesModel(&dictionaries);
        model.setDocument(data.get());
        auto scene = model.itemForIndex(model.index(0, 0));
        auto participants = model.createTextItem();
        participants->setParagraphType(TextParagraphType::SceneCharacters);
        participants->setText("ALICE");
        model.appendItem(participants, scene);
        auto speaker = model.createTextItem();
        speaker->setParagraphType(TextParagraphType::Character);
        speaker->setText("ALICE");
        model.appendItem(speaker, scene);

        Ui::ScreenplayTextEdit editor;
        editor.setCorrectionOptions(true, false, false);
        editor.initWithModel(&model);

        const auto before = model.toXml();
        auto after = before;
        after.replace("<scene_characters><v><![CDATA[ALICE]]>",
                      "<scene_characters><v><![CDATA[ALICE, BOB]]>");
        QVERIFY(after != before);
        model.applyDocumentChanges({ model.makePatch(before, after) });

        QCOMPARE(model.toXml(), after);
        QCOMPARE(data->content(), after);
        QVERIFY(editor.toPlainText().contains("ALICE, BOB"));

        // A subsequent local edit should still update the list of participants.
        auto cursor = editor.document()->find("ALICE", editor.document()->characterCount() - 1,
                                              QTextDocument::FindBackward);
        QVERIFY(!cursor.isNull());
        cursor.insertText("CAROL");
        QTRY_VERIFY(model.toXml().contains("<scene_characters><v><![CDATA[CAROL]]>"));
    }

    void preservePosition_data()
    {
        QTest::addColumn<bool>("pageMode");
        QTest::addColumn<QString>("change");
        const QStringList changes = {
            "grow-above", "shrink-above", "same-paragraph-before", "same-paragraph-after",
            "disjoint-edits", "batch", "forward-selection", "backward-selection",
            "offscreen-cursor", "insert-paragraph", "delete-paragraph", "delete-current",
            "empty-batch", "unicode", "wide-patch", "wide-batch", "wide-selection"
        };
        for (bool pageMode : { false, true }) {
            for (const auto& change : changes) {
                QTest::newRow(qPrintable((pageMode ? "paged-" : "continuous-") + change))
                    << pageMode << change;
            }
        }
    }

    void preservePosition()
    {
        QFETCH(bool, pageMode);
        QFETCH(QString, change);

        std::unique_ptr<Domain::DocumentObject> data(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::ScreenplayText, {}, {}));
        ScreenplayInformationModel information;
        ScreenplayDictionariesModel dictionaries;
        TestModel model;
        model.setInformationModel(&information);
        model.setDictionariesModel(&dictionaries);
        model.setDocument(data.get());
        auto scene = model.itemForIndex(model.index(0, 0));
        const QString above = "ABOVE " + QString("old words ").repeated(60) + " end above";
        const QString target = "Beginning of paragraph. TARGET anchor tail of paragraph.";
        for (int i = 0; i < 100; ++i) {
            auto item = model.createTextItem();
            item->setParagraphType(TextParagraphType::Action);
            item->setText(i == 10 ? above : i == 60 ? target
                : QString("Paragraph %1: a line of screenplay action for layout testing.").arg(i));
            model.appendItem(item, scene);
        }

        Ui::ScreenplayTextEdit editor;
        editor.resize(900, 600);
        editor.setUsePageMode(pageMode);
        editor.setCorrectionOptions(false, false, pageMode);
        editor.initWithModel(&model);
        editor.show();
        QTest::qWait(20);
        auto find = [&](const QString& text) {
            auto result = editor.document()->find(text);
            result.setPosition(result.selectionStart());
            return result;
        };
        auto cursor = find("TARGET");
        QVERIFY(!cursor.isNull());
        if (change == "forward-selection" || change == "wide-selection") {
            cursor.setPosition(cursor.position() + 13, QTextCursor::KeepAnchor);
        } else if (change == "backward-selection") {
            cursor.setPosition(cursor.position() + 13);
            cursor.setPosition(cursor.position() - 13, QTextCursor::KeepAnchor);
        }
        editor.setTextCursor(cursor);
        const auto selected = cursor.selectedText();
        const auto backward = cursor.position() < cursor.anchor();
        auto viewAnchor = change == "offscreen-cursor" ? find("Paragraph 35:") : cursor;
        viewAnchor.clearSelection();
        editor.setVerticalScroll(editor.verticalScroll() + editor.cursorRect(viewAnchor).top() - 180);
        QTest::qWait(20);
        if (change == "offscreen-cursor") {
            QVERIFY(!editor.viewport()->rect().intersects(editor.cursorRect()));
            // Repagination can insert a page gap between visible paragraphs.
            // The editor preserves the top visible text, not an arbitrary later paragraph.
            viewAnchor = editor.cursorForPosition(QPoint(0, 0));
        }
        const auto viewAnchorText = viewAnchor.block().text();
        const auto viewAnchorOffset = viewAnchor.positionInBlock();
        const auto oldTop = editor.cursorRect(viewAnchor).top();
        const auto oldHorizontal = editor.horizontalScroll();

        auto xml = model.toXml();
        QVector<QByteArray> patches;
        auto patch = [&](const QByteArray& next) {
            patches.append(model.makePatch(xml, next));
            xml = next;
        };
        auto next = xml;
        const auto larger = QString("new remote words ").repeated(100).toUtf8();
        if (change == "grow-above" || change.endsWith("selection")
            || change == "offscreen-cursor" || change == "batch") {
            next.replace(above.toUtf8(), above.toUtf8() + larger);
        } else if (change == "shrink-above") {
            next.replace(above.toUtf8(), "ABOVE end above");
        } else if (change == "same-paragraph-before") {
            next.replace("TARGET", "remote insertion TARGET");
        } else if (change == "same-paragraph-after") {
            next.replace("tail of paragraph", "remotely edited tail of paragraph");
        } else if (change == "disjoint-edits") {
            next.replace("Beginning of paragraph.", "New beginning.");
            next.replace("tail of paragraph.", "a different ending.");
        } else if (change == "unicode") {
            next.replace("TARGET", QString::fromUtf8("😀 е́ TARGET").toUtf8());
        } else if (change == "insert-paragraph" || change == "delete-paragraph") {
            const auto start = next.lastIndexOf("<action", next.indexOf("Paragraph 20:"));
            const auto end = next.indexOf("</action>", start) + QByteArray("</action>\n").size();
            QVERIFY(start >= 0 && end > start);
            if (change == "insert-paragraph") {
                next.insert(start, next.mid(start, end - start));
            } else {
                next.remove(start, end - start);
            }
        } else if (change == "delete-current") {
            next.replace(target.toUtf8(), "Replacement paragraph.");
        }
        if (change == "forward-selection" || change == "backward-selection") {
            patch(next);
            next = xml;
            next.replace("Beginning of paragraph.", "Remote prefix. Beginning of paragraph.");
            next.replace("tail of paragraph.", "tail of remote ending.");
        }
        if (change.startsWith("wide-")) {
            next.replace("Paragraph 15:", "Inserted words in Paragraph 15:");
            next.replace("Paragraph 50:", "Inserted words in Paragraph 50:");
        }
        if (change != "empty-batch") {
            patch(next);
        }
        if (change == "batch" || change == "wide-batch") {
            next = xml;
            next.replace("Beginning of paragraph.", "Remote prefix. Beginning of paragraph.");
            patch(next);
            next = xml;
            next.replace("Paragraph 80:", "A later change in Paragraph 80:");
            patch(next);
        }

        model.applyDocumentChanges(patches);
        QCOMPARE(model.toXml(), xml);
        // Check immediately and again after deferred layout/correction work.
        for (int pass = 0; pass < 2; ++pass) {
            if (pass != 0) {
                QTest::qWait(30);
            }
            if (change == "delete-current") {
                QVERIFY(editor.textCursor().position() >= 0);
                QVERIFY(editor.textCursor().position() < editor.document()->characterCount());
                QVERIFY(editor.toPlainText().contains("Replacement paragraph."));
                continue;
            }
            const auto expectedStart = find("TARGET").position();
            const auto expectedPosition = expectedStart + ((change == "forward-selection" || change == "wide-selection") ? 13 : 0);
            QCOMPARE(editor.textCursor().position(), expectedPosition);
            QCOMPARE(editor.textCursor().selectedText(), selected);
            QCOMPARE(editor.textCursor().position() < editor.textCursor().anchor(), backward);
            auto expectedAnchor = editor.textCursor();
            if (change == "offscreen-cursor") {
                expectedAnchor = find(viewAnchorText);
                QVERIFY(!expectedAnchor.isNull());
                expectedAnchor.setPosition(expectedAnchor.position() + viewAnchorOffset);
            }
            QCOMPARE(editor.cursorRect(expectedAnchor).top(), oldTop);
            QCOMPARE(editor.horizontalScroll(), oldHorizontal);
        }
    }
};

int main(int argc, char** argv)
{
    QCoreApplication::setAttribute(Qt::AA_Use96Dpi);
    QApplication app(argc, argv);
    RemoteTextChangesTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_remote_text_changes.moc"
