#include "text_document.h"

#include "abstract_text_corrector.h"
#include "text_block_data.h"
#include "text_cursor.h"

#include <business_layer/model/text/text_model.h>
#include <business_layer/model/text/text_model_folder_item.h>
#include <business_layer/model/text/text_model_group_item.h>
#include <business_layer/model/text/text_model_splitter_item.h>
#include <business_layer/model/text/text_model_text_item.h>
#include <business_layer/templates/screenplay_template.h>
#include <business_layer/templates/templates_facade.h>
#include <data_layer/storage/settings_storage.h>
#include <data_layer/storage/storage_facade.h>
#include <ui/widgets/text_edit/page/page_text_edit.h>
#include <utils/3rd_party/qt_text_layout/paged_text_layout.h>
#include <utils/diff_match_patch/diff_match_patch.h>
#include <utils/helpers/color_helper.h>
#include <utils/helpers/text_helper.h>
#include <utils/shugar.h>
#include <utils/tools/debouncer.h>

#include <QDateTime>
#include <QPointer>
#include <QScopedValueRollback>
#include <QTextTable>

#include <algorithm>

using BusinessLayer::TemplatesFacade;
using BusinessLayer::TextBlockStyle;
using BusinessLayer::TextParagraphType;


namespace BusinessLayer {

namespace {

/**
 * @brief Применить форматы текстового элемента к параграфу
 * @note Диапазоны модели используют смещения QString, измеряемые в кодовых единицах UTF-16
 */
void applyInlineFormats(TextCursor _cursor, const TextModelTextItem* _item)
{
    const auto block = _cursor.block();
    const int blockLength = block.length() - 1;
    auto apply = [&](const auto& ranges) {
        for (const auto& range : ranges) {
            if (range.from < 0 || range.from >= blockLength || range.length <= 0) {
                continue;
            }
            const int start = block.position() + range.from;
            const int length = std::min(range.length, blockLength - range.from);
            _cursor.setPosition(start);
            _cursor.setPosition(start + length, QTextCursor::KeepAnchor);
            _cursor.mergeCharFormat(range.charFormat());
        }
    };
    apply(_item->formats());
    apply(_item->reviewMarks());
    apply(_item->resourceMarks());
}

/**
 * @brief Направление удаления блока
 */
enum class BlockDeleteDirection { Forward, Backward };

/**
 * @brief Удалить границу блока, сохранив данные и формат блока, который остаётся в документе
 */
void deleteBlock(TextCursor& _cursor, BlockDeleteDirection _direction)
{
    const auto blockToKeep = _direction == BlockDeleteDirection::Forward
        ? _cursor.block().next()
        : _cursor.block().previous();
    TextBlockData* blockData = nullptr;
    if (blockToKeep.userData() != nullptr) {
        blockData = new TextBlockData(static_cast<TextBlockData*>(blockToKeep.userData()));
    }
    const auto blockFormat = blockToKeep.blockFormat();
    const auto blockCharFormat = blockToKeep.charFormat();

    if (_direction == BlockDeleteDirection::Forward) {
        _cursor.deleteChar();
    } else {
        _cursor.deletePreviousChar();
    }

    _cursor.block().setUserData(blockData);
    _cursor.setBlockFormat(blockFormat);
    _cursor.setBlockCharFormat(blockCharFormat);
}


/**
 * @brief Найти предыдущий элемент, который можно изолировать
 */
TextModelItem* previousVisibleItem(TextModelItem* _item)
{
    if (!_item || !_item->hasParent()) {
        return nullptr;
    }
    TextModelItem* parent = _item->parent();
    int currentRow = parent->rowOfChild(_item);
    //
    // Проверяем предыдущие элементы на том же уровне
    //
    if (currentRow > 0) {
        for (int i = currentRow - 1; i >= 0; --i) {
            const auto previousSiblingItem = parent->childAt(i);
            if (previousSiblingItem
                && (previousSiblingItem->type() == TextModelItemType::Folder
                    || previousSiblingItem->type() == TextModelItemType::Group)) {
                return previousSiblingItem;
            }
        }
    }
    //
    // Проверяем родителя
    //
    if ((parent->type() == TextModelItemType::Folder
         || parent->type() == TextModelItemType::Group)) {
        return parent;
    }
    return previousVisibleItem(parent);
}

} // namespace

enum class DocumentState { Undefined, Loading, Changing, Correcting, Ready };


class TextDocument::Implementation
{
public:
    explicit Implementation(TextDocument* _document);

    /**
     * @brief Получить шаблон оформления текущего документа
     */
    const TextTemplate& documentTemplate() const;

    /**
     * @brief Получить элемент блока
     */
    TextModelItem* itemFor(const QTextBlock& _block) const;
    TextModelItem* itemFor(const TextCursor& _cursor) const;

    /**
     * @brief Скорректировать позиции элементов на заданную дистанцию
     */
    void correctPositionsToItems(std::map<int, TextModelItem*>::iterator _from, int _distance);
    void correctPositionsToItems(int _fromPosition, int _distance);

    /**
     * @brief Считать содержимое элмента модели с заданным индексом
     *        и вставить считанные данные в текущее положение курсора
     */
    void readModelItemContent(int _itemRow, const QModelIndex& _parent, TextCursor& _cursor,
                              bool& _isFirstParagraph);

    /**
     * @brief Считать содержимое вложенных в заданный индекс элементов
     *        и вставить считанные данные в текущее положение курсора
     */
    void readModelItemsContent(const QModelIndex& _parent, TextCursor& _cursor,
                               bool& _isFirstParagraph);

    /**
     * @brief Скорректировать документ, если это возможно
     */
    void tryToCorrectDocument();


    /**
     * @brief Владелец
     */
    TextDocument* q = nullptr;

    /**
     * @brief Находится ли документ в состоянии изменения
     */
    bool isEditTransactionActive = false;

    /**
     * @brief Текущее состояние документа
     */
    DocumentState state = DocumentState::Undefined;
    QPointer<BusinessLayer::TextModel> model;
    bool canChangeModel = true;
    std::map<int, TextModelItem*> positionsToItems;
    QScopedPointer<AbstractTextCorrector> corrector;

    /**
     * @brief Дебаунсер для корректировки текста после изменений в модели
     * @note Тут нужен именно дебаунсинг, т.к. некоторые изменения в модели могут быть
     *       несгруппированными, поэтому чтобы на каждое изменение не делать корректировки
     *       группируем их в конце очереди событий
     */
    Debouncer modelChangeCorrectionDebouncer;
};

TextDocument::Implementation::Implementation(TextDocument* _document)
    : q(_document)
    , modelChangeCorrectionDebouncer(0)
{
}

const TextTemplate& TextDocument::Implementation::documentTemplate() const
{
    return TemplatesFacade::textTemplate(model);
}

TextModelItem* TextDocument::Implementation::itemFor(const QTextBlock& _block) const
{
    if (_block.userData() == nullptr) {
        return {};
    }

    const auto blockData = static_cast<TextBlockData*>(_block.userData());
    if (blockData == nullptr) {
        return {};
    }

    return blockData->item();
}

TextModelItem* TextDocument::Implementation::itemFor(const TextCursor& _cursor) const
{
    return itemFor(_cursor.block());
}

void TextDocument::Implementation::correctPositionsToItems(
    std::map<int, TextModelItem*>::iterator _from, int _distance)
{
    if (_from == positionsToItems.end() || _distance == 0) {
        return;
    }

    //
    // Сначала атомарно вынимаем весь изменяемый хвост, корректируем ключи
    //
    std::vector<decltype(positionsToItems)::node_type> correctedItems;
    correctedItems.reserve(std::distance(_from, positionsToItems.end()));
    while (_from != positionsToItems.end()) {
        const auto itemToCorrect = _from++;
        auto item = positionsToItems.extract(itemToCorrect);
        item.key() += _distance;
        correctedItems.emplace_back(std::move(item));
    }
    //
    // ... а потом возвращаем элементы обратно
    //
    for (auto& item : correctedItems) {
        const auto insertionResult = positionsToItems.insert(std::move(item));
        Q_ASSERT_X(insertionResult.inserted,
                   "TextDocument::Implementation::correctPositionsToItems",
                   "Position correction produced duplicate item positions");
    }
}

void TextDocument::Implementation::correctPositionsToItems(int _fromPosition, int _distance)
{
    correctPositionsToItems(positionsToItems.lower_bound(_fromPosition), _distance);
}

void TextDocument::Implementation::readModelItemContent(int _itemRow, const QModelIndex& _parent,
                                                        TextCursor& _cursor,
                                                        bool& _isFirstParagraph)
{
    const auto itemIndex = model->index(_itemRow, 0, _parent);
    const auto item = model->itemForIndex(itemIndex);
    switch (item->type()) {
    case TextModelItemType::Folder: {
        break;
    }

    case TextModelItemType::Group: {
        break;
    }

    case TextModelItemType::Splitter: {
        const auto splitterItem = static_cast<TextModelSplitterItem*>(item);
        switch (splitterItem->splitterType()) {
        case TextModelSplitterItemType::Start: {
            // В старых проектах или во вставленном фрагменте может не быть
            // конца предыдущей таблицы. Независимые реплики не вкладываются.
            if (TextModelSplitterItem::isDialogueModel(model)) {
                if (auto* table = _cursor.currentTable()) {
                    _cursor.setPosition(table->lastPosition() + 1);
                    _isFirstParagraph = false;
                }
            }

            //
            // Если это не первый абзац, вставим блок для него
            //
            if (!_isFirstParagraph) {
                _cursor.insertBlock();
            }
            //
            // ... в противном же случае, новый блок нет необходимости вставлять
            //
            else {
                _isFirstParagraph = false;
            }

            //
            // Скорректируем позиции последующих элементов
            //
            correctPositionsToItems(_cursor.position(), 4);

            //
            // Запомним позицию разделителя
            //
            positionsToItems.emplace(_cursor.position(), splitterItem);

            //
            // Назначим блоку перед таблицей формат PageSplitter
            //
            auto insertPageSplitter = [&_cursor, this] {
                const auto& style
                    = documentTemplate().paragraphStyle(TextParagraphType::PageSplitter);
                _cursor.setBlockFormat(style.blockFormat());
                _cursor.setBlockCharFormat(style.charFormat());
                _cursor.setCharFormat(style.charFormat());
            };
            insertPageSplitter();
            //
            // ... и сохраним данные блока
            //
            auto blockData = new TextBlockData(splitterItem);
            _cursor.block().setUserData(blockData);

            //
            // Вставляем таблицу
            //
            q->insertTable(_cursor);

            //
            // Назначим блоку после таблицы формат PageSplitter
            //
            insertPageSplitter();

            //
            // После вставки таблицы нужно завершить транзакцию изменения документа,
            // чтобы корректно считывались таблицы в положении курсора
            //
            _cursor.restartEditBlock();

            //
            // Помещаем курсор в первую ячейку для дальнейшего наполнения
            //
            _cursor.movePosition(QTextCursor::PreviousBlock, QTextCursor::MoveAnchor, 2);
            //
            // ... и помечаем, что вставлять новый блок нет необходимости
            //
            _isFirstParagraph = true;

            break;
        }

        case TextModelSplitterItemType::End: {
            // Лишний разделитель не должен перезаписать данные следующего абзаца.
            if (TextModelSplitterItem::isDialogueModel(model) && !_cursor.currentTable()) {
                break;
            }
            //
            // Блок завершения таблицы уже был вставлен, при вставке начала и самой таблицы,
            // поэтому тут лишь сохраняем его в карту позиций элементов
            //
            _cursor.movePosition(QTextCursor::NextBlock);
            positionsToItems.emplace(_cursor.position(), splitterItem);
            //
            // ... и сохраняем в блоке информацию об элементе
            //
            auto blockData = new TextBlockData(splitterItem);
            _cursor.block().setUserData(blockData);

            break;
        }

        default:
            break;
        }

        break;
    }

    case TextModelItemType::Text: {
        const auto textItem = static_cast<TextModelTextItem*>(item);

        //
        // Пустой блок ячейки занимаем новым элементом, а если в ячейке уже есть абзацы (например,
        // при отмене удаления первого абзаца колонки), то новый вставляем перед ними, а данные
        // первого абзаца ячейки переносим вместе с его текстом в следующий блок
        //
        auto freeCellBlock = [this, &_cursor] {
            auto block = _cursor.block();
            const auto cellBlockData = static_cast<TextBlockData*>(block.userData());
            if (cellBlockData == nullptr || cellBlockData->item() == nullptr
                || cellBlockData->item()->type() != TextModelItemType::Text) {
                return;
            }

            auto blockData = new TextBlockData(cellBlockData);
            block.setUserData(nullptr);
            correctPositionsToItems(_cursor.position(), 1);
            _cursor.insertBlock();
            _cursor.block().setUserData(blockData);
            _cursor.movePosition(QTextCursor::PreviousBlock);
        };

        //
        // Если новый блок должен быть в другой колонке
        //
        if (_cursor.inTable() && _cursor.inFirstColumn()) {
            //
            // Если флаг размещения в таблице ещё не задан, то оставляем в той колонке,
            // в которой работаем в данный момент
            //
            if (textItem->isInFirstColumn().value_or(true) == false) {
                //
                // Переходим к следующей колонке
                //
                _cursor.movePosition(QTextCursor::NextBlock);
                freeCellBlock();
                //
                // ... и помечаем, что вставлять новый блок нет необходимости
                //
                _isFirstParagraph = true;
            }
        }

        //
        // Если вставляемый элемент должен быть в таблице, а курсор стоит на разделителе
        //
        if (auto item = itemFor(_cursor);
            item != nullptr && item->type() == TextModelItemType::Splitter) {
            const auto splitterItem = static_cast<TextModelSplitterItem*>(item);
            if (splitterItem->splitterType() == TextModelSplitterItemType::Start
                && textItem->isInFirstColumn().has_value()) {
                //
                // Зайдём внутрь таблицы
                //
                _cursor.movePosition(TextCursor::NextBlock);
                freeCellBlock();
                //
                // ... и пометим, что вставлять новый блок нет нужны
                //
                _isFirstParagraph = true;
            }
        }

        //
        // Формируем стиль блока
        //
        const auto& style = documentTemplate().paragraphStyle(textItem->paragraphType());
        auto blockFormat = style.blockFormat(_cursor.inTable());
        //
        // ... для докараций, добавим дополнительные флаги
        //
        if (textItem->isCorrection()) {
            blockFormat.setProperty(TextBlockStyle::PropertyIsCorrection, true);
            blockFormat.setProperty(PageTextEdit::PropertyDontShowCursor, true);
        }
        if (textItem->isCorrectionContinued()) {
            blockFormat.setProperty(TextBlockStyle::PropertyIsCorrectionContinued, true);
            blockFormat.setTopMargin(0);
        }
        if (textItem->isBreakCorrectionStart()) {
            blockFormat.setProperty(TextBlockStyle::PropertyIsBreakCorrectionStart, true);
        }
        if (textItem->isBreakCorrectionEnd()) {
            blockFormat.setProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd, true);
        }
        //
        // ... выравнивание
        //
        if (textItem->alignment().has_value()) {
            blockFormat.setAlignment(textItem->alignment().value());
        }

        //
        // При корректировке положений блоков нужно учитывать перенос строки:
        // - если это не первый абзац, вставим блок для него
        // - в противном же случае, новый блок нет необходимости вставлять
        //
        const int additionalDistance = _isFirstParagraph ? 0 : 1;
        if (_isFirstParagraph) {
            _isFirstParagraph = false;
            _cursor.setBlockFormat(blockFormat);
            _cursor.setBlockCharFormat(style.charFormat());
            _cursor.setCharFormat(style.charFormat());
        } else {
            _cursor.insertBlock(blockFormat, style.charFormat());
        }

        //
        // Запомним позицию элемента
        //
        correctPositionsToItems(_cursor.position(), textItem->text().length() + additionalDistance);
        positionsToItems.emplace(_cursor.position(), textItem);

        //
        // Вставим текст абзаца
        //
        const auto textToInsert = TextHelper::fromHtmlEscaped(textItem->text());
        _cursor.insertText(textToInsert);

        //
        // Вставим данные блока
        //
        auto blockData = new TextBlockData(textItem);
        _cursor.block().setUserData(blockData);

        //
        // Вставим форматирование
        //
        applyInlineFormats(_cursor, textItem);

        //
        // Настроим видимость блока
        //
        if (corrector != nullptr) {
            _cursor.block().setVisible(corrector->isBlockVisible(textItem->paragraphType()));
        }

        break;
    }

    default: {
        Q_ASSERT(false);
        break;
    }
    }
}

