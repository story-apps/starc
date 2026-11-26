#include "chronometer.h"

#include <business_layer/templates/audioplay_template.h>
#include <business_layer/templates/screenplay_template.h>
#include <business_layer/templates/templates_facade.h>
#include <utils/helpers/measurement_helper.h>
#include <utils/helpers/text_helper.h>

#include <QTextBlock>
#include <QtMath>


namespace BusinessLayer {

namespace {

/**
 * @brief Абстрактный класс вычислителя хронометража
 */
class AbstractChronometer
{
public:
    explicit AbstractChronometer(const ChronometerOptions& _options)
        : m_options(_options)
    {
    }
    virtual ~AbstractChronometer() = default;
    virtual std::chrono::milliseconds duration(TextParagraphType _type, const QString& _text,
                                               const TextTemplate& _textTemplate) const
        = 0;

protected:
    const ChronometerOptions& m_options;
};

/**
 * @brief Размер абзаца для расчёта длительности и восьмушек за одну раскладку текста
 */
struct PageMetrics {
    qreal textHeight = {};
    qreal pageHeight = {};


    //
    // При вычислении длительности и восьмушек добавляем небольшую дельту, т.к. из-за
    // приблизительности рассчётов не удаётся попадать точно в минуты
    //

    std::chrono::milliseconds duration(const ChronometerOptions& _options) const
    {
        const auto milliseconds = _options.page.seconds * 1000;
        return std::chrono::milliseconds{ qCeil(textHeight / pageHeight * milliseconds * 1.01) };
    }

