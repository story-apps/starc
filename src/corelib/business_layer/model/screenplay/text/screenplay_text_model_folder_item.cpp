#include "screenplay_text_model_folder_item.h"

#include "screenplay_text_model.h"
#include "screenplay_text_model_beat_item.h"
#include "screenplay_text_model_scene_item.h"
#include "screenplay_text_model_text_item.h"

#include <business_layer/templates/screenplay_template.h>
#include <utils/helpers/text_helper.h>


namespace BusinessLayer {

class ScreenplayTextModelFolderItem::Implementation
{
public:
    /**
     * @brief Параметры отображения папки на доске с карточками
     */
    CardInfo cardInfo;

    //
    // Ридонли свойства, которые формируются по ходу работы с текстом
    //

    /**
     * @brief Длительность папки
     */
    std::chrono::milliseconds duration = std::chrono::milliseconds{ 0 };

    /**
     * @brief Сколько восьмушек занимает папка
     */
    qreal eighths = 0.0;

    /**
     * @brief Глубина очереди для пересчёта истогов
     */
    int totalsBatchDepth = 0;

    /**
     * @brief Нужно ли пересчитывать итоги по завершению очереди пересчёта
     */
    bool totalsPending = false;
};


// ****


ScreenplayTextModelFolderItem::ScreenplayTextModelFolderItem(const ScreenplayTextModel* _model,
                                                             TextFolderType _type)
    : TextModelFolderItem(_model, _type)
    , d(new Implementation)
{
}

ScreenplayTextModelFolderItem::~ScreenplayTextModelFolderItem() = default;

const ScreenplayTextModelFolderItem::CardInfo& ScreenplayTextModelFolderItem::cardInfo() const
{
    return d->cardInfo;
}

void ScreenplayTextModelFolderItem::setCardInfo(const CardInfo& _info)
{
    if (d->cardInfo.geometry == _info.geometry && d->cardInfo.isOpened == _info.isOpened) {
        return;
    }

    d->cardInfo = _info;
    setChanged(true);
}

std::chrono::milliseconds ScreenplayTextModelFolderItem::duration() const
{
    return d->duration;
}

qreal ScreenplayTextModelFolderItem::eighths() const
{
    return d->eighths;
}

void ScreenplayTextModelFolderItem::beginTotalsBatch()
{
    ++d->totalsBatchDepth;
}

void ScreenplayTextModelFolderItem::endTotalsBatch()
{
    Q_ASSERT(d->totalsBatchDepth > 0);

    if (--d->totalsBatchDepth == 0 && d->totalsPending) {
        d->totalsPending = false;
        handleChange();
    }
}

QVariant ScreenplayTextModelFolderItem::data(int _role) const
{
    switch (_role) {
    case FolderDurationRole: {
        const int duration = std::chrono::duration_cast<std::chrono::seconds>(d->duration).count();
        return duration;
    }

    case FolderEighthsRole: {
        return d->eighths;
    }

    default: {
        return TextModelFolderItem::data(_role);
    }
    }
}

bool ScreenplayTextModelFolderItem::isFilterAccepted(const QString& _text, bool _isCaseSensitive,
                                                     int _filterType) const
{
    auto contains = [text = _text, cs = _isCaseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive](
                        const QString& _text) { return _text.contains(text, cs); };
    switch (_filterType) {
    default:
    case 0: {
        return contains(heading()) || contains(stamp());
    }

    case 1: {
        return contains(heading());
    }

    case 2:
    case 3: {
        return false;
    }
    }
}

void ScreenplayTextModelFolderItem::handleChange()
{
    //
    // Если мы в процессе сложного перестроения модели, то не выполняем обработку до завершения
    // прохода всех вложенных в папку элементов
    //
    if (d->totalsBatchDepth > 0) {
        d->totalsPending = true;
        return;
    }

    setHeading({});
    setWordsCount(0);
    setCharactersCount({});
    d->duration = std::chrono::seconds{ 0 };
    d->eighths = 0.0;

    for (int childIndex = 0; childIndex < childCount(); ++childIndex) {
        auto child = childAt(childIndex);
        switch (child->type()) {
        case TextModelItemType::Folder: {
            auto folderItem = static_cast<ScreenplayTextModelFolderItem*>(child);
            setWordsCount(wordsCount() + folderItem->wordsCount());
            setCharactersCount({ charactersCount().first + folderItem->charactersCount().first,
                                 charactersCount().second + folderItem->charactersCount().second });
            d->duration += folderItem->duration();
            d->eighths += folderItem->eighths();
            break;
        }

        case TextModelItemType::Group: {
            auto childItem = static_cast<TextModelGroupItem*>(child);
            if (childItem->groupType() == TextGroupType::Scene) {
                const auto sceneItem = static_cast<ScreenplayTextModelSceneItem*>(childItem);
                setWordsCount(wordsCount() + sceneItem->wordsCount());
                setCharactersCount(
                    { charactersCount().first + sceneItem->charactersCount().first,
                      charactersCount().second + sceneItem->charactersCount().second });
                d->duration += sceneItem->duration();
                d->eighths += sceneItem->eighths();
            } else {
                const auto beatItem = static_cast<ScreenplayTextModelBeatItem*>(childItem);
                setWordsCount(wordsCount() + beatItem->wordsCount());
                setCharactersCount(
                    { charactersCount().first + beatItem->charactersCount().first,
                      charactersCount().second + beatItem->charactersCount().second });
                d->duration += beatItem->duration();
                d->eighths += beatItem->eighths();
            }
            break;
        }

        case TextModelItemType::Text: {
            auto childItem = static_cast<ScreenplayTextModelTextItem*>(child);
            if (childItem->paragraphType() == TextParagraphType::ActHeading
                || childItem->paragraphType() == TextParagraphType::SequenceHeading) {
                setHeading(childItem->text());
            }

            //
            // Собираем счётчики
            //
            setWordsCount(wordsCount() + childItem->wordsCount());
            setCharactersCount({ charactersCount().first + childItem->charactersCount().first,
                                 charactersCount().second + childItem->charactersCount().second });
            d->duration += childItem->duration();
            d->eighths += childItem->eighths();
            break;
        }

        default:
            break;
        }
    }
}

} // namespace BusinessLayer
