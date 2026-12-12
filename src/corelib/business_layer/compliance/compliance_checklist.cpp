#include "compliance_checklist.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>


namespace BusinessLayer {

QStringList ComplianceCategory::lineNames() const
{
    QStringList names;
    for (const auto& line : lines) {
        names.append(line.name);
    }
    return names;
}

QVector<ComplianceRuleType> ComplianceCategory::ruleTypes(Type _type)
{
    using Rule = ComplianceRuleType;
    switch (_type) {
    case General:
        return { Rule::TotalDuration, Rule::ScenesCount, Rule::SceneDuration, Rule::LongScenes,
                 Rule::TotalPages };
    case Characters:
        return { Rule::CharacterShouldSpeakInEveryScene, Rule::SceneMaxCharactersCount };
    case Locations:
        return { Rule::PrimaryLocationsPercent, Rule::SecondaryLocationsCount,
                 Rule::SecondaryLocationsSceneCount, Rule::SecondaryLocationsNightScenePercent };
    case Lines:
        return { Rule::ScenesDistributionByLocationsAndCharacters,
                 Rule::LongScenesByLocationsAndCharacters };
    }
    return {};
}

QVector<ComplianceRule> ComplianceChecklist::rules() const
{
    QVector<ComplianceRule> result;
    for (const auto& category : categories) {
        for (auto rule : category.rules) {
            if (category.type == ComplianceCategory::Lines) {
                if (!category.lineNames().contains(rule.lineName)) {
                    continue;
                }
                rule.lines = category.lines;
            } else if (category.type == ComplianceCategory::Locations
                       || rule.type == ComplianceRuleType::CharacterShouldSpeakInEveryScene) {
                rule.textValues = category.values;
            }
            result.append(rule);
        }
    }
    return result;
}

QByteArray ComplianceChecklist::toJson() const
{
    QJsonArray groups;
    for (const auto& category : categories) {
        QJsonArray lines;
        for (const auto& line : category.lines) {
            lines.append(QJsonObject{ { "name", line.name },
                                      { "locations", QJsonArray::fromStringList(line.locations) },
                                      { "characters", QJsonArray::fromStringList(line.characters) },
                                      { "threshold", line.thresholdEighths } });
        }
        QJsonArray rules;
        for (const auto& rule : category.rules) {
            QJsonObject data{ { "type", static_cast<int>(rule.type) }, { "name", rule.name },
                              { "strict", rule.isStrict }, { "min", rule.minimumValue },
                              { "max", rule.maximumValue } };
            if (!rule.lineName.isEmpty()) {
                data["line"] = rule.lineName;
            }
            if (rule.type == ComplianceRuleType::LongScenes) {
                data["seconds"] = rule.thresholdSeconds;
            }
            rules.append(data);
        }
        groups.append(QJsonObject{ { "type", category.type }, { "name", category.name },
                                   { "values", QJsonArray::fromStringList(category.values) },
                                   { "lines", lines }, { "rules", rules } });
    }
    return QJsonDocument(groups).toJson(QJsonDocument::Compact);
}

ComplianceChecklist ComplianceChecklist::fromJson(const QByteArray& _json)
{
    ComplianceChecklist result;
    const auto groups = QJsonDocument::fromJson(_json).array();
    for (const auto& group : groups) {
        const auto data = group.toObject();
        const int type = data["type"].toInt(-1);
        if (type < ComplianceCategory::General || type > ComplianceCategory::Lines) {
            continue;
        }
        ComplianceCategory category;
        category.type = static_cast<ComplianceCategory::Type>(type);
        category.name = data["name"].toString();
        category.values = data["values"].toVariant().toStringList();
        const auto lines = data["lines"].toArray();
        for (const auto& item : lines) {
            const auto line = item.toObject();
            category.lines.append({ line["name"].toString(),
                                    line["locations"].toVariant().toStringList(),
                                    line["characters"].toVariant().toStringList(),
                                    line["threshold"].toInt(16) });
        }
        const auto types = ComplianceCategory::ruleTypes(category.type);
        const auto rules = data["rules"].toArray();
        for (const auto& item : rules) {
            const auto fields = item.toObject();
            ComplianceRule rule;
            rule.type = static_cast<ComplianceRuleType>(fields["type"].toInt());
            if (!types.contains(rule.type)) {
                continue;
            }
            rule.name = fields["name"].toString();
            rule.isStrict = fields["strict"].toBool(true);
            rule.minimumValue = fields["min"].toInt();
            rule.maximumValue = fields["max"].toInt();
            rule.lineName = fields["line"].toString();
            rule.thresholdSeconds = fields["seconds"].toInt();
            category.rules.append(rule);
        }
        result.categories.append(category);
    }
    return result;
}

} // namespace BusinessLayer
