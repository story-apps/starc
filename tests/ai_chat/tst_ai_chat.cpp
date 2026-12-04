#include <ui/modules/ai_assistant/ai_chat_session.h>

#include <QJsonObject>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

class AiChatTest : public QObject
{
    Q_OBJECT
private slots:
    void completeHistoryHasAStablePrefixAndSeparateContext();
    void accountChangesCancelPendingHistoryResearch();
    void episodeDirectorySelectsRangesAndSpecials();
    void modelCanSelectSynopsesAndCancellationStopsTheQueue();
    void synopsesReadEverySceneAndPreserveCompletedResults();
    void changedSearchQueryStartsAtFirstPage();
    void emptyRepliesNeverBecomeCitationWarnings();
    void searchPrefersDialogueToRepeatedTitles();
    void sceneCitationsUseEditorNumbersAndPersistTooltip();
    void chatOnlyContextNeverReadsDocuments();
    void completeEpisodeStaysInContext();
    void pagedResearchRetainsFindingsAndCoverage();
    void concatenatedRetrievalCommandsStayOutOfChat();
    void malformedRetrievalRepairsOnce();
    void documentIdsRecoverOnlyKnownUuids();
    void projectCorpusFindsLateEpisodesAndScenes();
    void scopeAndSourcesSurviveRestart();
    void projectPreparationWaitsForCloudAndCancels();
    void retrievalKeepsOriginAndHasABudget();
    void persistsAndIsolatesProjectsAndAccounts();
    void replacesDocumentButKeepsConversation();
    void routesReplyToOriginalConversation();
    void deletingPendingChatDoesNotResurrectIt();
    void failuresAndAvailability();
    void coexistsWithSessionStatistics();
    void reportsStorageFailure();
    void timeoutConsumesLateReplies();
    void legacyRequestsCannotOverlapChatRequests();
    void changingAccountKeepsOnlyCurrentDocument();
    void renamesPersistAndSurviveFirstMessage();
    void toolRepliesKeepTheirOriginAndIgnoreStaleTargets();
    void toolTimeoutAndMultipleResults();
    void clearingChatKeepsNameAndDiscardsPendingReply();
};

namespace {
QVector<Ui::AiContextDocument> episodeProject()
{
    QVector<Ui::AiContextDocument> documents;
    for (int i = 0; i < 574; ++i) {
        documents.append({ QUuid::createUuid().toString(), QString("Metadata %1").arg(i), "Description" });
    }
    for (int episode = 1; episode <= 90; ++episode) {
        QString xml = "<document>";
        for (int scene = 1; scene <= 14; ++scene) {
            xml += QString("<scene uuid=\"%1\"><value>EP_%2_SCENE_%3. Симка узнаёт новости. %4</value></scene>")
                .arg(QUuid::createUuid().toString()).arg(episode).arg(scene).arg(QString(2400, QChar('x')));
        }
        xml += "</document>";
        documents.append({ QUuid::createUuid().toString(), QString("ИЕС_%1 серия / Сценарий / Драфт 3.3").arg(episode),
                           xml, true, QString("ИЕС_%1 серия").arg(episode) });
    }
    documents.append({ QUuid::createUuid().toString(), "Рождественский спешл / Сценарий / Драфт 91",
                       "Christmas story", true, "Рождественский спешл" });
    return documents;
}
QJsonObject synopsisPage(const QString& prompt)
{
    return QJsonDocument::fromJson(prompt.section("SOURCE PAGE (JSON):\n", 1).toUtf8()).object();
}
QJsonArray evidencePages(const QString& prompt)
{
    return QJsonDocument::fromJson(prompt.section("EVIDENCE PAGES (JSON):\n", 1)
        .section("\nSOURCE COVERAGE", 0, 0).toUtf8()).array();
}
}

void AiChatTest::episodeDirectorySelectsRangesAndSpecials()
{
    auto documents = episodeProject();
    Ui::AiProjectContext corpus;
    corpus.resetDocuments(documents);
    for (const auto& doc : documents) { corpus.updateDocument(doc); }
    QCOMPARE(corpus.documentCount(), 665);
    QCOMPARE(corpus.stories().size(), 91);
    auto selected = corpus.synopsisDocuments("Подготовь краткие синопсисы последних восьми серий");
    QCOMPARE(selected.size(), 8);
    QCOMPARE(selected.first().toObject().value("episode").toInt(), 83);
    QCOMPARE(selected.last().toObject().value("episode").toInt(), 90);
    selected = corpus.synopsisDocuments("сделай краткий синопсис для серий 86–90, по предложению на каждую серию");
    QCOMPARE(selected.size(), 5);
    QCOMPARE(selected.first().toObject().value("episode").toInt(), 86);
    selected = corpus.synopsisDocuments("Синопсисы последних пяти серий и рождественского спешла");
    QCOMPARE(selected.size(), 6);
    QVERIFY(selected.last().toObject().value("special").toBool());
    QVERIFY(corpus.synopsisDocuments("В какой серии Симка узнала новость?").isEmpty());
    QVERIFY(corpus.synopsisDocuments("синопсисы последних восьми серий, включая спешл").isEmpty());
    QVERIFY(corpus.synopsisDocuments("синопсисы последних восьми серий без спешла").isEmpty());
    documents.removeAt(574 + 87 - 1);
    corpus.resetDocuments(documents);
    selected = corpus.synopsisDocuments("синопсисы серий 86-90");
    QCOMPARE(selected.size(), 5);
    QVERIFY(selected.at(1).toObject().value("missing").toBool());
    // Ambiguous episode numbers from different seasons must not be silently merged.
    documents.append({ QUuid::createUuid().toString(), "Season 2 / Episode 90", "Other story", true, "Episode 90" });
    corpus.resetDocuments(documents);
    corpus.updateDocument(documents.last());
    QVERIFY(corpus.synopsisDocuments("синопсисы последних восьми серий").isEmpty());
}

