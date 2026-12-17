#include "spell_checker.h"

#include <hunspell/hunspell.hxx>
#include <utils/helpers/hunspell_helper.h>
#include <utils/logging.h>

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QStringList>
#include <QTextCodec>


namespace {
/**
 * @brief Тип словаря
 */
enum class SpellCheckerFileType { Affinity, Indexes, Dictionary };

/**
 * @brief Получить путь до файла со словарём, необходимый ханспелу
 */
QByteArray hunspellPath(const QFileInfo& _file)
{
#if defined(Q_OS_WIN) && defined(_MSC_VER)
    //
    // В сборке MSVC Hunspell открывает пути в UTF-8 через WinAPI только с префиксом \\?\
    //
    auto path = QDir::toNativeSeparators(_file.absoluteFilePath());
    if (!path.startsWith("\\\\?\\")) {
        if (path.startsWith("\\\\")) {
            path = "\\\\?\\UNC\\" + path.mid(2);
        } else {
            path.prepend("\\\\?\\");
        }
    }
    return path.toUtf8();
#else
    return QFile::encodeName(_file.absoluteFilePath());
#endif
}
} // namespace


class SpellChecker::Implementation
{
public:
    Implementation();

    /**
     * @brief Получить путь к файлу со словарём
     * @param Язык словаря
     * @param Тип словаря
     * @return Путь к файлу словаря
     */
    QString hunspellFilePath(const QString& _fileName, SpellCheckerFileType _fileType) const;

    /**
     * @brief Добавить слово в словарный запас проверяющего
     * @param Слово для добавления
     *
     * @note После добавления слово считается корректным до удаления объекта проверяющего.
     *		 Для того, чтобы слово всегда считалось корректным его нужно добавить в
     *		 пользовательский словарь.
     */
    void addWordToChecker(const QString& _word) const;


    /**
     * @brief Текущий язык проверки орфографии
     */
    QString languageCode;

    /**
     * @brief Объект проверяющий орфографию
     */
    QScopedPointer<Hunspell> checker;

    /**
     * @brief Кодировка, которую использует проверяющий
     */
    QTextCodec* checkerTextCodec = nullptr;

    /**
     * @brief Путь к файлу со словарём пользователя
     */
    QString userDictionaryPath;
};

SpellChecker::Implementation::Implementation()
{
    const QString appDataFolderPath
        = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString hunspellDictionariesFolderPath
        = appDataFolderPath + QDir::separator() + "hunspell";
    userDictionaryPath
        = hunspellDictionariesFolderPath + QDir::separator() + "user_dictionary.dict";
}

QString SpellChecker::Implementation::hunspellFilePath(const QString& _fileName,
                                                       SpellCheckerFileType _fileType) const
{
    //
    // Получим файл со словарём в зависимости от выбранного языка
    //
    QString fileName = _fileName;

    //
    // Определим расширение файла, в зависимости от словаря
    //
    fileName += _fileType == SpellCheckerFileType::Affinity ? ".aff" : ".dic";

    //
    // Сохраним словарь на диск во папку программы, если такового ещё нет
    //
    // ... определяемся с именем файла
    //
    const QString appDataFolderPath
        = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString hunspellDictionariesFolderPath
        = appDataFolderPath + QDir::separator() + "hunspell";
    const QString dictionaryFilePath
        = hunspellDictionariesFolderPath + QDir::separator() + fileName;
    return dictionaryFilePath;
}

void SpellChecker::Implementation::addWordToChecker(const QString& _word) const
{
    if (checker == nullptr || checkerTextCodec == nullptr) {
        return;
    }

    //
    // Преобразуем слово в кодировку словаря и добавляем его в словарный запас
    //
    const auto encodedWord = checkerTextCodec->fromUnicode(_word);
    checker->add(encodedWord.toStdString());
}


// ****


SpellChecker& SpellChecker::instance()
{
    static SpellChecker spellChecker;
    return spellChecker;
}

SpellChecker::~SpellChecker() = default;

bool SpellChecker::isAvailable() const
{
    return !d->checker.isNull();
}

QString SpellChecker::spellingLanguage() const
{
    return d->languageCode;
}

