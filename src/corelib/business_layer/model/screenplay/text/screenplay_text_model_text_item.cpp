#include "screenplay_text_model_text_item.h"

#include "screenplay_text_model.h"

#include <business_layer/chronometry/chronometer.h>
#include <business_layer/model/screenplay/screenplay_information_model.h>
#include <business_layer/templates/screenplay_template.h>
#include <business_layer/templates/templates_facade.h>
#include <domain/document_object.h>
#include <utils/tools/run_once.h>


namespace BusinessLayer {

class ScreenplayTextModelTextItem::Implementation
{
public:
    //
    // Ридонли свойства, которые формируются по ходу работы
    //

    /**
     * @brief Длительность сцены
     */
    std::chrono::milliseconds duration = std::chrono::milliseconds{ 0 };

    /**
     * @brief Восьмушки
     */
    qreal eighths = 0.0;
};

ScreenplayTextModelTextItem::ScreenplayTextModelTextItem(const ScreenplayTextModel* _model)
    : TextModelTextItem(_model)
    , d(new Implementation)
{
}

ScreenplayTextModelTextItem::~ScreenplayTextModelTextItem() = default;

std::chrono::milliseconds ScreenplayTextModelTextItem::duration() const
{
    return d->duration;
}

qreal ScreenplayTextModelTextItem::eighths() const
{
    return d->eighths;
}

void ScreenplayTextModelTextItem::updateCounters(bool _force)
{
    if (!_force && !isCountersDirty()) {
        return;
    }

    auto canRun = RunOnce::tryRun(Q_FUNC_INFO);
    if (!canRun) {
        return;
    }

    //
    // Не учитываем биты
    //
    if (paragraphType() == TextParagraphType::BeatHeading) {
        return;
    }

    //
    // Считаем
    //
    const bool isCountsChanged = updateTextCounts(_force);
    //
    const auto screenplayModel = qobject_cast<const ScreenplayTextModel*>(model());
    Q_ASSERT(screenplayModel);
    const auto counters = ScreenplayChronometer::counters(
        paragraphType(), text(), screenplayModel->informationModel()->templateId(),
        screenplayModel->informationModel()->chronometerOptions());
    const auto duration = counters.duration;
    const auto eighths = counters.eighths;

    //
    // Если не было изменений, то и ладно, выходим тогда
    //
    if (!isCountsChanged && d->duration == duration && qFuzzyCompare(d->eighths, eighths)) {
        return;
    }

    d->duration = duration;
    d->eighths = eighths;

    //
    // Помечаем изменённым для пересчёта счетчиков в родительском элементе
    //
    markChanged();
}

QVariant ScreenplayTextModelTextItem::data(int _role) const
{
    switch (_role) {
    case Qt::DecorationRole: {
        return paragraphType() == TextParagraphType::Shot ? u8"\U000F0332" : u8"\U000F09A8";
    }

    default: {
        return TextModelTextItem::data(_role);
    }
    }
}

} // namespace BusinessLayer
