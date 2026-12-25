#include "text_model_splitter_item.h"

#include "text_model.h"
#include "text_model_text_item.h"
#include "text_model_xml.h"

#include <business_layer/templates/text_template.h>
#include <domain/document_object.h>

#include <QVariant>
#include <QXmlStreamReader>

#include <utility>


namespace BusinessLayer {

namespace {
const QHash<TextModelSplitterItemType, QString> kSplitterTypeToString = {
    { TextModelSplitterItemType::Undefined, QLatin1String("undefined") },
    { TextModelSplitterItemType::Start, QLatin1String("start") },
    { TextModelSplitterItemType::End, QLatin1String("end") },
};
}

bool TextModelSplitterItem::isDialogueModel(const TextModel* _model)
{
    const auto* document = _model ? _model->document() : nullptr;
    if (!document) {
        return false;
    }
    switch (document->type()) {
    case Domain::DocumentObjectType::AudioplayText:
    case Domain::DocumentObjectType::StageplayText:
    case Domain::DocumentObjectType::ComicBookText:
        return true;
    default:
        return false;
    }
}

void TextModelSplitterItem::restoreDialogueEnds(const TextModel* _model,
                                               QVector<AbstractModelItem*>& _items)
{
    if (!isDialogueModel(_model)) {
        return;
    }

    // Сначала сопоставляем существующие пары. Не переписываем сбалансированные
    // таблицы и не переносим границы между сценами, страницами и панелями.
    QVector<int> unmatched;
    for (int i = 0; i < _items.size(); ++i) {
        const auto* item = static_cast<TextModelItem*>(_items.at(i));
        if (item->type() != TextModelItemType::Splitter) {
            continue;
        }
        const auto type = static_cast<const TextModelSplitterItem*>(item)->splitterType();
        if (type == TextModelSplitterItemType::Start) {
            unmatched.append(i);
        } else if (type == TextModelSplitterItemType::End && !unmatched.isEmpty()) {
            unmatched.removeLast();
        }
    }

    // Восстанавливаем только полную пару «персонаж слева, реплика справа».
    // У многоблочных ячеек нельзя угадать место разрыва по одному типу абзаца.
    auto textAt = [&_items](int index) -> const TextModelTextItem* {
        if (index >= _items.size()) {
            return nullptr;
        }
        const auto* item = static_cast<TextModelItem*>(_items.at(index));
        return item->type() == TextModelItemType::Text
            ? static_cast<const TextModelTextItem*>(item)
            : nullptr;
    };
    QVector<AbstractModelItem*> restored;
    int copied = 0;
    for (const int start : std::as_const(unmatched)) {
        const auto* character = textAt(start + 1);
        const auto* dialogue = textAt(start + 2);
        const auto* next = textAt(start + 3);
        if (!character || character->paragraphType() != TextParagraphType::Character
            || character->isInFirstColumn() != true || !dialogue
            || dialogue->paragraphType() != TextParagraphType::Dialogue
            || dialogue->isInFirstColumn() != false
            || (next && next->isInFirstColumn().has_value())) {
            continue;
        }
        // Даже если утеряны сотни границ, копируем каждый указатель один раз.
        if (restored.isEmpty()) {
            restored.reserve(_items.size() + unmatched.size());
        }
        while (copied < start + 3) {
            restored.append(_items.at(copied++));
        }
        auto* end = _model->createSplitterItem();
        end->setSplitterType(TextModelSplitterItemType::End);
        restored.append(end);
    }
    if (!restored.isEmpty()) {
        while (copied < _items.size()) {
            restored.append(_items.at(copied++));
        }
        _items.swap(restored);
    }
}

class TextModelSplitterItem::Implementation
{
public:
    Implementation() = default;
    explicit Implementation(TextModelSplitterItemType _type);

    TextModelSplitterItemType splitterType = TextModelSplitterItemType::Undefined;
};

TextModelSplitterItem::Implementation::Implementation(TextModelSplitterItemType _type)
    : splitterType(_type)
{
}


// ****


TextModelSplitterItem::TextModelSplitterItem(const TextModel* _model)
    : TextModelItem(TextModelItemType::Splitter, _model)
    , d(new Implementation)
{
}

TextModelSplitterItem::~TextModelSplitterItem() = default;

TextModelSplitterItemType TextModelSplitterItem::splitterType() const
{
    return d->splitterType;
}

void TextModelSplitterItem::setSplitterType(TextModelSplitterItemType _type)
{
    if (d->splitterType == _type) {
        return;
    }

    d->splitterType = _type;
    setChanged(true);
}

void TextModelSplitterItem::readContent(QXmlStreamReader& _contentReader)
{
    Q_ASSERT(_contentReader.name() == xml::kSplitterTag);

    d->splitterType = kSplitterTypeToString.key(
        _contentReader.attributes().value(xml::kTypeAttribute).toString());

    xml::readNextElement(_contentReader); // end
    xml::readNextElement(_contentReader); // next
}

QByteArray TextModelSplitterItem::toXml() const
{
    if (d->splitterType == TextModelSplitterItemType::Undefined) {
        Q_ASSERT(0);
        return {};
    }

    return QString("<%1 %2=\"%3\"/>\n")
        .arg(xml::kSplitterTag, xml::kTypeAttribute, kSplitterTypeToString.value(d->splitterType))
        .toUtf8();
}

void TextModelSplitterItem::copyFrom(TextModelItem* _item)
{
    if (_item == nullptr || type() != _item->type()) {
        Q_ASSERT(false);
        return;
    }

    const auto splitterItem = static_cast<TextModelSplitterItem*>(_item);
    d->splitterType = splitterItem->splitterType();
}

bool TextModelSplitterItem::isEqual(TextModelItem* _item) const
{
    if (_item == nullptr || type() != _item->type()) {
        return false;
    }

    const auto splitterItem = static_cast<TextModelSplitterItem*>(_item);
    return d->splitterType == splitterItem->d->splitterType;
}

} // namespace BusinessLayer
