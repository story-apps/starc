#include "abstract_text_corrector.h"

#include <business_layer/document/text/text_document.h>
#include <business_layer/model/text/text_model.h>
#include <business_layer/model/text/text_model_item.h>
#include <utils/logging.h>

#include <QTextDocument>


namespace BusinessLayer {

class AbstractTextCorrector::Implementation
{
public:
    explicit Implementation(QTextDocument* _document);


    /**
     * @brief Документ который будем корректировать
     */
    QTextDocument* document = nullptr;

    /**
     * @brief Шаблон оформления сценария
     */
    QString templateId;

    /**
     * @brief Верхнеуровневый видимый элемент модели
     */
    TextModelItem* visibleTopLevelItem = nullptr;

    /**
     * @brief Запланированная корректировка
     */
    struct {
        bool isValid = false;
        int position = 0;
        int length = 0;
        int end() const
        {
            return position + length;
        }
    } plannedCorrection;

    /**
     * @brief Ревизия последнего скорректированного документа
     */
    quint64 lastContentRevision = 0;
};

AbstractTextCorrector::Implementation::Implementation(QTextDocument* _document)
    : document(_document)
{
}


// ****


AbstractTextCorrector::AbstractTextCorrector(QTextDocument* _document)
    : QObject(_document)
    , d(new Implementation(_document))
{
    Q_ASSERT_X(d->document, Q_FUNC_INFO, "Document couldn't be a nullptr");
}

AbstractTextCorrector::~AbstractTextCorrector() = default;

QTextDocument* AbstractTextCorrector::document() const
{
    return d->document;
}

void AbstractTextCorrector::setTemplateId(const QString& _templateId)
{
    if (d->templateId == _templateId) {
        return;
    }

    d->templateId = _templateId;
    makeCorrections();
}

QString AbstractTextCorrector::templateId() const
{
    return d->templateId;
}

void AbstractTextCorrector::setCorrectionOptions(const QStringList& _options)
{
    d->lastContentRevision = 0;

    setCorrectionOptionsImpl(_options);
}

void AbstractTextCorrector::setVisibleTopLevelItem(TextModelItem* _item)
{
    if (d->visibleTopLevelItem == _item) {
        return;
    }

    //
    // Убираем иконку с элемента, котрый раньше был изолирован
    //
    if (d->visibleTopLevelItem != nullptr) {
        d->visibleTopLevelItem->setCustomIcon({});
    }

    //
    // Сохраним новый элемент
    //
    d->visibleTopLevelItem = _item;

    //
    // Применяем к новому элементу иконку изолированности
    //
    if (d->visibleTopLevelItem != nullptr) {
        d->visibleTopLevelItem->setCustomIcon(u8"\U000F0EFF");
    }

    makeCorrections(-1, -1);
}

TextModelItem* AbstractTextCorrector::visibleTopLevelItem() const
{
    return d->visibleTopLevelItem;
}

bool AbstractTextCorrector::isBlockVisible(TextParagraphType _type) const
{
    Q_UNUSED(_type)
    return true;
}

void AbstractTextCorrector::clear()
{
    if (d->visibleTopLevelItem != nullptr) {
        d->visibleTopLevelItem->setCustomIcon({});
        d->visibleTopLevelItem = nullptr;
    }

    d->plannedCorrection = {};
    d->lastContentRevision = 0;

    clearImpl();
}

void AbstractTextCorrector::planCorrection(int _position, int _charsRemoved, int _charsAdded)
{
    const auto length = std::max(_charsRemoved, _charsAdded);

    //
    // Если корректировка ещё не была запланирована, то просто заполняем информацию
    // об изменённой части текстового документ
    //
    if (!d->plannedCorrection.isValid) {
        d->plannedCorrection = { true, _position, length };
        return;
    }

    //
    // А если уже была запланирована, то расширим выделение в обе стороны
    //
    const auto end = std::max(d->plannedCorrection.end(), _position + length);
    d->plannedCorrection.position = std::min(d->plannedCorrection.position, _position);
    d->plannedCorrection.length = end - d->plannedCorrection.position;
}

void AbstractTextCorrector::planFullCorrection()
{
    d->lastContentRevision = 0;
    d->plannedCorrection = { true, 0, d->document->characterCount() };
}

void AbstractTextCorrector::makePlannedCorrection(quint64 _contentRevision)
{
    //
    // Проверяем есть ли чего корректировать
    //
    if (!d->plannedCorrection.isValid) {
        return;
    }

    //
    // Проверяем изменилась ли ревизия контента
    //
    if (d->lastContentRevision == _contentRevision) {
        d->plannedCorrection = {};
        return;
    }

    makeCorrections(d->plannedCorrection.position, d->plannedCorrection.length);

    d->lastContentRevision = _contentRevision;
    d->plannedCorrection = {};
}

} // namespace BusinessLayer