void AiChatTest::synopsesReadEverySceneAndPreserveCompletedResults()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    const auto documents = episodeProject();
    chat.setProjectDocumentsProvider([documents](bool) { return documents; });
    chat.setContextScope(Ui::AiChatSession::ContextScope::Project);
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("Подготовь краткие синопсисы последних восьми серий, по предложению на каждую"));
    const auto origin = chat.currentChat();
    QTRY_COMPARE(requests.size(), 1);
    QVERIFY(chat.createChat()); // Research retains its original conversation.
    int expectedRequest = 1;
    for (int episode = 83; episode <= 90; ++episode) {
        QSet<QString> sources;
        for (int part = 0; part < 3; ++part) {
            QCOMPARE(requests.size(), expectedRequest++);
            const auto prompt = requests.last().first().toString();
            QVERIFY(prompt.size() < 40000);
            const auto page = synopsisPage(prompt);
            QCOMPARE(page.value("total_chunks").toInt(), 14);
            for (const auto& source : page.value("results").toArray()) {
                const auto item = source.toObject();
                QVERIFY(item.value("text").toString().contains(QString("EP_%1_SCENE_").arg(episode)));
                sources.insert(item.value("source").toString());
            }
            if (part > 0) { QVERIFY(prompt.contains(QString("NOTES_%1_%2").arg(episode).arg(part - 1))); }
            if (part == 2) { QVERIFY(prompt.contains(QString("EP_%1_SCENE_14").arg(episode))); }
            const auto id = page.value("results").toArray().first().toObject().value("source").toString();
            chat.finishReply(QString("NOTES_%1_%2 [[source:%3]]").arg(episode).arg(part).arg(id));
        }
        QCOMPARE(sources.size(), 14);
    }
    QVERIFY(chat.canSend());
    QVERIFY(!chat.messages().last().toObject().value("text").toString().contains("NOTES_83"));
    QVERIFY(chat.selectChat(origin));
    auto answer = chat.messages().last().toObject().value("text").toString();
    for (int episode = 83; episode <= 90; ++episode) {
        QVERIFY(answer.contains(QString("NOTES_%1_2").arg(episode)));
        QVERIFY(answer.contains(QString("ИЕС_%1 серия").arg(episode)));
    }
    QVERIFY(!answer.contains("Christmas"));
    QCOMPARE(answer.count("starc-source:"), 8);
    // Terminal service failure on the second episode keeps the completed first one.
    QVERIFY(chat.send("синопсисы серий 89-90"));
    QTRY_COMPARE(requests.size(), 25);
    for (int part = 0; part < 3; ++part) {
        const auto id = synopsisPage(requests.last().first().toString()).value("results")
            .toArray().first().toObject().value("source").toString();
        chat.finishReply("Completed episode [[source:" + id + "]]");
    }
    QCOMPARE(requests.size(), 28);
    chat.finishReply("");
    QVERIFY(chat.canSend());
    QCOMPARE(requests.size(), 28); // No citation-repair request for an empty response.
    const auto messages = chat.messages();
    QCOMPARE(messages.last().toObject().value("role").toString(), QString("error"));
    QVERIFY(messages.at(messages.size() - 2).toObject().value("text").toString().contains("Completed episode"));
}

void AiChatTest::modelCanSelectSynopsesAndCancellationStopsTheQueue()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    const auto documents = episodeProject();
    chat.setProjectDocumentsProvider([documents](bool) { return documents; });
    chat.setContextScope(Ui::AiChatSession::ContextScope::Project);
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("Кратко перескажи две финальные серии"));
    QTRY_COMPARE(requests.size(), 1);
    const auto episode = documents.at(574 + 89 - 1).id;
    chat.finishReply(QString::fromUtf8(QJsonDocument(QJsonObject{ { "tool", "synopses" },
        { "documents", QJsonArray{ episode, documents.at(574 + 90 - 1).id } } }).toJson()));
    QCOMPARE(requests.size(), 2);
    QVERIFY(requests.last().first().toString().contains("EP_89_SCENE_1"));
    const auto source = synopsisPage(requests.last().first().toString()).value("results")
        .toArray().first().toObject().value("source").toString();
    QVERIFY(chat.clearChat());
    QVERIFY(!chat.canSend());
    chat.finishReply("Late notes [[source:" + source + "]]");
    QCOMPARE(requests.size(), 2); // Deleted research never advances to another page.
    QVERIFY(chat.canSend());
    QVERIFY(chat.startTool("/rephrase", "rephrase"));
    QVERIFY(chat.finishToolReply("rephrase", "Tool result"));
    QCOMPARE(chat.messages().last().toObject().value("text").toString(), QString("Tool result"));
}

void AiChatTest::changedSearchQueryStartsAtFirstPage()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    QVector<Ui::AiContextDocument> documents;
    for (int i = 0; i < 20; ++i) {
        documents.append({ QUuid::createUuid().toString(), QString("Episode %1").arg(i),
                           "Симка беременна. Потап приехал. Other evidence." });
    }
    chat.setProjectDocumentsProvider([documents](bool) { return documents; });
    chat.setContextScope(Ui::AiChatSession::ContextScope::Project);
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("В какой сцене Симка узнает, что беременна?"));
    QTRY_COMPARE(requests.size(), 1);
    chat.finishReply(R"({"tool":"search","query":"Симка беременность Потап","offset":18})");
    auto pages = evidencePages(requests.last().first().toString());
    QCOMPARE(pages.last().toObject().value("request").toObject().value("offset").toInt(), 0);
    QCOMPARE(pages.last().toObject().value("next_offset").toInt(), 6);
    chat.finishReply(R"({"tool":"search","query":"Симка беременность Потап","offset":6})");
    pages = evidencePages(requests.last().first().toString());
    QCOMPARE(pages.last().toObject().value("request").toObject().value("offset").toInt(), 6);
    chat.finishReply(R"({"tool":"search","query":"Симка врач","offset":12})");
    pages = evidencePages(requests.last().first().toString());
    QCOMPARE(pages.last().toObject().value("request").toObject().value("offset").toInt(), 0);
    const auto id = pages.last().toObject().value("results").toArray().first().toObject().value("source").toString();
    chat.finishReply("Answer [[starc-source:" + id.toUpper() + "]]");
    QVERIFY(chat.canSend());
    QCOMPARE(requests.size(), 4); // A valid spelling variant doesn't need citation repair.
    QVERIFY(chat.messages().last().toObject().value("text").toString().contains("starc-source:" + id));
}

void AiChatTest::emptyRepliesNeverBecomeCitationWarnings()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    const Ui::AiContextDocument document{ QUuid::createUuid().toString(), "Episode", "Evidence" };
    chat.setProjectDocumentsProvider([document](bool) { return QVector<Ui::AiContextDocument>{ document }; });
    chat.setContextScope(Ui::AiChatSession::ContextScope::Project);
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    for (const auto& empty : QStringList{ "", "   \n", "[[source:000000000000000000000000]]" }) {
        const int before = requests.size();
        QVERIFY(chat.send("Evidence?"));
        QTRY_COMPARE(requests.size(), before + 1);
        chat.finishReply(empty);
        QCOMPARE(requests.size(), before + 1);
        QVERIFY(chat.canSend());
        const auto message = chat.messages().last().toObject();
        QCOMPARE(message.value("role").toString(), QString("error"));
        QVERIFY(message.value("text").toString().contains("empty response"));
        QVERIFY(!message.value("text").toString().contains("citations"));
    }
}

void AiChatTest::searchPrefersDialogueToRepeatedTitles()
{
    Ui::AiProjectContext corpus;
    QVector<Ui::AiContextDocument> documents;
    for (int i = 0; i < 10; ++i) {
        documents.append({ QUuid::createUuid().toString(), "Юля Смирнов любовь поцелуй", "Николай осмотрел дуб." });
    }
    const auto target = QUuid::createUuid().toString();
    documents.append({ target, "Series / Episode 90", "Юли поцелуй. Смирнова она любит." });
    corpus.resetDocuments(documents);
    for (const auto& document : documents) { corpus.updateDocument(document); }
    const auto hits = corpus.search("Юля целует Смирнова по любви").value("results").toArray();
    QVERIFY(!hits.isEmpty());
    QCOMPARE(hits.first().toObject().value("document").toString(), target);
}

