#include <business_layer/model/structure/structure_model.h>
#include <business_layer/model/structure/structure_model_item.h>
#include <domain/document_object.h>
#include <domain/objects_builder.h>

#include <QtTest>
#include <memory>

using namespace BusinessLayer;

class DocumentDraftsTest : public QObject
{
    Q_OBJECT

private slots:
    void preserveDraftIdentity()
    {
        const auto initialXml = QByteArray("<document/>");
        std::unique_ptr<Domain::DocumentObject> document(Domain::ObjectsBuilder::createDocument(
            {}, QUuid::createUuid(), Domain::DocumentObjectType::Structure, initialXml, {}));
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
};

QTEST_GUILESS_MAIN(DocumentDraftsTest)
#include "tst_document_drafts.moc"
