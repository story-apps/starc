#include <business_layer/model/abstract_image_wrapper.h>
#include <business_layer/model/project/project_information_model.h>
#include <business_layer/model/screenplay/screenplay_information_model.h>
#include <business_layer/model/screenplay/text/screenplay_text_model.h>
#include <business_layer/model/text/text_model_text_item.h>
#include <business_layer/templates/text_template.h>
#include <domain/document_object.h>
#include <domain/objects_builder.h>
#include <interfaces/ui/i_document_view.h>
#include <management_layer/plugins/project_checklist/project_checklist_manager.h>
#include <management_layer/plugins_builder.h>
#include <ui/design_system/design_system.h>
#include <QFontDatabase>
#include <ui/widgets/combo_box/combo_box.h>
#include <ui/widgets/icon_button/icon_button.h>

#include <QtTest>


using namespace BusinessLayer;

class Images : public AbstractImageWrapper
{
public:
    QPixmap load(const QUuid&) const override { return {}; }
    QUuid save(const QPixmap&) override { return {}; }
    void save(const QUuid&, const QPixmap&) override {}
    void save(const QUuid&, const QByteArray&) override {}
    void remove(const QUuid&) override {}
};

class ProjectChecklistTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        const auto fonts = QDir(":/fonts").entryList(QDir::Files);
        for (const auto& font : fonts) {
            QFontDatabase::addApplicationFont(":/fonts/" + font);
        }
        Ui::DesignSystem::setTheme(Ui::ApplicationTheme::Dark);
    }

    void registration()
    {
        ManagementLayer::PluginsBuilder plugins;
        const QString document = "application/x-starc/document/project";
        const QString checklist = "application/x-starc/editor/project/checklist";
        const auto cloud = plugins.editorsInfoFor(document, true);
        QVERIFY(cloud.size() >= 2);
        QCOMPARE(cloud.at(cloud.size() - 2).mimeType, checklist);
        QCOMPARE(cloud.last().mimeType, QString("application/x-starc/editor/project/collaborators"));
        const auto local = plugins.editorsInfoFor(document, false);
        for (const auto& editor : local) {
            QVERIFY(editor.mimeType != checklist);
        }
    }

    void roundTrip()
    {
        ComplianceChecklist checklist;
        for (auto type : { ComplianceCategory::General, ComplianceCategory::Characters,
                           ComplianceCategory::Locations, ComplianceCategory::Lines }) {
            ComplianceCategory group;
            group.type = type;
            group.name = "Тест <content> ]]> 🎥";
            if (type == ComplianceCategory::Lines) {
                group.lines.append({ "Линия", { "Дом. *" }, { "Ирина" }, 12 });
            } else if (type != ComplianceCategory::General) {
                group.values = QStringList{ "Дом. *", "А" };
            }
            for (auto kind : ComplianceCategory::ruleTypes(type)) {
                ComplianceRule rule;
                rule.type = kind;
                rule.name = "Моё правило";
                rule.isStrict = false;
                rule.minimumValue = 15;
                rule.maximumValue = 20;
                if (kind == ComplianceRuleType::LongScenes) {
                    rule.thresholdSeconds = 105;
                }
                if (type == ComplianceCategory::Lines) {
                    rule.lineName = "Линия";
                }
                group.rules.append(rule);
            }
            checklist.categories.append(group);
        }
        QCOMPARE(checklist.rules().size(), 13);
        QCOMPARE(checklist.rules().last().lines.first().thresholdEighths, 12);
        QCOMPARE(checklist.rules().at(7).textValues, checklist.categories.at(2).values);

        Images images;
        QScopedPointer<Domain::DocumentObject> document(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::Project, "<document/>", {}));
        ProjectInformationModel model;
        model.setImageWrapper(&images);
        model.setDocument(document.data());
        model.setName("Project");
        model.reassignContent();
        const auto initial = document->content();
        QSignalSpy changes(&model, &ProjectInformationModel::contentsChanged);
        model.setComplianceChecklist(checklist);
        model.saveChanges();
        QCOMPARE(changes.size(), 1);
        auto patches = changes.first();
        const auto xml = document->content();
        model.undoChange(patches.first().toByteArray(), patches.last().toByteArray());
        QVERIFY(model.complianceChecklist().categories.isEmpty());
        model.redo();
        QCOMPARE(model.complianceChecklist().toJson(), checklist.toJson());
        model.setDocumentContent(initial);
        model.applyDocumentChanges({ patches.last().toByteArray() });
        QCOMPARE(model.complianceChecklist().toJson(), checklist.toJson());
        model.setDocumentContent(xml);
        QCOMPARE(model.complianceChecklist().toJson(), checklist.toJson());
        QVERIFY(model.complianceChecklist().rules() == checklist.rules());
        QCOMPARE(model.name(), QString("Project"));

        model.setComplianceChecklist({});
        model.saveChanges();
        model.setDocumentContent(document->content());
        model.importLegacyChecklist(checklist.toJson());
        QVERIFY(model.complianceChecklist().categories.isEmpty());
    }

    void checker()
    {
        ComplianceChecker checker;
        QSignalSpy finished(&checker, &ComplianceChecker::checkingFinished);
        checker.setScreenplay("<document/>", "<document/>");
        ComplianceRule rule;
        rule.type = ComplianceRuleType::ScenesCount;
        rule.name = "Custom name";
        rule.minimumValue = 15;
        rule.maximumValue = 22;
        for (bool strict : { true, false }) {
            rule.isStrict = strict;
            checker.setRules({ rule });
            QTRY_COMPARE(finished.size(), 1);
            const auto results = finished.takeFirst().first().value<QVector<ComplianceCheckResult>>();
            QCOMPARE(results.size(), 1);
            QCOMPARE(results.first().title, rule.name);
            QCOMPARE(results.first().status, strict ? ComplianceCheckResultStatus::Failed
                                                    : ComplianceCheckResultStatus::Warning);
            checker.setRules({});
        }
    }

    void storylineCheck()
    {
        QScopedPointer<Domain::DocumentObject> document(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::ScreenplayText, {}, {}));
        ScreenplayInformationModel information;
        ScreenplayTextModel model;
        model.setInformationModel(&information);
        model.setDocument(document.data());
        auto scene = model.itemForIndex(model.index(0, 0));
        auto heading = static_cast<TextModelTextItem*>(scene->childAt(0));
        heading->setText("INT. HOUSE. KITCHEN - DAY");
        auto action = model.createTextItem();
        action->setParagraphType(TextParagraphType::Action);
        action->setText(QString("A line of action. ").repeated(50));
        model.appendItem(action, scene);
        model.reassignContent();

        ComplianceChecker checker;
        QSignalSpy finished(&checker, &ComplianceChecker::checkingFinished);
        checker.setScreenplay("<document/>", document->content());
        ComplianceRule rule;
        rule.type = ComplianceRuleType::ScenesDistributionByLocationsAndCharacters;
        rule.minimumValue = rule.maximumValue = 100;
        rule.lines.append({ "Home", { "House. *" }, {}, 8 });
        rule.lineName = "Home";
        checker.setRules({ rule });
        QTRY_COMPARE(finished.size(), 1);
        const auto results = finished.first().first().value<QVector<ComplianceCheckResult>>();
        QCOMPARE(results.size(), 1);
        QCOMPARE(results.first().status, ComplianceCheckResultStatus::Passed);
    }

    void legacyChecklist()
    {
        ProjectInformationModel model;
        const QByteArray legacy = R"([{"type":0,"name":"General","rules":[{"type":1,"min":10,"max":30}]}])";
        model.importLegacyChecklist(legacy);
        QCOMPARE(model.complianceChecklist().rules().size(), 1);
        model.setComplianceChecklist({});
        model.importLegacyChecklist(legacy);
        QVERIFY(model.complianceChecklist().rules().isEmpty());
    }

    void editor()
    {
        ManagementLayer::ProjectChecklistManager manager;
        ProjectInformationModel model;
        QScopedPointer<QWidget> view(manager.view(&model)->asQWidget());
        view->resize(1024, 650);
        view->show();
        auto find = [&](const QString& name) -> QWidget* {
            QCoreApplication::processEvents();
            for (auto widget : view->findChildren<QWidget*>()) {
                if (widget->isVisible() && widget->accessibleName() == name) {
                    return widget;
                }
            }
            return nullptr;
        };
        QVERIFY(!find("Add category"));
        view->resize(580, 600);
        manager.view()->setEditingMode(ManagementLayer::DocumentEditingMode::Edit);
        QCOMPARE(manager.view(&model)->asQWidget(), view.data());
        auto click = [&](const QString& name) {
            auto widget = find(name);
            QVERIFY2(widget, qPrintable(name));
            QTest::mouseClick(widget, Qt::LeftButton);
        };
        auto fill = [&](const QString& name, const QString& value) {
            auto field = qobject_cast<TextField*>(find(name));
            QVERIFY2(field, qPrintable(name));
            field->setText(value);
        };
        click("Add category");
        fill("Category name", "General");
        click("Save category");
        QCOMPARE(model.complianceChecklist().categories.size(), 1);
        click("Add rule");
        fill("Rule name", "Duration");
        fill("Minimum", "1440");
        fill("Maximum", "1200");
        click("Save rule");
        QVERIFY(model.complianceChecklist().rules().isEmpty());
        fill("Maximum", "1500");
        click("Save rule");
        QCOMPARE(model.complianceChecklist().rules().size(), 1);
        QCOMPARE(model.complianceChecklist().rules().first().minimumValue, 1440);
        click("Edit rule");
        fill("Rule name", "Updated");
        click("Save rule");
        QCOMPARE(model.complianceChecklist().rules().first().name, QString("Updated"));
        QCOMPARE(model.complianceChecklist().rules().first().maximumValue, 1500);
        click("Add rule");
        fill("Rule name", "Second");
        click("Save rule");
        click("Move down");
        QCOMPARE(model.complianceChecklist().rules().first().name, QString("Second"));

        ComplianceChecklist lines;
        ComplianceCategory group;
        group.type = ComplianceCategory::Lines;
        group.name = "Storylines";
        lines.categories.append(group);
        model.setComplianceChecklist(lines);
        click("Add storyline");
        fill("Storyline name", "Home");
        fill("Locations", "House. *");
        fill("Characters", "Ann\nJohn");
        click("Save storyline");
        click("Add rule");
        fill("Maximum", "101");
        click("Save rule");
        QVERIFY(model.complianceChecklist().rules().isEmpty());
        fill("Maximum", "50");
        click("Save rule");
        QCOMPARE(model.complianceChecklist().rules().size(), 1);
        click("Edit storyline");
        fill("Storyline name", "Renamed");
        click("Save storyline");
        const auto rule = model.complianceChecklist().rules().first();
        QCOMPARE(rule.lineName, QString("Renamed"));
        QCOMPARE(rule.lines.first().characters.size(), 2);

        click("Edit rule");
        manager.setEditingMode(ManagementLayer::DocumentEditingMode::Read);
        QVERIFY(!find("Save rule"));
        QVERIFY(!find("Add category"));
        manager.resetModels();
    }
};

QTEST_MAIN(ProjectChecklistTest)
#include "tst_project_checklist.moc"