void AiChatTest::completeHistoryHasAStablePrefixAndSeparateContext()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), "author");
    chat.setBackendAvailable(true);
    chat.setContextScope(Ui::AiChatSession::ContextScope::None);
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    const auto question = QString("Начало. ") + QString("Диалог 🙂\n").repeated(8000) + "КОНЕЦ ВОПРОСА";
    const auto answer = QString("Ответ. ").repeated(8000) + "КОНЕЦ ОТВЕТА";
    QVERIFY(chat.send(question));
    QCOMPARE(chat.requestPayload(requests.last().first().toString()).value("question").toString(), question);
    chat.finishReply(answer);
    QVERIFY(chat.send("Продолжи"));
    auto payload = chat.requestPayload(requests.last().first().toString());
    QCOMPARE(payload.value("format").toString(), QString("starc-chat-v1"));
    const auto history = payload.value("history").toArray();
    QCOMPARE(history.at(history.size() - 2).toObject().value("content").toString(), question);
    QCOMPARE(history.last().toObject().value("content").toString(), answer);
    QVERIFY(QJsonDocument(history).toJson().size() > 100000);
    QVERIFY(!payload.value("context").toString().contains(answer));
    QCOMPARE(payload.value("question").toString(), QString("Продолжи"));
    chat.finishReply("Continuation");
    chat.setDocument(QUuid::createUuid(), "New document", [] { return "ONLY_CURRENT_SOURCE"; });
    chat.setContextScope(Ui::AiChatSession::ContextScope::Document);
    QVERIFY(chat.send("Обсудим этот документ"));
    const auto next = chat.requestPayload(requests.last().first().toString());
    QCOMPARE(next.value("instructions"), payload.value("instructions"));
    QCOMPARE(next.value("chat_id"), payload.value("chat_id"));
    for (int i = 0; i < history.size(); ++i) { QCOMPARE(next.value("history").toArray().at(i), history.at(i)); }
    QVERIFY(next.value("context").toString().contains("ONLY_CURRENT_SOURCE"));
    QVERIFY(!QString::fromUtf8(QJsonDocument(next.value("history").toArray()).toJson()).contains("ONLY_CURRENT_SOURCE"));
    chat.finishReply("New document response");
    QVERIFY(chat.createChat());
    QVERIFY(chat.send("Другой чат"));
    const auto other = chat.requestPayload(requests.last().first().toString());
    QVERIFY(other.value("chat_id") != next.value("chat_id"));
    QVERIFY(!QString::fromUtf8(QJsonDocument(other).toJson()).contains("КОНЕЦ ОТВЕТА"));
}

void AiChatTest::accountChangesCancelPendingHistoryResearch()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), "first-account");
    chat.setBackendAvailable(true);
    chat.setDocument(QUuid::createUuid(), "Private", [] { return "Private content"; });
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("Research using PRIVATE_HISTORY"));
    chat.setAccount("second-account");
    QVERIFY(!chat.canSend());
    chat.finishReply(R"({"tool":"search","query":"more sources"})");
    QCOMPARE(requests.size(), 1);
    QVERIFY(chat.canSend());
    QVERIFY(chat.send("Hello"));
    QVERIFY(!QString::fromUtf8(QJsonDocument(chat.requestPayload(requests.last().first().toString())).toJson()).contains("PRIVATE_HISTORY"));
}

void AiChatTest::persistsAndIsolatesProjectsAndAccounts()
{
    QTemporaryDir dir;
    const auto path = dir.filePath("sessions.db");
    const auto project = QUuid::createUuid();
    const auto otherProject = QUuid::createUuid();
    QString first;
    QString second;
    {
        Ui::AiChatSession chat(path);
        chat.setProject(project, "one@example.com");
        chat.setBackendAvailable(true);
        QVERIFY(chat.send("Привет, обсудим документ"));
        first = chat.currentChat();
        chat.finishReply("Давайте");
        QVERIFY(chat.createChat());
        second = chat.currentChat();
        QVERIFY(chat.send("Другой разговор"));
        chat.finishReply("Хорошо");
        QCOMPARE(chat.chats().size(), 2);
        chat.setProject(otherProject, "one@example.com");
        QVERIFY(chat.chats().isEmpty());
        QVERIFY(!chat.selectChat(first));
        chat.setProject(project, "two@example.com");
        QVERIFY(chat.chats().isEmpty());
        QVERIFY(!chat.selectChat(first));
        QVERIFY(chat.deleteChat());
    }
    Ui::AiChatSession restored(path);
    restored.setProject(project, "one@example.com");
    QCOMPARE(restored.currentChat(), second);
    QCOMPARE(restored.chats().size(), 2);
    QVERIFY(restored.selectChat(first));
    QCOMPARE(restored.messages().last().toObject().value("text").toString(), QString("Давайте"));
    QVERIFY(restored.deleteChat());
    QCOMPARE(restored.chats().size(), 1);
    QCOMPARE(restored.currentChat(), second);
}

void AiChatTest::replacesDocumentButKeepsConversation()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    const auto original = QUuid::createUuid();
    const auto draft = QUuid::createUuid();
    QString content = "ORIGINAL_ONLY_CONTENT";
    chat.setDocument(original, "Original", [&content] { return content; });
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("What is the theme?"));
    QVERIFY(QString::fromUtf8(QJsonDocument(chat.requestPayload(requests.last().first().toString())).toJson()).contains(content));
    chat.finishReply("A discussion of courage.");
    content = "UNSAVED_LATEST_EDIT";
    QVERIFY(chat.send("What changed?"));
    auto prompt = QString::fromUtf8(QJsonDocument(chat.requestPayload(requests.last().first().toString())).toJson());
    QVERIFY(prompt.contains(content));
    QVERIFY(!prompt.contains("ORIGINAL_ONLY_CONTENT"));
    chat.finishReply("An edit.");
    chat.setDocument(draft, "Draft 2", [] { return "DRAFT_ONLY_CONTENT"; });
    QCOMPARE(chat.messages().last().toObject().value("role").toString(), QString("context"));
    QCOMPARE(chat.messages().last().toObject().value("document").toString(), draft.toString());
    const auto count = chat.messages().size();
    chat.setDocument(draft, "Draft 2", [] { return "DRAFT_ONLY_CONTENT"; });
    QCOMPARE(chat.messages().size(), count);
    QVERIFY(chat.send("/summarize"));
    prompt = QString::fromUtf8(QJsonDocument(chat.requestPayload(requests.last().first().toString())).toJson());
    QVERIFY(prompt.contains("DRAFT_ONLY_CONTENT"));
    QVERIFY(prompt.contains("What is the theme?"));
    QVERIFY(prompt.contains("A discussion of courage."));
    QVERIFY(!prompt.contains("UNSAVED_LATEST_EDIT"));
    QVERIFY(!prompt.contains("ORIGINAL_ONLY_CONTENT"));
    chat.finishReply("Summary");
    chat.setDocument({}, {}, {});
    QVERIFY(chat.send("Continue our conversation"));
    prompt = QString::fromUtf8(QJsonDocument(chat.requestPayload(requests.last().first().toString())).toJson());
    QVERIFY(!prompt.contains("DRAFT_ONLY_CONTENT"));
    QVERIFY(prompt.contains("Summary"));
}

void AiChatTest::routesReplyToOriginalConversation()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    const auto project = QUuid::createUuid();
    chat.setProject(project, {});
    chat.setBackendAvailable(true);
    QVERIFY(chat.send("First request"));
    const auto first = chat.currentChat();
    QVERIFY(chat.createChat());
    QVERIFY(!chat.send("Must wait"));
    chat.setProject(QUuid::createUuid(), {});
    chat.finishReply("Reply for the first chat");
    QVERIFY(chat.messages().isEmpty());
    chat.setProject(project, {});
    QVERIFY(chat.selectChat(first));
    QCOMPARE(chat.messages().last().toObject().value("text").toString(), QString("Reply for the first chat"));
}