bool SpellChecker::setSpellingLanguage(const QString& _languageCode)
{
    if (d->languageCode == _languageCode && !d->checker.isNull()
        && d->checkerTextCodec != nullptr) {
        return false;
    }

    //
    // Удаляем предыдущего проверяющего
    //
    d->checker.reset();

    //
    // Получаем пути к файлам словарей
    //
    const QFileInfo affFileInfo(d->hunspellFilePath(_languageCode, SpellCheckerFileType::Affinity));
    const QFileInfo dicFileInfo(
        d->hunspellFilePath(_languageCode, SpellCheckerFileType::Dictionary));
    if (!affFileInfo.exists() || affFileInfo.size() == 0 || !dicFileInfo.exists()
        || dicFileInfo.size() == 0) {
        return false;
    }

    //
    // Валидируем файлы
    //
    if (const auto validationError = HunspellHelper::validateDictionaryFiles(
            affFileInfo.absoluteFilePath(), dicFileInfo.absoluteFilePath());
        !validationError.isEmpty()) {
        Log::warning("[SpellChecker] Spell checker dictionaries is not valid: %1", validationError);
        return false;
    }

    //
    // Создаём нового проверяющего
    //
    const auto affPath = hunspellPath(affFileInfo);
    const auto dicPath = hunspellPath(dicFileInfo);
    d->checker.reset(new Hunspell(affPath.constData(), dicPath.constData()));
    d->checkerTextCodec = QTextCodec::codecForName(d->checker->get_dict_encoding().c_str());
    if (d->checkerTextCodec == nullptr) {
        d->checker.reset();
        return false;
    }

    //
    // Сохраняем значение установленного языка, только если файлы со словарями существуют и прошли
    // все проверки
    //
    d->languageCode = _languageCode;

    //
    // Загружаем слова из пользовательского словаря
    //
    if (!d->userDictionaryPath.isEmpty()) {
        QFile userDictonaryFile(d->userDictionaryPath);
        if (userDictonaryFile.open(QIODevice::ReadOnly)) {
            while (!userDictonaryFile.atEnd()) {
                const QString word = QString::fromUtf8(userDictonaryFile.readLine());
                d->addWordToChecker(word.trimmed());
            }
            userDictonaryFile.close();
        }
    }

    return true;
}

bool SpellChecker::spellCheckWord(const QString& _word) const
{
    //
    // Если проверяющего орфографию не удалось настроить, то и проверять нет смысла
    //
    if (d->checker == nullptr || d->checkerTextCodec == nullptr) {
        return false;
    }

    //
    // Игнорируем двойной минус, т.к. это служебное обозначение в сценарной записи
    //
    if (_word == "--") {
        return true;
    }

    //
    // Собственно проверка
    //
    QString correctedWord = _word;
    //
    // Для слов заканчивающихся на s с апострофом убираем апостроф в конце, т.к. ханспел его не
    // умеет
    //
    if (d->languageCode.startsWith("en")
        && (correctedWord.endsWith("s'", Qt::CaseInsensitive)
            || correctedWord.endsWith("s’", Qt::CaseInsensitive))) {
        correctedWord.chop(1);
    }

    //
    // Преобразуем слово в кодировку словаря и осуществим проверку
    //
    const auto encodedWord = d->checkerTextCodec->fromUnicode(correctedWord).toStdString();
    return d->checker->spell(encodedWord);
}

QStringList SpellChecker::suggestionsForWord(const QString& _word) const
{
    if (d->checker == nullptr || d->checkerTextCodec == nullptr) {
        return {};
    }

    //
    // Проверяем необходимость получения списка вариантов
    //
    if (spellCheckWord(_word)) {
        return {};
    }

    //
    // Преобразуем варианты исправления из кодировки словаря
    //
    const auto encodedWord = d->checkerTextCodec->fromUnicode(_word).toStdString();
    QStringList suggestions;
    for (const auto& suggestion : d->checker->suggest(encodedWord)) {
        suggestions.append(d->checkerTextCodec->toUnicode(suggestion.c_str()));
    }
    return suggestions;
}

void SpellChecker::ignoreWord(const QString& _word) const
{
    //
    // Добавим слово в словарный запас проверяющего на текущую сессию
    //
    d->addWordToChecker(_word);
}

void SpellChecker::addWordToDictionary(const QString& _word) const
{
    //
    // Добавим слово в словарный запас проверяющего
    //
    d->addWordToChecker(_word);

    //
    // Запишем слово в пользовательский словарь
    //
    if (!d->userDictionaryPath.isEmpty()) {
        QFile userDictonaryFile(d->userDictionaryPath);
        if (userDictonaryFile.open(QIODevice::WriteOnly | QIODevice::Append)) {
            userDictonaryFile.write(_word.toUtf8());
            userDictonaryFile.write("\n");
            userDictonaryFile.close();
        }
    }
}

QString SpellChecker::userDictionaryPath() const
{
    return d->userDictionaryPath;
}

SpellChecker::SpellChecker()
    : d(new Implementation)
{
}
