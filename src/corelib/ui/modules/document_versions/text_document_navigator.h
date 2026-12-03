#pragma once

#include <ui/abstract_navigator.h>

#include <QPointer>

class QAbstractProxyModel;

namespace Ui {

class CORE_LIBRARY_EXPORT TextDocumentNavigator : public AbstractNavigator
{
    Q_OBJECT

public:
    explicit TextDocumentNavigator(QWidget* _parent = nullptr);

    void bindHistoricalModel(QAbstractProxyModel* _model);
    Q_SLOT void setSourceModelIndex(const QModelIndex& _index);

signals:
    void sourceIndexSelected(const QModelIndex& _index);

private:
    Q_SLOT void notifySourceIndexSelected(const QModelIndex& _index);

    QPointer<QAbstractProxyModel> m_historicalModel;
};

} // namespace Ui