void TextDocument::Implementation::readModelItemsContent(const QModelIndex& _parent,
                                                         TextCursor& _cursor,
                                                         bool& _isFirstParagraph)
{
    for (int itemRow = 0; itemRow < model->rowCount(_parent); ++itemRow) {
        readModelItemContent(itemRow, _parent, _cursor, _isFirstParagraph);

        //
        // Считываем информацию о детях
        //
        const auto itemIndex = model->index(itemRow, 0, _parent);
        readModelItemsContent(itemIndex, _cursor, _isFirstParagraph);
    }
}

void TextDocument::Implementation::tryToCorrectDocument()
{
    if (state != DocumentState::Ready || model.isNull() || corrector.isNull()) {
        return;
    }

    QScopedValueRollback temporatryState(state, DocumentState::Correcting);
    corrector->makePlannedCorrection(model->contentRevision());
}


// ****


TextDocument::TextDocument(QObject* _parent)
    : QTextDocument(_parent)
    , d(new Implementation(this))
{
    connect(this, &TextDocument::contentsChange, this, &TextDocument::updateModelOnContentChange);
    connect(this, &TextDocument::contentsChanged, this, [this] { d->tryToCorrectDocument(); });
    connect(&d->modelChangeCorrectionDebouncer, &Debouncer::gotWork, this,
            [this] { d->tryToCorrectDocument(); });
}

TextDocument::~TextDocument() = default;

bool TextDocument::isEditTransactionActive()
{
    return d->isEditTransactionActive;
}

