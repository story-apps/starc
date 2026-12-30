#include <table-composition/Lines.h>
#include <text-composition/TextComposer.h>

#include <QTextCursor>
#include <QTextDocument>
#include <QtTest>

namespace {
ParsedTextPlacement placement(const QString& text, double x, double y)
{
    const double matrix[] = { 1, 0, 0, 1, x, y };
    const double width = text.size() * 7;
    const double local[] = { 0, 0, width, 12 };
    const double global[] = { x, y, x + width, y + 12 };
    const double space[] = { 7, 0 };
    return { text.toStdString(), matrix, local, global, 7, space };
}
} // namespace

class PdfImportTest : public QObject
{
    Q_OBJECT

private slots:
    void firstLineAfterPageNumber_data()
    {
        QTest::addColumn<QString>("pageNumber");
        QTest::addColumn<QStringList>("fragments");
        QTest::addColumn<QString>("expected");

        QTest::newRow("single glyph") << "2." << QStringList{ "Р", "Е", "К", "А" } << "РЕКА";
        QTest::newRow("multiple glyphs") << "12." << QStringList{ "Па", "рк" } << "Парк";
        QTest::newRow("punctuation after initial") << "12" << QStringList{ "А", ".", "Б" } << "А.Б";
        QTest::newRow("dialogue number") << "12" << QStringList{ "3.", "Текст" } << "Текст";
    }

    void firstLineAfterPageNumber()
    {
        QFETCH(QString, pageNumber);
        QFETCH(QStringList, fragments);
        QFETCH(QString, expected);

        ParsedTextPlacementList items = { placement(pageNumber, 540, 744) };
        double x = 108;
        for (const auto& fragment : fragments) {
            items.push_back(placement(fragment, x, 708));
            x = items.back().globalBbox[2];
        }
        items.push_back(placement("Далее", 108, 684));

        QTextDocument document;
        QTextCursor cursor(&document);
        TextComposer composer(0, TextComposer::eSpacingHorizontal);
        composer.ComposeDocument(items, PDFRectangle(0, 0, 612, 792), Lines{}, cursor);

        QCOMPARE(document.toPlainText().simplified(), expected + " Далее");
    }
};

QTEST_GUILESS_MAIN(PdfImportTest)
#include "tst_pdf_import.moc"