void AiChatTest::deletingPendingChatDoesNotResurrectIt()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    QVERIFY(chat.send("Delete me"));
    const auto id = chat.currentChat();
    QVERIFY(chat.deleteChat());
    chat.finishReply("Late reply");
    QVERIFY(chat.chats().isEmpty());
    QVERIFY(!chat.selectChat(id));
    QVERIFY(!chat.hasPendingReply());
    QVERIFY(chat.messages().isEmpty());
}

void AiChatTest::failuresAndAvailability()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setBackendAvailable(true);
    QVERIFY(!chat.send("No project"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(false);
    QVERIFY(!chat.send("Offline"));
    chat.setBackendAvailable(true);
    QVERIFY(!chat.send("   \n"));
    QVERIFY(chat.send("Question"));
    QVERIFY(!chat.send("Duplicate"));
    chat.failReply("Connection lost");
    QCOMPARE(chat.messages().last().toObject().value("role").toString(), QString("error"));
    QVERIFY(!chat.hasPendingReply());
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("Try again"));
    QVERIFY(!requests.last().first().toString().contains("Connection lost"));
    chat.finishReply("Done");
    chat.finishReply("Unsolicited response");
    QCOMPARE(chat.messages().last().toObject().value("text").toString(), QString("Done"));
}

void AiChatTest::coexistsWithSessionStatistics()
{
    QTemporaryDir dir;
    const auto path = dir.filePath("sessions.db");
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", "statistics_test");
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec("CREATE TABLE sessions (uuid TEXT PRIMARY KEY, words INTEGER)"));
        QVERIFY(query.exec("INSERT INTO sessions VALUES ('existing-session', 42)"));
    }
    QSqlDatabase::removeDatabase("statistics_test");
    {
        Ui::AiChatSession chat(path);
        chat.setProject(QUuid::createUuid(), {});
        QVERIFY(chat.createChat());
    }
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", "statistics_test");
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec("SELECT words FROM sessions WHERE uuid = 'existing-session'"));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 42);
    }
    QSqlDatabase::removeDatabase("statistics_test");
}

void AiChatTest::reportsStorageFailure()
{
    Ui::AiChatSession chat("/nonexistent-directory/ai-test/sessions.db");
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    QSignalSpy errors(&chat, &Ui::AiChatSession::errorOccurred);
    QVERIFY(!chat.createChat());
    QCOMPARE(errors.size(), 1);
    QVERIFY(!chat.canSend());
}

void AiChatTest::timeoutConsumesLateReplies()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    QVERIFY(chat.send("Slow request"));
    auto timer = chat.findChild<QTimer*>("aiChatReplyTimeout");
    QVERIFY(timer);
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QVERIFY(!chat.hasPendingReply());
    QVERIFY(!chat.canSend());
    QVERIFY(!chat.beginLegacyRequest());
    QCOMPARE(chat.messages().last().toObject().value("role").toString(), QString("error"));
    QVERIFY(chat.finishReply("Late response that must not enter the editor"));
    QVERIFY(chat.canSend());
    QCOMPARE(chat.messages().last().toObject().value("role").toString(), QString("error"));
    QVERIFY(chat.send("New request"));
    chat.setBackendAvailable(false);
    chat.failReply("Disconnected");
    QVERIFY(chat.finishReply("Unsolicited response after disconnection"));
    QVERIFY(!chat.canSend());
    chat.setBackendAvailable(true);
    QVERIFY(chat.canSend());
}

void AiChatTest::legacyRequestsCannotOverlapChatRequests()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    QVERIFY(chat.beginLegacyRequest());
    QVERIFY(!chat.beginLegacyRequest());
    QVERIFY(!chat.send("Chat must wait for the editor"));
    QVERIFY(!chat.finishReply("Legacy result belongs to the editor"));
    QVERIFY(chat.send("Chat request"));
    QVERIFY(!chat.beginLegacyRequest());
    QVERIFY(chat.finishReply("Chat result"));
    QVERIFY(chat.beginLegacyRequest());
    chat.setBackendAvailable(false);
    chat.setBackendAvailable(true);
    QVERIFY(chat.canSend());
    QVERIFY(chat.finishReply("Unsolicited result must be ignored"));
}

void AiChatTest::changingAccountKeepsOnlyCurrentDocument()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), "first@example.com");
    chat.setBackendAvailable(true);
    chat.setDocument(QUuid::createUuid(), "Current draft", [] { return "CURRENT_CONTENT"; });
    QVERIFY(chat.send("PRIVATE_ACCOUNT_MESSAGE"));
    chat.finishReply("PRIVATE_ACCOUNT_REPLY");
    chat.setAccount("second@example.com");
    QVERIFY(chat.chats().isEmpty());
    QCOMPARE(chat.documentName(), QString("Current draft"));
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("New account question"));
    const auto prompt = requests.last().first().toString();
    QVERIFY(prompt.contains("CURRENT_CONTENT"));
    QVERIFY(!prompt.contains("PRIVATE_ACCOUNT_MESSAGE"));
    QVERIFY(!prompt.contains("PRIVATE_ACCOUNT_REPLY"));
}

void AiChatTest::renamesPersistAndSurviveFirstMessage()
{
    QTemporaryDir dir;
    const auto path = dir.filePath("sessions.db");
    const auto project = QUuid::createUuid();
    QString id;
    {
        // Emulate the schema shipped before rename support.
        auto db = QSqlDatabase::addDatabase("QSQLITE", "old-chat-schema");
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec("CREATE TABLE ai_chats (id TEXT PRIMARY KEY, project_uuid TEXT NOT NULL, "
                           "account_email TEXT NOT NULL, title TEXT NOT NULL, created_at TEXT NOT NULL, selected_at TEXT NOT NULL)"));
    }
    QSqlDatabase::removeDatabase("old-chat-schema");
    {
        Ui::AiChatSession chat(path);
        chat.setProject(project, {});
        chat.setBackendAvailable(true);
        QVERIFY(chat.createChat());
        id = chat.currentChat();
        QVERIFY(!chat.renameChat(" "));
        QVERIFY(!chat.renameChat(QString(161, 'x')));
        QVERIFY(chat.renameChat("  My   story  "));
        QVERIFY(chat.send("First message must not replace my name"));
        chat.finishReply("Reply");
        QCOMPARE(chat.chats().first().toObject().value("title").toString(), QString("My story"));
    }
    Ui::AiChatSession restored(path);
    restored.setProject(project, {});
    QCOMPARE(restored.currentChat(), id);
    QCOMPARE(restored.chats().first().toObject().value("title").toString(), QString("My story"));
    restored.setBackendAvailable(true);
    QVERIFY(restored.createChat());
    QVERIFY(restored.startTool("/expand An idea", "expand"));
    QCOMPARE(restored.chats().first().toObject().value("title").toString(), QString("/expand An idea"));
    restored.finishToolReply("expand", "An expanded idea");
}