void TextDocument::setModel(BusinessLayer::TextModel* _model, bool _canChangeModel)
{
    d->state = DocumentState::Loading;

    if (d->model) {
        d->model->disconnect(this);
    }

    d->model = _model;
    d->canChangeModel = _canChangeModel;
    d->positionsToItems.clear();

    //
    // Сбрасываем корректор
    //
    if (d->corrector != nullptr) {
        d->corrector->clear();
    }

    //
    // Аккуратно очищаем текст, чтобы не сломать форматирование самого документа
    //
    TextCursor cursor(this);
    cursor.beginEditBlock();
    cursor.select(QTextCursor::Document);
    cursor.deleteChar();
    cursor.block().setUserData(nullptr);
    cursor.endEditBlock();

    if (d->model == nullptr) {
        d->state = DocumentState::Ready;
        return;
    }

    if (d->corrector != nullptr) {
        d->corrector->setTemplateId(d->documentTemplate().id());
    }

    //
    // Обновим шрифт документа, в моменте когда текста нет
    //
    const auto templateDefaultFont = d->documentTemplate().baseFont();
    if (defaultFont() != templateDefaultFont) {
        setDefaultFont(templateDefaultFont);
    }

    {
        // Qt должен обновлять структуру таблиц после каждой вставки. Вёрстку
        // промежуточных состояний можно отложить до заполнения документа.
        Starc::PagedTextLayout::DialogueLoad load(this);
        cursor.beginEditBlock();
        bool isFirstParagraph = true;
        d->readModelItemsContent({}, cursor, isFirstParagraph);
        cursor.endEditBlock();
    }

    //
    // Настроим соединения
    //
    connect(d->model, &TextModel::modelAboutToBeReset, this, [this] {
        //
        // При сбросе модели, делаем финт ушами
        // - сначала отключаемся от модели
        // - а потом переустанавливаем модель по сигналу завершения сброса
        //

        emit documentAboutToBeRebuilt();
        auto model = d->model;
        setModel(nullptr);

        connect(model, &TextModel::modelReset, this, [this, model] {
            setModel(model);
            processModelReset();
        });
    });
    connect(
        d->model, &TextModel::dataChanged, this,
        [this](const QModelIndex& _topLeft, const QModelIndex& _bottomRight,
               const QVector<int>& _roles) {
            if (d->state != DocumentState::Ready || d->isEditTransactionActive) {
                return;
            }

            if (_roles.size() == 1
                && (_roles.constFirst() == TextModelGroupItem::GroupNumberRole
                    || _roles.constFirst() == TextModelTextItem::TextNumberRole)) {
                return;
            }

            Q_ASSERT(_topLeft == _bottomRight);

            QScopedValueRollback temporatryState(d->state, DocumentState::Changing);
            d->modelChangeCorrectionDebouncer.orderWork();

            const auto position = itemStartPosition(_topLeft);
            if (position < 0) {
                return;
            }

            const auto item = d->model->itemForIndex(_topLeft);
            if (item->type() != TextModelItemType::Text) {
                //
                // ... если у нас изменились параметры сцены, то нужно сделать фиктивное изменение,
                //     чтобы корректоры могли корректно обработать вещи, связанные с параметрами
                //     самих сцен
                //
                if (item->type() == TextModelItemType::Group && item->hasChildren()
                    && item->childAt(0)->type() == TextModelItemType::Text) {
                    d->corrector->planCorrection(position, 0, 0);
                }

                return;
            }

            const auto textItem = static_cast<TextModelTextItem*>(item);

            TextCursor cursor(this);
            cursor.setPosition(position);
            cursor.beginEditBlock();

            //
            // Если элемент расположен там, где и должен быть, обновим его
            //
            if (textItem->isInFirstColumn().has_value() == cursor.inTable()) {
                //
                // ... тип параграфа
                //
                if (TextBlockStyle::forBlock(cursor.block()) != textItem->paragraphType()) {
                    applyParagraphType(textItem->paragraphType(), cursor);
                    //
                    // ... а также его видимость
                    //
                    if (d->corrector != nullptr) {
                        cursor.block().setVisible(
                            d->corrector->isBlockVisible(textItem->paragraphType()));
                    }
                }
                //
                // ... выравнивание
                //
                if (textItem->alignment().has_value()
                    && cursor.blockFormat().alignment() != textItem->alignment()) {
                    //
                    // ... если пользователь задал выравнивание
                    //
                    auto blockFormat = cursor.blockFormat();
                    blockFormat.setAlignment(textItem->alignment().value());
                    cursor.setBlockFormat(blockFormat);
                } else if (!textItem->alignment().has_value()
                           && cursor.blockFormat().alignment()
                               != d->documentTemplate()
                                      .paragraphStyle(textItem->paragraphType())
                                      .align()) {
                    //
                    // ... если выравнивание должно быть, как в стиле
                    //
                    auto blockFormat = cursor.blockFormat();
                    blockFormat.setAlignment(
                        d->documentTemplate().paragraphStyle(textItem->paragraphType()).align());
                    cursor.setBlockFormat(blockFormat);
                }
                //
                // ... текст
                //
                if (cursor.block().text() != textItem->text()) {
                    //
                    // Корректируем позиции всех элментов идущих за обновляемым
                    //
                    const auto distanse
                        = textItem->text().length() - cursor.block().text().length();
                    d->correctPositionsToItems(position + 1, distanse);

                    //
                    // Меняем только отличающиеся фрагменты, чтобы QTextCursor сохранил
                    // позицию и оба конца выделения в неизменённом тексте.
                    //
                    const auto diffs
                        = diff_match_patch().diff_main(cursor.block().text(), textItem->text());
                    for (const auto& diff : diffs) {
                        switch (diff.operation) {
                        case EQUAL:
                            cursor.setPosition(cursor.position() + diff.text.length());
                            break;
                        case DELETE:
                            cursor.setPosition(cursor.position() + diff.text.length(),
                                               QTextCursor::KeepAnchor);
                            cursor.removeSelectedText();
                            break;
                        case INSERT:
                            cursor.insertText(diff.text);
                            break;
                        }
                    }
                }
                //
                // ... редакторские заметки и форматирование
                //
                {
                    //
                    // TODO: придумать, как не перезаписывать форматирование каждый раз
                    //

                    //
                    // Сбросим текущее форматирование
                    //
                    cursor.movePosition(QTextCursor::StartOfBlock);
                    cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                    const auto blockType = TextBlockStyle::forBlock(cursor.block());
                    const auto& blockStyle = d->documentTemplate().paragraphStyle(blockType);
                    cursor.setBlockCharFormat(blockStyle.charFormat());
                    cursor.setCharFormat(blockStyle.charFormat());

                    //
                    // Применяем форматирование из форматов и редакторских заметок элемента
                    //
                    applyInlineFormats(cursor, textItem);
                }
                //
                // ... разрыв
                //
                if (cursor.blockFormat().boolProperty(
                        TextBlockStyle::PropertyIsBreakCorrectionStart)
                    && !textItem->isBreakCorrectionStart()) {
                    auto clearFormat = cursor.blockFormat();
                    clearFormat.clearProperty(TextBlockStyle::PropertyIsBreakCorrectionStart);
                    cursor.setBlockFormat(clearFormat);
                    //
                    // ... в обратную сторону не делаем, т.к. это реализует сам корректор текста
                    //
                }
            }
            //
            // А если нужно скорректировать позицию элемента
            //
            else {
                //
                // ... то удалим его старую версию
                //
                cursor.movePosition(TextCursor::EndOfBlock, TextCursor::KeepAnchor);
                const auto positionsCorrectionDelta = cursor.selectedText().length();
                if (cursor.hasSelection()) {
                    cursor.deleteChar();
                }
                //
                // ... удаляем блок в карте
                //
                d->positionsToItems.erase(cursor.position());
                //
                // ... и корректируем позиции элементов
                //
                d->correctPositionsToItems(cursor.position(), -1 * positionsCorrectionDelta);
                //
                // ... удалим сам блок и при этом нужно сохранить данные и формат предыдущего блока
                //
                const auto previousBlock = cursor.block().previous();
                TextBlockData* previousBlockData = nullptr;
                if (previousBlock.userData() != nullptr) {
                    previousBlockData
                        = new TextBlockData(static_cast<TextBlockData*>(previousBlock.userData()));
                }
                const auto previousBlockFormat = previousBlock.blockFormat();
                cursor.deletePreviousChar();
                cursor.block().setUserData(previousBlockData);
                cursor.setBlockFormat(previousBlockFormat);
                d->correctPositionsToItems(cursor.position(), -1);

                //
                // ... и вставим новую
                //
                if (*textItem->isInFirstColumn()) {
                    while (!cursor.inTable() || !cursor.inFirstColumn()) {
                        cursor.movePosition(TextCursor::PreviousBlock);
                        cursor.movePosition(TextCursor::EndOfBlock);
                    }
                } else {
                    while (!cursor.inTable()) {
                        cursor.movePosition(TextCursor::PreviousBlock);
                        cursor.movePosition(TextCursor::EndOfBlock);
                    }
                }
                bool isFirstParagraph
                    = TextBlockStyle::forBlock(cursor.block()) == TextParagraphType::Undefined;
                d->readModelItemContent(_topLeft.row(), _topLeft.parent(), cursor,
                                        isFirstParagraph);
            }

            cursor.endEditBlock();
        });
    connect(d->model, &TextModel::rowsInserted, this,
            [this](const QModelIndex& _parent, int _from, int _to) {
                if (d->state != DocumentState::Ready || d->isEditTransactionActive) {
                    return;
                }

                QScopedValueRollback temporatryState(d->state, DocumentState::Changing);
                d->modelChangeCorrectionDebouncer.orderWork();

                //
                // Игнорируем добавление пустых сцен и папок
                //
                const auto item = d->model->itemForIndex(d->model->index(_from, 0, _parent));
                if ((item->type() == TextModelItemType::Folder
                     || item->type() == TextModelItemType::Group)
                    && !item->hasChildren()) {
                    return;
                }

                //
                // Определим позицию курсора откуда нужно начинать вставку
                //
                QModelIndex cursorItemIndex;
                if (_from > 0) {
                    cursorItemIndex = d->model->index(_from - 1, 0, _parent);

                    //
                    // В кейсе, когда вставляется новая папка/группа перед уже существующей и
                    // существующую нужно перенести после неё, добавляем дополнительное условие на
                    // определение позиции, т.к. у новой папки/группы ещё нет элементов и мы не
                    // знаем о её позиции, поэтому берём предыдущую, либо смотрим в конец общего
                    // родителя
                    //
                    const auto cursorItem = d->model->itemForIndex(cursorItemIndex);
                    if ((cursorItem->type() == TextModelItemType::Folder
                         || cursorItem->type() == TextModelItemType::Group)
                        && !cursorItem->hasChildren()) {
                        if (_from > 1) {
                            cursorItemIndex = d->model->index(_from - 2, 0, _parent);
                        } else {
                            cursorItemIndex
                                = d->model->index(_parent.row() - 1, 0, _parent.parent());
                        }
                    }
                } else {
                    cursorItemIndex = d->model->index(_parent.row() - 1, 0, _parent.parent());
                }
                //
                bool isFirstParagraph = !cursorItemIndex.isValid();
                const int cursorPosition = isFirstParagraph ? 0 : itemEndPosition(cursorItemIndex);
                if (cursorPosition < 0) {
                    return;
                }

                //
                // Собственно вставляем контент
                //
                TextCursor cursor(this);
                cursor.beginEditBlock();

                cursor.setPosition(cursorPosition);
                if (isFirstParagraph) {
                    //
                    // Если первый параграф и это не вставка блока в самого себя (а такое возможно
                    // как минимум в кейсе, когда в сценарии два блока - заголовок сцены и действие
                    // и заголовок сцены меняется на бит, что приводит как бы к удалению блоков из
                    // сцены и их вставке в бит), то нужно перенести блок со своими данными дальше
                    //
                    if (begin().userData() != nullptr
                        && static_cast<TextBlockData*>(begin().userData())->item() != item) {
                        TextBlockData* blockData = nullptr;
                        auto block = cursor.block();
                        if (block.userData() != nullptr) {
                            blockData
                                = new TextBlockData(static_cast<TextBlockData*>(block.userData()));
                            block.setUserData(nullptr);
                        }
                        cursor.insertBlock();
                        cursor.block().setUserData(blockData);
                        //
                        // И вернуться назад, для вставки данныхшт
                        //
                        cursor.movePosition(QTextCursor::PreviousBlock);
                        //
                        // Корректируем позиции всех блоков на один символ
                        //
                        d->correctPositionsToItems(0, 1);
                    }
                } else {
                    cursor.movePosition(QTextCursor::EndOfBlock);
                }

                for (int itemRow = _from; itemRow <= _to; ++itemRow) {
                    d->readModelItemContent(itemRow, _parent, cursor, isFirstParagraph);

                    //
                    // Считываем информацию о детях
                    //
                    const auto itemIndex = d->model->index(itemRow, 0, _parent);
                    d->readModelItemsContent(itemIndex, cursor, isFirstParagraph);
                }

                cursor.endEditBlock();
            });
    connect(
        d->model, &TextModel::rowsAboutToBeRemoved, this,
        [this](const QModelIndex& _parent, int _from, int _to) {
            if (d->state != DocumentState::Ready || d->isEditTransactionActive) {
                return;
            }

            QScopedValueRollback temporatryState(d->state, DocumentState::Changing);
            d->modelChangeCorrectionDebouncer.orderWork();

            const QModelIndex fromIndex = d->model->index(_from, 0, _parent);
            if (!fromIndex.isValid()) {
                return;
            }
            auto fromPosition = itemStartPosition(fromIndex);
            if (fromPosition < 0) {
                return;
            }

            //
            // Если происходит удаление одного лишь разделителя таблицы, то удаляем таблицу,
            // а все блоки переносим за таблицу
            //
            auto item = d->model->itemForIndex(fromIndex);
            if (_from == _to && item->type() == TextModelItemType::Splitter) {
                auto splitterItem = static_cast<TextModelSplitterItem*>(item);

                //
                // ... убираем таблицу, если она ещё не была удалена
                //
                TextCursor cursor(this);
                cursor.setPosition(fromPosition);
                if (TextBlockStyle::forBlock(cursor.block()) == TextParagraphType::PageSplitter) {
                    int row = _from + 1;
                    if (splitterItem->splitterType() == TextModelSplitterItemType::End) {
                        //
                        // ... идём в начало таблицы
                        //
                        do {
                            cursor.movePosition(TextCursor::PreviousBlock);
                            --row;
                        } while (TextBlockStyle::forCursor(cursor)
                                 != TextParagraphType::PageSplitter);
                        fromPosition = cursor.position();
                    }
                    //
                    // ... заходим в таблицу
                    //
                    cursor.movePosition(TextCursor::NextBlock);

                    //
                    // Берём второй курсор, куда будем переносить блоки
                    //
                    auto insertCursor = cursor;
                    while (TextBlockStyle::forBlock(insertCursor.block())
                           != TextParagraphType::PageSplitter) {
                        insertCursor.movePosition(TextCursor::NextBlock);
                        insertCursor.movePosition(TextCursor::EndOfBlock);
                    }
                    bool isFirstParagraph = false;

                    //
                    // Идём по таблице
                    //
                    while (TextBlockStyle::forBlock(cursor.block())
                           != TextParagraphType::PageSplitter) {
                        //
                        // ... удаляем блок в таблице
                        //
                        cursor.movePosition(TextCursor::EndOfBlock, TextCursor::KeepAnchor);
                        const auto positionsCorrectionDelta = cursor.selectedText().length();
                        if (cursor.hasSelection()) {
                            cursor.deleteChar();
                        }
                        //
                        // ... удаляем блок в карте
                        //
                        d->positionsToItems.erase(cursor.position());
                        //
                        // ... и корректируем позиции элементов
                        //
                        d->correctPositionsToItems(cursor.position(),
                                                   -1 * positionsCorrectionDelta);

                        //
                        // ... если всё ещё в одной колонке, то удаляем текущий пустой блок
                        //
                        const auto currentBlockInFirstColumnAttribute = cursor.inFirstColumn();
                        if (cursor.movePosition(TextCursor::NextBlock, TextCursor::KeepAnchor)) {
                            if (currentBlockInFirstColumnAttribute == cursor.inFirstColumn()) {
                                cursor.deleteChar();
                                d->correctPositionsToItems(cursor.position(), -1);
                            }
                            //
                            // ... если перешли в другую колонку, то сбросим выделение
                            //
                            else {
                                cursor.clearSelection();
                            }
                        }
                        //
                        // ... если дошли до конца таблицы, то переходим в следующий блок
                        //
                        else {
                            cursor.movePosition(TextCursor::NextBlock);
                        }

                        //
                        // ... вставляем этот же блок после таблицы
                        //
                        d->readModelItemContent(row++, fromIndex.parent(), insertCursor,
                                                isFirstParagraph);
                    }

                    //
                    // Удаляем саму таблицу
                    //
                    cursor.movePosition(QTextCursor::NextBlock);
                    //
                    // ... и при этом нужно сохранить данные блока и его формат
                    //
                    TextBlockData* blockData = nullptr;
                    Q_ASSERT(cursor.block().userData());
                    if (cursor.block().userData() != nullptr) {
                        blockData = new TextBlockData(
                            static_cast<TextBlockData*>(cursor.block().userData()));
                    }
                    const auto blockFormat = cursor.block().blockFormat();
                    //
                    cursor.movePosition(QTextCursor::PreviousBlock, QTextCursor::KeepAnchor);
                    cursor.movePosition(QTextCursor::PreviousBlock, QTextCursor::KeepAnchor);
                    cursor.deletePreviousChar();
                    //
                    cursor.block().setUserData(blockData);
                    cursor.setBlockFormat(blockFormat);

                    //
                    // Корректируем карту позиций блоков
                    //
                    auto fromIter = d->positionsToItems.lower_bound(fromPosition);
                    auto endIter = std::next(fromIter, 2);
                    d->positionsToItems.erase(fromIter, endIter);

                    //
                    // Корректируем позиции элементов
                    //
                    d->correctPositionsToItems(cursor.position(), -4);
                }

                return;
            }

            //
            // Если удаляется изолированный элемент, то перенесем изоляцию на предыдущий
            //
            if (d->corrector != nullptr && d->corrector->visibleTopLevelItem() == item) {
                const auto newVisibleItem
                    = previousVisibleItem(d->corrector->visibleTopLevelItem());
                d->corrector->setVisibleTopLevelItem(newVisibleItem);
            }

            const QModelIndex toIndex = d->model->index(_to, 0, _parent);
            if (!toIndex.isValid()) {
                return;
            }
            const auto toPosition = itemEndPosition(toIndex);
            if (toPosition < 0) {
                return;
            }

            TextCursor cursor(this);
            cursor.setPosition(fromPosition);
            cursor.setPosition(toPosition, QTextCursor::KeepAnchor);
            cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            if (!cursor.hasSelection() && !cursor.block().text().isEmpty()) {
                return;
            }

            //
            // Корректируем карту позиций элементов
            //
            auto fromIter = d->positionsToItems.lower_bound(cursor.selectionInterval().from);
            auto endIter = d->positionsToItems.lower_bound(cursor.selectionInterval().to);
            //
            // ... если удаление заканчивается на пустом абзаце, берём следующий за ним элемент
            //
            if (cursor.block().text().isEmpty()) {
                endIter = std::next(endIter);
            }
            //
            // ... определим дистанцию занимаемую удаляемыми элементами
            //
            const auto distance = endIter->first - fromIter->first;
            //
            // ... удаляем сами элементы из карты
            //
            d->positionsToItems.erase(fromIter, endIter);
            //
            // ... корректируем позиции остальных элементов
            //
            d->correctPositionsToItems(cursor.selectionInterval().to, -1 * distance);

            cursor.beginEditBlock();
            if (cursor.hasSelection()) {
                cursor.deleteChar();
            }

            //
            // Если это самый первый блок, то нужно удалить на один символ больше, чтобы удалить
            // сам блок
            //
            if (fromPosition == 0) {
                //
                // Если это не конец документа, удалим перенос строки
                //
                if (!cursor.atEnd()) {
                    deleteBlock(cursor, BlockDeleteDirection::Forward);
                }
                //
                // А если конец (документ остаётся пустым), то затрём данные блока
                //
                else {
                    cursor.block().setUserData(nullptr);
                }
            }
            //
            // Если это не самый первый блок
            //
            else if (fromPosition > 0) {
                //
                // ... если это верхний блок в какой-либо из колонок таблицы,
                //     то берём на один символ вперёд
                //
                const bool isFirstBlockOfFirstColumn = cursor.inFirstColumn()
                    && TextBlockStyle::forBlock(cursor.block().previous())
                        == TextParagraphType::PageSplitter;
                auto previousBlockCursor = cursor;
                previousBlockCursor.movePosition(QTextCursor::PreviousBlock);
                const bool isFirstBlockOfSecondColumn
                    = !cursor.inFirstColumn() && previousBlockCursor.inFirstColumn();
                if (isFirstBlockOfFirstColumn || isFirstBlockOfSecondColumn) {
                    //
                    // ... если курсор стоит в последнем блоке таблицы, то переход между блоками,
                    //     или граница таблицы не удаляются, поэтому нужно добавить единичку к
                    //     положению всех последующих блоков, а также удалить данные блока
                    //
                    if (TextBlockStyle::forBlock(cursor.block().next())
                        == TextParagraphType::PageSplitter) {
                        cursor.block().setUserData(nullptr);
                        d->correctPositionsToItems(cursor.selectionInterval().to, 1);
                    }
                    //
                    // ... если же дальше есть блоки, удаляем перенос строки и действуем стандартно
                    //
                    else {
                        deleteBlock(cursor, BlockDeleteDirection::Forward);
                    }
                }
                //
                // ... в остальных случаях берём на один символ назад, чтобы удалить сам блок
                //
                else {
                    deleteBlock(cursor, BlockDeleteDirection::Backward);
                }
            }
            cursor.endEditBlock();
        });
    //
    // Группируем массовые изменения, чтобы не мелькать пользователю перед глазами, но только в
    // случае, если массовые изменения были инициированы извне, а не во время изменения модели самим
    // документом
    //
    connect(d->model, &TextModel::rowsAboutToBeChanged, this, [this] {
        if (d->state == DocumentState::Changing) {
            return;
        }

        TextCursor(this).beginEditBlock();
    });
    connect(d->model, &TextModel::rowsChanged, this, [this] {
        if (d->state == DocumentState::Changing) {
            return;
        }

        //
        // Завершаем групповое изменение, но при этом обходим стороной корректировки документа,
        // т.к. всё это происходило в модели и документ уже находится в синхронизированном с
        // моделью состоянии
        //
        d->state = DocumentState::Changing;
        TextCursor(this).endEditBlock();
        d->state = DocumentState::Ready;

        //
        // После того, как все изменения были выполнены, пробуем скорректировать документ
        //
        d->tryToCorrectDocument();
    });

    d->state = DocumentState::Ready;

    //
    // Корректируем документ после загрузки
    //
    correctEntireDocument();
}