    qreal eighths() const
    {
        return textHeight / (pageHeight / 8.0) * 1.01;
    }
};

/**
 * @brief Вычислить метрики для параграфа с заданным текстом и шаблоном
 */
PageMetrics pageMetrics(TextParagraphType _type, const QString& _text,
                        const TextTemplate& _textTemplate)
{
    const auto mmPageSize
        = QPageSize(_textTemplate.pageSizeId()).rect(QPageSize::Millimeter).size();
    const bool x = true, y = false;
    const auto pxPageSize = QSizeF(MeasurementHelper::mmToPx(mmPageSize.width(), x),
                                   MeasurementHelper::mmToPx(mmPageSize.height(), y));
    const auto mmPageMargins = _textTemplate.pageMargins();
    const auto pxPageMargins = QMarginsF(MeasurementHelper::mmToPx(mmPageMargins.left(), x),
                                         MeasurementHelper::mmToPx(mmPageMargins.top(), y),
                                         MeasurementHelper::mmToPx(mmPageMargins.right(), x),
                                         MeasurementHelper::mmToPx(mmPageMargins.bottom(), y));
    const auto pageHeight = pxPageSize.height() - pxPageMargins.top() - pxPageMargins.bottom();

    const auto& blockStyle = _textTemplate.paragraphStyle(_type);
    const auto mmBlockMargins = blockStyle.margins();
    const auto pxBlockMargins = QMarginsF(MeasurementHelper::mmToPx(mmBlockMargins.left(), x),
                                          MeasurementHelper::mmToPx(mmBlockMargins.top(), y),
                                          MeasurementHelper::mmToPx(mmBlockMargins.right(), x),
                                          MeasurementHelper::mmToPx(mmBlockMargins.bottom(), y));
    const auto textWidth = pxPageSize.width() - pxPageMargins.left() - pxPageMargins.right()
        - pxBlockMargins.left() - pxBlockMargins.right();
    auto textLineHeight = TextHelper::documentLineSpacing(blockStyle.font());
    switch (blockStyle.lineSpacingType()) {
    case TextBlockStyle::LineSpacingType::FixedLineSpacing: {
        textLineHeight = MeasurementHelper::mmToPx(blockStyle.lineSpacingValue());
        break;
    }
    case TextBlockStyle::LineSpacingType::DoubleLineSpacing: {
        textLineHeight *= 2.0;
        break;
    }
    case TextBlockStyle::LineSpacingType::OneAndHalfLineSpacing: {
        textLineHeight *= 1.5;
        break;
    }
    case TextBlockStyle::LineSpacingType::SingleLineSpacing:
    default: {
        break;
    }
    }
    const auto textHeight
        = TextHelper::layoutHeightForWidth(_text, blockStyle.font(), textWidth, textLineHeight)
        + pxBlockMargins.top() + pxBlockMargins.bottom() + blockStyle.linesBefore() * textLineHeight
        + blockStyle.linesAfter() * textLineHeight;

    return { textHeight, pageHeight };
}

/**
 * @brief Расчёт хронометража по количеству символов
 */
class CharactersChronometer : public AbstractChronometer
{
public:
    explicit CharactersChronometer(const ChronometerOptions& _options)
        : AbstractChronometer(_options)
    {
    }
    std::chrono::milliseconds duration(TextParagraphType _type, const QString& _text,
                                       const TextTemplate& _textTemplate) const override
    {
        Q_UNUSED(_type)
        Q_UNUSED(_textTemplate)

        auto text = _text;
        if (!m_options.characters.considerSpaces) {
            text.remove(' ');
        }

        const int milliseconds = m_options.characters.seconds * 1000;
        const auto characterDuration
            = static_cast<qreal>(milliseconds) / m_options.characters.characters;
        return std::chrono::milliseconds{ qCeil(text.length() * characterDuration) };
    }
};

/**
 * @brief Расчёт хронометража по количеству слов
 */
class WordsChronometer : public AbstractChronometer
{
public:
    explicit WordsChronometer(const ChronometerOptions& _options)
        : AbstractChronometer(_options)
    {
    }
    std::chrono::milliseconds duration(TextParagraphType _type, const QString& _text,
                                       const TextTemplate& _textTemplate) const override
    {
        Q_UNUSED(_type)
        Q_UNUSED(_textTemplate)

        return duration(TextHelper::wordsCount(_text));
    }
    std::chrono::milliseconds duration(int _wordsCount) const
    {
        const int milliseconds = m_options.words.seconds * 1000;
        const auto wordDuration = static_cast<qreal>(milliseconds) / m_options.words.words;
        return std::chrono::milliseconds{ qCeil(_wordsCount * wordDuration) };
    }
};

/**
 * @brief Расчёт хронометража а-ля Софокл
 */
class SophoclesChronometer : public AbstractChronometer
{
public:
    explicit SophoclesChronometer(const ChronometerOptions& _options)
        : AbstractChronometer(_options)
    {
    }
    std::chrono::milliseconds duration(TextParagraphType _type, const QString& _text,
                                       const TextTemplate& _textTemplate) const override
    {
        Q_UNUSED(_textTemplate)

        if (_text.isEmpty()) {
            return std::chrono::seconds{ 0 };
        }

        if (_type != TextParagraphType::SceneHeading && _type != TextParagraphType::Action
            && _type != TextParagraphType::Dialogue && _type != TextParagraphType::Lyrics) {
            return std::chrono::seconds{ 0 };
        }

        //
        // Длительность зависит от блока
        //
        qreal secondsForParagraph = 0.0;
        qreal secondsForEvery50 = 0.0;

        if (_type == TextParagraphType::Action) {
            secondsForParagraph = m_options.sophocles.secsPerAction;
            secondsForEvery50 = m_options.sophocles.secsPerEvery50Action;
        } else if (_type == TextParagraphType::Dialogue || _type == TextParagraphType::Lyrics) {
            secondsForParagraph = m_options.sophocles.secsPerDialogue;
            secondsForEvery50 = m_options.sophocles.secsPerEvery50Dialogue;
        } else {
            secondsForParagraph = m_options.sophocles.secsPerSceneHeading;
            secondsForEvery50 = m_options.sophocles.secsPerEvery50SceneHeading;
        }

        const qreal every50 = 50.0;
        const qreal secondsPerCharacter = secondsForEvery50 / every50;
        const qreal textDuration = secondsForParagraph + _text.length() * secondsPerCharacter;
        return std::chrono::milliseconds{ qCeil(textDuration * 1000) };
    }
};

} // namespace


ScreenplayChronometer::Counters ScreenplayChronometer::counters(TextParagraphType _type,
                                                                const QString& _text,
                                                                const QString& _templateId,
                                                                const ChronometerOptions& _options)
{
    const auto& screenplayTemplate = TemplatesFacade::screenplayTemplate(_templateId);
    const auto metrics = pageMetrics(_type, _text, screenplayTemplate);
    return { _options.type == ChronometerType::Page ? metrics.duration(_options)
                                                    : duration(_type, _text, _templateId, _options),
             metrics.eighths() };
}

std::chrono::milliseconds ScreenplayChronometer::duration(TextParagraphType _type,
                                                          const QString& _text,
                                                          const QString& _templateId,
                                                          const ChronometerOptions& _options)
{
    const auto& screenplayTemplate = TemplatesFacade::screenplayTemplate(_templateId);

    switch (_options.type) {
    case ChronometerType::Page: {
        return pageMetrics(_type, _text, screenplayTemplate).duration(_options);
    }

    case ChronometerType::Characters: {
        return CharactersChronometer(_options).duration(_type, _text, screenplayTemplate);
    }

    case ChronometerType::Sophocles: {
        return SophoclesChronometer(_options).duration(_type, _text, screenplayTemplate);
    }

    default: {
        Q_ASSERT(false);
        return {};
    }
    }
}

qreal ScreenplayChronometer::eighths(TextParagraphType _type, const QString& _text,
                                     const QString& _templateId, const ChronometerOptions& _options)
{
    Q_UNUSED(_options)

    const auto& screenplayTemplate = TemplatesFacade::screenplayTemplate(_templateId);
    return pageMetrics(_type, _text, screenplayTemplate).eighths();
}

std::chrono::milliseconds AudioplayChronometer::duration(TextParagraphType _type,
                                                         const QString& _text,
                                                         const QString& _templateId,
                                                         const ChronometerOptions& _options)
{
    const auto& audioplayTemplate = TemplatesFacade::audioplayTemplate(_templateId);
    return WordsChronometer(_options).duration(_type, _text, audioplayTemplate);
}

std::chrono::milliseconds AudioplayChronometer::duration(int _wordsCount,
                                                         const ChronometerOptions& _options)
{
    return WordsChronometer(_options).duration(_wordsCount);
}

} // namespace BusinessLayer
