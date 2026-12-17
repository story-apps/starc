#include <ui/widgets/text_edit/spell_check/spell_checker.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTest>
#include <QUuid>


class SpellCheckerTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setApplicationName("starc-spelling-" + QUuid::createUuid().toString());
        const auto dataPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QVERIFY(!dataPath.isEmpty());
        QVERIFY(!QDir(dataPath).exists());
        QVERIFY(QDir().mkpath(dataPath + "/hunspell"));
        m_dataPath = dataPath;

        writeFile("en.aff", "SET UTF-8\nSFX S Y 1\nSFX S 0 s .\n");
        writeFile("en.dic", "1\ncat/S\n");
        writeFile("ru-тест.aff", "SET UTF-8\n");
        writeFile("ru-тест.dic", "1\nпривет\n");
        writeFile("fr.aff", "SET ISO8859-1\n");
        writeFile("fr.dic", "1\ncaf\xe9\n");
    }

    void cleanupTestCase()
    {
        if (!m_dataPath.isEmpty()) {
            QVERIFY(QDir(m_dataPath).removeRecursively());
        }
    }

    void affixesAndPunctuation()
    {
        auto& checker = SpellChecker::instance();
        QVERIFY(checker.setSpellingLanguage("en"));
        QVERIFY(checker.spellCheckWord("cats"));
        QVERIFY(checker.spellCheckWord("cats’"));
        QVERIFY(checker.spellCheckWord("--"));
        QVERIFY(checker.suggestionsForWord("cat").isEmpty());
    }

    void encodingsAndSuggestions()
    {
        auto& checker = SpellChecker::instance();
        QVERIFY(checker.setSpellingLanguage("ru-тест"));
        QVERIFY(checker.spellCheckWord("привет"));
        QVERIFY(!checker.spellCheckWord("првиет"));
        QVERIFY(checker.suggestionsForWord("првиет").contains("привет"));

        QVERIFY(checker.setSpellingLanguage("fr"));
        QVERIFY(checker.spellCheckWord("café"));
        QVERIFY(checker.suggestionsForWord("caéf").contains("café"));
        checker.ignoreWord("scénario");
        QVERIFY(checker.spellCheckWord("scénario"));
    }

    void personalDictionary()
    {
        auto& checker = SpellChecker::instance();
        QVERIFY(checker.setSpellingLanguage("ru-тест"));
        checker.ignoreWord("временное");
        checker.addWordToDictionary("постоянное");
        QVERIFY(checker.spellCheckWord("временное"));
        QVERIFY(checker.spellCheckWord("постоянное"));

        QVERIFY(!checker.setSpellingLanguage("missing"));
        QVERIFY(!checker.isAvailable());
        QVERIFY(checker.setSpellingLanguage("ru-тест"));
        QVERIFY(!checker.spellCheckWord("временное"));
        QVERIFY(checker.spellCheckWord("постоянное"));
    }

private:
    void writeFile(const QString& _name, const QByteArray& _contents)
    {
        QFile file(m_dataPath + "/hunspell/" + _name);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(_contents), qint64(_contents.size()));
    }

    QString m_dataPath;
};

QTEST_GUILESS_MAIN(SpellCheckerTest)
#include "tst_spell_checker.moc"