TextModel* TextDocument::model() const
{
    return d->model;
}

void TextDocument::setCorrectionOptions(const QStringList& _options)
{
    if (d->corrector == nullptr) {
        return;
    }

    d->corrector->setCorrectionOptions(_options);
}

void TextDocument::finishDelayedCorrections()
{
    //
    // Корректировка может быть запланирована и без активного таймера, например при сбросе модели,
    // поэтому прерываем ожидание дебаунсера, если оно было и форсим вызов корректировки
    //
    d->modelChangeCorrectionDebouncer.abortWork();
    d->tryToCorrectDocument();
}

QModelIndex TextDocument::visibleTopLeveLItem() const
{
    if (d->corrector == nullptr) {
        return {};
    }

    return d->model->indexForItem(d->corrector->visibleTopLevelItem());
}

void TextDocument::setVisibleTopLevelItem(const QModelIndex& _index)
{
    if (d->corrector == nullptr) {
        return;
    }

    //
    // Сюда может прилететь любой индекс, но сделать видимой мы должны как минимум сцену,
    // или группу, а так же папку
    //
    auto item = _index.isValid() ? d->model->itemForIndex(_index) : nullptr;
    if (item != nullptr && item->type() != TextModelItemType::Folder) {
        if (item->type() == TextModelItemType::Text
            || item->type() == TextModelItemType::Splitter) {
            item = item->parent();
        }
        //
        // ... изолировать можно любой элемент, кроме битов
        //
        if (item != nullptr && item->type() == TextModelItemType::Group) {
            auto groupItem = static_cast<TextModelGroupItem*>(item);
            if (groupItem->groupType() == TextGroupType::Beat) {
                item = item->parent();
            }
        }
    }

    const auto previousVisibleTopLevelItem = d->corrector->visibleTopLevelItem();
    d->corrector->setVisibleTopLevelItem(item);

    //
    // Уведомляем об изменении декорации вручную, т.к. данные иконки не влияют на содержимое модели
    // по-сути и их изменение не приведёт к срабатыванию механизмов оповещения модели об изменениях
    //
    auto updateItem = [this](TextModelItem* _item) {
        if (_item == nullptr) {
            return;
        }

        const auto itemIndex = d->model->indexForItem(_item);
        emit d->model->dataChanged(itemIndex, itemIndex, { Qt::DecorationRole });
    };
    updateItem(previousVisibleTopLevelItem);
    updateItem(item);
}

int TextDocument::itemPosition(const QModelIndex& _index, bool _fromStart)
{
    auto item = d->model->itemForIndex(_index);
    if (item == nullptr) {
        return -1;
    }

    while (item->childCount() > 0) {
        item = item->childAt(_fromStart ? 0 : item->childCount() - 1);
    }
    //
    // FIXME: оптимизировать это место
    //
    for (const auto& [key, value] : d->positionsToItems) {
        if (value == item) {
            return key;
        }
    }

    return -1;
}

int TextDocument::itemStartPosition(const QModelIndex& _index)
{
    return itemPosition(_index, true);
}

int TextDocument::itemEndPosition(const QModelIndex& _index)
{
    return itemPosition(_index, false);
}

QModelIndex TextDocument::itemIndex(const QTextBlock& _forBlock) const
{
    if (_forBlock.userData() == nullptr) {
        return {};
    }

    const auto blockData = static_cast<TextBlockData*>(_forBlock.userData());
    if (blockData == nullptr) {
        return {};
    }

    return d->model->indexForItem(blockData->item());
}

QColor TextDocument::itemColor(const QTextBlock& _forBlock) const
{
    if (_forBlock.userData() == nullptr) {
        return {};
    }

    const auto blockData = static_cast<TextBlockData*>(_forBlock.userData());
    if (blockData == nullptr) {
        return {};
    }

    const auto itemParent = blockData->item()->parent();
    if (itemParent == nullptr) {
        return {};
    }
    QColor color;
    if (itemParent->type() == TextModelItemType::Folder) {
        const auto folderItem = static_cast<const TextModelFolderItem*>(itemParent);
        color = folderItem->color();
    } else if (itemParent->type() == TextModelItemType::Group) {
        const auto groupItem = static_cast<const TextModelGroupItem*>(itemParent);
        color = groupItem->color();
    }

    return color;
}

static QVector<QColor> parentColors(const QTextBlock& _forBlock, bool _includeBeats)
{
    if (_forBlock.userData() == nullptr) {
        return {};
    }

    const auto blockData = static_cast<TextBlockData*>(_forBlock.userData());
    if (blockData == nullptr || blockData->item() == nullptr) {
        return {};
    }

    auto itemParent = blockData->item()->parent();
    if (itemParent == nullptr) {
        return {};
    }

    QVector<QColor> colors;
    while (itemParent != nullptr) {
        QColor itemParentColor;
        if (itemParent->type() == TextModelItemType::Folder) {
            const auto folderItem = static_cast<const TextModelFolderItem*>(itemParent);
            itemParentColor = folderItem->color();
        } else if (itemParent->type() == TextModelItemType::Group) {
            const auto groupItem = static_cast<const TextModelGroupItem*>(itemParent);
            if (!_includeBeats && groupItem->groupType() == TextGroupType::Beat) {
                itemParent = itemParent->parent();
                continue;
            }
            itemParentColor = groupItem->color();
        }

        colors.prepend(itemParentColor);

        itemParent = itemParent->parent();
    }
    return colors;
}

QVector<QColor> TextDocument::itemColors(const QTextBlock& _forBlock) const
{
    return parentColors(_forBlock, true);
}

QVector<QColor> TextDocument::sectionColors(const QTextBlock& _forBlock) const
{
    return parentColors(_forBlock, false);
}

QString TextDocument::groupTitle(const QTextBlock& _forBlock) const
{
    if (_forBlock.userData() == nullptr) {
        return {};
    }

    const auto blockData = static_cast<TextBlockData*>(_forBlock.userData());
    if (blockData == nullptr) {
        return {};
    }

    const auto itemParent = blockData->item()->parent();
    if (itemParent == nullptr) {
        return {};
    }
    QString title;
    if (itemParent->type() == TextModelItemType::Group) {
        const auto groupItem = static_cast<const TextModelGroupItem*>(itemParent);
        title = groupItem->title();
    }

    return title;
}

QString TextDocument::mimeFromSelection(int _fromPosition, int _toPosition) const
{
    const auto fromBlock = findBlock(_fromPosition);
    if (fromBlock.userData() == nullptr) {
        return {};
    }
    auto fromBlockData = static_cast<TextBlockData*>(fromBlock.userData());
    if (fromBlockData == nullptr) {
        return {};
    }
    const auto fromItemIndex = d->model->indexForItem(fromBlockData->item());
    const auto fromPositionInBlock = _fromPosition - fromBlock.position();

    const auto toBlock = findBlock(_toPosition);
    if (toBlock.userData() == nullptr) {
        return {};
    }
    auto toBlockData = static_cast<TextBlockData*>(toBlock.userData());
    if (toBlockData == nullptr) {
        return {};
    }
    const auto toItemIndex = d->model->indexForItem(toBlockData->item());
    const auto toPositionInBlock = _toPosition - toBlock.position();

    const bool clearUuid = true;
    return d->model->mimeFromSelection(fromItemIndex, fromPositionInBlock, toItemIndex,
                                       toPositionInBlock, clearUuid);
}

int TextDocument::insertFromMime(int _position, const QString& _mimeData)
{
    constexpr auto invalidPosition = -1;
    const auto block = findBlock(_position);
    if (block.userData() == nullptr) {
        return invalidPosition;
    }

    auto blockData = static_cast<TextBlockData*>(block.userData());
    if (blockData == nullptr) {
        return invalidPosition;
    }

    const auto itemIndex = d->model->indexForItem(blockData->item());
    const auto positionInBlock = _position - block.position();
    const auto insertedMimeLength = d->model->insertFromMime(itemIndex, positionInBlock, _mimeData);
    if (insertedMimeLength <= 0) {
        return invalidPosition;
    }

    return _position + insertedMimeLength;
}

void TextDocument::addParagraph(BusinessLayer::TextParagraphType _type, TextCursor _cursor)
{
    _cursor.beginEditBlock();

    //
    // Если параграф целиком переносится (энтер нажат перед всем текстом блока),
    // необходимо перенести данные блока с текущего на следующий
    //
    if (_cursor.block().text().left(_cursor.positionInBlock()).isEmpty()
        && !_cursor.block().text().isEmpty()) {
        TextBlockData* blockData = nullptr;
        auto block = _cursor.block();
        if (block.userData() != nullptr) {
            blockData = new TextBlockData(static_cast<TextBlockData*>(block.userData()));
            block.setUserData(nullptr);
        }

        //
        // Вставим блок
        //
        _cursor.insertBlock();

        //
        // Перенесём данные блока
        //
        _cursor.block().setUserData(blockData);

        //
        // Перейдём к предыдущему абзацу
        //
        _cursor.movePosition(QTextCursor::PreviousBlock);
        //
        // ...и применим стиль к нему
        //
        applyParagraphType(_type, _cursor);
    }
    //
    // Вставляем новый блок после текущего
    //
    else {
        //
        // Вставим блок
        //
        _cursor.insertBlock();

        //
        // Применим стиль к новому блоку
        //
        applyParagraphType(_type, _cursor);
    }

    _cursor.endEditBlock();
}

