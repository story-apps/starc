#pragma once

#include <QObject>
#include <QUuid>

#include <chrono>
#include <corelib_global.h>


namespace BusinessLayer {

/**
 * @brief Типы правил. Числовые значения сохраняются в документе проекта.
 */
enum class CORE_LIBRARY_EXPORT ComplianceRuleType {
    Undefined = 0,
    //
    // Правила ориентирующиеся на хронометраж
    //
    // RCode 2026-05-22
    //
    TotalDuration = 1, //!< Хронометраж серии
    ScenesCount = 2, //!< Количество сцен в серии
    SceneDuration = 3, //!< Хронометраж сцены
    CharacterShouldSpeakInEveryScene = 4, //!< Реплики персонажа
    SceneMaxCharactersCount = 5, //!< Количество персонажей в сцене
    PrimaryLocationsPercent = 6, //!< Процент сцен в основных локациях
    SecondaryLocationsCount = 7, //!< Количество дополнительных локаций
    SecondaryLocationsSceneCount = 8, //!< Количество сцен в дополнительных локациях
    SecondaryLocationsNightScenePercent = 9, //!< Количество ночных сцен в дополнительных локациях
    //
    // RCode 2026-11-19
    //
    LongScenes = 10, //!< Длительность сцен
    //
    // Правила ориентирующиеся на количество страниц
    //
    // RCode дополнительные по моей инициативе 2026-07-16 ИЕС
    //
    TotalPages = 11, //!< Количество страниц серии
    ScenesDistributionByLocationsAndCharacters = 12, //!< Распределение сцен по линиям
    LongScenesByLocationsAndCharacters = 13, //!< Длительность сцен в линиях
};

struct CORE_LIBRARY_EXPORT ComplianceLine {
    QString name;
    QStringList locations;
    QStringList characters;
    int thresholdEighths = 16;

    bool operator==(const ComplianceLine& _other) const
    {
        return name == _other.name && locations == _other.locations
            && characters == _other.characters && thresholdEighths == _other.thresholdEighths;
    }
};

/**
 * @brief Правило для описания конкретного требования к сценарию
 */
struct CORE_LIBRARY_EXPORT ComplianceRule {
    /**
     * @brief Тип правила
     */
    ComplianceRuleType type = ComplianceRuleType::Undefined;

    /**
     * @brief Кастомное название правила
     */
    QString name;

    /**
     * @brief Строгое ли правило (от этого зависит иконка в чекере, если не выполнено)
     */
    bool isStrict = true;

    /**
     * @brief Минимальный порог
     */
    int minimumValue = 0;

    /**
     * @brief Максимальный порог
     */
    int maximumValue = 0;

    /**
     * @brief Текстовое значение для правила
     */
    QStringList textValues;
    QString lineName;
    QVector<ComplianceLine> lines;
    int thresholdSeconds = 0;
};

/**
 * @brief Определим оператор сравнения правил
 */
bool operator==(const ComplianceRule& _lhs, const ComplianceRule& _rhs);

/**
 * @brief Тип элемента результата проверки
 */
enum class CORE_LIBRARY_EXPORT ComplianceCheckResultItemType {
    Undefined,
    Scene,
    Character,
    Location,
    Other,
};

/**
 * @brief Конкретный персонаж в конкретной сцене из результатов проверки
 */
struct CORE_LIBRARY_EXPORT ComplianceCheckResultItemSceneCharacter {
    bool isValid() const;

    QString name;
    bool isFirstAppearance = false;
    int totalDialogues = 0;
};

/**
 * @brief Конкретная сцена из результатов проверки
 */
struct CORE_LIBRARY_EXPORT ComplianceCheckResultItemScene {
    bool isValid() const;
    int durationInSeconds() const;
    ComplianceCheckResultItemSceneCharacter& character(const QString& _name);
    ComplianceCheckResultItemSceneCharacter character(const QString& _name) const;

    QUuid uuid;
    QString number;
    QString heading;
    std::chrono::milliseconds duration;
    qreal eighths = 0.0;
    QVector<ComplianceCheckResultItemSceneCharacter> characters;
};

/**
 * @brief Элемент результата проверки
 */
struct CORE_LIBRARY_EXPORT ComplianceCheckResultItem {
    ComplianceCheckResultItemType type = ComplianceCheckResultItemType::Undefined;
    QString title;
    QString subtitle;
    QVector<ComplianceCheckResultItemScene> scenes;
};

/**
 * @brief Тип результата проверки
 */
enum class CORE_LIBRARY_EXPORT ComplianceCheckResultStatus {
    Undefined,
    Passed,
    Warning,
    Failed,
};

/**
 * @brief Результат проверки правила
 */
struct CORE_LIBRARY_EXPORT ComplianceCheckResult {
    ComplianceCheckResultStatus status = ComplianceCheckResultStatus::Undefined;
    QString title;
    QString subtitle;
    QVector<ComplianceCheckResultItem> items;
};

/**
 * @brief Фасад для управления проверяющим требования
 * @note Так как проверяющий работает в отдельном потоке, то всё общение строится через сигналы
 */
class CORE_LIBRARY_EXPORT ComplianceChecker : public QObject
{
    Q_OBJECT

public:
    explicit ComplianceChecker(QObject* _parent = nullptr);
    ~ComplianceChecker() override;

    /**
     * @brief Задать данные сценария
     */
    void setScreenplay(const QByteArray& _information, const QByteArray& _screenplay);

    /**
     * @brief Задать список правил для проверки
     */
    void setRules(const QVector<ComplianceRule>& _rules);

signals:
    /**
     * @brief Изменились данные сценария
     */
    void screenplayChanged(const QByteArray& _information, const QByteArray& _screenplay);

    /**
     * @brief Изменились требования
     */
    void rulesChanged(const QVector<ComplianceRule>& _rules);

    /**
     * @brief Проверка закончена с указанными результатами
     */
    void checkingFinished(const QVector<ComplianceCheckResult>& _results);

private:
    class Implementation;
    QScopedPointer<Implementation> d;
};

} // namespace BusinessLayer

Q_DECLARE_METATYPE(BusinessLayer::ComplianceRule)
Q_DECLARE_METATYPE(QVector<BusinessLayer::ComplianceRule>)
Q_DECLARE_METATYPE(BusinessLayer::ComplianceCheckResult)
Q_DECLARE_METATYPE(QVector<BusinessLayer::ComplianceCheckResult>)