void AiChatTest::toolRepliesKeepTheirOriginAndIgnoreStaleTargets()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    const auto project = QUuid::createUuid();
    const auto doc = QUuid::createUuid();
    QString content = "Original content";
    chat.setProject(project, {});
    chat.setBackendAvailable(true);
    chat.setDocument(doc, "Book / Draft", [&content] { return content; });
    QVERIFY(chat.startTool("/generate A scene", "generate"));
    const auto origin = chat.currentChat();
    QVERIFY(chat.toolTargetsCurrentDocument());
    QVERIFY(!chat.startTool("/expand", "expand"));
    QVERIFY(chat.beginLegacyRequest());
    QVERIFY(!chat.beginLegacyRequest());
    QVERIFY(!chat.finishToolReply("expand", "Wrong tool"));
    QVERIFY(chat.createChat());
    QVERIFY(chat.toolTargetsCurrentDocument());
    chat.setDocument(doc, "Book / Other draft", [&content] { return content; });
    QVERIFY(!chat.toolTargetsCurrentDocument());
    QVERIFY(chat.messages().last().toObject().value("text").toString().contains("Other draft"));
    QVERIFY(chat.finishToolReply("generate", "Result for the first chat"));
    QVERIFY(chat.selectChat(origin));
    const auto reply = chat.messages().at(chat.messages().size() - 2).toObject();
    QCOMPARE(reply.value("role").toString(), QString("assistant"));
    QVERIFY(reply.value("text").toString().startsWith("Result for the first chat"));
    QVERIFY(reply.value("text").toString().contains("not added"));
    QVERIFY(chat.startTool("/translate English", "translate-document"));
    QVERIFY(chat.toolTargetsCurrentDocument());
    content += " Edited while translating";
    QVERIFY(!chat.toolTargetsCurrentDocument());
    chat.finishToolReply("translate-document", "Translation");
    QVERIFY(chat.startTool("/generate Again", "generate"));
    QVERIFY(chat.deleteChat());
    QVERIFY(!chat.toolTargetsCurrentDocument());
    chat.finishToolReply("generate", "Late result");
    QVERIFY(!chat.selectChat(origin));
    QVERIFY(chat.canSend());
}

void AiChatTest::toolTimeoutAndMultipleResults()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setDocument(QUuid::createUuid(), "Character", [] { return "Content"; });
    chat.setBackendAvailable(true);
    QVERIFY(chat.startTool("/character --personal --image Hero", "generate", 2));
    QVERIFY(chat.finishToolReply("generate", "Character description"));
    QVERIFY(chat.hasPendingReply());
    QVERIFY(!chat.canSend());
    QVERIFY(chat.finishToolReply("generate", "Character image generated"));
    QVERIFY(chat.canSend());
    QVERIFY(chat.startTool("/generate Slow", "generate"));
    QVERIFY(QMetaObject::invokeMethod(chat.findChild<QTimer*>("aiChatReplyTimeout"), "timeout", Qt::DirectConnection));
    QVERIFY(!chat.toolTargetsCurrentDocument());
    QVERIFY(!chat.canSend());
    QVERIFY(chat.finishToolReply("generate", "Late reply"));
    QCOMPARE(chat.messages().last().toObject().value("role").toString(), QString("error"));
    QVERIFY(chat.canSend());
}

void AiChatTest::clearingChatKeepsNameAndDiscardsPendingReply()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    chat.setDocument(QUuid::createUuid(), "Document", [] { return "Text"; });
    QVERIFY(chat.createChat());
    const auto id = chat.currentChat();
    QVERIFY(chat.renameChat("My notes"));
    QVERIFY(chat.send("Old question"));
    QVERIFY(chat.clearChat());
    QCOMPARE(chat.currentChat(), id);
    QCOMPARE(chat.chats().first().toObject().value("title").toString(), QString("My notes"));
    QCOMPARE(chat.messages().size(), 1);
    QCOMPARE(chat.messages().first().toObject().value("role").toString(), QString("context"));
    QVERIFY(!chat.canSend());
    chat.finishReply("Late reply must not restore cleared messages");
    QCOMPARE(chat.messages().size(), 1);
    QVERIFY(chat.canSend());
    QVERIFY(chat.startTool("/generate More", "generate"));
    QVERIFY(chat.clearChat());
    QVERIFY(!chat.toolTargetsCurrentDocument());
    chat.finishToolReply("generate", "Late result");
    QCOMPARE(chat.messages().size(), 1);
}


void AiChatTest::projectCorpusFindsLateEpisodesAndScenes()
{
    Ui::AiProjectContext corpus;
    QVector<Ui::AiContextDocument> documents;
    const auto scene = QUuid::createUuid().toString();
    for (int i = 1; i <= 90; ++i) {
        const auto content = i == 90
            ? QString("<document><scene uuid=\"%1\"><heading><value>INT. ARCHIVE</value></heading>"
                      "<action><value>%2</value></action><action><value>Ксения спрятала завещание в сейфе.</value>"
                      "</action></scene><facts><occupation value=\"ASTRONOMER\"/><secret>HIDDEN_METADATA</secret></facts></document>")
                  .arg(scene, QString("Long scene text. ").repeated(3000))
            : QString("Ordinary episode %1. ").arg(i).repeated(1000);
        documents.append({ QUuid::createUuid().toString(), QString("Series / Episode %1 / Latest draft").arg(i), content });
    }
    corpus.resetDocuments(documents);
    for (const auto& document : documents) { corpus.updateDocument(document); }
    QCOMPARE(corpus.documentCount(), 90);
    QVERIFY(corpus.chunkCount() > 600); // Several megabytes, not just a catalog of empty episodes.
    QCOMPARE(corpus.catalog().value("documents").toArray().size(), 40);
    QCOMPARE(corpus.catalog(80).value("documents").toArray().size(), 10);
    auto results = corpus.search("завещание").value("results").toArray();
    QCOMPARE(results.size(), 1);
    const auto result = results.first().toObject();
    QCOMPARE(result.value("document").toString(), documents.last().id);
    QCOMPARE(result.value("scene").toString(), scene);
    QVERIFY(result.value("title").toString().contains("INT. ARCHIVE"));
    QVERIFY(result.value("text").toString().contains("сейфе"));
    QCOMPARE(corpus.source(result.value("source").toString()), result);
    QVERIFY(!corpus.search("ASTRONOMER").value("results").toArray().isEmpty());
    QVERIFY(!corpus.search("HIDDEN_METADATA").value("results").toArray().isEmpty());
    QCOMPARE(corpus.read(documents.last().id).value("results").toArray().size(), 6);
    QString reconstructed;
    for (int offset = 0; offset >= 0;) {
        const auto page = corpus.read(documents.last().id, offset);
        for (const auto& chunk : page.value("results").toArray()) { reconstructed += chunk.toObject().value("text").toString(); }
        offset = page.value("next_offset").toInt();
    }
    QVERIFY(reconstructed.contains("завещание"));
    documents.last().content = "Updated latest draft, no old secrets.";
    corpus.updateDocument(documents.last());
    QVERIFY(corpus.search("завещание").value("results").toArray().isEmpty());
    QVERIFY(corpus.source(result.value("source").toString()).isEmpty());
    documents.removeLast();
    corpus.resetDocuments(documents);
    QCOMPARE(corpus.documentCount(), 89);
    QVERIFY(corpus.search("Updated").value("results").toArray().isEmpty());
}