QTextCursor TextDocument::addDialogueTable(TextCursor _cursor, TextParagraphType _type)
{
    Q_ASSERT(!_cursor.hasSelection() && _cursor.atBlockEnd() && !_cursor.inTable());
    Q_ASSERT(_type == TextParagraphType::Character || _type == TextParagraphType::Dialogue);

    // Создаём оба разделителя и обе колонки за одну правку, чтобы модель и вёрстка
    // не обрабатывали промежуточные состояния таблицы.
    const auto& textTemplate = d->documentTemplate();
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

void TextDocument::setParagraphType(BusinessLayer::TextParagraphType _type,
                                    const TextCursor& _cursor)
{
    const auto currentParagraphType = TextBlockStyle::forBlock(_cursor.block());
    if (currentParagraphType == _type) {
        return;
    }

    //
    // Нельзя сменить стиль конечных элементов папок
    //
    if (currentParagraphType == TextParagraphType::ActFooter
        || currentParagraphType == TextParagraphType::SequenceFooter
        || currentParagraphType == TextParagraphType::PartFooter
        || currentParagraphType == TextParagraphType::ChapterFooter) {
        return;
    }

    auto cursor = _cursor;
    cursor.beginEditBlock();

    const auto selectionInterval = _cursor.selectionInterval();
    for (int cursorPosition = selectionInterval.from; cursorPosition <= selectionInterval.to;) {
        cursor.setPosition(cursorPosition);

        //
        // NOTE: Тут костылик - перед применением стиля, добавляем пробел, чтобы блоки корректно
        //       обновились на всех связанных с моделью документах, почему-то при попытке изменения
        //       стиля пустого блока в кейсе НАЧАЛО/КОНЕЦ в связанных документах остаётся лишний
        //       блок конца блока
        //
        const struct {
            bool isEmpty = false;
            int postion = -1;
        } sourceBlockInfo = { cursor.block().text().isEmpty(), cursor.position() };
        if (sourceBlockInfo.isEmpty) {
            cursor.insertText(" ");
        }

        //
        // Первым делом очищаем пользовательские данные
        //
        cursor.block().setUserData(nullptr);

        //
        // Обработаем предшествующий установленный стиль
        //
        cleanParagraphType(cursor);

        //
        // Применим новый стиль к блоку
        //
        applyParagraphType(_type, cursor);

        //
        // NOTE: После завершения операции, удаляем добавленный пробел
        //
        if (sourceBlockInfo.isEmpty) {
            cursor.setPosition(sourceBlockInfo.postion);
            cursor.deleteChar();
        }

        //
        // Перейдём к работе над следующим блоком
        //
        if (cursor.block().next().isValid()) {
            cursorPosition = cursor.block().next().position();
        } else {
            ++cursorPosition;
        }
    }

    cursor.endEditBlock();
}

void TextDocument::cleanParagraphType(const TextCursor& _cursor)
{
    const auto oldBlockType = TextBlockStyle::forBlock(_cursor.block());
    if (oldBlockType != TextParagraphType::ActHeading
        && oldBlockType != TextParagraphType::SequenceHeading
        && oldBlockType != TextParagraphType::PartHeading
        && oldBlockType != TextParagraphType::ChapterHeading) {
        return;
    }

    auto cursor = _cursor;

    //
    // Удалить завершающий блок папки
    //
    cursor.movePosition(QTextCursor::NextBlock);
    //
    // ... открытые группы на пути поиска необходимого для обновления блока
    //
    int openedGroups = 0;
    bool isFooterUpdated = false;
    do {
        const auto currentType = TextBlockStyle::forBlock(cursor.block());
        if (currentType == TextParagraphType::ActFooter
            || currentType == TextParagraphType::SequenceFooter
            || currentType == TextParagraphType::PartFooter
            || currentType == TextParagraphType::ChapterFooter) {
            if (openedGroups == 0) {
                //
                // ... переходим к предыдущему блоку, который должен остаться на месте
                //
                cursor.movePosition(QTextCursor::PreviousBlock);
                cursor.movePosition(QTextCursor::EndOfBlock);
                //
                // ... сохраняем данные футера, чтобы восстановить их после удаления, делать это
                // нужно для кейса с пустыми блоками, Qt в таком случае оставляет в результирующем
                // блоке данные из второго блока, нам же нужно удалить именно второй блок, оставив
                // данные первого
                //
                TextBlockData* blockData = nullptr;
                if (cursor.block().userData() != nullptr) {
                    blockData
                        = new TextBlockData(static_cast<TextBlockData*>(cursor.block().userData()));
                }
                //
                // ... выделяем блок футера, который нужно удалить и удаляем его
                //
                cursor.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
                cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                cursor.deleteChar();
                //
                // ... восстанавливаем данные блока, который шёл перед футером
                //
                cursor.block().setUserData(blockData);

                isFooterUpdated = true;
            } else {
                --openedGroups;
            }
        } else if (currentType == oldBlockType) {
            //
            // Встретилась новая папка
            //
            ++openedGroups;
        }

        if (cursor.atEnd()) {
            break;
        }

        cursor.movePosition(QTextCursor::EndOfBlock);
        cursor.movePosition(QTextCursor::NextBlock);
    } while (!isFooterUpdated);
}

void TextDocument::applyParagraphType(BusinessLayer::TextParagraphType _type,
                                      const TextCursor& _cursor)
{
    auto cursor = _cursor;
    cursor.beginEditBlock();

    const auto& newBlockStyle = d->documentTemplate().paragraphStyle(_type);

    //
    // Применим стиль текста ко всему блоку, выделив его,
    // т.к. в блоке могут находиться фрагменты в другом стиле
    // + сохраняем форматирование выделений
    // + делать это нужно до того, как блоку будут обновлены стили, чтобы можно было извлечь старый
    //   формат самого блока и скорректировать только нужные параметры
    //
    TextHelper::applyTextFormattingForBlock(cursor, newBlockStyle.charFormat());

    //
    // Обновим стили самого блока
    //
    cursor.setBlockCharFormat(newBlockStyle.charFormat());
    cursor.setBlockFormat(newBlockStyle.blockFormat(cursor.inTable()));

    //
    // Для заголовка папки нужно создать завершение
    //
    if (_type == TextParagraphType::ActHeading || _type == TextParagraphType::SequenceHeading
        || _type == TextParagraphType::PartHeading || _type == TextParagraphType::ChapterHeading) {
        const auto& footerStyle = d->documentTemplate().paragraphStyle([_type] {
            switch (_type) {
            default:
            case TextParagraphType::ActHeading: {
                return TextParagraphType::ActFooter;
            }
            case TextParagraphType::SequenceHeading: {
                return TextParagraphType::SequenceFooter;
            }
            case TextParagraphType::PartHeading: {
                return TextParagraphType::PartFooter;
            }
            case TextParagraphType::ChapterHeading: {
                return TextParagraphType::ChapterFooter;
            }
            }
        }());

        //
        // Вставляем закрывающий блок после заголовка
        //
        cursor.insertBlock();
        cursor.setBlockCharFormat(footerStyle.charFormat());
        cursor.setBlockFormat(footerStyle.blockFormat(cursor.inTable()));
    }

    cursor.endEditBlock();
}

void TextDocument::splitParagraph(const TextCursor& _cursor)
{
    //
    // Получим курсор для блока, который хочет разделить пользователь
    //
    TextCursor cursor = _cursor;
    cursor.beginEditBlock();

    //
    // Сохраним текущий формат блока
    //
    const auto lastBlockType = TextBlockStyle::forBlock(findBlock(cursor.selectionInterval().from));
    //
    // Вырезаем выделение, захватывая блоки целиком
    //
    if (cursor.hasSelection()) {
        const auto selection = cursor.selectionInterval();
        cursor.setPosition(selection.from);
        cursor.movePosition(QTextCursor::StartOfBlock);
        cursor.setPosition(selection.to, QTextCursor::KeepAnchor);
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    }
    //
    // ... либо только текущий блок
    //
    else {
        cursor.movePosition(QTextCursor::StartOfBlock);
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    }
    //
    // ... проставляем вырезаемым элементам флаг, что они будут теперь внутри таблицы
    //
    {
        auto block = findBlock(cursor.selectionStart());
        while (block.isValid() && block.position() < cursor.selectionEnd()) {
            auto item = d->positionsToItems[block.position()];
            if (item->type() == TextModelItemType::Text) {
                auto textItem = static_cast<TextModelTextItem*>(item);
                textItem->setInFirstColumn(true);
            }

            block = block.next();
        }
    }
    //
    // ... собственно вырезаем
    //
    const QString mime
        = mimeFromSelection(cursor.selectionInterval().from, cursor.selectionInterval().to);
    cursor.removeSelectedText();

    //
    // Назначим блоку перед таблицей формат PageSplitter
    //
    setParagraphType(TextParagraphType::PageSplitter, cursor);

    //
    // Вставляем таблицу
    //
    insertTable(cursor);
    //
    // Назначим блоку после таблицы формат PageSplitter
    //
    setParagraphType(TextParagraphType::PageSplitter, cursor);
    cursor.restartEditBlock();

    cursor.movePosition(QTextCursor::PreviousBlock, QTextCursor::MoveAnchor, 2);

    //
    // Применяем сохранённый формат блока каждой из колонок
    //
    setParagraphType(lastBlockType, cursor);
    cursor.movePosition(QTextCursor::NextBlock);
    setParagraphType(lastBlockType, cursor);
    cursor.movePosition(QTextCursor::NextBlock);


    //
    // Завершаем редактирование
    //
    cursor.endEditBlock();
    //
    // ... и только после этого вставляем текст в первую колонку
    //
    cursor.movePosition(QTextCursor::PreviousBlock, QTextCursor::MoveAnchor, 2);
    insertFromMime(cursor.position(), mime);
}

int TextDocument::mergeParagraph(const TextCursor& _cursor)
{
    //
    // Если курсор в пустом абзаце в конце таблицы, то по-видимому пользователь хочет
    // перенести этот абзац после таблицы, чтобы продолжить писать ниже
    //
    if (_cursor.block().text().isEmpty() && _cursor.inTable() && !_cursor.inFirstColumn()) {
        TextCursor cursor = _cursor;
        //
        // ... проверяем предыдущий блок, он не должен быть пустым и должен быть в этой же колонке
        //
        cursor.movePosition(TextCursor::PreviousBlock);
        if (!cursor.block().text().isEmpty() && cursor.inTable() && !cursor.inFirstColumn()) {
            //
            // ... проверяем следующий блок, он должен быть границей таблицы
            //
            cursor = _cursor;
            cursor.movePosition(TextCursor::NextBlock);
            if (!cursor.inTable()) {
                //
                // Если всё сходится, то переносим блок
                //
                cursor.beginEditBlock();
                addParagraph(TextBlockStyle::forCursor(_cursor), cursor);
                cursor.setPosition(_cursor.position());
                cursor.deletePreviousChar();
                cursor.endEditBlock();
                cursor.movePosition(TextCursor::NextBlock);
                cursor.movePosition(TextCursor::NextBlock);
                return cursor.position();
            }
        }
    }

    //
    // Получим курсор для блока, из которого пользователь хочет убрать разделение
    //
    TextCursor cursor = _cursor;
    cursor.movePosition(QTextCursor::StartOfBlock);
    const auto sourceBlockType = TextBlockStyle::forCursor(cursor);
    cursor.beginEditBlock();

    //
    // Идём до начала таблицы
    //
    while (TextBlockStyle::forCursor(cursor) != TextParagraphType::PageSplitter) {
        cursor.movePosition(QTextCursor::PreviousBlock);
    }

    //
    // Проставить элементам блоков в таблице флаг, что они будут теперь вне таблицы
    //
    {
        auto updateCursor = cursor;
        updateCursor.movePosition(QTextCursor::NextBlock);
        while (!updateCursor.atEnd() && updateCursor.inTable()) {
            auto item = d->positionsToItems[updateCursor.position()];
            if (item->type() == TextModelItemType::Text) {
                auto textItem = static_cast<TextModelTextItem*>(item);
                textItem->setInFirstColumn({});
            }

            updateCursor.movePosition(QTextCursor::EndOfBlock);
            updateCursor.movePosition(QTextCursor::NextBlock);
        }
    }

    //
    // Выделяем и сохраняем текст из первой ячейки
    //
    cursor.movePosition(QTextCursor::NextBlock);
    const auto firstColumnType = TextBlockStyle::forCursor(cursor);
    QTextTable* table = cursor.currentTable();
    while (table != nullptr && table->cellAt(cursor).column() == 0) {
        cursor.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
    }
    cursor.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor);
    const QString firstColumnData = cursor.selectedText().isEmpty()
        ? QString()
        : mimeFromSelection(cursor.selectionInterval().from, cursor.selectionInterval().to);
    cursor.removeSelectedText();

    //
    // Выделяем и сохраняем текст из второй ячейки
    //
    cursor.movePosition(QTextCursor::NextBlock);
    const auto secondColumnType = TextBlockStyle::forCursor(cursor);
    while (cursor.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor))
        ;
    cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    const QString secondColumnData = cursor.selectedText().isEmpty()
        ? QString()
        : mimeFromSelection(cursor.selectionInterval().from, cursor.selectionInterval().to);
    cursor.removeSelectedText();

    //
    // Удаляем таблицу
    //
    // NOTE: Делается это только таким костылём, как удалить таблицу по-человечески я не нашёл...
    //
    // ... page splitter после таблицы
    cursor.movePosition(QTextCursor::NextBlock);
    // ... page splitter перед таблицей
    cursor.movePosition(QTextCursor::PreviousBlock, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    cursor.block().setUserData(nullptr);
    cursor.endEditBlock();

    //
    // Вставляем текст из удалённых ячеек
    //
    const int insertPosition = cursor.position();
    //
    // Если таблица была пуста, то создаём пустой блок, с типом исходного блока, где был курсор
    //
    if (firstColumnData.isEmpty() && secondColumnData.isEmpty()) {
        const auto& blockStyle = d->documentTemplate().paragraphStyle(sourceBlockType);
        cursor.insertBlock(blockStyle.blockFormat(), blockStyle.charFormat());
    }
    //
    // В противном случае, вставляем тексты обеих колонок сохраняя порядок следования текста
    //
    else {
        //
        // При вставке одного абзаца модель сохраняет тип блока назначения. Задаём его
        // до вставки, иначе абзац с неопределённым типом пропадёт при сохранении.
        //
        const auto insertColumn = [&](TextParagraphType _type, const QString& _data) {
            if (_data.isEmpty()) {
                return;
            }
            const auto& style = d->documentTemplate().paragraphStyle(_type);
            cursor.setPosition(insertPosition);
            cursor.insertBlock(style.blockFormat(), style.charFormat());
            insertFromMime(cursor.position(), _data);
        };
        insertColumn(secondColumnType, secondColumnData);
        insertColumn(firstColumnType, firstColumnData);
    }

    //
    // Удаляем оставшийся от таблицы блок
    //
    cursor.setPosition(insertPosition);
    cursor.deleteChar();
    return cursor.position();
}

