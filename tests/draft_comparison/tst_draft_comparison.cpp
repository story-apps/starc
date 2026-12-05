#include <business_layer/model/simple_text/simple_text_model.h>
#include <business_layer/model/structure/structure_model.h>
#include <business_layer/model/structure/structure_model_item.h>
#include <business_layer/model/text/text_model_group_item.h>
#include <business_layer/model/text/text_model_text_item.h>
#include <business_layer/templates/text_template.h>
#include <domain/document_object.h>
#include <domain/objects_builder.h>
#include <interfaces/management_layer/i_document_manager.h>
#include <management_layer/content/project/project_models_facade.h>
#include <management_layer/plugins/simple_text/simple_text_view.h>
#include <management_layer/plugins/simple_text/text/simple_text_edit.h>
#include <management_layer/plugins/simple_text_structure/simple_text_structure_manager.h>
#include <ui/modules/bookmarks/bookmarks_model.h>
#include <ui/modules/bookmarks/bookmarks_view.h>
#include <ui/modules/comments/comments_model.h>
#include <ui/modules/comments/comments_view.h>
#include <ui/project/create_draft_dialog.h>
#include <ui/project/project_view.h>
#include <ui/widgets/floating_tool_bar/temporary_document_toolbar.h>
#include <ui/widgets/text_edit/scalable_wrapper/scalable_wrapper.h>
#include <ui/widgets/text_field/text_field.h>
#include <ui/widgets/tree/tree.h>

#include <QAbstractProxyModel>
#include <QAction>
#include <QGraphicsProxyWidget>
#include <QLoggingCategory>
#include <QtTest>

#include <memory>

using namespace BusinessLayer;

namespace {
std::unique_ptr<Domain::DocumentObject> makeDocument()
{
    return std::unique_ptr<Domain::DocumentObject>(Domain::ObjectsBuilder::createDocument(
        {}, QUuid::createUuid(), Domain::DocumentObjectType::SimpleText, QByteArray(""), {}));
}

Ui::SimpleTextEdit* textEdit(Ui::SimpleTextView* view)
{
    const auto wrapper = view->findChild<ScalableWrapper*>();
    for (auto item : wrapper->scene()->items()) {
        if (auto proxy = qgraphicsitem_cast<QGraphicsProxyWidget*>(item)) {
            if (auto editor = qobject_cast<Ui::SimpleTextEdit*>(proxy->widget())) {
                return editor;
            }
        }
    }
    return nullptr;
}

void appendText(SimpleTextModel& model, const QString& text)
{
    auto item = model.createTextItem();
    item->setParagraphType(TextParagraphType::Text);
    item->setText(text);
    model.appendItem(item);
    model.saveChanges();
}
} // namespace

class DraftComparisonTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QLoggingCategory::setFilterRules("*.debug=false");
        qRegisterMetaType<Domain::DocumentObjectType>("Domain::DocumentObjectType");
        qRegisterMetaType<BusinessLayer::AbstractModel*>("BusinessLayer::AbstractModel*");
    }

    void temporaryModelDoesNotChangeProject()
    {
        auto data = makeDocument();
        SimpleTextModel source;
        source.setDocument(data.get());
        appendText(source, QStringLiteral("Original draft"));
        const auto original = data->content();
        auto pending = source.createTextItem();
        pending->setParagraphType(TextParagraphType::Text);
        pending->setText("Pending edit");
        source.appendItem(pending);
        const auto snapshot = source.toXml();
        QVERIFY(snapshot != original);
        QSignalSpy writes(&source, &AbstractModel::contentsChanged);
        StructureModel structure;
        ManagementLayer::ProjectModelsFacade facade(&structure, nullptr, nullptr);
        QSignalSpy changes(&facade, &ManagementLayer::ProjectModelsFacade::modelContentChanged);
        QSignalSpy rows(&structure, &StructureModel::rowsInserted);
        const auto sourceRows = source.rowCount();
        std::unique_ptr<TextModel> comparison(
            facade.createTemporaryTextModel(&source, snapshot));
        QVERIFY(comparison != nullptr);
        QVERIFY(comparison->document()->uuid() != data->uuid());
        QVERIFY(comparison->toXml().contains("Pending edit"));
        comparison->compareWith(QByteArray(snapshot).replace("Original draft", "Changed draft"),
                                "Draft A", "Draft B");
        CommentsModel comments;
        comments.setTextModel(comparison.get());
        bool addition = false;
        bool removal = false;
        for (int row = 0; row < comments.rowCount(); ++row) {
            const auto index = comments.index(row, 0);
            addition |= index.data(CommentsModel::ReviewMarkIsAdditionRole).toBool();
            removal |= index.data(CommentsModel::ReviewMarkIsRemovalRole).toBool();
        }
        QVERIFY(addition);
        QVERIFY(removal);
        comparison->saveChanges();
        QCOMPARE(data->content(), original);
        QCOMPARE(source.rowCount(), sourceRows);
        QCOMPARE(source.toXml(), snapshot);
        QCOMPARE(writes.count(), 0);
        QVERIFY(facade.loadedModels().isEmpty());
        QVERIFY(facade.loadedDocuments().isEmpty());
        QCOMPARE(changes.count(), 0);
        QCOMPARE(rows.count(), 0);
    }

    void comparisonDraftNameDialog_data()
    {
        QTest::addColumn<QString>("input");
        QTest::addColumn<bool>("cancel");
        QTest::newRow("default name") << QString() << false;
        QTest::newRow("custom name") << QString("  Revised scene  ") << false;
        QTest::newRow("cancel") << QString("Discarded name") << true;
    }

    void comparisonDraftNameDialog()
    {
        QFETCH(QString, input);
        QFETCH(bool, cancel);
        QWidget parent;
        Ui::CreateDraftDialog dialog(&parent);
        const QString defaultName = "Draft A vs Draft B";
        dialog.setSnapshotName(defaultName);
        TextField* name = nullptr;
        for (auto field : dialog.findChildren<TextField*>()) {
            if (field->text() == defaultName) {
                name = field;
            }
        }
        QVERIFY(name);
        parent.show();
        dialog.showDialog();
        QTRY_VERIFY(name->hasFocus());
        QCOMPARE(name->textCursor().selectedText(), defaultName);
        QSignalSpy saved(&dialog, &Ui::CreateDraftDialog::savePressed);
        if (!input.isNull()) {
            name->setText("   ");
            QTest::keyClick(name, Qt::Key_Return);
            QCOMPARE(saved.count(), 0);
            name->setText(input);
        }
        if (cancel) {
            QTest::keyClick(name, Qt::Key_Escape);
            QTRY_VERIFY(!dialog.isVisible());
            QCOMPARE(saved.count(), 0);
        } else {
            QTest::keyClick(name, Qt::Key_Return);
            QCOMPARE(saved.count(), 1);
            QCOMPARE(saved.takeFirst().first().toString(),
                     input.isNull() ? defaultName : input.trimmed());
        }
    }

    void savedComparisonBecomesTheEditableWorkingDraft()
    {
        auto sourceData = makeDocument();
        SimpleTextModel source;
        source.setDocument(sourceData.get());
        appendText(source, "Original draft");
        const auto original = sourceData->content();
        auto structureData = makeDocument();
        structureData->setType(Domain::DocumentObjectType::Structure);
        StructureModel structure;
        structure.setDocument(structureData.get());
        const auto hostIndex = structure.addDocument(Domain::DocumentObjectType::SimpleText,
                                                     "Document", {}, original);
        auto host = structure.itemForIndex(hostIndex);
        sourceData->setUuid(host->uuid());
        structure.addItemDraft(host, "Older draft", {}, false, original, false);
        structure.addItemDraft(host, "Locked draft", {}, true, original, false);
        structure.addItemDraft(host, "Legacy comparison", {}, true, original, true);
        const auto previousDrafts = host->drafts();
        const auto mainDraftName = host->draftName();
        const auto hostUuid = host->uuid();

        ManagementLayer::ProjectModelsFacade facade(&structure, nullptr, nullptr);
        std::unique_ptr<TextModel> comparison(
            facade.createTemporaryTextModel(&source, source.toXml()));
        comparison->compareWith(QByteArray(original).replace("Original draft", "Changed draft"),
                                "Draft A", "Draft B");
        const auto content = comparison->toXml();
        auto pending = source.createTextItem();
        pending->setParagraphType(TextParagraphType::Text);
        pending->setText("Unsaved work");
        source.appendItem(pending);
        const auto previousContent = source.toXml();
        QCOMPARE(sourceData->content(), original);
        QSignalSpy documentsAdded(&structure, &StructureModel::documentAdded);
        const QString name = "Reviewed version";
        facade.createCurrentDraft(host, &source, name, {}, content, false);
        QCOMPARE(documentsAdded.count(), 1);
        const auto archived = documentsAdded.takeFirst();
        QCOMPARE(archived.last().toByteArray(), previousContent);
        QCOMPARE(host->draftName(), name);
        QCOMPARE(host->drafts().size(), previousDrafts.size() + 1);
        QCOMPARE(host->drafts().first()->name(), mainDraftName);
        QCOMPARE(host->drafts().first()->uuid(), archived.first().toUuid());
        QCOMPARE(host->drafts().mid(1), previousDrafts);
        QCOMPARE(sourceData->content(), content);
        structure.saveChanges();
        StructureModel reopened;
        reopened.setDocument(structureData.get());
        const auto restored = reopened.itemForUuid(hostUuid);
        QCOMPARE(restored->draftName(), name);
        QCOMPARE(restored->drafts().first()->uuid(), archived.first().toUuid());
        QVERIFY(!restored->isReadOnly());
        QVERIFY(!restored->isComparison());
        SimpleTextModel savedModel;
        savedModel.setDocument(sourceData.get());
        CommentsModel savedComments;
        savedComments.setTextModel(&savedModel);
        QVERIFY(savedComments.rowCount() > 0);
        Ui::SimpleTextView savedView;
        savedView.setModel(&savedModel);
        savedView.setEditingMode(ManagementLayer::DocumentEditingMode::Edit);
        auto editor = textEdit(&savedView);
        QVERIFY(editor);
        QVERIFY(!editor->isReadOnly());
        const auto before = editor->toPlainText();
        QTest::keyClicks(editor, "Editable ");
        QVERIFY(editor->toPlainText() != before);
    }

    void comparisonIsReadOnlyAndBackRestoresDraft()
    {
        auto data = makeDocument();
        SimpleTextModel source;
        source.setDocument(data.get());
        for (int i = 0; i < 60; ++i) {
            appendText(source, QString("Original paragraph %1").arg(i));
        }
        StructureModel structure;
        ManagementLayer::ProjectModelsFacade facade(&structure, nullptr, nullptr);
        Ui::ProjectView project;
        project.resize(1100, 800);
        auto original = new Ui::SimpleTextView;
        original->setModel(&source);
        project.showEditor(original);
        project.show();
        QTest::qWait(350);
        original->setCursorPosition(500);
        original->setVerticalScroll(200);
        const auto cursor = original->cursorPosition();
        const auto scroll = original->verticalScroll();
        const auto content = data->content();

        auto model = facade.createTemporaryTextModel(&source, source.toXml());
        model->compareWith(
            QByteArray(content).replace("Original paragraph 10", "Changed paragraph 10"), "Draft A",
            "Draft B");
        auto comparison = new Ui::SimpleTextView;
        comparison->setModel(qobject_cast<SimpleTextModel*>(model));
        model->setParent(comparison);
        QPointer<TextModel> guardedModel(model);
        QPointer<Ui::SimpleTextView> guardedView(comparison);
        QAction save;
        comparison->showTemporaryDocument("Draft A vs Draft B", { &save },
                                          [&project] { project.closeTemporaryEditor(); });
        project.showTemporaryEditor(comparison);
        QTest::qWait(350);
        QCOMPARE(project.currentEditor(), comparison);
        auto editor = textEdit(comparison);
        QVERIFY(editor != nullptr);
        QVERIFY(editor->isReadOnly());
        comparison->setEditingMode(ManagementLayer::DocumentEditingMode::Edit);
        QVERIFY(editor->isReadOnly());
        auto comments = comparison->findChild<Ui::CommentsView*>();
        QVERIFY(comments != nullptr);
        QVERIFY(comments->isReadOnly());
        QTRY_VERIFY(comments->isVisible());
        const auto commentModel = comparison->findChild<CommentsModel*>();
        QVERIFY(commentModel != nullptr);
        QVERIFY(commentModel->rowCount() > 0);
        const auto beforeTyping = editor->toPlainText();
        QTest::keyClicks(editor, "must not be inserted");
        QCOMPARE(editor->toPlainText(), beforeTyping);
        auto toolbar = comparison->findChild<Ui::TemporaryDocumentToolbar*>();
        QVERIFY(toolbar != nullptr);
        QVERIFY(toolbar->isVisible());
        QCOMPARE(toolbar->actions().at(1)->toolTip(), QString("Draft A vs Draft B"));
        QSignalSpy saveRequested(&save, &QAction::triggered);
        QCOMPARE(toolbar->actions().last(), &save);
        toolbar->actions().last()->trigger();
        QCOMPARE(saveRequested.count(), 1);
        QCOMPARE(project.currentEditor(), comparison);
        QVERIFY(editor->isReadOnly());
        toolbar->actions().first()->trigger();
        QCOMPARE(project.currentEditor(), original);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(guardedModel.isNull());
        QVERIFY(guardedView.isNull());
        // Exercise resizing during the outgoing comparison animation after its deletion.
        project.resize(1000, 750);
        QTest::qWait(350);
        QCOMPARE(original->cursorPosition(), cursor);
        QCOMPARE(original->verticalScroll(), scroll);
        QCOMPARE(data->content(), content);
    }

    void snapshotPanelsFollowOnlyTheTemporaryDocument()
    {
        auto data = makeDocument();
        SimpleTextModel source;
        source.setDocument(data.get());
        appendText(source, "Current draft");
        const auto persisted = data->content();
        QSignalSpy writes(&source, &AbstractModel::contentsChanged);

        auto historyData = makeDocument();
        SimpleTextModel history;
        history.setDocument(historyData.get());
        auto chapter = history.createGroupItem(TextGroupType::Chapter1);
        history.appendItem(chapter);
        auto heading = history.createTextItem();
        heading->setParagraphType(TextParagraphType::ChapterHeading1);
        heading->setText("Historical chapter");
        history.appendItem(heading, chapter);
        auto paragraph = history.createTextItem();
        paragraph->setParagraphType(TextParagraphType::Text);
        paragraph->setText("A bookmarked passage");
        paragraph->setBookmark({ Qt::blue, "Historical bookmark" });
        TextModelTextItem::ReviewMark mark;
        mark.length = 5;
        mark.backgroundColor = Qt::yellow;
        mark.comments.append({ "Reader", {}, {}, "Historical comment" });
        paragraph->setReviewMarks(QVector<TextModelTextItem::ReviewMark>{ mark });
        history.appendItem(paragraph, chapter);

        StructureModel structure;
        ManagementLayer::ProjectModelsFacade facade(&structure, nullptr, nullptr);
        Ui::ProjectView pane;
        auto original = new Ui::SimpleTextView;
        original->setModel(&source);
        pane.showEditor(original);
        const auto cursor = original->cursorPosition();
        auto model = facade.createTemporaryTextModel(&source, history.toXml());
        auto editor = new Ui::SimpleTextView;
        editor->setModel(qobject_cast<SimpleTextModel*>(model));
        model->setParent(editor);
        ManagementLayer::SimpleTextStructureManager factory;
        factory.view()->asQWidget()->setParent(&pane);
        auto outline = factory.createTemporaryNavigator(model, editor)->asQWidget();
        editor->showTemporaryDocument("Historical version", {},
                                      [&pane] { pane.closeTemporaryEditor(); });
        pane.showTemporaryEditor(editor, outline);
        QPointer<QWidget> guardedOutline(outline);
        auto tree = outline->findChild<Tree*>();
        QVERIFY(tree);
        QCOMPARE(tree->contextMenuPolicy(), Qt::NoContextMenu);
        auto proxy = qobject_cast<QAbstractProxyModel*>(tree->model());
        QVERIFY(proxy);
        QCOMPARE(proxy->sourceModel(), model);
        QCOMPARE(proxy->rowCount(), 1);
        auto bookmarks = editor->findChild<BookmarksModel*>();
        auto comments = editor->findChild<CommentsModel*>();
        QVERIFY(bookmarks);
        QVERIFY(comments);
        QCOMPARE(bookmarks->rowCount(), 1);
        QCOMPARE(comments->rowCount(), 1);
        const auto passage = bookmarks->mapToModel(bookmarks->index(0, 0));
        QCOMPARE(passage.model(), model);
        QCOMPARE(comments->mapToModel(comments->index(0, 0)).index, passage);
        editor->setCurrentModelIndex(passage);
        tree->clicked(proxy->index(0, 0), true);
        QCOMPARE(editor->currentModelIndex(), model->index(0, 0, passage.parent()));
        editor->findChild<Ui::BookmarksView*>()->bookmarkSelected(bookmarks->index(0, 0));
        QCOMPARE(editor->currentModelIndex(), passage);
        editor->setCursorPosition(0);
        editor->findChild<Ui::CommentsView*>()->commentSelected(comments->index(0, 0));
        QCOMPARE(editor->currentModelIndex(), passage);
        QCOMPARE(tree->currentIndex(), proxy->index(0, 0));
        pane.closeTemporaryEditor();
        QCOMPARE(pane.currentEditor(), original);
        QCOMPARE(original->cursorPosition(), cursor);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(guardedOutline.isNull());
        QCOMPARE(source.toXml(), persisted);
        QCOMPARE(data->content(), persisted);
        QCOMPARE(writes.count(), 0);
        QVERIFY(facade.loadedDocuments().isEmpty());
    }

    void navigationAndRepeatedComparisonReleaseTemporaryViews()
    {
        Ui::ProjectView left;
        Ui::ProjectView right;
        auto original = new QWidget;
        auto otherOriginal = new QWidget;
        left.showEditor(original);
        right.showEditor(otherOriginal);
        QPointer<QWidget> first = new QWidget;
        QPointer<QWidget> second = new QWidget;
        QPointer<QWidget> other = new QWidget;
        left.showTemporaryEditor(first);
        right.showTemporaryEditor(other);
        left.showTemporaryEditor(second);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(first.isNull());
        QCOMPARE(left.temporaryEditor(), second.data());
        QCOMPARE(right.temporaryEditor(), other.data());
        left.closeTemporaryEditor();
        QCOMPARE(left.currentEditor(), original);
        QCOMPARE(right.currentEditor(), other.data());
        right.showDefaultPage();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(second.isNull());
        QVERIFY(other.isNull());
        QVERIFY(right.temporaryEditor() == nullptr);
        right.showEditor(otherOriginal);
        QPointer<QWidget> temporary = new QWidget;
        right.showTemporaryEditor(temporary);
        auto nextDocument = new QWidget;
        right.showEditor(nextDocument);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(temporary.isNull());
        QCOMPARE(right.currentEditor(), nextDocument);
    }
};

QTEST_MAIN(DraftComparisonTest)
#include "tst_draft_comparison.moc"
