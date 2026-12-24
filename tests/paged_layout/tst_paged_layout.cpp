#include "paged_text_layout.h"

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

void populate(QTextDocument& document, bool tables)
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
    void unchangedTablesKeepTheirLayout()
    {
        QTextDocument document;
        // The editor replaces an existing native layout on an empty document.
        document.documentLayout()->documentSize();
        auto* layout = new CountingLayout(&document);
        document.setDocumentLayout(layout);
        populate(document, true);
        QTextImageFormat image;
        image.setWidth(8);
        image.setHeight(8);
        image.setName(QStringLiteral("marker"));
        document.addResource(QTextDocument::ImageResource, QUrl(image.name()),
                             QImage(8, 8, QImage::Format_RGB32));
        // One table before the next checkpoint, another far beyond it.
        atLine(document, true, 1).insertImage(image);
        atLine(document, true, 201).insertImage(image);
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
