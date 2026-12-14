#include "audioplay_text_document.h"

#include "audioplay_text_corrector.h"

#include <business_layer/document/text/text_block_data.h>
#include <business_layer/document/text/text_cursor.h>
#include <business_layer/model/audioplay/text/audioplay_text_model.h>
#include <business_layer/templates/audioplay_template.h>
#include <business_layer/templates/templates_facade.h>


namespace BusinessLayer {

AudioplayTextDocument::AudioplayTextDocument(QObject* _parent)
    : TextDocument(_parent)
{
    setCorrector(new AudioplayTextCorrector(this));

    connect(this, &AudioplayTextDocument::contentsChanged, this, [this] {
        if (!canChangeModel()) {
            return;
        }

        auto audioplayModel = qobject_cast<AudioplayTextModel*>(model());
        if (audioplayModel == nullptr) {
            return;
        }

        audioplayModel->setTextPageCount(pageCount());
    });
}

AudioplayTextDocument::~AudioplayTextDocument() = default;

void AudioplayTextDocument::setCorrectionOptions(bool _needToCorrectPageBreaks)
{
    QStringList correctionOptions;
    if (_needToCorrectPageBreaks) {
        correctionOptions.append("correct-page-breaks");
    }
    TextDocument::setCorrectionOptions(correctionOptions);
}

QTextCursor AudioplayTextDocument::addDialogueTable(TextCursor _cursor, TextParagraphType _type)
{
    Q_ASSERT(!_cursor.hasSelection() && _cursor.atBlockEnd() && !_cursor.inTable());
    Q_ASSERT(_type == TextParagraphType::Character || _type == TextParagraphType::Dialogue);

    // Создаём оба разделителя и обе колонки за одну правку, чтобы модель и вёрстка
    // не обрабатывали промежуточные состояния таблицы.
    const auto& textTemplate = TemplatesFacade::textTemplate(model());
    const auto& splitter = textTemplate.paragraphStyle(TextParagraphType::PageSplitter);
    _cursor.beginEditBlock();
    _cursor.insertBlock(splitter.blockFormat(), splitter.charFormat());
    insertTable(_cursor);
    _cursor.setBlockFormat(splitter.blockFormat());
    _cursor.setBlockCharFormat(splitter.charFormat());

    // До завершения правки currentTable() ещё не обновлён. Обращаемся к пустым
    // ячейкам по блокам перед завершающим разделителем.
    const auto dialogue = _cursor.block().previous();
    const auto character = dialogue.previous();
    auto formatCell = [&textTemplate](const QTextBlock& _block, TextParagraphType _cellType) {
        const auto& style = textTemplate.paragraphStyle(_cellType);
        QTextCursor cursor(_block);
        cursor.setBlockFormat(style.blockFormat(true));
        cursor.setBlockCharFormat(style.charFormat());
    };
    formatCell(character, TextParagraphType::Character);
    formatCell(dialogue, TextParagraphType::Dialogue);
    _cursor.endEditBlock();

    return QTextCursor(_type == TextParagraphType::Character ? character : dialogue);
}

QString AudioplayTextDocument::blockNumber(const QTextBlock& _forBlock) const
{
    if (_forBlock.userData() == nullptr) {
        return {};
    }

    const auto blockData = static_cast<TextBlockData*>(_forBlock.userData());
    if (blockData == nullptr) {
        return {};
    }

    const auto item = blockData->item();
    if (item == nullptr || item->type() != TextModelItemType::Text) {
        return {};
    }

    const auto textItem = static_cast<const TextModelTextItem*>(item);
    return textItem->number().value_or(TextModelTextItem::Number()).text;
}

} // namespace BusinessLayer
