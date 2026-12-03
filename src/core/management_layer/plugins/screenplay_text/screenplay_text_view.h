#pragma once

#include <domain/starcloud_api.h>
#include <interfaces/ui/i_document_versions_view.h>
#include <interfaces/ui/i_document_view.h>
#include <ui/widgets/widget/widget.h>


namespace BusinessLayer {
class ScreenplayTextModel;
}

namespace Ui {
class DictionariesView;
class ComplianceCheckResultView;

/**
 * @brief Представление редактора документа сценария
 */
class ScreenplayTextView : public Widget, public IDocumentView, public IDocumentVersionsView
{
    Q_OBJECT

public:
    explicit ScreenplayTextView(QWidget* _parent = nullptr);
    ~ScreenplayTextView() override;

    /**
     * @brief Реализация интерфейса IDocumentView
     */
    /** @{ */
    QWidget* asQWidget() override;
    bool isComparison() const override;
    void showComparison(const QString& _title, const std::function<void()>& _close) override;
    void toggleFullScreen(bool _isFullScreen) override;
    void configureDocumentVersions(bool _available,
                                   const CreateVersionModel& _createModel) override;
    HistoricalDocumentView historicalDocumentView() const override;
    void setEditingMode(ManagementLayer::DocumentEditingMode _mode) override;
    void setCursors(const QVector<Domain::CursorInfo>& _cursors) override;
    void setCurrentCursor(const Domain::CursorInfo& _cursor) override;
    Q_SLOT void setCurrentModelIndex(const QModelIndex& _index) override;
    void setAvailableCredits(int _credits) override;
    void setRephrasedText(const QString& _text) override;
    void setExpandedText(const QString& _text) override;
    void setShortenedText(const QString& _text) override;
    void setInsertedText(const QString& _text) override;
    void setSummarizedText(const QString& _text) override;
    void setTranslatedText(const QString& _text) override;
    void setTranslatedDocument(const QVector<QString>& _text) override;
    void setGeneratedSynopsis(const QString& _text) override;
    void setGeneratedText(const QString& _text) override;
    /** @} */

    /**
     * @brief Представление редактора справочников
     */
    DictionariesView* dictionariesView() const;

    /**
     * @brief Задать возможность отобаржения списка проверок
     */
    void setComplianceCheckResultAvailable(bool _available);

    /**
     * @brief Представление чеклиста проверки требований к сценарию
     */
    ComplianceCheckResultView* complianceCheckResultView() const;

    /**
     * @brief Настроить редактор сценария в соответствии с параметрами заданными в настройках
     */
    void reconfigure(const QStringList& _changedSettingsKeys);

    /**
     * @brief Работа с параметрами отображения представления
     */
    void loadViewSettings();
    void saveViewSettings();

    /**
     * @brief Установить модель сценария
     */
    void setModel(BusinessLayer::ScreenplayTextModel* _model);

    /**
     * @brief Получить индекс элемента модели в текущей позиции курсора
     */
    QModelIndex currentModelIndex() const;

    /**
     * @brief Позиция курсора
     */
    int cursorPosition() const;
    void setCursorPosition(int _position);

    /**
     * @brief Положение прокрутки
     */
    int verticalScroll() const;
    void setVerticalScroll(int _value);

public slots:
    void setDocumentVersions(const QUuid& _documentUuid,
                             const QVector<Domain::DocumentVersionInfo>& _versions, bool _success);
    void setDocumentVersion(qint64 _versionId, const QUuid& _documentUuid,
                            const QByteArray& _content, bool _success);

signals:
    void documentVersionsRequested(const QUuid& _documentUuid);
    void documentVersionRequested(qint64 _versionId, const QUuid& _documentUuid);
    void historicalViewChanged();

    /**
     * @brief Изменился индекс текущего элемента модели в текстовом документе (перестился курсор)
     */
    void currentModelIndexChanged(const QModelIndex& _index);

    /**
     * @brief Нажатия пользователя в контекстном меню для активации действия
     */
    void addBookmarkRequested();
    void editBookmarkRequested();

    /**
     * @brief Уведомления, что пользователь осуществил действие в панели редактирования закладки
     */
    void createBookmarkRequested(const QString& _text, const QColor& _color);
    void changeBookmarkRequested(const QModelIndex& _index, const QString& _text,
                                 const QColor& _color);

    /**
     * @brief Пользователь хочет удалить закладку
     */
    void removeBookmarkRequested();

    /**
     * @brief Изменилась позиция курсора
     */
    void cursorChanged(const QByteArray& _cursorData);

    /**
     * @brief Запросы к интеллектуальному помощнику
     */
    void rephraseTextRequested(const QString& _sourceText, const QString& _style);
    void expandTextRequested(const QString& _text);
    void shortenTextRequested(const QString& _text);
    void insertTextRequested(const QString& _after, const QString& _before);
    void summarizeTextRequested(const QString& _text);
    void translateTextRequested(const QString& _text, const QString& _languageCode);
    void translateDocumentRequested(const QString& _languageCode);
    void generateSynopsisRequested(int _maxWordsPerScene);
    void generateNovelRequested();
    void generateTextRequested(const QString& _text);

    /**
     * @brief Пользователь хочет докупить кредитов
     */
    void buyCreditsRequested();

protected:
    /**
     * @brief Фильтруем события для корректировки панелей
     */
    bool eventFilter(QObject* _target, QEvent* _event) override;

    /**
     * @brief Переопределяем для корректировки положения тулбара действий над проектами
     */
    void resizeEvent(QResizeEvent* _event) override;

    /**
     * @brief Обновить переводы
     */
    void updateTranslations() override;

    /**
     * @brief Обновляем виджет при изменении дизайн системы
     */
    void designSystemChangeEvent(DesignSystemChangeEvent* _event) override;

private:
    void loadDocumentVersions();
    void previewDocumentVersion(const QModelIndex& _index);
    void closeHistoricalVersion();
    void beginHistoricalVersion(const QString& _title, const QModelIndex& _index);

private:
    class Implementation;
    QScopedPointer<Implementation> d;
};

} // namespace Ui
