#pragma once

#include "floating_tool_bar.h"

#include <functional>

class FloatingToolbarAnimator;

namespace Ui {

/**
 * @brief Панель просмотра временного документа
 */
class CORE_LIBRARY_EXPORT TemporaryDocumentToolbar : public FloatingToolBar
{
    Q_OBJECT

public:
    explicit TemporaryDocumentToolbar(FloatingToolBar* _toolbar, FloatingToolbarAnimator* _animator,
                                      const QString& _title, const QVector<QAction*>& _actions,
                                      const std::function<void()>& _close);

protected:
    bool eventFilter(QObject* _watched, QEvent* _event) override;
    void updateTranslations() override;
    void designSystemChangeEvent(DesignSystemChangeEvent* _event) override;

private:
    void updateGeometryAndTitle();

    FloatingToolBar* m_toolbar = nullptr;
    QAction* m_back = nullptr;
    QAction* m_title = nullptr;
    QString m_fullTitle;
};

} // namespace Ui