void AiChatTest::scopeAndSourcesSurviveRestart()
{
    QTemporaryDir dir;
    const auto project = QUuid::createUuid();
    const auto document = QUuid::createUuid();
    const auto scene = QUuid::createUuid();
    const Ui::AiContextDocument latest{ document.toString(), "Series / Episode 90 / Latest draft",
        QString("<text><scene uuid=\"%1\"><value>Final scene</value><value>LATEST_SECRET</value></scene></text>").arg(scene.toString()) };
    Ui::AiProjectContext corpus;
    corpus.resetDocuments({ latest }); corpus.updateDocument(latest);
    const auto source = corpus.search("LATEST_SECRET").value("results").toArray().first().toObject().value("source").toString();
    const QUrl url("starc-source:" + source);
    QString origin;
    {
        Ui::AiChatSession chat(dir.filePath("sessions.db"));
        chat.setProject(project, "author");
        chat.setBackendAvailable(true);
        chat.setDocument(QUuid::createUuid(), "Archived draft", [] { return "ARCHIVE_SECRET"; });
        chat.setProjectDocumentsProvider([latest](bool) { return QVector<Ui::AiContextDocument>{ latest }; });
        chat.setContextScope(Ui::AiChatSession::ContextScope::Project);
        QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
        QVERIFY(chat.send("Find LATEST_SECRET"));
        origin = chat.currentChat();
        QTRY_COMPARE(requests.size(), 1);
        const auto prompt = requests.last().first().toString();
        QVERIFY(prompt.contains("LATEST_SECRET"));
        QVERIFY(!prompt.contains("ARCHIVE_SECRET"));
        QVERIFY(prompt.size() < 65000);
        const auto count = chat.messages().size();
        chat.setDocument(QUuid::createUuid(), "Another document", [] { return "UNRELATED"; });
        QCOMPARE(chat.messages().size(), count); // Project context did not change.
        QVERIFY(chat.finishReply("The secret is here [[source:" + source + "]]."));
        QVERIFY(chat.messages().last().toObject().value("text").toString().contains(url.toString()));
        QSignalSpy navigation(&chat, &Ui::AiChatSession::sourceRequested);
        QVERIFY(chat.openSource(url));
        QCOMPARE(navigation.last().at(0).toUuid(), document);
        QCOMPARE(navigation.last().at(1).toUuid(), scene);
        QVERIFY(!chat.openSource(QUrl("https://example.com")));
        QVERIFY(!chat.openSource(QUrl("starc-source:000000000000000000000000")));
        QVERIFY(chat.createChat());
        QVERIFY(!chat.openSource(url));
        chat.setContextScope(Ui::AiChatSession::ContextScope::Document);
        QVERIFY(chat.selectChat(origin));
        QCOMPARE(chat.contextScope(), Ui::AiChatSession::ContextScope::Project);
    }
    Ui::AiChatSession restored(dir.filePath("sessions.db"));
    restored.setProject(project, "author");
    QCOMPARE(restored.contextScope(), Ui::AiChatSession::ContextScope::Project);
    QVERIFY(restored.openSource(url));
    restored.setAccount("other");
    QVERIFY(!restored.openSource(url));
    restored.setAccount("author");
    QVERIFY(restored.openSource(url));
    QVERIFY(restored.clearChat());
    QVERIFY(!restored.openSource(url));
}

void AiChatTest::projectPreparationWaitsForCloudAndCancels()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    const auto project = QUuid::createUuid();
    chat.setProject(project, {});
    chat.setBackendAvailable(true);
    QVector<Ui::AiContextDocument> documents;
    for (int i = 0; i < 7; ++i) {
        documents.append({ QUuid::createUuid().toString(), "Episode", "Cloud text", false });
    }
    int snapshots = 0;
    chat.setProjectDocumentsProvider([&documents, &snapshots](bool includeContent) {
        if (includeContent) { ++snapshots; }
        return documents;
    });
    chat.setContextScope(Ui::AiChatSession::ContextScope::Project);
    QSignalSpy downloads(&chat, &Ui::AiChatSession::projectDocumentRequested);
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("Question"));
    QTRY_COMPARE(downloads.size(), 4);
    QCOMPARE(requests.size(), 0);
    QTest::qWait(450);
    QCOMPARE(downloads.size(), 4); // Don't request the same missing documents repeatedly.
    QCOMPARE(snapshots, 0);
    for (auto& document : documents) { document.available = true; }
    QTRY_COMPARE(requests.size(), 1);
    QCOMPARE(snapshots, 1);
    chat.failReply("Test complete");
    for (auto& document : documents) { document.available = false; }
    QVERIFY(chat.send("Cancelled"));
    QTRY_COMPARE(downloads.size(), 8);
    QVERIFY(chat.clearChat());
    for (auto& document : documents) { document.available = true; }
    QTest::qWait(500);
    QCOMPARE(requests.size(), 1);
    QVERIFY(chat.canSend());
    for (auto& document : documents) { document.available = false; }
    QVERIFY(chat.send("Cloud timeout"));
    QTRY_COMPARE(downloads.size(), 12);
    QVERIFY(QMetaObject::invokeMethod(chat.findChild<QTimer*>("aiChatReplyTimeout"), "timeout", Qt::DirectConnection));
    QCOMPARE(chat.messages().last().toObject().value("role").toString(), QString("error"));
    QVERIFY(chat.canSend());
    QVERIFY(chat.send("Switch project before indexing"));
    chat.setProject(QUuid::createUuid(), {});
    QTest::qWait(50);
    QCOMPARE(requests.size(), 1);
    QVERIFY(chat.canSend());
}

void AiChatTest::retrievalKeepsOriginAndHasABudget()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    QVector<Ui::AiContextDocument> documents;
    for (int i = 1; i <= 90; ++i) {
        documents.append({ QUuid::createUuid().toString(), QString("Episode %1").arg(i),
                           i == 90 ? "RARE_DISCOVERY" : "Ordinary dialogue" });
    }
    chat.setProjectDocumentsProvider([documents](bool) { return documents; });
    chat.setContextScope(Ui::AiChatSession::ContextScope::Project);
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("Research the ending"));
    const auto origin = chat.currentChat();
    QTRY_COMPARE(requests.size(), 1);
    QVERIFY(chat.createChat());
    chat.finishReply(R"({"tool":"search","query":"RARE_DISCOVERY","notes":"Search episode endings"})");
    QCOMPARE(requests.size(), 2);
    QVERIFY(requests.last().first().toString().contains("RARE_DISCOVERY"));
    QVERIFY(!chat.messages().last().toObject().value("text").toString().contains("RARE_DISCOVERY"));
    Ui::AiProjectContext corpus;
    corpus.resetDocuments(documents);
    for (const auto& document : documents) { corpus.updateDocument(document); }
    const auto source = corpus.search("RARE_DISCOVERY").value("results").toArray().first().toObject().value("source").toString();
    chat.finishReply("An unsupported answer without citations.");
    QCOMPARE(requests.size(), 3); // One citation repair request.
    chat.finishReply("Episode 90 [[source:" + source + "]]");
    QVERIFY(chat.selectChat(origin));
    QVERIFY(chat.messages().last().toObject().value("text").toString().contains("starc-source:" + source));
    QVERIFY(chat.send("Keep searching"));
    QTRY_COMPARE(requests.size(), 4);
    for (int i = 0; i < 8; ++i) { chat.finishReply("```json\n{\"tool\":\"catalog\",\"offset\":40}\n```"); }
    QCOMPARE(requests.size(), 12);
    chat.finishReply("Still no citations");
    QCOMPARE(requests.size(), 13);
    chat.finishReply("```json\n{\"tool\":\"catalog\",\"offset\":80}\n```");
    QVERIFY(chat.canSend());
    QVERIFY(chat.messages().last().toObject().value("text").toString().contains("step limit"));
}


