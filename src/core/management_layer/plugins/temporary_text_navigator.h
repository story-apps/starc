#pragma once

#include <business_layer/model/abstract_model.h>
#include <interfaces/management_layer/i_document_manager.h>
#include <interfaces/ui/i_document_view.h>

#include <QWidget>

namespace ManagementLayer {

// A private navigator manager keeps the project's primary editor and navigator bindings intact.
template<typename Manager>
Ui::IDocumentView* createTextSnapshotNavigator(BusinessLayer::AbstractModel* model,
                                               Ui::IDocumentView* editor)
{
    auto manager = new Manager;
    auto navigator = manager->view(model);
    auto widget = navigator->asQWidget();
    widget->setParent(editor->asQWidget());
    widget->hide();
    manager->setParent(widget);
    manager->setEditingMode(DocumentEditingMode::Read);
    QObject::connect(editor->asQWidget(), SIGNAL(currentModelIndexChanged(QModelIndex)), manager,
                     SLOT(setCurrentModelIndex(QModelIndex)));
    QObject::connect(manager, &Manager::currentModelIndexChanged, editor->asQWidget(),
                     [editor, model](const QModelIndex& index) {
                         if (index.isValid() && index.model() == model) {
                             editor->setCurrentModelIndex(index);
                         }
                     });
    return navigator;
}

} // namespace ManagementLayer
