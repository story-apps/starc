#include "novel_text_model_text_item.h"

#include "novel_text_model.h"

#include <business_layer/templates/novel_template.h>
#include <domain/document_object.h>


namespace BusinessLayer {

NovelTextModelTextItem::NovelTextModelTextItem(const NovelTextModel* _model)
    : TextModelTextItem(_model)
{
}

NovelTextModelTextItem::~NovelTextModelTextItem() = default;

void NovelTextModelTextItem::updateCounters(bool _force)
{
    //
    // Не учитываем биты
    //
    if (paragraphType() == TextParagraphType::BeatHeading) {
        return;
    }

    TextModelTextItem::updateCounters(_force);
}

QVariant NovelTextModelTextItem::data(int _role) const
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