void AiChatTest::concatenatedRetrievalCommandsStayOutOfChat()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    const auto document = QUuid::createUuid();
    chat.setDocument(document, "Episode", [] { return QString("Scene text with important events. ").repeated(600); });
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("Собери синопсис серии."));
    const auto messageCount = chat.messages().size();
    auto malformedId = document.toString();
    malformedId.chop(1); // As in the reported response: the UUID loses its closing brace.
    const auto command = [&](int offset, const QString& notes) {
        return QString::fromUtf8(QJsonDocument(QJsonObject{
            { "tool", "read" }, { "document", malformedId }, { "offset", offset }, { "notes", notes }
        }).toJson(QJsonDocument::Compact));
    };
    const auto response = command(0, "A quoted \"word\" and {braces} in notes") + " "
        + command(5, "Continue reading") + " transport separator\n"
        + command(5, "Repeated command with different notes");
    QVERIFY(chat.finishReply(response));
    QCOMPARE(requests.size(), 2); // One transport request for the bounded batch.
    QCOMPARE(chat.messages().size(), messageCount);
    const auto prompt = requests.last().first().toString();
    QVERIFY(prompt.contains("\"offset\":0,\"tool\":\"read\""));
    QVERIFY(prompt.contains("\"offset\":5,\"tool\":\"read\""));
    QVERIFY(!prompt.contains("Unknown document"));
    QVERIFY(!prompt.contains("transport separator"));
    QVERIFY(!prompt.contains("Repeated command"));
    QVERIFY(prompt.size() < 65000);
    QVERIFY(chat.preparationStatus().contains("2 of 8"));
    chat.finishReply("Синопсис серии: герои находят важные сведения.");
    QCOMPARE(chat.messages().size(), messageCount + 1);
    QVERIFY(!chat.messages().last().toObject().value("text").toString().contains("tool"));
    QVERIFY(chat.canSend());

    // Concatenated/fenced commands must also remain hidden after the step budget.
    QVERIFY(chat.send("Read more"));
    for (int i = 0; i < 4; ++i) {
        chat.finishReply("```json\n[" + command(0, "") + ',' + command(5, "") + "]\n```");
    }
    QCOMPARE(requests.size(), 7);
    chat.finishReply(response);
    QCOMPARE(requests.size(), 7);
    QCOMPARE(chat.messages().last().toObject().value("role").toString(), QString("error"));
    QVERIFY(chat.messages().last().toObject().value("text").toString().contains("step limit"));
    QVERIFY(chat.canSend());
}

void AiChatTest::malformedRetrievalRepairsOnce()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setDocument(QUuid::createUuid(), "Document", [] { return "A story"; });
    chat.setBackendAvailable(true);
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("Summarize"));
    const auto count = chat.messages().size();
    const QString malformed = "```json\n{\"tool\":\"read\",\"document\":\"unfinished";
    chat.finishReply(malformed);
    QCOMPARE(requests.size(), 2);
    QCOMPARE(chat.messages().size(), count);
    QVERIFY(requests.last().first().toString().contains("could not be parsed"));
    chat.finishReply(malformed);
    QCOMPARE(requests.size(), 2);
    QCOMPARE(chat.messages().last().toObject().value("role").toString(), QString("error"));
    QVERIFY(!chat.messages().last().toObject().value("text").toString().contains("tool"));
    QVERIFY(chat.canSend());
    QVERIFY(chat.send("Try again"));
    chat.finishReply(malformed);
    QCOMPARE(requests.size(), 4); // Repair budget resets for the new question.
    chat.finishReply("A normal answer with JSON data: {\"theme\":\"hope\"}");
    QCOMPARE(requests.size(), 4);
    QVERIFY(chat.messages().last().toObject().value("text").toString().contains("hope"));
}

void AiChatTest::documentIdsRecoverOnlyKnownUuids()
{
    Ui::AiProjectContext corpus;
    const auto uuid = QUuid::createUuid();
    const Ui::AiContextDocument document{ uuid.toString(), "Episode", "Searchable evidence" };
    corpus.resetDocuments({ document }); corpus.updateDocument(document);
    const auto expected = corpus.read(uuid.toString());
    auto missingBrace = uuid.toString(); missingBrace.chop(1);
    QCOMPARE(corpus.read(missingBrace), expected);
    QCOMPARE(corpus.read(uuid.toString(QUuid::WithoutBraces).toUpper()), expected);
    QCOMPARE(corpus.search("evidence", 0, missingBrace), corpus.search("evidence", 0, uuid.toString()));
    QVERIFY(corpus.read(QUuid::createUuid().toString()).contains("error"));
    QVERIFY(corpus.search("evidence", 0, "invalid-id").contains("error"));
}


void AiChatTest::completeEpisodeStaysInContext()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    const auto document = QUuid::createUuid();
    QString content = "<document>";
    // Reproduce the report's 45 chunks and approximately 48k characters of text.
    for (int i = 0; i < 45; ++i) {
        content += QString("<scene uuid=\"%1\"><v>Scene %2</v><v>%3 MARKER_%2_END</v></scene>")
            .arg(QUuid::createUuid().toString()).arg(i).arg(QString::fromUtf8("Важное событие в истории. ").repeated(44));
    }
    content += "</document>";
    chat.setDocument(document, "Episode / Screenplay / Latest draft", [content] { return content; });
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("Собери синопсис серии."));
    QCOMPARE(requests.size(), 1);
    auto prompt = requests.last().first().toString();
    QVERIFY(prompt.contains("COMPLETE CURRENT DOCUMENT"));
    QVERIFY(prompt.contains("\"total_chunks\":45"));
    QVERIFY(prompt.contains("\"chunks_supplied\":45"));
    QVERIFY(prompt.contains("\"all_chunks_supplied\":true"));
    QVERIFY(prompt.contains("MARKER_0_END"));
    QVERIFY(prompt.contains("MARKER_22_END"));
    QVERIFY(prompt.contains("MARKER_44_END"));
    QVERIFY(prompt.size() < 96000);
    // If the model still asks for pages, no scene is evicted and no source bundle
    // is duplicated. Even returning to the beginning retains the middle and end.
    for (int offset : { 6, 12, 18, 24, 30, 36, 42, 0 }) {
        chat.finishReply(QString::fromUtf8(QJsonDocument(QJsonObject{
            { "tool", "read" }, { "document", document.toString() }, { "offset", offset }
        }).toJson(QJsonDocument::Compact)));
        prompt = requests.last().first().toString();
        QCOMPARE(prompt.count("MARKER_0_END"), 1);
        QCOMPARE(prompt.count("MARKER_22_END"), 1);
        QCOMPARE(prompt.count("MARKER_44_END"), 1);
        QVERIFY(prompt.size() < 96000);
    }
    chat.finishReply("A synopsis covering the opening, middle and ending.");
    QVERIFY(chat.canSend());
    QCOMPARE(chat.messages().last().toObject().value("role").toString(), QString("assistant"));
}

