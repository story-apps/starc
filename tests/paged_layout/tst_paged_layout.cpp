#include "paged_text_layout.h"
#include <business_layer/document/text/page_break_cache.h>
#include <business_layer/document/text/page_count_observer.h>

#include <QPainter>
#include <QTextDocument>
#include <QTextTable>
#include <QtTest>

namespace {
class CountingLayout : public Starc::PagedTextLayout
{
public:
    using PagedTextLayout::PagedTextLayout;
    int measurements = 0;

protected:
    void resizeInlineObject(QTextInlineObject item, int position,
                            const QTextFormat& format) override
    {
        ++measurements;
        PagedTextLayout::resizeInlineObject(item, position, format);
    }
};

void populate(QTextDocument& document, bool tables, bool fixedColumns = false)
{
    document.setPageSize(QSizeF(480, 560));
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    QTextTableFormat format;
    format.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    format.setColumnWidthConstraints({ QTextLength(QTextLength::PercentageLength, 25),
                                       QTextLength(QTextLength::PercentageLength, 75) });
    format.setCellPadding(3);
    format.setBorder(0);
    if (fixedColumns) {
        // The script editors compensate for the default Qt cell spacing.
        format.setTopMargin(-4);
        format.setWidth(QTextLength(QTextLength::FixedLength, 460));
        format.setColumnWidthConstraints({ QTextLength(QTextLength::FixedLength, 110),
                                           QTextLength(QTextLength::FixedLength, 340) });
    }
    for (int i = 0; i < 240; ++i) {
        const auto text
            = QStringLiteral("Line %1. A dialogue with several words. ").arg(i).repeated(1 + i % 4);
        if (tables) {
            auto* table = cursor.insertTable(1, 2, format);
            table->cellAt(0, 0).firstCursorPosition().insertText(QString::number(i));
            table->cellAt(0, 1).firstCursorPosition().insertText(text);
            cursor.movePosition(QTextCursor::End);
        } else {
            cursor.insertText(text);
            cursor.insertBlock();
        }
    }
    cursor.endEditBlock();
}

QTextCursor atLine(QTextDocument& document, bool tables, int line)
{
    if (tables) {
        auto* table = qobject_cast<QTextTable*>(document.rootFrame()->childFrames().at(line));
        return table->cellAt(0, 1).firstCursorPosition();
    }
    return QTextCursor(document.findBlockByNumber(line));
}

void insertMarker(QTextDocument& document, int line)
{
    QTextImageFormat image;
    image.setWidth(8);
    image.setHeight(8);
    image.setName(QStringLiteral("marker"));
    document.addResource(QTextDocument::ImageResource, QUrl(image.name()),
                         QImage(8, 8, QImage::Format_RGB32));
    atLine(document, true, line).insertImage(image);
}

void insertDialogue(QTextDocument& document, int line)
{
    auto cursor = atLine(document, true, line);
    const auto format = cursor.currentTable()->format();
    cursor.movePosition(QTextCursor::EndOfBlock);
    cursor.movePosition(QTextCursor::NextBlock);
    cursor.beginEditBlock();
    cursor.insertBlock();
    cursor.insertTable(1, 2, format);
    cursor.setBlockFormat(QTextBlockFormat());
    cursor.setBlockCharFormat(QTextCharFormat());
    cursor.endEditBlock();
}

QImage render(QAbstractTextDocumentLayout* layout, const QRectF& rect, int cursor)
{
    QImage result(rect.size().toSize(), QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::white);
    QPainter painter(&result);
    painter.translate(-rect.topLeft());
    QAbstractTextDocumentLayout::PaintContext context;
    context.clip = rect;
    context.cursorPosition = cursor;
    layout->draw(&painter, context);
    return result;
}

void compareDocuments(QTextDocument& actual, QTextDocument& reference)
{
    auto* layout = actual.documentLayout();
    auto* native = reference.documentLayout();
    QCOMPARE(layout->documentSize(), native->documentSize());
    QCOMPARE(layout->pageCount(), native->pageCount());
    QCOMPARE(qobject_cast<Starc::PagedTextLayout*>(layout)->idealWidth(), reference.idealWidth());
    QCOMPARE(actual.blockCount(), reference.blockCount());
    auto expected = reference.begin();
    for (auto block = actual.begin(); block.isValid(); block = block.next()) {
        QCOMPARE(block.position(), expected.position());
        const auto bounds = layout->blockBoundingRect(block);
        QCOMPARE(bounds, native->blockBoundingRect(expected));
        QCOMPARE(block.layout()->lineCount(), expected.layout()->lineCount());
        for (int i = 0; i < block.layout()->lineCount(); ++i) {
            const auto line = block.layout()->lineAt(i);
            const auto other = expected.layout()->lineAt(i);
            QCOMPARE(line.textStart(), other.textStart());
            QCOMPARE(line.textLength(), other.textLength());
            QCOMPARE(line.rect(), other.rect());
            QCOMPARE(line.naturalTextWidth(), other.naturalTextWidth());
        }
        if (block.blockNumber() % 37 == 0) {
            QCOMPARE(layout->hitTest(bounds.center(), Qt::FuzzyHit),
                     native->hitTest(bounds.center(), Qt::FuzzyHit));
        }
        expected = expected.next();
    }
    const auto frames = actual.rootFrame()->childFrames();
    const auto others = reference.rootFrame()->childFrames();
    QCOMPARE(frames.size(), others.size());
    for (int i = 0; i < frames.size(); ++i)
        QCOMPARE(layout->frameBoundingRect(frames.at(i)), native->frameBoundingRect(others.at(i)));
}
} // namespace

