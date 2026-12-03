#pragma once

#include <interfaces/ui/i_document_view.h>
#include <ui/modules/document_versions/text_document_view.h>

namespace BusinessLayer {
class TitlePageModel;
}

namespace Ui {

/**
 * @brief Представление редактора титульной страницы
 */
class TitlePageView : public TextDocumentView, public IDocumentView
{
    Q_OBJECT

public:
    explicit TitlePageView(QWidget* _parent = nullptr);
    ~TitlePageView() override;

    /**
     * @brief Реализация интерфейса IDocumentView
     */
    /** @{ */
    QWidget* asQWidget() override;
    void toggleFullScreen(bool _isFullScreen) override;
    void setEditingMode(ManagementLayer::DocumentEditingMode _mode) override;
    /** @} */

    /**
     * @brief Настроить редактор в соответствии с параметрами заданными в настройках
     */
    void reconfigure(const QStringList& _changedSettingsKeys);

    /**
     * @brief Работа с параметрами отображения представления
     */
    void loadViewSettings();
    void saveViewSettings();

    /**
     * @brief Установить модель текста
     */
    void setModel(BusinessLayer::TitlePageModel* _model);

    /**
     * @brief Позиция курсора
     */
    int cursorPosition() const;
    void setCursorPosition(int _position);

protected:
    /**
     * @brief Фильтруем события представления, чтобы корректировать положение панели инструментов
     */
    bool eventFilter(QObject* _watched, QEvent* _event) override;

    /**
     * @brief Переопределяем для корректировки положения тулбара действий над проектами
     */
    void resizeEvent(QResizeEvent* _event) override;

    /**
     * @brief Обновляем виджет при изменении дизайн системы
     */
    void designSystemChangeEvent(DesignSystemChangeEvent* _event) override;

private:
    TextDocumentView* createVersionEditor() const override;
    void setVersionEditorModel(BusinessLayer::TextModel* _model) override;

private:
    class Implementation;
    QScopedPointer<Implementation> d;
};

} // namespace Ui
