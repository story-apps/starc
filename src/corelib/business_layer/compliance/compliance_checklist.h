#pragma once

#include "compliance_checker.h"

namespace BusinessLayer {

struct CORE_LIBRARY_EXPORT ComplianceCategory {
    enum Type { General = 0, Characters = 1, Locations = 2, Lines = 3 };

    Type type = General;
    QString name;
    QStringList values;
    QVector<ComplianceLine> lines;
    QVector<ComplianceRule> rules;

    QStringList lineNames() const;
    static QVector<ComplianceRuleType> ruleTypes(Type _type);
};

struct CORE_LIBRARY_EXPORT ComplianceChecklist {
    QVector<ComplianceCategory> categories;

    // Общие параметры категории подставляются только при передаче правил проверяющему.
    QVector<ComplianceRule> rules() const;

    QByteArray toJson() const;
    static ComplianceChecklist fromJson(const QByteArray& _json);
};

} // namespace BusinessLayer