void AiChatTest::pagedResearchRetainsFindingsAndCoverage()
{
    QTemporaryDir dir;
    Ui::AiChatSession chat(dir.filePath("sessions.db"));
    chat.setProject(QUuid::createUuid(), {});
    chat.setBackendAvailable(true);
    const auto document = QUuid::createUuid();
    QString content = "<document>";
    for (int i = 0; i < 54; ++i) {
        content += QString("<scene uuid=\"%1\"><v>Scene %2</v><v>%3</v></scene>")
            .arg(QUuid::createUuid().toString()).arg(i).arg(QString::fromUtf8("События большого документа. ").repeated(70));
    }
    content += "</document>";
    chat.setDocument(document, "Long document", [content] { return content; });
    QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
    QVERIFY(chat.send("Обсуди всю историю"));
    QVERIFY(!requests.last().first().toString().contains("COMPLETE CURRENT DOCUMENT"));
    for (int step = 1; step <= 8; ++step) {
        chat.finishReply(QString::fromUtf8(QJsonDocument(QJsonObject{
            { "tool", "read" }, { "document", document.toString() }, { "offset", step * 6 },
            { "notes", QString("FACT_STEP_%1: a decision and its consequences.").arg(step) }
        }).toJson(QJsonDocument::Compact)));
        const auto prompt = requests.last().first().toString();
        for (int previous = 1; previous <= step; ++previous) {
            QVERIFY(prompt.contains(QString("FACT_STEP_%1:").arg(previous)));
        }
        QVERIFY(prompt.contains(QString("\"chunks_supplied\":%1").arg((step + 1) * 6)));
        QVERIFY(prompt.size() < 96000);
    }
    const auto prompt = requests.last().first().toString();
    QVERIFY(prompt.contains("\"all_chunks_supplied\":true"));
    QVERIFY(prompt.contains("\"complete_text_in_prompt\":false"));
    chat.finishReply("Synthesis from the retained findings and final scenes.");
    QVERIFY(chat.canSend());
}


void AiChatTest::chatOnlyContextNeverReadsDocuments()
{
    QTemporaryDir dir;
    const auto project = QUuid::createUuid();
    const auto path = dir.filePath("sessions.db");
    QString chatOnly;
    QString documentChat;
    {
        Ui::AiChatSession chat(path);
        chat.setProject(project, "author");
        chat.setBackendAvailable(true);
        int documentReads = 0, projectReads = 0;
        chat.setDocument(QUuid::createUuid(), "PRIVATE_DOCUMENT_TITLE", [&documentReads] {
            ++documentReads; return "PRIVATE_DOCUMENT_CONTENT";
        });
        chat.setProjectDocumentsProvider([&projectReads](bool) {
            ++projectReads; return QVector<Ui::AiContextDocument>{};
        });
        chat.setContextScope(Ui::AiChatSession::ContextScope::None);
        QSignalSpy requests(&chat, &Ui::AiChatSession::replyRequested);
        QSignalSpy downloads(&chat, &Ui::AiChatSession::projectDocumentRequested);
        QVERIFY(chat.send("Let's discuss MY_IDEA"));
        chatOnly = chat.currentChat();
        QCOMPARE(requests.size(), 1);
        const auto prompt = requests.last().first().toString();
        QVERIFY(prompt.contains("MY_IDEA"));
        QVERIFY(prompt.contains("chat history only"));
        QVERIFY(!prompt.contains("PRIVATE_DOCUMENT"));
        QVERIFY(!prompt.contains("PROJECT CATALOG"));
        QCOMPARE(documentReads, 0);
        QCOMPARE(projectReads, 0);
        QCOMPARE(downloads.size(), 0);
        QVERIFY(chat.messages().last().toObject().value("document").toString().isEmpty());
        chat.finishReply("A useful IDEA_FROM_HISTORY");
        const auto count = chat.messages().size();
        chat.setDocument(QUuid::createUuid(), "OTHER_PRIVATE_TITLE", [&documentReads] {
            ++documentReads; return "OTHER_PRIVATE_CONTENT";
        });
        QCOMPARE(chat.messages().size(), count); // No spurious context-change notice.
        QVERIFY(chat.send("Continue"));
        QVERIFY(QString::fromUtf8(QJsonDocument(chat.requestPayload(requests.last().first().toString())).toJson()).contains("IDEA_FROM_HISTORY"));
        QVERIFY(!requests.last().first().toString().contains("OTHER_PRIVATE"));
        QCOMPARE(documentReads, 0);
        chat.finishReply("More ideas");
        QVERIFY(chat.createChat());
        documentChat = chat.currentChat();
        chat.setContextScope(Ui::AiChatSession::ContextScope::Document);
        QVERIFY(chat.send("Discuss the document"));
        QVERIFY(requests.last().first().toString().contains("OTHER_PRIVATE_CONTENT"));
        QVERIFY(documentReads > 0);
        chat.finishReply("Document answer");
        QVERIFY(chat.selectChat(chatOnly));
        QCOMPARE(chat.contextScope(), Ui::AiChatSession::ContextScope::None);
    }
    Ui::AiChatSession restored(path);
    restored.setProject(project, "author");
    QCOMPARE(restored.currentChat(), chatOnly);
    QCOMPARE(restored.contextScope(), Ui::AiChatSession::ContextScope::None);
    QVERIFY(restored.selectChat(documentChat));
    QCOMPARE(restored.contextScope(), Ui::AiChatSession::ContextScope::Document);
    QVERIFY(restored.selectChat(chatOnly));
    restored.setProject(QUuid::createUuid(), "author");
    QCOMPARE(restored.contextScope(), Ui::AiChatSession::ContextScope::Document);
    restored.setProject(project, "author");
    QCOMPARE(restored.contextScope(), Ui::AiChatSession::ContextScope::None);
}


void AiChatTest::sceneCitationsUseEditorNumbersAndPersistTooltip()
{
    QTemporaryDir dir;
    const auto project = QUuid::createUuid();
    const auto document = QUuid::createUuid();
    const auto scene = QUuid::createUuid();
    const QString title = "Series \"A\" / Episode / Draft";
    const QString content = QString("<document><scene uuid=\"%1\"><number value=\"7\" custom=\"true\"/>"
                                    "<v>INT. ROOM</v><v>Evidence</v></scene></document>").arg(scene.toString());
    Ui::AiProjectContext corpus;
    const Ui::AiContextDocument input{ document.toString(), title, content };
    corpus.resetDocuments({ input }); corpus.updateDocument(input);
    const auto result = corpus.search("Evidence").value("results").toArray().first().toObject();
    QCOMPARE(result.value("number").toString(), QString("7"));
    const auto source = result.value("source").toString();
    QString saved;
    {
        Ui::AiChatSession chat(dir.filePath("sessions.db"));
        chat.setProject(project, {});
        chat.setBackendAvailable(true);
        chat.setDocument(document, title, [content] { return content; });
        bool correctTarget = false;
        chat.setSourceNumberProvider([&](const QUuid& p, const QUuid& d, const QUuid& s) {
            correctTarget = p == project && d == document && s == scene;
            return QString("19B");
        });
        QVERIFY(chat.send("Find evidence"));
        chat.finishReply("Evidence [[source:" + source + "]].");
        QVERIFY(correctTarget);
        saved = chat.messages().last().toObject().value("text").toString();
        QVERIFY(saved.contains("[\\[19B\\]](starc-source:" + source));
        QVERIFY(saved.contains("Series \\\"A\\\" / Episode / Draft / INT. ROOM"));
        chat.setSourceNumberProvider({});
        QVERIFY(chat.send("Again"));
        chat.finishReply("Evidence [[source:" + source + "]].");
        QVERIFY(chat.messages().last().toObject().value("text").toString().contains("[\\[7\\]]"));
    }
    Ui::AiChatSession restored(dir.filePath("sessions.db"));
    restored.setProject(project, {});
    QVERIFY(restored.messages().at(2).toObject().value("text").toString() == saved);
    QSignalSpy navigation(&restored, &Ui::AiChatSession::sourceRequested);
    QVERIFY(restored.openSource(QUrl("starc-source:" + source)));
    QCOMPARE(navigation.last().at(1).toUuid(), scene);
}

QTEST_GUILESS_MAIN(AiChatTest)
#include "tst_ai_chat.moc"
