#include <business_layer/model/structure/structure_model.h>
#include <business_layer/model/structure/structure_model_item.h>
#include <domain/document_object.h>
#include <domain/objects_builder.h>

#include <ui/project/project_view.h>

#include <QtTest>
#include <memory>

using namespace BusinessLayer;

class DocumentDraftsTest : public QObject
{
    Q_OBJECT

    static std::unique_ptr<Domain::DocumentObject> makeDocument(const QByteArray& xml)
    {
        return std::unique_ptr<Domain::DocumentObject>(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::Structure, xml, {}));
    }

private slots:
    void preserveDraftIdentity()
    {
        auto document = makeDocument("<document/>");
        StructureModel model;
        model.setDocument(document.get());
        auto item = new StructureModelItem(QUuid::createUuid(), Domain::DocumentObjectType::SimpleText,
                                           "Document", "First", {}, true, false, false);
        model.prependItem(item);
        const auto first = item->uuid();
        QUuid created;
        QByteArray content;
        connect(&model, &StructureModel::documentAdded, this,
                [&](const QUuid& id, const QUuid&, Domain::DocumentObjectType, const QString&,
                    const QByteArray& data) {
                    created = id;
                    content = data;
                });
        model.startItemDraft(item, "Second", Qt::red, true, "second content");
        const auto second = item->uuid();
        QVERIFY(second != first);
        QCOMPARE(created, second);
        QCOMPARE(content, QByteArray("second content"));
        QCOMPARE(item->drafts().first()->uuid(), first);
        QVERIFY(item->drafts().first()->isReadOnly());

        model.startItemDraft(item, "Third", Qt::blue, false, "third content");
        const auto third = item->uuid();
        QVERIFY(third != first && third != second);
        model.addItemDraft(item, "Comparison", {}, true, {}, true);
        model.reassignContent();

        StructureModel reopened;
        reopened.setDocument(document.get());
        const auto current = reopened.itemForUuid(third);
        QVERIFY(current);
        QCOMPARE(current->drafts().size(), 3);
        QCOMPARE(current->drafts().at(0)->uuid(), second);
        QCOMPARE(current->drafts().at(1)->uuid(), first);

        QSignalSpy promotions(&reopened, &StructureModel::currentDraftChanged);
        reopened.removeItemDraft(current, 1);
        QCOMPARE(promotions.count(), 0);
        QVERIFY(!reopened.itemForUuid(first));
        QCOMPARE(current->uuid(), third);
        reopened.removeItemDraft(current, -1);
        QCOMPARE(promotions.count(), 1);
        QCOMPARE(promotions.first().at(0).toUuid(), third);
        QCOMPARE(promotions.first().at(1).toUuid(), second);
        QVERIFY(!reopened.itemForUuid(third));
        QCOMPARE(current->uuid(), second);
        QCOMPARE(current->draftName(), QString("Second"));
        QCOMPARE(current->draftColor(), QColor(Qt::red));
        reopened.removeItemDraft(current, -1);
        QCOMPARE(current->uuid(), second);
        QCOMPARE(promotions.count(), 1);
        QCOMPARE(current->drafts().size(), 1);
        QVERIFY(current->drafts().first()->isComparison());
    }

    void moveDrafts()
    {
        auto document = makeDocument("<document/>");
        StructureModel model;
        model.setDocument(document.get());
        const auto first = QUuid::createUuid();
        auto item = new StructureModelItem(first, Domain::DocumentObjectType::SimpleText,
                                           "Document", "First", Qt::yellow, true, false, false);
        model.prependItem(item);
        model.startItemDraft(item, "Second", Qt::red, false, {});
        const auto second = item->uuid();
        model.startItemDraft(item, "Third", Qt::blue, true, {});
        const auto third = item->uuid();
        model.addItemDraft(item, "Comparison", {}, true, {}, true);
        const auto comparison = item->drafts().last()->uuid();
        QSignalSpy promotions(&model, &StructureModel::currentDraftChanged);
        int additions = 0;
        connect(&model, &StructureModel::documentAdded, this, [&] { ++additions; });

        QVERIFY(model.moveItemDraft(item, 1, 2));
        QCOMPARE(item->uuid(), third);
        QCOMPARE(item->drafts().at(0)->uuid(), first);
        QCOMPARE(promotions.count(), 0);

        QVERIFY(model.moveItemDraft(item, 0, 2));
        QCOMPARE(item->uuid(), first);
        QCOMPARE(item->drafts().at(0)->uuid(), second);
        QCOMPARE(item->drafts().at(1)->uuid(), third);
        QVERIFY(model.moveItemDraft(item, 2, 0));
        QVERIFY(model.moveItemDraft(item, 2, 0));
        QCOMPARE(item->uuid(), second);
        QCOMPARE(item->name(), QString("Document"));
        QCOMPARE(item->color(), QColor(Qt::yellow));
        QCOMPARE(item->draftName(), QString("Second"));
        QCOMPARE(item->draftColor(), QColor(Qt::red));
        QVERIFY(item->isReadOnly());
        QCOMPARE(item->drafts().at(0)->uuid(), third);
        QCOMPARE(item->drafts().at(1)->uuid(), first);
        QCOMPARE(item->drafts().at(2)->uuid(), comparison);
        QVERIFY(!model.moveItemDraft(item, 1, 3));
        QVERIFY(!model.moveItemDraft(item, 3, 0));
        QVERIFY(!model.moveItemDraft(item, 0, 0));
        QVERIFY(!model.moveItemDraft(item, -1, 0));
        QVERIFY(!model.moveItemDraft(item, 0, 4));
        QCOMPARE(promotions.count(), 3);
        QCOMPARE(additions, 0);

        model.reassignContent();
        StructureModel reopened;
        reopened.setDocument(document.get());
        const auto current = reopened.itemForUuid(second);
        QVERIFY(current && current->isReadOnly());
        QCOMPARE(current->drafts().size(), 3);
        QCOMPARE(current->drafts().at(0)->uuid(), third);
        QCOMPARE(current->drafts().at(1)->uuid(), first);
        QCOMPARE(current->drafts().at(2)->uuid(), comparison);
        reopened.removeItemDraft(current, -1);
        QCOMPARE(current->uuid(), third);
        QVERIFY(!current->isReadOnly());
    }

    void collaboratorCreatesDraft_data()
    {
        QTest::addColumn<bool>("snapshot");
        QTest::addColumn<bool>("hasHistory");
        QTest::newRow("first addition, patch") << false << false;
        QTest::newRow("first addition, full structure") << true << false;
        QTest::newRow("existing drafts, patch") << false << true;
        QTest::newRow("existing drafts, full structure") << true << true;
    }

    void collaboratorCreatesDraft()
    {
        QFETCH(bool, snapshot);
        QFETCH(bool, hasHistory);
        auto remoteDocument = makeDocument("<document/>");
        StructureModel remote;
        remote.setDocument(remoteDocument.get());
        const auto first = QUuid::createUuid();
        auto host = new StructureModelItem(first, Domain::DocumentObjectType::SimpleText,
                                           "Document", "Draft", {}, true, false, false);
        remote.prependItem(host);
        if (hasHistory) {
            remote.startItemDraft(host, "Draft", {}, false, {});
        }
        const auto latest = host->uuid();
        remote.reassignContent();

        auto localDocument = makeDocument(remoteDocument->content());
        StructureModel local;
        local.setDocument(localDocument.get());
        Ui::ProjectView editingLatest, editingEarlier;
        editingLatest.setDocumentDrafts(local.itemForUuid(latest));
        editingEarlier.setDocumentDrafts(local.itemForUuid(latest));
        editingEarlier.setCurrentDraft(hasHistory ? 1 : 0);
        QSignalSpy switches(&editingLatest, &Ui::ProjectView::showDraftPressed);
        QSignalSpy earlierSwitches(&editingEarlier, &Ui::ProjectView::showDraftPressed);

        remote.startItemDraft(host, "Draft", {}, false, {});
        const auto patch = remote.adoptDocumentChanges(localDocument->content()).second;
        remote.reassignContent();
        if (snapshot) {
            QVERIFY(local.mergeDocumentChanges(remoteDocument->content(), {}));
        } else {
            local.applyDocumentChanges({ patch });
        }
        const auto index = local.documentIndexForUuid(latest);
        QVERIFY(index.isValid());
        QCOMPARE(index, local.documentIndexForUuid(first));
        auto updatedHost = local.itemForIndex(index);
        QCOMPARE(updatedHost->uuid(), host->uuid());
        editingLatest.setDocumentDrafts(updatedHost, editingLatest.currentDraftUuid());
        editingEarlier.setDocumentDrafts(updatedHost, editingEarlier.currentDraftUuid());
        QCOMPARE(editingLatest.currentDraftUuid(), latest);
        QCOMPARE(editingEarlier.currentDraftUuid(), first);
        QCOMPARE(editingLatest.currentDraft(), 1);
        QCOMPARE(editingEarlier.currentDraft(), hasHistory ? 2 : 1);
        QCOMPARE(switches.count(), 0);
        QCOMPARE(earlierSwitches.count(), 0);
    }

    void collaboratorRenamesOpenDraft_data()
    {
        QTest::addColumn<bool>("snapshot");
        QTest::addColumn<int>("tab");
        QTest::newRow("latest, patch") << false << 0;
        QTest::newRow("earlier, patch") << false << 1;
        QTest::newRow("latest, full structure") << true << 0;
        QTest::newRow("earlier, full structure") << true << 1;
    }

    void collaboratorRenamesOpenDraft()
    {
        QFETCH(bool, snapshot);
        QFETCH(int, tab);
        auto remoteDocument = makeDocument("<document/>");
        StructureModel remote;
        remote.setDocument(remoteDocument.get());
        auto host = new StructureModelItem(QUuid::createUuid(), Domain::DocumentObjectType::SimpleText,
                                           "Document", "Draft", {}, true, false, false);
        remote.prependItem(host);
        remote.startItemDraft(host, "Draft", {}, false, {});
        remote.reassignContent();

        auto localDocument = makeDocument(remoteDocument->content());
        StructureModel local;
        local.setDocument(localDocument.get());
        Ui::ProjectView editing;
        editing.setDocumentDrafts(local.itemForUuid(host->uuid()));
        editing.setCurrentDraft(tab);
        const auto opened = editing.currentDraftUuid();
        const auto order = editing.draftUuids();
        QSignalSpy switches(&editing, &Ui::ProjectView::showDraftPressed);

        const auto newName = QStringLiteral("Версия \"А\" & Б");
        if (tab == 0) {
            host->setDraftName(newName);
            remote.updateItem(host);
        } else {
            remote.updateItemDraft(host, tab - 1, newName, {}, false);
        }
        if (snapshot) {
            remote.reassignContent();
            QVERIFY(local.mergeDocumentChanges(remoteDocument->content(), {}));
        } else {
            QSignalSpy updates(&local, &StructureModel::dataChanged);
            const auto patch = remote.adoptDocumentChanges(localDocument->content()).second;
            local.applyDocumentChanges({ patch });
            QVERIFY(!updates.isEmpty());
        }
        const auto updated = local.itemForUuid(host->uuid());
        QVERIFY(updated);
        editing.setDocumentDrafts(updated, editing.currentDraftUuid());
        QCOMPARE(editing.draftUuids(), order);
        QCOMPARE(editing.currentDraftUuid(), opened);
        QCOMPARE(editing.currentDraft(), tab);
        QCOMPARE(switches.count(), 0);
        QCOMPARE(updated->draftName(), tab == 0 ? newName : QString("Draft"));
        QCOMPARE(updated->drafts().first()->name(), tab == 1 ? newName : QString("Draft"));
    }

    void collaboratorMovesDraft_data()
    {
        QTest::addColumn<bool>("snapshot");
        QTest::addColumn<int>("from");
        QTest::addColumn<int>("to");
        QTest::newRow("promote open draft, patch") << false << 2 << 0;
        QTest::newRow("move latest past open draft, patch") << false << 0 << 2;
        QTest::newRow("swap earlier drafts, patch") << false << 1 << 2;
        QTest::newRow("promote open draft, full structure") << true << 2 << 0;
        QTest::newRow("move latest past open draft, full structure") << true << 0 << 2;
        QTest::newRow("swap earlier drafts, full structure") << true << 1 << 2;
    }

    void collaboratorMovesDraft()
    {
        QFETCH(bool, snapshot);
        QFETCH(int, from);
        QFETCH(int, to);
        auto remoteDocument = makeDocument("<document/>");
        StructureModel remote;
        remote.setDocument(remoteDocument.get());
        const auto first = QUuid::createUuid();
        auto host = new StructureModelItem(first, Domain::DocumentObjectType::SimpleText,
                                           "Document", "Draft", {}, true, false, false);
        remote.prependItem(host);
        remote.startItemDraft(host, "Draft", {}, false, {});
        remote.startItemDraft(host, "Draft", {}, false, {});
        const auto latest = host->uuid();
        remote.reassignContent();

        auto localDocument = makeDocument(remoteDocument->content());
        StructureModel local;
        local.setDocument(localDocument.get());
        Ui::ProjectView editing, other;
        editing.setDocumentDrafts(local.itemForUuid(latest));
        editing.setCurrentDraft(2);
        other.setDocumentDrafts(local.itemForUuid(latest));
        QSignalSpy switches(&editing, &Ui::ProjectView::showDraftPressed);
        QSignalSpy otherSwitches(&other, &Ui::ProjectView::showDraftPressed);

        // Редактор передаёт первую строку текста как новое имя документа.
        local.setItemName(local.itemForUuid(first), "First line");
        QCOMPARE(local.itemForUuid(first)->name(), QString("Draft"));
        local.saveChanges();
        auto order = editing.draftUuids();
        order.move(from, to);
        QVERIFY(remote.moveItemDraft(host, from, to));
        const auto patch = remote.adoptDocumentChanges(remoteDocument->content()).second;
        remote.reassignContent();
        if (snapshot) {
            QVERIFY(local.mergeDocumentChanges(remoteDocument->content(), {}));
        } else {
            local.applyDocumentChanges({ patch });
        }
        const auto index = local.documentIndexForUuid(latest);
        QVERIFY(index.isValid());
        const auto updated = local.itemForIndex(index);
        editing.setDocumentDrafts(updated, editing.currentDraftUuid());
        other.setDocumentDrafts(updated, other.currentDraftUuid());
        QCOMPARE(editing.draftUuids(), order);
        QCOMPARE(other.draftUuids(), order);
        QCOMPARE(editing.currentDraftUuid(), first);
        QCOMPARE(other.currentDraftUuid(), latest);
        QCOMPARE(editing.currentDraft(), order.indexOf(first));
        QCOMPARE(other.currentDraft(), order.indexOf(latest));
        QCOMPARE(switches.count(), 0);
        QCOMPARE(otherSwitches.count(), 0);
    }

    void collaboratorRemovesDraft_data()
    {
        QTest::addColumn<bool>("snapshot");
        QTest::addColumn<int>("removedTab");
        QTest::addColumn<int>("preservedTab");
        for (int removed = 0; removed < 3; ++removed) {
            for (int preserved = 0; preserved < 3; ++preserved) {
                if (removed == preserved) {
                    continue;
                }
                QTest::addRow("remove %d, keep %d, patch", removed, preserved)
                    << false << removed << preserved;
                QTest::addRow("remove %d, keep %d, full structure", removed, preserved)
                    << true << removed << preserved;
            }
        }
    }

    void collaboratorRemovesDraft()
    {
        QFETCH(bool, snapshot);
        QFETCH(int, removedTab);
        QFETCH(int, preservedTab);
        auto remoteDocument = makeDocument("<document/>");
        StructureModel remote;
        remote.setDocument(remoteDocument.get());
        const auto first = QUuid::createUuid();
        auto host = new StructureModelItem(first, Domain::DocumentObjectType::SimpleText,
                                           "Document", "Draft", {}, true, false, false);
        remote.prependItem(host);
        remote.startItemDraft(host, "Draft", {}, true, {});
        const auto second = host->uuid();
        remote.startItemDraft(host, "Draft", {}, false, {});
        const auto latest = host->uuid();
        remote.addItemDraft(host, "Comparison", {}, true, {}, true);
        remote.reassignContent();

        auto localDocument = makeDocument(remoteDocument->content());
        StructureModel local;
        local.setDocument(localDocument.get());
        Ui::ProjectView editing, other;
        editing.setDocumentDrafts(local.itemForUuid(latest));
        editing.setCurrentDraft(removedTab);
        other.setDocumentDrafts(local.itemForUuid(latest));
        other.setCurrentDraft(preservedTab);
        QSignalSpy switches(&other, &Ui::ProjectView::showDraftPressed);
        const auto removed = editing.currentDraftUuid();
        const auto preserved = other.currentDraftUuid();
        const auto expected = removedTab == 1 ? latest : second;

        remote.removeItemDraft(host, removedTab - 1);
        const auto patch = remote.adoptDocumentChanges(localDocument->content()).second;
        remote.reassignContent();
        if (snapshot) {
            QVERIFY(local.mergeDocumentChanges(remoteDocument->content(), {}));
        } else {
            local.applyDocumentChanges({ patch });
        }
        QVERIFY(!local.itemForUuid(removed));
        const auto index = snapshot ? local.documentIndexForUuid(latest, editing.draftUuids())
                                    : local.index(0, 0);
        QVERIFY(index.isValid());
        const auto updated = local.itemForIndex(index);
        editing.setDocumentDrafts(updated, removed);
        other.setDocumentDrafts(updated, preserved);
        QCOMPARE(editing.currentDraftUuid(), expected);
        QCOMPARE(other.currentDraftUuid(), preserved);
        QCOMPARE(other.currentDraft(), preservedTab - (removedTab < preservedTab ? 1 : 0));
        QCOMPARE(switches.count(), 0);
    }

    void multipleDraftsRemovedWhileLoading()
    {
        const auto first = QUuid::createUuid();
        StructureModelItem host(first, Domain::DocumentObjectType::SimpleText,
                                "Document", "Draft", {}, true, false, false);
        host.startDraft("Draft", {}, false);
        host.startDraft("Draft", {}, false);
        const auto latest = host.uuid();
        Ui::ProjectView pane;
        pane.setDocumentDrafts(&host);
        pane.setCurrentDraft(2);
        pane.showDocumentLoadingPage(first);
        QCOMPARE(pane.loadingDraftUuid(), first);

        host.removeDraft(1);
        host.removeDraft(0);
        pane.setDocumentDrafts(&host, first);
        QCOMPARE(pane.currentDraftUuid(), latest);
        QCOMPARE(pane.currentDraft(), 0);
        pane.showDocumentLoadingPage(latest);
        QCOMPARE(pane.loadingDraftUuid(), latest);
        pane.showDefaultPage();
        QVERIFY(pane.loadingDraftUuid().isNull());
    }
};

QTEST_MAIN(DocumentDraftsTest)
#include "tst_document_drafts.moc"
