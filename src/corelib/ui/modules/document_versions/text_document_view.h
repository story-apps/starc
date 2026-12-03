#pragma once

#include <domain/starcloud_api.h>
#include <interfaces/ui/i_document_versions_view.h>
#include <ui/widgets/widget/widget.h>

class QAction;
class FloatingToolBar;
class ScalableWrapper;
class Splitter;
class StackWidget;
class TabBar;

namespace ManagementLayer {
enum class DocumentEditingMode;
}

namespace Ui {

class CORE_LIBRARY_EXPORT TextDocumentView : public Widget, public IDocumentVersionsView
{
    Q_OBJECT

public:
    explicit TextDocumentView(QWidget* _parent = nullptr);
    ~TextDocumentView() override;

    void configureDocumentVersions(bool _available,
                                   const CreateVersionModel& _createModel) override;
    HistoricalDocumentView historicalDocumentView() const override;

public slots:
    void setDocumentVersions(const QUuid& _documentUuid,
                             const QVector<Domain::DocumentVersionInfo>& _versions, bool _success);
    void setDocumentVersion(qint64 _versionId, const QUuid& _documentUuid,
                            const QByteArray& _content, bool _success);

signals:
    void documentVersionsRequested(const QUuid& _documentUuid);
    void documentVersionRequested(qint64 _versionId, const QUuid& _documentUuid);
    void historicalViewChanged();
    void documentVersionsVisibilityChanged();

protected:
    QAction* showDocumentVersionsAction() const;
    bool documentVersionsVisible() const;
    int documentVersionsTabIndex() const;

    QWidget* initializeDocumentVersions(ScalableWrapper* _wrapper, FloatingToolBar* _toolbar,
                                        Splitter* _splitter = nullptr, TabBar* _tabs = nullptr,
                                        StackWidget* _sidebar = nullptr);
    void setDocumentVersionsModel(BusinessLayer::TextModel* _model);
    ManagementLayer::DocumentEditingMode versionAwareEditingMode(
        ManagementLayer::DocumentEditingMode _mode);

    virtual TextDocumentView* createVersionEditor() const = 0;
    virtual void setVersionEditorModel(BusinessLayer::TextModel* _model) = 0;
    virtual QModelIndex historicalCursorIndex() const;

    void updateTranslations() override;
    void designSystemChangeEvent(DesignSystemChangeEvent* _event) override;

private:
    void selectVersion(const QModelIndex& _index);
    void closeHistoricalVersion();

private:
    class Implementation;
    QScopedPointer<Implementation> d;
};

} // namespace Ui
