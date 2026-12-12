#include "project_checklist_manager.h"

#include "project_checklist_view.h"

#include <business_layer/model/project/project_information_model.h>

#include <QPointer>


namespace ManagementLayer {

class ProjectChecklistManager::Implementation
{
public:
    Ui::ProjectChecklistView* bind(Ui::ProjectChecklistView* _view,
                                   BusinessLayer::AbstractModel* _model)
    {
        if (!_view) {
            _view = new Ui::ProjectChecklistView;
            views.append(_view);
            _view->setEditingMode(mode);
        }
        _view->setModel(qobject_cast<BusinessLayer::ProjectInformationModel*>(_model));
        return _view;
    }

    QPointer<Ui::ProjectChecklistView> primary;
    QPointer<Ui::ProjectChecklistView> secondary;
    QVector<QPointer<Ui::ProjectChecklistView>> views;
    DocumentEditingMode mode = DocumentEditingMode::Read;
};

ProjectChecklistManager::ProjectChecklistManager(QObject* _parent)
    : QObject(_parent)
    , d(new Implementation)
{
}

ProjectChecklistManager::~ProjectChecklistManager() = default;

Ui::IDocumentView* ProjectChecklistManager::view()
{
    return d->primary;
}

Ui::IDocumentView* ProjectChecklistManager::view(BusinessLayer::AbstractModel* _model)
{
    d->primary = d->bind(d->primary, _model);
    return d->primary;
}

Ui::IDocumentView* ProjectChecklistManager::secondaryView()
{
    return d->secondary;
}

Ui::IDocumentView* ProjectChecklistManager::secondaryView(BusinessLayer::AbstractModel* _model)
{
    d->secondary = d->bind(d->secondary, _model);
    return d->secondary;
}

Ui::IDocumentView* ProjectChecklistManager::createView(BusinessLayer::AbstractModel* _model)
{
    return d->bind(nullptr, _model);
}

void ProjectChecklistManager::resetModels()
{
    for (auto view : std::as_const(d->views)) {
        if (view) {
            view->setModel(nullptr);
        }
    }
}

void ProjectChecklistManager::setEditingMode(DocumentEditingMode _mode)
{
    d->mode = _mode;
    for (auto view : std::as_const(d->views)) {
        if (view) {
            view->setEditingMode(_mode);
        }
    }
}

} // namespace ManagementLayer