class PagedLayoutTest : public QObject
{
    Q_OBJECT

private slots:
    void dialogueLoad()
    {
        QTextDocument actual, reference;
        auto* layout = new CountingLayout(&actual, true);
        actual.setDocumentLayout(layout);
        actual.setPageSize(QSizeF(480, 560));
        layout->documentSize();
        QSignalSpy updates(layout, &QAbstractTextDocumentLayout::update);
        {
            Starc::PagedTextLayout::DialogueLoad outer(&actual);
            populate(actual, true, true);
            {
                Starc::PagedTextLayout::DialogueLoad inner(&actual);
                insertMarker(actual, 12);
                insertDialogue(actual, 50);
            }
            QCOMPARE(actual.rootFrame()->childFrames().size(), 241);
            QCOMPARE(layout->measurements, 0);
            QVERIFY(updates.isEmpty());
        }
        QVERIFY(!updates.isEmpty());
        populate(reference, true, true);
        insertMarker(reference, 12);
        insertDialogue(reference, 50);
        compareDocuments(actual, reference);
        QVERIFY(layout->measurements > 0);
        updates.clear();
        {
            Starc::PagedTextLayout::DialogueLoad empty(&actual);
        }
        QVERIFY(updates.isEmpty());
        for (auto* doc : { &actual, &reference })
            atLine(*doc, true, 100).insertText("edit after load");
        compareDocuments(actual, reference);
    }

    void sparsePageBreakCorrection()
    {
        QTextDocument actual, reference;
        auto* layout = new CountingLayout(&actual);
        actual.setDocumentLayout(layout);
        for (auto* doc : { &actual, &reference }) {
            populate(*doc, false);
            doc->documentLayout()->documentSize();
            atLine(*doc, false, 3).insertBlock();
        }
        QVERIFY(layout->hasDeferredLayout());

        auto edit = [](QTextDocument& doc) {
            auto cursor = atLine(doc, false, 6);
            cursor.insertBlock();
            auto distant = atLine(doc, false, 197);
            distant.insertText(QStringLiteral("changed words ").repeated(19));
            auto format = distant.blockFormat();
            format.setLeftMargin(83);
            distant.setBlockFormat(format);
        };
        auto anchor = atLine(actual, false, 6);
        anchor.beginEditBlock();
        Starc::PageBreakCorrection correction(&actual);
        QCOMPARE(Starc::PageBreakCorrection::current(&actual), &correction);
        QVERIFY(!Starc::PageBreakCorrection::current(&reference));
        const auto untouched = actual.findBlockByNumber(93);
        const auto measured = actual.findBlockByNumber(103);
        correction.remember(untouched);
        correction.remember(measured);
        correction.invalidate(measured);
        correction.remember(measured);
        QVERIFY(!correction.canReuse(measured));

        bool notified = false;
        connect(&actual, &QTextDocument::contentsChange, this, [&] {
            auto* active = Starc::PageBreakCorrection::current(&actual);
            notified = active && active->canReuse(untouched);
        });
        edit(actual);
        anchor.endEditBlock();
        QVERIFY(notified);
        QVERIFY(!Starc::PageBreakCorrection::current(&actual));

        edit(reference);
        reference.documentLayout()->documentSize();
        // Lines must be available to the next correction even before
        // pagination reaches the second change.
        QVERIFY(layout->hasDeferredLayout());
        QVERIFY(layout->layoutStatus() < 50);
        auto* lines = actual.findBlockByNumber(197).layout();
        auto* other = reference.findBlockByNumber(197).layout();
        QCOMPARE(lines->lineCount(), other->lineCount());
        QVERIFY(lines->lineCount() > 2);
        for (int i = 0; i < lines->lineCount(); ++i) {
            QCOMPARE(lines->lineAt(i).textLength(), other->lineAt(i).textLength());
            QCOMPARE(lines->lineAt(i).width(), other->lineAt(i).width());
        }
        for (auto* doc : { &actual, &reference })
            atLine(*doc, false, 4).insertText(QStringLiteral("next keystroke"));
        compareDocuments(actual, reference);
    }