void TextDocument::addReviewMark(const QColor& _textColor, const QColor& _backgroundColor,
                                 const QString& _comment, bool _isRevision, bool _isAddition,
                                 bool _isRemoval, const TextCursor& _cursor, bool _isContinuation)
{
    if (!_cursor.hasSelection()) {
        return;
    }

    TextModelTextItem::ReviewMark newReviewMark;
    if (_textColor.isValid()) {
        newReviewMark.textColor = _textColor;
    }
    if (_backgroundColor.isValid()) {
        newReviewMark.backgroundColor = _backgroundColor;
        if (!_textColor.isValid()) {
            newReviewMark.textColor = ColorHelper::contrasted(_backgroundColor);
        }
    }

    //
    // Собираем обсуждения до замены формата из всего выделенного текста (границы выделения
    // полуоткрытые: соседняя заметка не входит в обсуждение)
    //
    const auto selection = _cursor.selectionInterval();
    for (auto block = findBlock(selection.from); block.isValid() && block.position() < selection.to;
         block = block.next()) {
        const auto iter = d->positionsToItems.find(block.position());
        if (iter == d->positionsToItems.end() || iter->second->type() != TextModelItemType::Text) {
            continue;
        }

        const auto textItem = static_cast<const TextModelTextItem*>(iter->second);
        for (const auto& mark : textItem->reviewMarks()) {
            if (block.position() + mark.from >= selection.to
                || block.position() + mark.end() <= selection.from) {
                continue;
            }

            //
            // Сохраняем все записи каждого фрагмента, исключая одинаковые комментарии
            //
            for (const auto& comment : mark.comments) {
                //
                // ... тут кейс, когда коммент относится к нескольким блокам текста, он хранится в
                //     каждом блоке текста, поэтому если мы будем сохранять всё подряд в итоге
                //     количество дубликатов будет увеличиваться с геометрической прогрессией в
                //     каждом последующем выделении
                //
                if (!newReviewMark.comments.contains(comment)) {
                    newReviewMark.comments.append(comment);
                }
            }
        }
    }
    std::stable_sort(newReviewMark.comments.begin(), newReviewMark.comments.end(),
                     [](const auto& _lhs, const auto& _rhs) { return _lhs.date < _rhs.date; });

    //
    // Пробуем сшить пустую заметку при автоматическом рецензировании, если в выделении
    // нет других обсуждений. Ручное выделение всегда добавляет запись в историю.
    //
    do {
        if (!_isContinuation || !_comment.isEmpty()) {
            break;
        }
        //
        // ... если добавляемая заметка касается только одного блока
        //
        auto selectionInterval = _cursor.selectionInterval();
        if (findBlock(selectionInterval.from) != findBlock(selectionInterval.to)) {
            break;
        }
        //
        // ... определим область которую будет занимать новый контент
        //
        const auto blockPosition = _cursor.block().position();
        selectionInterval.from -= blockPosition;
        selectionInterval.to -= blockPosition;
        //
        // ... ищем текстовый элемент для текста куда добавляется новая заметка
        //
        const auto iter = d->positionsToItems.lower_bound(blockPosition);
        if (iter == d->positionsToItems.end() || iter->second->type() != TextModelItemType::Text) {
            break;
        }
        //
        // ... ищем редакторскую заметку с которой пересекается добавляемая
        //
        auto textItem = static_cast<TextModelTextItem*>(iter->second);
        auto reviewMarks = textItem->reviewMarks();
        for (auto& mark : reviewMarks) {
            const auto markEnd = mark.end();
            if (mark.from > selectionInterval.to || markEnd < selectionInterval.from) {
                continue;
            }

            const auto& lastComment = mark.comments.constLast();
            const bool isSystemComment = lastComment.text.isEmpty();
            const bool hasCompatibleDiscussion
                = newReviewMark.comments.isEmpty() || newReviewMark.comments == mark.comments;
            const bool hasSameColors = mark.textColor == newReviewMark.textColor
                && mark.backgroundColor == newReviewMark.backgroundColor;
            const bool hasSameChangeType = lastComment.isRevision == _isRevision
                && lastComment.isAddition == _isAddition && lastComment.isRemoval == _isRemoval;
            const auto settings = DataStorageLayer::StorageFacade::settingsStorage();
            const bool isCurrentUser = lastComment.author == settings->accountName()
                && lastComment.authorEmail == settings->accountEmail();

            //
            // Если нашли редакторскую заметку с которой пересекается добавляемая
            //
            if (isSystemComment && hasCompatibleDiscussion && hasSameColors && hasSameChangeType
                && isCurrentUser) {
                //
                // ... и они равны по формату, то объединим их
                //
                mark.from = std::min(mark.from, selectionInterval.from);
                mark.length = std::max(markEnd, selectionInterval.to) - mark.from;
                textItem->setReviewMarks(reviewMarks);
                d->model->updateItem(textItem);
                return;
            }
        }
    }
    once;

    //
    // Добавляем новую редакторскую заметку
    //
    const bool isEdited = false;
    newReviewMark.comments.append(
        { DataStorageLayer::StorageFacade::settingsStorage()->accountName(),
          DataStorageLayer::StorageFacade::settingsStorage()->accountEmail(),
          QDateTime::currentDateTime().toString(Qt::ISODateWithMs), _comment, isEdited, _isRevision,
          _isAddition, _isRemoval });
    auto cursor = _cursor;
    cursor.mergeCharFormat(newReviewMark.charFormat());
}

void TextDocument::addResourceMark(const QUuid& _resourceUuid, const TextCursor& _cursor)
{
    TextModelTextItem::ResourceMark resourceMark;
    resourceMark.uuid = _resourceUuid;

    auto cursor = _cursor;
    cursor.mergeCharFormat(resourceMark.charFormat());
}

TextModelTextItem::Bookmark TextDocument::bookmark(const QTextBlock& _forBlock) const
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
    return textItem->bookmark().value_or(TextModelTextItem::Bookmark());
}

bool TextDocument::canChangeModel() const
{
    return d->canChangeModel;
}

void TextDocument::setCorrector(AbstractTextCorrector* _corrector)
{
    d->corrector.reset(_corrector);
    connect(this, &TextDocument::contentsChange, d->corrector.data(),
            &AbstractTextCorrector::planCorrection);
}

void TextDocument::correctEntireDocument()
{
    if (d->corrector != nullptr) {
        d->corrector->planFullCorrection();
        d->tryToCorrectDocument();
    }
}

void TextDocument::processModelReset()
{
}

namespace {
/**
 * @brief Вспомогательный гард для обновления нумерации в модели после её полного построения
 */
class NumberingBatch
{
public:
    explicit NumberingBatch(TextModel* _model)
        : m_model(_model)
    {
        m_model->beginNumberingBatch();
    }

    ~NumberingBatch()
    {
        if (m_model) {
            m_model->endNumberingBatch();
        }
    }

private:
    Q_DISABLE_COPY(NumberingBatch)
    QPointer<TextModel> m_model;
};
} // namespace

