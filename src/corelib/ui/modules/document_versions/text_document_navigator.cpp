#include "text_document_navigator.h"

#include <interfaces/ui/i_document_view.h>

#include <QAbstractProxyModel>

namespace Ui {

TextDocumentNavigator::TextDocumentNavigator(QWidget* _parent)
    : AbstractNavigator(_parent)
{
}

void TextDocumentNavigator::bindHistoricalModel(QAbstractProxyModel* _model)
{
    m_historicalModel = _model;
    connect(this, SIGNAL(currentModelIndexChanged(QModelIndex)), this,
            SLOT(notifySourceIndexSelected(QModelIndex)), Qt::UniqueConnection);
}

void TextDocumentNavigator::setSourceModelIndex(const QModelIndex& _index)
{
    if (!_index.isValid() || m_historicalModel == nullptr
        || _index.model() != m_historicalModel->sourceModel()) {
        return;
    }

    auto index = _index;
    while (index.isValid()) {
        const auto mapped = m_historicalModel->mapFromSource(index);
        if (mapped.isValid()) {
            dynamic_cast<IDocumentView*>(this)->setCurrentModelIndex(mapped);
            return;
        }
        index = index.parent();
    }
}

void TextDocumentNavigator::notifySourceIndexSelected(const QModelIndex& _index)
{
    if (m_historicalModel != nullptr && _index.isValid()) {
        emit sourceIndexSelected(m_historicalModel->mapToSource(_index));
    }
}

} // namespace Ui
