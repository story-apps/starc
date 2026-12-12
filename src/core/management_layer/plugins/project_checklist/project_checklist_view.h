#pragma once

#include <interfaces/ui/i_document_view.h>
#include <ui/widgets/widget/widget.h>

namespace BusinessLayer {
class ProjectInformationModel;
}

namespace Ui {

class ProjectChecklistView : public Widget, public IDocumentView
{
    Q_OBJECT

public:
    explicit ProjectChecklistView(QWidget* _parent = nullptr);
    ~ProjectChecklistView() override;

    QWidget* asQWidget() override;
    void setEditingMode(ManagementLayer::DocumentEditingMode _mode) override;
    void setModel(BusinessLayer::ProjectInformationModel* _model);

protected:
    void updateTranslations() override;
    void designSystemChangeEvent(DesignSystemChangeEvent* _event) override;
    void resizeEvent(QResizeEvent* _event) override;

private:
    class Implementation;
    QScopedPointer<Implementation> d;
};

} // namespace Ui
