#include <cloud_service_client.h>
#include <cloud_service_manager.h>
#include <domain/document_change_object.h>
#include <domain/objects_builder.h>
#include <shredder/src/include/starcloud.h>
#include <QtTest>
#include <memory>

using namespace ManagementLayer;
using namespace starcloud;

// Replace only the WebSocket transport. Exercise the real timers and CBOR messages.
class CloudServiceClient::Implementation {};
static CloudServiceClient* transport;
static QList<QCborMap> sent;

CloudServiceClient::CloudServiceClient(QObject* parent)
    : QObject(parent)
{
    transport = this;
}
CloudServiceClient::~CloudServiceClient() = default;
void CloudServiceClient::connectToServer(const QString&, quint16) {}
bool CloudServiceClient::isConnected() const { return true; }
void CloudServiceClient::sendMessage(const QCborMap& message) { sent.append(message); }

class ClientTest : public QObject
{
    Q_OBJECT
private slots:
    void retryWithoutLosingNextEdit()
    {
        CloudServiceManager manager;
        const auto doc = QUuid::createUuid();
        const std::unique_ptr<Domain::DocumentChangeObject> edit(
            Domain::ObjectsBuilder::createDocumentChange({}, doc, QUuid::createUuid(), "undo",
                "redo", QDateTime::currentDateTimeUtc(), "name", "email", false));
        QCborMap message, params;
        params[cbor::kDocumentUuidKey] = QCborValue::fromVariant(doc);
        message[cbor::kMessageParametersKey] = params;
        QSignalSpy allowed(&manager, &CloudServiceManager::documentChangeAllowed);
        QSignalSpy accepted(&manager, &CloudServiceManager::documentChangesPushed);
        int received = 0;
        connect(&manager, &CloudServiceManager::documentChanged, this,
                [&](const Domain::DocumentInfo&) { ++received; });
        manager.startDocumentChange(1, doc);
        QCOMPARE(sent.size(), 1);
        const auto start = sent.takeFirst();
        QCOMPARE(start.value(cbor::kMessageTypeKey).toInteger(), int(MessageType::StartDocumentChange));

        // Lose the first grant, then the acknowledgement of the first push.
        QTRY_VERIFY_WITH_TIMEOUT(!sent.isEmpty(), 25000);
        QCOMPARE(sent.takeFirst(), start);
        emit transport->messageRecieved(MessageType::DocumentChangeAllowed, message);
        QCOMPARE(allowed.size(), 1);
        manager.pushDocumentChange(1, doc, QVector<Domain::DocumentChangeObject*>{ edit.get() });
        const auto push = sent.takeFirst();
        QCOMPARE(push.value(cbor::kMessageTypeKey).toInteger(), int(MessageType::PushDocumentChange));
        manager.startDocumentChange(1, doc);
        QVERIFY(sent.isEmpty());

        // The socket is alive and still receives a co-author's changes.
        QCborMap remote, patch;
        patch[cbor::kChangeUuidKey] = QCborValue::fromVariant(QUuid::createUuid());
        patch[cbor::kChangeRedoPatchKey] = qCompress("remote");
        params[cbor::kChangesKey] = QCborArray{ patch };
        remote[cbor::kMessageParametersKey] = params;
        emit transport->messageRecieved(MessageType::DocumentChanged, remote);
        QCOMPARE(received, 1);
        QVERIFY(accepted.isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!sent.isEmpty(), 25000);
        QCOMPARE(sent.takeFirst(), start);
        emit transport->messageRecieved(MessageType::DocumentChangeAllowed, message);
        QCOMPARE(allowed.size(), 1);
        QCOMPARE(sent.takeFirst(), push);
        QVERIFY(accepted.isEmpty());

        emit transport->messageRecieved(MessageType::DocumentChanged, message);
        QCOMPARE(accepted.size(), 1);
        QCOMPARE(sent.takeFirst(), start);
        emit transport->messageRecieved(MessageType::DocumentChanged, message);
        QCOMPARE(accepted.size(), 1);
        emit transport->messageRecieved(MessageType::DocumentChangeAllowed, message);
        QCOMPARE(allowed.size(), 2);
        const std::unique_ptr<Domain::DocumentChangeObject> next(
            Domain::ObjectsBuilder::createDocumentChange({}, doc, QUuid::createUuid(), "undo2",
                "redo2", QDateTime::currentDateTimeUtc(), "name", "email", false));
        manager.pushDocumentChange(1, doc, QVector<Domain::DocumentChangeObject*>{ next.get() });
        const auto data = sent.takeFirst().value(cbor::kMessageParametersKey).toMap();
        const auto patches = data.value(cbor::kChangesKey).toArray();
        QCOMPARE(patches.size(), 1);
        QCOMPARE(patches.first().toMap().value(cbor::kChangeUuidKey).toUuid(), next->uuid());
        emit transport->messageRecieved(MessageType::DocumentChanged, message);
        QCOMPARE(accepted.size(), 2);
        QVERIFY(sent.isEmpty());
    }
};
QTEST_MAIN(ClientTest)
#include "tst_client.moc"