void TextDocument::updateModelOnContentChange(int _position, int _charsRemoved, int _charsAdded)
{
    if (d->model == nullptr || !d->canChangeModel) {
        return;
    }

    if (d->state != DocumentState::Ready && d->state != DocumentState::Correcting) {
        return;
    }

    QScopedValueRollback temporaryState(d->state, DocumentState::Changing);
    const NumberingBatch numberingBatch(d->model);

    using namespace BusinessLayer;

    auto isFolder = [](TextModelItem* _item) {
        return _item != nullptr && _item->type() == TextModelItemType::Folder;
    };
    auto isGroup = [](TextModelItem* _item) {
        return _item != nullptr && _item->type() == TextModelItemType::Group;
    };
    auto toGroup = [](TextModelItem* _item) -> TextModelGroupItem* {
        return static_cast<TextModelGroupItem*>(_item);
    };
    auto toText = [](TextModelItem* _item) -> TextModelTextItem* {
        return static_cast<TextModelTextItem*>(_item);
    };


    //
    // Удаляем из модели элементы удалённых блоков и корректируем позиции блоков идущих после правки
    //
    {
        //
        // Собираем элементы которые потенциально могут быть удалены
        //
        std::map<TextModelItem*, int> itemsToDelete;
        {
            auto itemsToDeleteIter = d->positionsToItems.lower_bound(_position);
            while (itemsToDeleteIter != d->positionsToItems.end()
                   && itemsToDeleteIter->first <= _position + _charsRemoved) {
                itemsToDelete.emplace(itemsToDeleteIter->second, itemsToDeleteIter->first);
                itemsToDeleteIter = d->positionsToItems.erase(itemsToDeleteIter);
            }

            //
            // Корректируем позиции элементов идущих за изменёнными блоками
            //
            d->correctPositionsToItems(itemsToDeleteIter, _charsAdded - _charsRemoved);
        }

        //
        // Проходим по изменённым блокам и фильтруем элементы, которые не были удалены
        //
        auto block = findBlock(_position);
        while (!itemsToDelete.empty() && block.isValid()
               && block.position() <= _position + std::max(_charsRemoved, _charsAdded)) {
            if (block.userData() != nullptr) {
                const auto blockData = static_cast<TextBlockData*>(block.userData());
                const auto notRemovedItemIter = itemsToDelete.find(blockData->item());
                if (notRemovedItemIter != itemsToDelete.end()) {
                    //
                    // Восстанавливаем позицию блока с учётом смещения
                    //
                    d->positionsToItems.emplace(block.position(), notRemovedItemIter->first);
                    itemsToDelete.erase(notRemovedItemIter);
                }
            }
            block = block.next();
        }

        //
        // Удаляем блоки, которые действительно были удалены из текста
        //

        //
        // Сначала группируем и "сжимаем" блоки
        //
        std::map<int, TextModelItem*> itemsToDeleteSorted;
        for (auto [item, position] : itemsToDelete) {
            itemsToDeleteSorted.emplace(position, item);
        }
        //
        std::map<int, TextModelItem*> itemsToDeleteCompressed;
        int compressionCycle = 0;
        while (!itemsToDeleteSorted.empty()) {
            //
            // Формируем список идущих подряд элементов
            //
            struct ItemToPosition {
                TextModelItem* item;
                int position;
            };
            QVector<ItemToPosition> itemsGroup;
            do {
                const auto beginIter = itemsToDeleteSorted.cbegin();
                const auto firstItem = beginIter->second;
                if (!itemsGroup.isEmpty()) {
                    //
                    // ... прерываем группировку, если у элементов разные родители
                    //
                    const auto lastGroupItem = itemsGroup.constLast().item;
                    const auto lastGroupItemParent = lastGroupItem->parent();
                    if (lastGroupItemParent != firstItem->parent()) {
                        break;
                    }
                    //
                    // ... или если они не идут друг за другом подряд
                    //
                    const auto lastGroupItemRow = lastGroupItemParent->rowOfChild(lastGroupItem);
                    const auto firstItemRow = lastGroupItemParent->rowOfChild(firstItem);
                    if (lastGroupItemRow + 1 != firstItemRow) {
                        break;
                    }
                }

                const auto firstItemPosition = beginIter->first;
                itemsGroup.append({ firstItem, firstItemPosition });
                itemsToDeleteSorted.erase(beginIter);
            } while (!itemsToDeleteSorted.empty());

            //
            // Если элемент удаляется целиком, то его и запишем на удаление,
            // за исключением случая, если это самый верхнеуровневый элемент
            //
            if (itemsGroup.constFirst().item->hasParent()
                && itemsGroup.constFirst().item->parent()->childCount() == itemsGroup.size()
                && itemsGroup.constFirst().item->parent()->hasParent()) {
                itemsToDeleteCompressed.emplace(itemsGroup.constFirst().position,
                                                itemsGroup.constFirst().item->parent());
            }
            //
            // В противном случае будем удалять поэлементно
            //
            else {
                for (const auto& item : itemsGroup) {
                    itemsToDeleteCompressed.emplace(item.position, item.item);
                }
            }

            //
            // Выполняем несколько циклов укорачивания очереди на удаление
            //
            const int maxCompressionCycles = 2;
            if (itemsToDeleteSorted.empty() && compressionCycle < maxCompressionCycles) {
                itemsToDeleteSorted.swap(itemsToDeleteCompressed);
                ++compressionCycle;
            }
        }

        //
        // Удаляем все верхнеуровневые элементы, а так же группы сцен и папок любого уровня
        //
        QVector<TextModelItem*> itemsToDeleteGroup;
        auto removeGroup = [this, &itemsToDeleteGroup] {
            if (itemsToDeleteGroup.isEmpty()) {
                return;
            }

            //
            // ... если в данный момент изолирован один из удаляемых элементов, перенесем изоляцию
            // на предыдущий
            //
            if (d->corrector != nullptr
                && itemsToDeleteGroup.contains(d->corrector->visibleTopLevelItem())) {
                auto newVisibleItem = previousVisibleItem(d->corrector->visibleTopLevelItem());
                while (newVisibleItem && itemsToDeleteGroup.contains(newVisibleItem)) {
                    newVisibleItem = previousVisibleItem(newVisibleItem);
                }
                d->corrector->setVisibleTopLevelItem(newVisibleItem);
            }

            //
            // ... собственно удаляем элементы
            //
            d->model->removeItems(itemsToDeleteGroup.constFirst(), itemsToDeleteGroup.constLast());

            itemsToDeleteGroup.clear();
        };
        for (auto removeIter = itemsToDeleteCompressed.begin();
             removeIter != itemsToDeleteCompressed.end();) {
            //
            // Будем удалять только если элемент лежит в руте, или является папкой, или сценой
            //
            if (removeIter->second->hasParent() && removeIter->second->parent()->hasParent()
                && removeIter->second->type() != TextModelItemType::Folder
                && removeIter->second->type() != TextModelItemType::Group) {
                removeGroup();
                ++removeIter;
                continue;
            }

            const auto item = removeIter->second;
            if (!itemsToDeleteGroup.isEmpty()) {
                const auto lastItemToDelete = itemsToDeleteGroup.constLast();
                const auto lastItemToDeleteParent = lastItemToDelete->parent();
                if (lastItemToDeleteParent != item->parent()) {
                    removeGroup();
                } else {
                    const auto lastItemToDeleteRow
                        = lastItemToDeleteParent->rowOfChild(lastItemToDelete);
                    const auto itemRow = lastItemToDeleteParent->rowOfChild(item);
                    if (lastItemToDeleteRow + 1 != itemRow) {
                        removeGroup();
                    }
                }
            }

            itemsToDeleteGroup.append(item);

            removeIter = itemsToDeleteCompressed.erase(removeIter);
        }
        removeGroup();

        //
        // Затем удаляем то, что осталось поэлементно
        //
        for (auto removeIter = itemsToDeleteCompressed.rbegin();
             removeIter != itemsToDeleteCompressed.rend(); ++removeIter) {
            auto item = removeIter->second;

            //
            // Если удаляется сцена или папка, нужно удалить соответствующий элемент
            // и перенести элементы к предыдущему группирующему элементу
            //
            bool needToDeleteParent = false;
            if (item->type() == TextModelItemType::Text) {
                const auto textItem = static_cast<TextModelTextItem*>(item);
                //
                // ... т.к. при удалении папки удаляются и заголовок и конец, но удаляются они
                //     снизу вверх (см. rbegin в цикле), то удалять непосредственно группу будем,
                //     когда дойдём до обработки её заголовка
                //
                needToDeleteParent = textItem->paragraphType() == TextParagraphType::ActHeading
                    || textItem->paragraphType() == TextParagraphType::SequenceHeading
                    || textItem->paragraphType() == TextParagraphType::PartHeading
                    || textItem->paragraphType() == TextParagraphType::ChapterHeading
                    || textItem->paragraphType() == TextParagraphType::SceneHeading
                    || textItem->paragraphType() == TextParagraphType::BeatHeading
                    || textItem->paragraphType() == TextParagraphType::PageHeading
                    || textItem->paragraphType() == TextParagraphType::PanelHeading
                    || textItem->paragraphType() == TextParagraphType::ChapterHeading1
                    || textItem->paragraphType() == TextParagraphType::ChapterHeading2
                    || textItem->paragraphType() == TextParagraphType::ChapterHeading3
                    || textItem->paragraphType() == TextParagraphType::ChapterHeading4
                    || textItem->paragraphType() == TextParagraphType::ChapterHeading5
                    || textItem->paragraphType() == TextParagraphType::ChapterHeading6;
            }

            //
            // Запомним родителя и удаляем сам элемент
            //
            auto itemParent = item->parent();
            //
            // ... если удаляется изолированный элемент, то перенесем изоляцию на предыдущий
            //
            if (d->corrector != nullptr && d->corrector->visibleTopLevelItem() == item) {
                const auto newVisibleItem = previousVisibleItem(item);
                d->corrector->setVisibleTopLevelItem(newVisibleItem);
            }
            d->model->removeItem(item);

            //
            // Если необходимо удаляем родительский элемент
            //
            if (needToDeleteParent && itemParent != nullptr) {
                //
                // Определим предыдущий
                //
                TextModelItem* previousItem = nullptr;
                const int itemRow
                    = itemParent->hasParent() ? itemParent->parent()->rowOfChild(itemParent) : 0;
                if (itemRow > 0) {
                    const int previousItemRow = itemRow - 1;
                    previousItem = itemParent->parent()->childAt(previousItemRow);
                }

                //
                // Переносим дочерние элементы на уровень родительского элемента
                //
                TextModelItem* lastMovedItem = nullptr;
                while (itemParent->hasChildren()) {
                    auto childItem = itemParent->childAt(0);
                    d->model->takeItem(childItem);

                    //
                    // Если дальше идут текстовые элементы пробуем вытащить их все
                    //
                    QVector<TextModelItem*> itemsToMove;
                    itemsToMove.append(childItem);
                    if (childItem->type() == TextModelItemType::Text) {
                        TextModelItem* fromItem = nullptr;
                        TextModelItem* toItem = nullptr;
                        int childIndex = 0;
                        while (itemParent->childCount() > childIndex
                               && itemParent->childAt(childIndex)->type()
                                   == TextModelItemType::Text) {
                            auto nextChildItem = itemParent->childAt(childIndex);
                            itemsToMove.append(nextChildItem);

                            if (fromItem == nullptr) {
                                fromItem = nextChildItem;
                            }
                            toItem = nextChildItem;
                            ++childIndex;
                        }
                        d->model->takeItems(fromItem, toItem, itemParent);
                    }

                    //
                    // Папки и сцены переносим на один уровень с текущим элементом
                    //
                    if (childItem->type() == TextModelItemType::Folder
                        || childItem->type() == TextModelItemType::Group) {
                        if (lastMovedItem == nullptr
                            || lastMovedItem->parent() != itemParent->parent()) {
                            //
                            // Если переносимый элемент ниже уровня, чем предыдущий,
                            // то вкладываем его внутрь предыдущего
                            //
                            bool moved = false;
                            if (previousItem != nullptr
                                && previousItem->type() == TextModelItemType::Group
                                && childItem->type() == TextModelItemType::Group) {
                                auto previousGroupItem = toGroup(previousItem);
                                auto childGroupItem = toGroup(childItem);
                                if (childGroupItem->level() > previousGroupItem->level()) {
                                    d->model->appendItem(childItem, previousItem);
                                    moved = true;
                                } else if (childGroupItem->level() == previousGroupItem->level()) {
                                    d->model->insertItem(childItem, previousItem);
                                    moved = true;
                                }
                            }
                            //
                            // В противном случае, если перенести не удалось, то ставим
                            // на один уровень с текущим
                            //
                            if (!moved) {
                                d->model->insertItem(childItem, itemParent);
                            }
                        } else {
                            d->model->insertItem(childItem, lastMovedItem);
                        }
                        previousItem = childItem;
                    }
                    //
                    // Все остальные элементы
                    //
                    else {
                        if (lastMovedItem == nullptr) {
                            //
                            // Если перед удаляемым была сцена, то в её конец
                            //
                            if (previousItem != nullptr
                                && previousItem->type() == TextModelItemType::Group) {
                                d->model->appendItems(itemsToMove, previousItem);
                            }
                            //
                            // Если перед удаляемым внутри родителя нет ни одного элемента, то
                            // вставляем в начало к деду
                            //
                            else if (previousItem == nullptr && itemParent->parent() != nullptr) {
                                d->model->prependItems(itemsToMove, itemParent->parent());
                            }
                            //
                            // Во всех остальных случаях просто кладём на один уровень с
                            // предыдущим элементом
                            //
                            else {
                                d->model->insertItems(itemsToMove, previousItem);
                            }
                        } else {
                            d->model->insertItems(itemsToMove, lastMovedItem);
                        }
                    }

                    lastMovedItem = itemsToMove.constLast();
                }

                //
                // Если удаляется изолированный элемент, то перенесем изоляцию на предыдущий
                //
                if (d->corrector != nullptr && d->corrector->visibleTopLevelItem() == itemParent) {
                    const auto newVisibleItem = previousVisibleItem(itemParent);
                    d->corrector->setVisibleTopLevelItem(newVisibleItem);
                }

                //
                // Удаляем родителя удалённого элемента
                //
                d->model->removeItem(itemParent);

                //
                // Если после удаляемого элемента есть текстовые элементы, пробуем их встроить в
                // предыдущую сцену
                //
                if (previousItem != nullptr && previousItem->type() == TextModelItemType::Group) {
                    const auto previousItemRow = previousItem->parent()->rowOfChild(previousItem);
                    if (previousItemRow >= 0
                        && previousItemRow < previousItem->parent()->childCount() - 1) {
                        const int nextItemRow = previousItemRow + 1;
                        //
                        // Подготовим элементы для переноса
                        //
                        QVector<TextModelItem*> itemsToMove;
                        for (int itemRow = nextItemRow;
                             itemRow < previousItem->parent()->childCount(); ++itemRow) {
                            const auto nextItem = previousItem->parent()->childAt(itemRow);
                            if (nextItem == nullptr
                                || (nextItem->type() != TextModelItemType::Text
                                    && nextItem->type() != TextModelItemType::Splitter)) {
                                break;
                            }

                            itemsToMove.append(previousItem->parent()->childAt(itemRow));
                        }
                        if (!itemsToMove.isEmpty()) {
                            d->model->takeItems(itemsToMove.constFirst(), itemsToMove.constLast(),
                                                previousItem->parent());
                            d->model->appendItems(itemsToMove, previousItem);
                        }
                    }
                }
            }
        }
    }

    //
    // Идём с позиции начала, до конца добавления
    //
    auto block = findBlock(_position);
    //
    // ... определим элемент модели для предыдущего блока
    //
    auto previousTextItem = [block]() -> TextModelItem* {
        if (!block.isValid()) {
            return nullptr;
        }

        auto previousBlock = block.previous();
        if (!previousBlock.isValid() || previousBlock.userData() == nullptr) {
            return nullptr;
        }

        auto blockData = static_cast<TextBlockData*>(previousBlock.userData());
        return blockData->item();
    }();

    //
    // Информация о таблице, в которой находится блок
    //
    struct TableInfo {
        bool inTable = false;
        bool inFirstColumn = false;
    } tableInfo;
    auto updateTableInfo = [this, &tableInfo](const QTextBlock& _block) {
        TextCursor cursor(this);
        cursor.setPosition(_block.position());
        tableInfo.inTable = cursor.inTable();
        tableInfo.inFirstColumn = cursor.inFirstColumn();
    };
    updateTableInfo(block);

    const auto* correction = Starc::PageBreakCorrection::current(this);
    while (block.isValid() && block.position() <= _position + _charsAdded) {
        if (correction && block.userData() && correction->canReuse(block)) {
            // The paragraph is unchanged, but its offset and the insertion
            // anchor for the next (possibly new) item still need updating.
            previousTextItem = static_cast<TextBlockData*>(block.userData())->item();
            d->positionsToItems.insert_or_assign(block.position(), previousTextItem);
            block = block.next();
            continue;
        }
        const auto paragraphType = TextBlockStyle::forBlock(block);

        //
        // Новый блок
        //
        if (block.userData() == nullptr) {
            //
            // Разделитель
            //
            if (paragraphType == TextParagraphType::PageSplitter) {
                TextCursor cursor(this);
                cursor.setPosition(block.position());
                cursor.movePosition(QTextCursor::NextBlock);
                //
                // Сформируем элемент в зависимости от типа разделителя
                //
                TextModelSplitterItem* splitterItem = nullptr;
                if (cursor.inTable() && !tableInfo.inTable) {
                    tableInfo.inTable = true;
                    tableInfo.inFirstColumn = true;
                    splitterItem = d->model->createSplitterItem();
                    splitterItem->setSplitterType(TextModelSplitterItemType::Start);
                } else {
                    tableInfo = {};
                    splitterItem = d->model->createSplitterItem();
                    splitterItem->setSplitterType(TextModelSplitterItemType::End);
                }
                if (previousTextItem == nullptr) {
                    d->model->prependItem(splitterItem);
                } else {
                    d->model->insertItem(splitterItem, previousTextItem);
                }

                //
                // Запомним информацию о разделителе в блоке
                //
                auto blockData = new TextBlockData(splitterItem);
                block.setUserData(blockData);
                previousTextItem = splitterItem;

                //
                // Запомним новый блок, или обновим старый
                //
                d->positionsToItems.insert_or_assign(block.position(), previousTextItem);

                block = block.next();
                continue;
            } else {
                updateTableInfo(block);
            }

            //
            // Создаём группирующий элемент, если создаётся непосредственно папка, сцена, бит,
            // страница или панель
            //
            TextModelItem* parentItem = nullptr;
            switch (paragraphType) {
            case TextParagraphType::ActHeading: {
                parentItem = d->model->createFolderItem(TextFolderType::Act);
                break;
            }

            case TextParagraphType::SequenceHeading: {
                parentItem = d->model->createFolderItem(TextFolderType::Sequence);
                break;
            }

            case TextParagraphType::PartHeading: {
                parentItem = d->model->createFolderItem(TextFolderType::Part);
                break;
            }

            case TextParagraphType::ChapterHeading: {
                parentItem = d->model->createFolderItem(TextFolderType::Chapter);
                break;
            }

            case TextParagraphType::SceneHeading: {
                parentItem = d->model->createGroupItem(TextGroupType::Scene);
                break;
            }

            case TextParagraphType::BeatHeading: {
                parentItem = d->model->createGroupItem(TextGroupType::Beat);
                break;
            }

            case TextParagraphType::PageHeading: {
                parentItem = d->model->createGroupItem(TextGroupType::Page);
                break;
            }

            case TextParagraphType::PanelHeading: {
                parentItem = d->model->createGroupItem(TextGroupType::Panel);
                break;
            }

            case TextParagraphType::ChapterHeading1: {
                parentItem = d->model->createGroupItem(TextGroupType::Chapter1);
                break;
            }
            case TextParagraphType::ChapterHeading2: {
                parentItem = d->model->createGroupItem(TextGroupType::Chapter2);
                break;
            }
            case TextParagraphType::ChapterHeading3: {
                parentItem = d->model->createGroupItem(TextGroupType::Chapter3);
                break;
            }
            case TextParagraphType::ChapterHeading4: {
                parentItem = d->model->createGroupItem(TextGroupType::Chapter4);
                break;
            }
            case TextParagraphType::ChapterHeading5: {
                parentItem = d->model->createGroupItem(TextGroupType::Chapter5);
                break;
            }
            case TextParagraphType::ChapterHeading6: {
                parentItem = d->model->createGroupItem(TextGroupType::Chapter6);
                break;
            }

            default:
                break;
            }

            //
            // Создаём сам текстовый элемент
            //
            auto textItem = d->model->createTextItem();
            textItem->beginChangeTransaction();
            textItem->setParagraphType(paragraphType);
            textItem->setCorrection(
                block.blockFormat().boolProperty(TextBlockStyle::PropertyIsCorrection));
            textItem->setCorrectionContinued(
                block.blockFormat().boolProperty(TextBlockStyle::PropertyIsCorrectionContinued));
            textItem->setBreakCorrectionStart(
                block.blockFormat().boolProperty(TextBlockStyle::PropertyIsBreakCorrectionStart));
            textItem->setBreakCorrectionEnd(
                block.blockFormat().boolProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd));
            if (tableInfo.inTable) {
                textItem->setInFirstColumn(tableInfo.inFirstColumn);
            } else {
                textItem->setInFirstColumn({});
            }
            if (d->documentTemplate().paragraphStyle(paragraphType).align()
                != block.blockFormat().alignment()) {
                textItem->setAlignment(block.blockFormat().alignment());
            } else {
                textItem->clearAlignment();
            }
            textItem->setText(block.text());
            const auto formats = block.textFormats();
            textItem->setFormats(formats);
            textItem->setReviewMarks(formats);
            textItem->setResourceMarks(formats);
            textItem->finishChangeTransaction();

            //
            // Является ли предыдущий элемент футером папки
            //
            const bool previousItemIsFolderFooter = [previousTextItem] {
                if (!previousTextItem || previousTextItem->type() != TextModelItemType::Text) {
                    return false;
                }

                auto textItem = static_cast<TextModelTextItem*>(previousTextItem);
                return textItem->paragraphType() == TextParagraphType::ActFooter
                    || textItem->paragraphType() == TextParagraphType::SequenceFooter
                    || textItem->paragraphType() == TextParagraphType::PartFooter
                    || textItem->paragraphType() == TextParagraphType::ChapterFooter;
            }();

            //
            // Добавляем элементы в модель
            //
            // ... в случае, когда вставляем внутрь созданной папки, или группы
            //
            if (parentItem != nullptr) {
                //
                // Вставляем родительский элемент
                //
                // ... если перед вставляемым элементом что-то уже есть
                //
                if (previousTextItem != nullptr) {
                    auto previousItemParent = previousTextItem->parent();
                    Q_ASSERT(previousItemParent);

                    //
                    // Если элемент вставляется после другого элемента того же уровня
                    //
                    if (previousItemParent->subtype() == parentItem->subtype()) {
                        //
                        // ... если папка вставляется в папку, и при этом не после её закрывающего
                        //     элемента, то она может быть вложена
                        //
                        if (isFolder(parentItem) && isFolder(previousItemParent)
                            && !previousItemIsFolderFooter) {
                            d->model->insertItem(parentItem, previousTextItem);
                        }
                        //
                        // ... в противном случае, вставляем на том же уровне, что и предыдущий
                        //
                        else {
                            d->model->insertItem(parentItem, previousItemParent);
                        }
                    }
                    //
                    // Если вставляется папка на уровне группы, то вставим в родителя более высокого
                    // уровня
                    //
                    else if (isFolder(parentItem) && !isFolder(previousItemParent)) {
                        auto targetParent = previousItemParent;
                        while (targetParent != nullptr
                               && targetParent->parent()->type() != TextModelItemType::Folder) {
                            targetParent = targetParent->parent();
                        };
                        Q_ASSERT(targetParent);
                        d->model->insertItem(parentItem, targetParent);
                    }
                    //
                    // Если вставляется группа в позицию, где находится другая группа более
                    // низкого уровня, то вставляем новую группу в родителя более высокого уровня
                    //
                    else if (isGroup(parentItem) && isGroup(previousItemParent)
                             && toGroup(parentItem)->level()
                                 < toGroup(previousItemParent)->level()) {
                        auto targetParent = previousItemParent->parent();
                        do {
                            if ((isGroup(targetParent)
                                 && toGroup(parentItem)->level() >= toGroup(targetParent)->level())
                                || isFolder(targetParent)) {
                                break;
                            }
                            previousItemParent = targetParent;
                            targetParent = targetParent->parent();
                        } while (targetParent != nullptr);
                        //
                        // Если дошли до элемента с таким же уровнем, то вставим после
                        //
                        if (isGroup(targetParent)
                            && toGroup(parentItem)->level() == toGroup(targetParent)->level()) {
                            d->model->insertItem(parentItem, targetParent);
                        }
                        //
                        // а если элемента с таким же уровнем нет, то вставим внутрь родителя
                        //
                        else {
                            d->model->insertItem(parentItem, previousItemParent);
                        }
                    }
                    //
                    // В противном случае вставляем после предыдущего элемента
                    //
                    else {
                        d->model->insertItem(parentItem, previousTextItem);
                    }
                }
                //
                // ... а если перед вставляемым ничего нет, просто вставим в самое начало
                //
                else {
                    d->model->prependItem(parentItem);
                }

                //
                // Вставляем текстовый элемент в родителя
                //
                d->model->appendItem(textItem, parentItem);

                //
                // Если вставляется группа, то все элементы идущие после неё нужно по возможности
                // положить к ней внутрь
                //
                if (isGroup(parentItem)) {
                    TextModelItem* grandParentItem = nullptr;
                    int startChildIndex = -1;
                    //
                    // Если группа вставлена в самое начало
                    //
                    if (previousTextItem == nullptr) {
                        grandParentItem = parentItem->parent();
                        startChildIndex = grandParentItem->rowOfChild(parentItem);
                    }
                    //
                    // Если группа вставлена на одном уровне с предыдущим
                    //
                    else if (parentItem->parent() == previousTextItem->parent()->parent()) {
                        //
                        // Переносим все элементы идущие за вставленной группой
                        //
                        grandParentItem = previousTextItem->parent();
                        startChildIndex = grandParentItem->rowOfChild(previousTextItem);
                    }
                    //
                    // А если предыдущий элемент на другом уровне
                    //
                    else {
                        //
                        // Переносим элементы идущие после предыдущего текстового
                        //
                        grandParentItem = previousTextItem->parent();
                        startChildIndex = grandParentItem->rowOfChild(previousTextItem);
                    }

                    //
                    // Соберём элементы для переноса
                    //
                    bool firstTry = true;
                    do {
                        //
                        // Элементы для первого прохода уже настроены, поэтому переходим в поиске
                        // на уровень выше только со второго прохода
                        //
                        if (!firstTry) {
                            startChildIndex
                                = grandParentItem->parent()->rowOfChild(grandParentItem);
                            grandParentItem = grandParentItem->parent();
                        } else {
                            firstTry = false;
                        }

                        QVector<TextModelItem*> itemsToMove;
                        //
                        // +1, т.к. начинаем со следующего элемента
                        //
                        for (int childIndex = startChildIndex + 1;
                             childIndex < grandParentItem->childCount(); ++childIndex) {
                            auto grandParentChildItem = grandParentItem->childAt(childIndex);
                            //
                            // В моменте, когда дошли до максимального родителя первоначальный
                            // индекс будет указывать на вставляемый элемент, поэтому пропускаем его
                            //
                            if (grandParentChildItem == parentItem) {
                                continue;
                            }

                            if (grandParentChildItem->type() == TextModelItemType::Text) {
                                const auto grandParentChildTextItem = toText(grandParentChildItem);
                                if (grandParentChildTextItem->paragraphType()
                                        == TextParagraphType::ActFooter
                                    || grandParentChildTextItem->paragraphType()
                                        == TextParagraphType::SequenceFooter
                                    || grandParentChildTextItem->paragraphType()
                                        == TextParagraphType::PartFooter
                                    || grandParentChildTextItem->paragraphType()
                                        == TextParagraphType::ChapterFooter) {
                                    break;
                                }
                            } else if (grandParentChildItem->type() == TextModelItemType::Group) {
                                if (toGroup(parentItem)->level()
                                    >= toGroup(grandParentChildItem)->level()) {
                                    break;
                                }
                            } else if (grandParentChildItem->type() == TextModelItemType::Folder) {
                                break;
                            }

                            itemsToMove.append(grandParentChildItem);
                        }

                        //
                        // ... собственно переносим элементы
                        //
                        if (!itemsToMove.isEmpty()) {
                            d->model->takeItems(itemsToMove.constFirst(), itemsToMove.constLast(),
                                                grandParentItem);
                            d->model->appendItems(itemsToMove, parentItem);
                        }

                        //
                        // Переходим на уровень выше
                        //
                        if (grandParentItem->parent() == nullptr) {
                            break;
                        }
                    } while (grandParentItem != parentItem->parent());
                }
                //
                // А для папки, если она вставляется после сцены, то нужно перенести все текстовые
                // элементы, которые идут после вставленной папки на уровень самой папки
                //
                else if (previousTextItem != nullptr && isGroup(previousTextItem->parent())) {
                    auto grandParentItem = previousTextItem->parent();
                    const int lastItemIndex = grandParentItem->rowOfChild(previousTextItem) + 1;

                    //
                    // Соберём элементы для переноса
                    //
                    QVector<TextModelItem*> itemsToMove;
                    for (int childIndex = lastItemIndex; childIndex < grandParentItem->childCount();
                         ++childIndex) {
                        auto grandParentChildItem = grandParentItem->childAt(childIndex);
                        if (grandParentChildItem->type() != TextModelItemType::Text) {
                            break;
                        }

                        auto grandParentChildTextItem
                            = static_cast<TextModelTextItem*>(grandParentChildItem);
                        if (grandParentChildTextItem->paragraphType()
                                == TextParagraphType::ActFooter
                            || grandParentChildTextItem->paragraphType()
                                == TextParagraphType::SequenceFooter
                            || grandParentChildTextItem->paragraphType()
                                == TextParagraphType::PartFooter
                            || grandParentChildTextItem->paragraphType()
                                == TextParagraphType::ChapterFooter) {
                            break;
                        }

                        itemsToMove.append(grandParentChildItem);
                    }
                    //
                    // ... собственно переносим элементы
                    //
                    if (!itemsToMove.isEmpty()) {
                        d->model->takeItems(itemsToMove.constFirst(), itemsToMove.constLast(),
                                            grandParentItem);
                        d->model->insertItems(itemsToMove, parentItem);
                    }
                }
            }
            //
            // ... в случае, когда добавился просто текст
            //
            else {
                //
                // ... в самое начало документа
                //
                if (previousTextItem == nullptr) {
                    d->model->prependItem(textItem);
                }
                //
                // ... после предыдущего элемента
                //
                else {
                    //
                    // ... если блок вставляется после конца папки, то нужно вынести на уровень с
                    // папкой
                    //
                    if (previousItemIsFolderFooter) {
                        d->model->insertItem(textItem, previousTextItem->parent());
                    }
                    //
                    // ... в противном случае ставим на уровне с предыдущим элементом
                    //
                    else {
                        d->model->insertItem(textItem, previousTextItem);
                    }
                }
            }

            auto blockData = new TextBlockData(textItem);
            block.setUserData(blockData);

            previousTextItem = textItem;
        }
        //
        // Старый блок
        //
        else {
            updateTableInfo(block);
            auto blockData = static_cast<TextBlockData*>(block.userData());
            auto item = blockData->item();

            if (item != nullptr && item->type() == TextModelItemType::Text) {
                auto textItem = static_cast<TextModelTextItem*>(item);
                textItem->setCorrection(
                    block.blockFormat().boolProperty(TextBlockStyle::PropertyIsCorrection));
                textItem->setCorrectionContinued(block.blockFormat().boolProperty(
                    TextBlockStyle::PropertyIsCorrectionContinued));
                textItem->setBreakCorrectionStart(block.blockFormat().boolProperty(
                    TextBlockStyle::PropertyIsBreakCorrectionStart));
                textItem->setBreakCorrectionEnd(
                    block.blockFormat().boolProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd));
                if (tableInfo.inTable) {
                    textItem->setInFirstColumn(tableInfo.inFirstColumn);
                } else {
                    textItem->setInFirstColumn({});
                }
                textItem->setParagraphType(paragraphType);
                if (d->documentTemplate().paragraphStyle(paragraphType).align()
                    != block.blockFormat().alignment()) {
                    textItem->setAlignment(block.blockFormat().alignment());
                } else {
                    textItem->clearAlignment();
                }
                textItem->setText(block.charFormat().fontCapitalization() == QFont::AllUppercase
                                      ? TextHelper::smartToUpper(block.text())
                                      : block.text());
                const auto formats = block.textFormats();
                textItem->setFormats(formats);
                textItem->setReviewMarks(formats);
                textItem->setResourceMarks(formats);
            }

            d->model->updateItem(item);
            previousTextItem = item;
        }

        //
        // Запомним новый блок, или обновим старый
        //
        d->positionsToItems.insert_or_assign(block.position(), previousTextItem);

        //
        // Переходим к обработке следующего блока
        //
        block = block.next();
    }
}