    void correctionInvalidation()
    {
        QTextDocument doc;
        auto* layout = new CountingLayout(&doc);
        doc.setDocumentLayout(layout);
        populate(doc, false);
        layout->documentSize();
        atLine(doc, false, 5).insertBlock();
        QVERIFY(layout->hasDeferredLayout());
        {
            Starc::PageBreakCorrection empty(&doc);
            QCOMPARE(Starc::PageBreakCorrection::current(&doc), &empty);
        }
        QVERIFY(!Starc::PageBreakCorrection::current(&doc));
        auto cursor = atLine(doc, false, 16);
        cursor.beginEditBlock();
        Starc::PageBreakCorrection correction(&doc);
        auto text = cursor.block();
        const auto rich = doc.findBlockByNumber(18);
        const auto styled = doc.findBlockByNumber(20);
        for (const auto& block : { text, rich, styled }) {
            correction.remember(block);
            QVERIFY(correction.canReuse(block));
        }
        cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        cursor.insertText(QStringLiteral("x"));
        QVERIFY(!correction.canReuse(text));
        auto partial = QTextCursor(rich);
        partial.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, 2);
        QTextCharFormat bold;
        bold.setFontWeight(QFont::Bold);
        partial.mergeCharFormat(bold);
        QVERIFY(!correction.canReuse(rich));
        auto format = styled.blockFormat();
        format.setRightMargin(105);
        QTextCursor(styled).setBlockFormat(format);
        QVERIFY(!correction.canReuse(styled));
        cursor.endEditBlock();
        QVERIFY(!Starc::PageBreakCorrection::current(&doc));
    }

    void pageBreakCheckpoints()
    {
        using namespace BusinessLayer;
        QTextDocument doc;
        populate(doc, false);
        int completed = doc.blockCount();
        QVector<PageBreakBlock> items(completed + 10);
        constexpr auto type = TextParagraphType::Action;
        for (int i = 0; i < completed; ++i)
            items[i] = { 10., qreal(i % 20) * 10, type };
        auto edit = atLine(doc, false, 31);
        const int from = edit.position();
        edit.insertBlock();
        PageBreakPass insertion(&doc, items, completed, from, 1);
        QCOMPARE(insertion.start(from).blockNumber(), 20);
        QVERIFY(!insertion.reusePage(doc.findBlockByNumber(20), 20, 10, 0, type));
        QVERIFY(!insertion.reusePage(doc.findBlockByNumber(40), 40, 10, 0, type));
        const auto nextPage = doc.findBlockByNumber(41);
        QVERIFY(!insertion.reusePage(nextPage, 41, 15, 0, type));
        QVERIFY(!insertion.reusePage(nextPage, 41, 10, 10, type));
        QVERIFY(!insertion.reusePage(nextPage, 41, 10, 0, TextParagraphType::Character));
        items[40] = {};
        QVERIFY(insertion.reusePage(nextPage, 41, 10, 0, type));
        QCOMPARE(completed, doc.blockCount());
        QCOMPARE(items[61].top, 0.);
        edit.deletePreviousChar();
        PageBreakPass removal(&doc, items, completed, from, 1);
        QVERIFY(removal.reusePage(doc.findBlockByNumber(40), 40, 10, 0, type));
        QCOMPARE(items[60].top, 0.);
        QCOMPARE(completed, doc.blockCount());
        items[40].isCorrection = true;
        PageBreakPass incomplete(&doc, items, completed, from, 1);
        QVERIFY(!incomplete.reusePage(doc.findBlockByNumber(40), 40, 10, 0, type));
        QCOMPARE(completed, 0);
    }

    void deferredUndoAndFallback()
    {
        QTextDocument actual, reference;
        auto* layout = new CountingLayout(&actual);
        actual.setDocumentLayout(layout);
        for (auto* doc : { &actual, &reference }) {
            populate(*doc, false);
            doc->documentLayout()->documentSize();
            atLine(*doc, false, 4).insertBlock();
            doc->undo();
            doc->redo();
        }
        QCOMPARE(layout->documentSize(), reference.size());
        QVERIFY(!layout->hasDeferredLayout());
        compareDocuments(actual, reference);

        for (auto* doc : { &actual, &reference }) {
            atLine(*doc, false, 20).insertBlock();
            atLine(*doc, false, 30).insertTable(2, 2);
        }
        QVERIFY(!layout->hasDeferredLayout());
        compareDocuments(actual, reference);

        for (auto* doc : { &actual, &reference }) {
            doc->setPageSize(QSizeF(480, -1));
            doc->documentLayout()->documentSize();
            atLine(*doc, false, 12).insertBlock();
        }
        QVERIFY(!layout->hasDeferredLayout());
        compareDocuments(actual, reference);
    }

    void deferredReflow_data()
    {
        QTest::addColumn<int>("line");
        QTest::newRow("start") << 3;
        QTest::newRow("middle") << 115;
    }

    void deferredReflow()
    {
        QFETCH(int, line);
        QTextDocument actual, reference;
        int published = 0;
        BusinessLayer::observePageCount(&actual, [&] { published = actual.pageCount(); });
        auto* layout = new CountingLayout(&actual);
        actual.setDocumentLayout(layout);
        for (auto* doc : { &actual, &reference }) {
            populate(*doc, false);
            doc->documentLayout()->documentSize();
        }
        const auto size = layout->documentSize();
        const int pages = layout->pageCount();
        QSignalSpy changed(layout, &QAbstractTextDocumentLayout::pageCountChanged);
        for (auto* doc : { &actual, &reference }) {
            auto cursor = atLine(*doc, false, line);
            cursor.movePosition(QTextCursor::EndOfBlock);
            cursor.insertBlock();
            cursor.insertText(QStringLiteral("new paragraph"));
            cursor.insertBlock();
            cursor.deletePreviousChar();
        }
        QVERIFY(layout->hasDeferredLayout());
        QCOMPARE(layout->dynamicDocumentSize(), size);
        QCOMPARE(layout->dynamicPageCount(), pages);
        const auto block = actual.findBlockByNumber(line);
        auto rect = layout->blockBoundingRect(block);
        rect.setHeight(680);
        QCOMPARE(render(layout, rect, -1), render(reference.documentLayout(), rect, -1));
        QVERIFY(layout->hasDeferredLayout());

        // Editing beyond the known prefix and then before it must preserve
        // both ranges. Force a count change and wait for idle publication.
        for (auto* doc : { &actual, &reference }) {
            atLine(*doc, false, 145).insertBlock();
            atLine(*doc, false, 2).insertText(QStringLiteral("more words ").repeated(500));
        }
        QVERIFY(layout->hasDeferredLayout());
        QTRY_VERIFY(!layout->hasDeferredLayout());
        QTRY_VERIFY(!changed.isEmpty());
        QCOMPARE(changed.last().at(0).toInt(), reference.pageCount());
        QCOMPARE(published, reference.pageCount());
        compareDocuments(actual, reference);

        for (auto* doc : { &actual, &reference })
            atLine(*doc, false, line).deletePreviousChar();
        QVERIFY(layout->hasDeferredLayout());
        QCOMPARE(layout->blockBoundingRect(actual.lastBlock()),
                 reference.documentLayout()->blockBoundingRect(reference.lastBlock()));
        QVERIFY(!layout->hasDeferredLayout());
        compareDocuments(actual, reference);

        for (auto* doc : { &actual, &reference })
            atLine(*doc, false, line).insertBlock();
        QVERIFY(layout->hasDeferredLayout());
        QCOMPARE(actual.pageCount(), reference.pageCount());
        QVERIFY(!layout->hasDeferredLayout());
        compareDocuments(actual, reference);

        for (auto* doc : { &actual, &reference }) {
            atLine(*doc, false, line).insertBlock();
            doc->setPageSize(QSizeF(410, 600));
        }
        compareDocuments(actual, reference);
    }

    void dialogueStopsAtStablePageBreak()
    {
        QTextDocument document;
        auto* layout = new CountingLayout(&document, true);
        document.setDocumentLayout(layout);
        populate(document, true);
        auto* anchor = atLine(document, true, 3).currentTable();
        auto format = anchor->format();
        format.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        anchor->setFormat(format);

        // A measured object beyond an explicit break makes redundant
        // reflow observable independently of the machine's speed.
        insertMarker(document, 201);
        const auto size = layout->documentSize();
        QVERIFY(layout->measurements > 0);
        layout->measurements = 0;
        insertDialogue(document, 0);
        QCOMPARE(layout->documentSize(), size);
        QCOMPARE(layout->measurements, 0);

        auto cursor = atLine(document, true, 1);
        cursor.insertText(QStringLiteral("A"));
        cursor.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor);
        QTextCharFormat character;
        character.setFontItalic(true);
        cursor.mergeCharFormat(character);
        QCOMPARE(layout->documentSize(), size);
        QCOMPARE(layout->measurements, 0);
    }

    void unchangedTablesKeepTheirLayout()
    {
        QTextDocument document;
        // The editor replaces an existing native layout on an empty document.
        document.documentLayout()->documentSize();
        auto* layout = new CountingLayout(&document);
        document.setDocumentLayout(layout);
        populate(document, true);
        // One table before the next checkpoint, another far beyond it.
        insertMarker(document, 1);
        insertMarker(document, 201);
        const auto size = layout->documentSize();
        QVERIFY(layout->measurements > 0);
        layout->measurements = 0;
        atLine(document, true, 0).insertText(QStringLiteral("i"));
        QCOMPARE(layout->documentSize(), size);
        QCOMPARE(layout->measurements, 0);

        document.setPageSize(QSizeF(360, 500));
        layout->documentSize();
        QVERIFY(layout->measurements > 0);
    }

    void alternatingEdits()
    {
        QTextDocument actual, reference;
        actual.setDocumentLayout(new Starc::PagedTextLayout(&actual));
        populate(actual, true);
        populate(reference, true);
        // Edit while lazy loading is still active, then alternate between
        // earlier and later checkpoints, including a wrap and its reversal.
        for (int line : { 2, 170, 4, 90, 235, 0 }) {
            auto cursor = atLine(actual, true, line);
            auto other = atLine(reference, true, line);
            const auto text = QStringLiteral("some more text for the next line ");
            for (const auto ch : text) {
                cursor.insertText(QString(ch));
                other.insertText(QString(ch));
            }
            compareDocuments(actual, reference);
            for (int i = 0; i < text.size(); ++i) {
                cursor.deletePreviousChar();
                other.deletePreviousChar();
            }
            compareDocuments(actual, reference);
        }
    }

    void dialogueInsertion_data()
    {
        QTest::addColumn<bool>("fixedColumns");
        QTest::newRow("percentage-columns") << false;
        QTest::newRow("fixed-columns-negative-margin") << true;
    }

    void dialogueInsertion()
    {
        QFETCH(bool, fixedColumns);
        QTextDocument actual, reference;
        actual.setDocumentLayout(new Starc::PagedTextLayout(&actual, true));
        for (auto* document : { &actual, &reference }) {
            populate(*document, true, fixedColumns);
            document->setPageSize(QSizeF(480, 390));
        }
        compareDocuments(actual, reference);

        for (int line : { 0, 120, 4, 178, 239 }) {
            insertDialogue(actual, line);
            insertDialogue(reference, line);
            compareDocuments(actual, reference);
            actual.undo();
            reference.undo();
            compareDocuments(actual, reference);
            actual.redo();
            reference.redo();
            compareDocuments(actual, reference);

            auto cursor = atLine(actual, true, line + 1);
            auto original = atLine(reference, true, line + 1);
            cursor.insertText(QStringLiteral("A"));
            original.insertText(QStringLiteral("A"));
            compareDocuments(actual, reference);
            QTextCharFormat larger;
            larger.setFontPointSize(32);
            for (auto* c : { &cursor, &original }) {
                c->movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor);
                c->mergeCharFormat(larger);
                c->clearSelection();
            }
            compareDocuments(actual, reference);
            // Change the height and then move the row through a page break.
            const auto text = QStringLiteral("A line of dialogue. ").repeated(16);
            cursor.insertText(text);
            original.insertText(text);
            compareDocuments(actual, reference);
            cursor.insertBlock();
            original.insertBlock();
            compareDocuments(actual, reference);
            cursor.deletePreviousChar();
            original.deletePreviousChar();
            compareDocuments(actual, reference);

            const auto bounds = actual.documentLayout()->blockBoundingRect(cursor.block());
            const QRectF clip(0, qMax(0., bounds.top() - 80), 480, 520);
            QCOMPARE(render(actual.documentLayout(), clip, cursor.position()),
                     render(reference.documentLayout(), clip, original.position()));
            if (QTest::currentTestFailed())
                return;
        }
    }

    void dialogueCacheInvalidation()
    {
        QTextDocument actual, reference;
        actual.setDocumentLayout(new Starc::PagedTextLayout(&actual, true));
        for (auto* document : { &actual, &reference }) {
            populate(*document, true);
            auto* table = atLine(*document, true, 12).currentTable();
            table->appendRows(2);
            table->mergeCells(1, 0, 1, 2);
            auto format = table->format();
            format.setHeaderRowCount(1);
            table->setFormat(format);
            table->cellAt(1, 0).firstCursorPosition().insertText(
                QStringLiteral("Long text ").repeated(250));
            auto cell = atLine(*document, true, 37);
            cell.insertTable(1, 2);
        }
        compareDocuments(actual, reference);
        for (const auto size :
             { QSizeF(480, 560), QSizeF(400, 310), QSizeF(480, -1), QSizeF(400, 500) }) {
            for (auto* document : { &actual, &reference }) {
                document->setPageSize(size);
                document->documentLayout()->documentSize();
                auto* table = atLine(*document, true, 8).currentTable();
                auto format = table->format();
                format.setCellPadding(9);
                table->setFormat(format);
                auto cursor = atLine(*document, true, 10);
                cursor.insertText(QString(160, QChar('X')));
            }
            compareDocuments(actual, reference);
            insertDialogue(actual, 2);
            insertDialogue(reference, 2);
            compareDocuments(actual, reference);
            if (QTest::currentTestFailed())
                return;
        }
    }

    void edits_data()
    {
        QTest::addColumn<bool>("tables");
        QTest::addColumn<int>("line");
        QTest::newRow("paragraphs-start") << false << 0;
        QTest::newRow("paragraphs-middle") << false << 120;
        QTest::newRow("tables-start") << true << 0;
        QTest::newRow("tables-middle") << true << 120;
        QTest::newRow("tables-end") << true << 239;
    }

    void edits()
    {
        QFETCH(bool, tables);
        QFETCH(int, line);
        QTextDocument actual, reference;
        actual.setDocumentLayout(new Starc::PagedTextLayout(&actual));
        populate(actual, tables);
        populate(reference, tables);
        compareDocuments(actual, reference);
        QVERIFY(actual.pageCount() > 5);

        auto cursor = atLine(actual, tables, line);
        auto other = atLine(reference, tables, line);
        for (const auto ch : QStringLiteral("Hello world! ")) {
            cursor.insertText(QString(ch));
            other.insertText(QString(ch));
            compareDocuments(actual, reference);
        }
        cursor.deletePreviousChar();
        other.deletePreviousChar();
        compareDocuments(actual, reference);

        const auto bounds = actual.documentLayout()->blockBoundingRect(cursor.block());
        const QRectF clip(0, qMax(0., bounds.top() - 60), 480, 400);
        QCOMPARE(render(actual.documentLayout(), clip, cursor.position()),
                 render(reference.documentLayout(), clip, other.position()));

        const auto extra = QStringLiteral("A very long line that needs wrapping. ").repeated(65);
        cursor.insertText(extra);
        other.insertText(extra);
        compareDocuments(actual, reference);
        cursor.insertBlock();
        other.insertBlock();
        compareDocuments(actual, reference);
        actual.undo();
        reference.undo();
        compareDocuments(actual, reference);
        actual.redo();
        reference.redo();
        compareDocuments(actual, reference);

        QTextBlockFormat format;
        format.setTopMargin(14);
        format.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        cursor.mergeBlockFormat(format);
        other.mergeBlockFormat(format);
        compareDocuments(actual, reference);
        for (const auto size : { QSizeF(390, 610), QSizeF(480, -1), QSizeF(480, 560) }) {
            actual.setPageSize(size);
            reference.setPageSize(size);
            compareDocuments(actual, reference);
            cursor.insertText(QStringLiteral("X"));
            other.insertText(QStringLiteral("X"));
            compareDocuments(actual, reference);
        }
    }
};

QTEST_MAIN(PagedLayoutTest)
#include "tst_paged_layout.moc"