void TextDocument::insertTable(const TextCursor& _cursor)
{
    const auto& scriptTemplate = d->documentTemplate();
    const auto pageSplitterWidth = scriptTemplate.pageSplitterWidth();
    //
    // Эта двухпиксельная рамка никак не убирается...
    //
    const int qtTableBorderWidth = 2;
    const qreal tableWidth = pageSize().width() - rootFrame()->frameFormat().leftMargin()
        - rootFrame()->frameFormat().rightMargin() - qtTableBorderWidth * 3 + pageSplitterWidth;
    const qreal leftColumnWidth = tableWidth * scriptTemplate.leftHalfOfPageWidthPercents() / 100.0;
    const qreal rightColumnWidth = tableWidth - leftColumnWidth;
    QTextTableFormat format;
    format.setBorder(0);
    format.setBorderStyle(QTextFrameFormat::BorderStyle_None);
    format.setWidth(QTextLength{ QTextLength::FixedLength, tableWidth });
    format.setColumnWidthConstraints({ QTextLength{ QTextLength::FixedLength, leftColumnWidth },
                                       QTextLength{ QTextLength::FixedLength, rightColumnWidth } });
    format.setLeftMargin(-1 * pageSplitterWidth);
    //
    // Делаем негативный отступ, чтобы отыграть место, которое занимает рамка сверху и снизу таблицы
    //
    format.setTopMargin(-1 * qtTableBorderWidth * 2);
    auto cursor = _cursor;
    cursor.insertTable(1, 2, format);
}

void TextDocument::setEditTransactionActive(bool _active)
{
    d->isEditTransactionActive = _active;
}

} // namespace BusinessLayer
