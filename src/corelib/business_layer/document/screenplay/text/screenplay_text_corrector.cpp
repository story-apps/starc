#include "screenplay_text_corrector.h"

#include "screenplay_text_document.h"

#include <business_layer/document/text/page_break_cache.h>
#include <business_layer/document/text/text_block_data.h>
#include <business_layer/document/text/text_cursor.h>
#include <business_layer/model/screenplay/text/screenplay_text_block_parser.h>
#include <business_layer/model/screenplay/text/screenplay_text_model.h>
#include <business_layer/model/screenplay/text/screenplay_text_model_scene_item.h>
#include <business_layer/templates/screenplay_template.h>
#include <business_layer/templates/templates_facade.h>
#include <ui/widgets/text_edit/page/page_text_edit.h>
#include <utils/3rd_party/qt_text_layout/paged_text_layout.h>
#include <utils/helpers/text_helper.h>
#include <utils/tools/run_once.h>

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>

#include <cmath>
#include <initializer_list>

using BusinessLayer::ScreenplayCharacterParser;
using BusinessLayer::TemplatesFacade;
using BusinessLayer::TextBlockStyle;
using BusinessLayer::TextParagraphType;


namespace BusinessLayer {

namespace {
/**
 * @brief Список символов пунктуации, разделяющие предложения
 */
const QRegularExpression kPunctuationCharacter("([.]|[!]|[?]|[:]|[;]|[…])[^\"']");

/**
 * @brief Высота блока посередине страницы, вместе с отступами
 */
qreal middleBlockHeight(const QTextBlock& _block)
{
    const auto format = _block.blockFormat();
    return format.lineHeight() * _block.layout()->lineCount() + format.topMargin()
        + format.bottomMargin();
}

/**
 * @brief Поместятся ли идущие подряд блоки на одной странице, если начать её с первого из них
 * @note Первый блок на странице идёт без верхнего отступа
 */
bool fitsOnOnePage(std::initializer_list<QTextBlock> _blocks, qreal _pageHeight)
{
    qreal height = -_blocks.begin()->blockFormat().topMargin();
    for (const auto& block : _blocks) {
        height += middleBlockHeight(block);
    }
    return height <= _pageHeight;
}

/**
 * @brief Автоматически добавляемые продолжения в диалогах
 */
//: Continued
static const char* kContinuedTerm
    = QT_TRANSLATE_NOOP("BusinessLogic::ScriptTextCorrector", "CONT'D");

/**
 * @brief Автоматически добавляемые продолжения в диалогах
 */
static const char* MORE = QT_TRANSLATE_NOOP("BusinessLogic::ScriptTextCorrector", "MORE");
static const QString moreTerm()
{
    return QString("(%1)").arg(QApplication::translate("BusinessLogic::ScriptTextCorrector", MORE));
}

/**
 * @brief Обновить компановку текста для блока
 */
void updateBlockLayout(qreal _pageWidth, const QTextBlock& _block)
{
    if (auto* correction = Starc::PageBreakCorrection::current(_block.document())) {
        correction->invalidate(_block);
    }
    _block.layout()->setText(_block.text());
    _block.layout()->beginLayout();
    forever
    {
        QTextLine line = _block.layout()->createLine();
        if (!line.isValid()) {
            break;
        }

        line.setLineWidth(_pageWidth - _block.blockFormat().leftMargin()
                          - _block.blockFormat().rightMargin());
    }
    _block.layout()->endLayout();
}

/**
 * @brief Вставить блок, обновив при этом лэйаут вставленного блока
 */
void insertBlock(int _pageWidth, QTextCursor& _cursor)
{
    _cursor.insertBlock();
    updateBlockLayout(_pageWidth, _cursor.block());
}

} // namespace


class ScreenplayTextCorrector::Implementation
{
public:
    explicit Implementation(ScreenplayTextCorrector* _q);

    /**
     * @brief Корректируемый документ
     */
    QTextDocument* document() const;

    /**
     * @brief Обновить видимость блоков в заданном интервале
     */
    void updateBlocksVisibility(int _from, int _charsChanged);

    /**
     * @brief Скорректировать список участников сцены
     */
    QPair<int, int> correctSceneCharacters(int _position = -1, int _charsChanged = 0);

    /**
     * @brief Очистить все корректировки списков персонажей
     */
    void clearSceneCharactersCorrections();

    /**
     * @brief Скорректировать состояния в именах персонажей (ПРОД для двух последовательных реплик
     *        одного и того же пресонажа)
     */
    void correctCharacterContinuedState(int _position = -1, int _charsChanged = 0);

    /**
     * @brief Очистить все корректировки персонажей
     */
    void clearCharacterContinuedStateCorrections();

    /**
     * @brief Скорректировать текст сценария
     */
    void correctPageBreaks(int _position = -1, int _charsChanged = -1);

    /**
     * @brief Очистить все корректировки персонажей
     */
    void clearPageBreaksCorrections();

    //
    // Функции работающие в рамках текущей коррекции
    //

    /**
     * @brief Сдвинуть номер текущего блока до предыдущего
     */
    void moveCurrentBlockNumberTo(const QTextBlock& _previousBlock, const QTextBlock& _block);

    /**
     * @brief Сместить текущий блок вместе с тремя предыдущими на следующую страницу
     */
    void moveCurrentBlockWithThreePreviousToNextPage(const QTextBlock& _prePrePreviousBlock,
                                                     const QTextBlock& _prePreviousBlock,
                                                     const QTextBlock& _previousBlock,
                                                     qreal _pageHeight, qreal _pageWidth,
                                                     TextCursor& _cursor, QTextBlock& _block,
                                                     qreal& _lastBlockHeight);

    /**
     * @brief Сместить текущий блок вместе с двумя предыдущими на следующую страницу
     */
    void moveCurrentBlockWithTwoPreviousToNextPage(const QTextBlock& _prePreviousBlock,
                                                   const QTextBlock& _previousBlock,
                                                   qreal _pageHeight, qreal _pageWidth,
                                                   TextCursor& _cursor, QTextBlock& _block,
                                                   qreal& _lastBlockHeight);

    /**
     * @brief Сместить текущий блок вместе с предыдущим на следующую страницу
     */
    void moveCurrentBlockWithPreviousToNextPage(const QTextBlock& _previousBlock, qreal _pageHeight,
                                                qreal _pageWidth, TextCursor& _cursor,
                                                QTextBlock& _block, qreal& _lastBlockHeight);

    /**
     * @brief Сместить текущий блок на следующую страницу
     */
    void moveCurrentBlockToNextPage(const QTextBlockFormat& _blockFormat, qreal _blockHeight,
                                    qreal _pageHeight, qreal _pageWidth, TextCursor& _cursor,
                                    QTextBlock& _block, qreal& _lastBlockHeight);

    /**
     * @brief Разорвать блок диалога
     */
    void breakDialogue(const QTextBlockFormat& _blockFormat, qreal _blockHeight, qreal _pageHeight,
                       qreal _pageWidth, TextCursor& _cursor, QTextBlock& _block,
                       qreal& _lastBlockHeight);

    //
    // Вспомогательные функции
    //

    /**
     * @brief Найти предыдущий блок
     */
    QTextBlock findPreviousBlock(const QTextBlock& _block);

    /**
     * @brief Найти следующий блок, который не является декорацией
     */
    QTextBlock findNextContentBlock(const QTextBlock& _block);

    /**
     * @brief Сместить блок в начало следующей страницы
     * @param _block - блок для смещения
     * @param _spaceToPageEnd - количество места до конца страницы
     * @param _pageHeight - высота страницы
     * @param _cursor - курсор редактироуемого документа
     */
    void moveBlockToNextPage(const QTextBlock& _block, qreal _spaceToPageEnd, qreal _pageHeight,
                             qreal _pageWidth, TextCursor& _cursor);

    //
    // Данные
    //

    ScreenplayTextCorrector* q = nullptr;

    /**
     * @brief Необходимо ли корректировать текст блоков участников сцены
     */
    bool needToCorrectSceneCharacters = true;

    /**
     * @brief Необходимо ли корректировать текст блоков имён персонажей
     */
    bool needToCorrectCharacterContinuedState = true;

    /**
     * @brief Необходимо ли корректировать текст на разрывах страниц
     */
    bool needToCorrectPageBreaks = true;

    /**
     * @brief Размер документа при последней проверке
     */
    QSizeF lastDocumentSize;

    /**
     * @brief Вспомогательная информация о текущем блоке
     */
    struct {
        /**
         * @brief Номер текущего блока при корректировке
         * @note Используем собственный счётчик номеров, т.к. во время
         *       коррекций номера блоков могут скакать в QTextBlock
         */
        int number = 0;

        /**
         * @brief Находится ли блок в таблице
         */
        bool inTable = false;

        /**
         * @brief Находится ли блок в первой колонке таблицы
         */
        bool inFirstColumn = false;
    } currentBlockInfo;

    using BlockInfo = PageBreakBlock;
    QVector<BlockInfo> blockItems;
    int completedBlockCount = 0;

    /**
     * @brief Параметры блока с заданным номером
     * @note Абзацы длиннее страницы при переносе добавляют блоки декораций, которых может
     *       оказаться больше, чем предусмотрено в начале корректировки, поэтому при необходимости
     *       модель расширяется
     */
    BlockInfo& blockItem(int _index)
    {
        Q_ASSERT(_index >= 0);
        if (_index >= blockItems.size()) {
            blockItems.resize(_index * 2 + 1);
        }
        return blockItems[_index];
    }
};

ScreenplayTextCorrector::Implementation::Implementation(ScreenplayTextCorrector* _q)
    : q(_q)
{
}

QTextDocument* ScreenplayTextCorrector::Implementation::document() const
{
    return q->document();
}

void ScreenplayTextCorrector::Implementation::updateBlocksVisibility(int _from, int _charsChanged)
{
    //
    // Пробегаем документ и настраиваем видимые и невидимые блоки в соответствии с шаблоном
    //
    const auto& currentTemplate = TemplatesFacade::screenplayTemplate(q->templateId());
    const auto startPosition = std::max(0, _from);
    const auto endPosition
        = _charsChanged > 0 ? (startPosition + _charsChanged) : document()->characterCount();
    bool isTextChanged = false;

    TextCursor cursor(document());
    cursor.setPosition(startPosition);
    bool isFirstVisibleBlock = cursor.block() == document()->begin();
    bool isFirstBlockAfterInvisible = true;
    auto block = cursor.block();
    while (block.isValid() && block.position() <= endPosition) {
        const auto blockType = TextBlockStyle::forBlock(block);

        //
        // В некоторых случаях, мы попадаем сюда, когда документ не до конца настроен, поэтому
        // когда обнаруживается такая ситация, завершаем выполнение
        //
        if (blockType == TextParagraphType::Undefined) {
            break;
        }

        //
        // При необходимости корректируем видимость блока
        //
        const auto isBlockShouldBeVisible = [this, block, blockType] {
            //
            // Если не задан верхнеуровневый видимый элемент, то смотрим только по типам
            //
            if (q->visibleTopLevelItem() == nullptr) {
                return q->isBlockVisible(blockType);
            }

            //
            // Если верхнеуровневый элемент задан и текущий элемент не является его дитём, то скроем
            //
            if (auto screenplayBlockData
                = static_cast<BusinessLayer::TextBlockData*>(block.userData());
                screenplayBlockData == nullptr || screenplayBlockData->item() == nullptr
                || !screenplayBlockData->item()->isChildOf(q->visibleTopLevelItem())) {
                return false;
            }

            //
            // А если является дитём, то смотрим опять же по типам
            //
            return q->isBlockVisible(blockType);
        }();

        cursor.setPosition(block.position());
        auto blockFormat = cursor.blockFormat();
        const auto& paragraphStyleBlockFormat
            = currentTemplate.paragraphStyle(TextBlockStyle::forBlock(block))
                  .blockFormat(cursor.inTable());

        //
        // Корректируем параметры в кейсах
        // - сменилась видимость блока
        // - это первый видимый блок (у него не должно быть дополнительных отступов сверху)
        // - это первый блок который шёл после невидимых (он был первым видимым в предыдущем проходе
        //   и поэтому у него сброшены отступы)
        // - это не первый видимый блок и его высота отличается от канонической
        //
        if (block.isVisible() != isBlockShouldBeVisible
            || (isBlockShouldBeVisible && isFirstVisibleBlock)
            || (block.isVisible() && isBlockShouldBeVisible && isFirstBlockAfterInvisible)
            || (block.isVisible() && !isFirstVisibleBlock
                && !qFuzzyCompare(blockFormat.topMargin(),
                                  paragraphStyleBlockFormat.topMargin()))) {
            //
            // ... если это кейс с обновлением формата первого блока следующего за невидимым,
            //     то запомним, что мы его выполнили
            //
            if (block.isVisible() && isBlockShouldBeVisible && isFirstBlockAfterInvisible) {
                isFirstBlockAfterInvisible = false;
            }
            //
            // ... уберём отступы у скрытых блоков, чтобы они не ломали компоновку документа
            //
            if (!isBlockShouldBeVisible) {
                blockFormat.setTopMargin(0);
                blockFormat.setBottomMargin(0);
                blockFormat.setPageBreakPolicy(QTextFormat::PageBreak_Auto);
            }
            //
            // ... а для блоков, которые возвращаются для отображения, настроим отступы
            //
            else {
                blockFormat.setTopMargin(
                    (isFirstVisibleBlock
                     || blockFormat.boolProperty(TextBlockStyle::PropertyIsCorrectionContinued))
                        ? 0
                        : paragraphStyleBlockFormat.topMargin());
                blockFormat.setBottomMargin(paragraphStyleBlockFormat.bottomMargin());
                blockFormat.setPageBreakPolicy(isFirstVisibleBlock
                                                   ? QTextFormat::PageBreak_Auto
                                                   : paragraphStyleBlockFormat.pageBreakPolicy());
            }
            //
            // ... если блоку нужно настроить видимость, запустим операцию изменения
            //
            if (block.isVisible() != isBlockShouldBeVisible
                || cursor.blockFormat() != blockFormat) {
                if (!isTextChanged) {
                    cursor.beginEditBlock();
                    isTextChanged = true;
                }
                //
                // ... применим настроенный стиль блока
                //
                cursor.setBlockFormat(blockFormat);
                //
                // ... собственно настраиваем видимость
                //
                block.setVisible(isBlockShouldBeVisible);
            }
        }

        if (isFirstVisibleBlock && isBlockShouldBeVisible) {
            isFirstVisibleBlock = false;
        }

        block = block.next();
    }

    if (isTextChanged) {
        cursor.endEditBlock();
    }
}

QPair<int, int> ScreenplayTextCorrector::Implementation::correctSceneCharacters(int _position,
                                                                                int _charsChanged)
{
    //
    // Если документ не сценарий, если модель не задана, или если она в состоянии наложения
    // изменений, не исполняем корректировки
    //
    const auto screenplay = qobject_cast<ScreenplayTextDocument*>(document());
    if (screenplay == nullptr || screenplay->model() == nullptr
        || screenplay->model()->isChangesApplyingInProcess()) {
        return { _position, _charsChanged };
    }

    //
    // Логика тут заложена следующая:
    // - идём в начало сцены
    // - идём в конец сцены, по пути собираем персонажей
    // - ищем блок с участниками сцену внутри
    // - если блока участников сцены нет, то создаём блок для этого
    // -- если был, то будем использовать его
    // - пишем участников сцены в нужный блок
    // - возвращаем координаты с учётом изменённого текста
    //

    //
    // Определим границы работы алгоритма
    //
    int startPosition = _position;
    int endPosition = _position + _charsChanged;
    if (startPosition == -1) {
        startPosition = 0;
        endPosition = document()->characterCount();
    }

    //
    // Начинаем работу с документом
    //
    TextCursor cursor(document());

    //
    // Идём в начало ближайшей сцены
    //
    QVector<TextParagraphType> sceneBorders = {
        TextParagraphType::SceneHeading,   TextParagraphType::ActHeading,
        TextParagraphType::ActFooter,      TextParagraphType::SequenceHeading,
        TextParagraphType::SequenceFooter,
    };
    QTextBlock block = document()->findBlock(startPosition);
    while (block != document()->begin()) {
        const auto blockType = TextBlockStyle::forBlock(block);
        if (sceneBorders.contains(blockType)) {
            break;
        }

        block = block.previous();
    }
    startPosition = block.position();

    //
    // Формируем регулярку для извлечения персонажей из описаний действия
    //
    QString rxPattern;
    {
        QSet<QString> characterNames;
        if (const auto model = qobject_cast<const ScreenplayTextModel*>(screenplay->model());
            model != nullptr && model->charactersList() != nullptr) {
            auto charactersModel = model->charactersList();
            for (int index = 0; index < charactersModel->rowCount(); ++index) {
                characterNames.insert(charactersModel->index(index, 0).data().toString());
            }
        }
        for (const auto& characterName : std::as_const(characterNames)) {
            if (!rxPattern.isEmpty()) {
                rxPattern.append("|");
            }
            rxPattern.append(TextHelper::toRxEscaped(characterName));
        }
        if (!rxPattern.isEmpty()) {
            rxPattern.prepend("(^|\\W)(");
            rxPattern.append(")($|\\W)");
        }
    }
    const QRegularExpression rxCharacterFinder(
        rxPattern,
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);

    //
    // Далее обрабатываем текст до конца сцены, которая содержит нижнюю границу изменённой области
    // Учитваем, что на пути может быть несколько сцен, поэтому обрабатываем каждую отдельно
    //
    QStringList sceneCharacters;
    QString sceneCustomCharacters;
    QTextBlock sceneCharactersBlock;
    QTextBlock endBlock = block;
    bool isTextChanged = false;
    auto writeCharactes = [&] {
        //
        // ... если есть кого записать в блок
        //
        if (!sceneCharacters.isEmpty() || !sceneCustomCharacters.isEmpty()) {
            //
            // ... создадим блок участников сцены, если его не было
            //
            if (!sceneCharactersBlock.isValid()) {
                ++endPosition;

                cursor.setPosition(block.position());
                cursor.movePosition(TextCursor::EndOfBlock);
                cursor.insertBlock();
                const auto& sceneCharactersStyle
                    = TemplatesFacade::screenplayTemplate(q->templateId())
                          .paragraphStyle(TextParagraphType::SceneCharacters);
                auto sceneCharactersFormat = sceneCharactersStyle.blockFormat();
                sceneCharactersFormat.setProperty(PageTextEdit::PropertyDontShowCursor, true);
                cursor.setBlockFormat(sceneCharactersFormat);
                cursor.setBlockCharFormat(sceneCharactersStyle.charFormat());
            }
            //
            // ... если был, используем его
            //
            else {
                cursor.setPosition(sceneCharactersBlock.position());
                auto sceneCharactersFormat = sceneCharactersBlock.blockFormat();
                if (!sceneCharactersFormat.boolProperty(PageTextEdit::PropertyDontShowCursor)) {
                    sceneCharactersFormat.setProperty(PageTextEdit::PropertyDontShowCursor, true);
                    cursor.setBlockFormat(sceneCharactersFormat);
                }
            }

            //
            // ... обновим текст блока персонажей сцены
            //
            sceneCharacters.removeAll("");
            const auto sceneCharactersText = !sceneCustomCharacters.isEmpty()
                ? sceneCustomCharacters
                : sceneCharacters.join(", ");
            if (cursor.block().text() != sceneCharactersText) {
                endPosition += sceneCharactersText.length() - cursor.block().length();

                cursor.movePosition(TextCursor::EndOfBlock, TextCursor::KeepAnchor);
                if (cursor.hasSelection()) {
                    cursor.deleteChar();
                }
                cursor.insertText(sceneCharactersText);

                isTextChanged = true;
            }
        }

        //
        // ... сбрасываем все структуры, для нового накопления в следующей сцене
        //
        sceneCharacters.clear();
        sceneCustomCharacters.clear();
        sceneCharactersBlock = {};
    };
    while (endBlock.isValid() && endBlock != document()->end()) {
        //
        // Если дошли до конца сцены
        //
        const TextParagraphType blockType = TextBlockStyle::forBlock(endBlock);
        if (endBlock != block && sceneBorders.contains(blockType)) {
            //
            // ... пишем персонажей
            //
            writeCharactes();
            //
            // ... и переходим к следующему блоку
            //
            block = endBlock;
            //
            // ... прерываем выполнение, если дошли до конца сцены в нижней границе
            //     NOTE: тут специально сравниваем начало блока, а не его конец, чтобы корректно
            //     обработать кейс, когда заголовком сцены сделан целый абзац и соответственно нам
            //     нужно найти персонажей из той части текста, что идёт после нового заголовка
            //
            if (endBlock.position() > endPosition) {
                break;
            }
        }

        //
        // Собираем информацию о персонажах в текущей сцене
        //
        switch (blockType) {
        case TextParagraphType::SceneHeading: {
            const auto sceneItem = [endBlock]() -> ScreenplayTextModelSceneItem* {
                auto blockData = endBlock.userData();
                if (blockData == nullptr) {
                    return {};
                }

                auto screenplayBlockData = static_cast<BusinessLayer::TextBlockData*>(blockData);
                if (screenplayBlockData->item() == nullptr) {
                    return {};
                }

                auto item = screenplayBlockData->item()->parent();
                if (item->type() != TextModelItemType::Group) {
                    return {};
                }

                auto groupItem = static_cast<TextModelGroupItem*>(item);
                if (groupItem->groupType() != TextGroupType::Scene) {
                    return {};
                }

                return static_cast<ScreenplayTextModelSceneItem*>(groupItem);
            }();

            if (sceneItem != nullptr) {
                sceneCustomCharacters = sceneItem->customCharacters();
            }
            break;
        }

        case TextParagraphType::SceneCharacters: {
            sceneCharactersBlock = endBlock;
            break;
        }

        case TextParagraphType::Action: {
            if (rxCharacterFinder.pattern().isEmpty()) {
                break;
            }

            auto match = rxCharacterFinder.match(endBlock.text());
            while (match.hasMatch()) {
                const QString character = TextHelper::smartToUpper(match.captured(2));
                if (!sceneCharacters.contains(character)) {
                    sceneCharacters.append(character);
                }

                //
                // ... ищем дальше
                //
                match = rxCharacterFinder.match(endBlock.text(), match.capturedEnd());
            }
            break;
        }

        case TextParagraphType::Character: {
            const auto character = ScreenplayCharacterParser::name(endBlock.text());
            if (!sceneCharacters.contains(character)) {
                sceneCharacters.append(character);
            }
            break;
        }

        default: {
            break;
        }
        }

        endBlock = endBlock.next();
    }
    //
    // ... при необходимости пишем персонажей в последнюю сцену
    //
    writeCharactes();

    if (isTextChanged) {
        return { startPosition, endPosition - startPosition };
    }
    return { _position, _charsChanged };
}

void ScreenplayTextCorrector::Implementation::clearSceneCharactersCorrections()
{
    //
    // Тут у нас снимаются запреты на редактирование блоков
    //

    TextCursor cursor(document());
    cursor.beginEditBlock();

    auto block = document()->begin();
    do {
        const auto blockType = TextBlockStyle::forBlock(block);
        if (blockType == TextParagraphType::SceneCharacters) {
            auto sceneCharactersFormat = block.blockFormat();
            sceneCharactersFormat.clearProperty(PageTextEdit::PropertyDontShowCursor);
            cursor.setPosition(block.position());
            cursor.setBlockFormat(sceneCharactersFormat);
        }

        block = block.next();
    } while (block.isValid());

    cursor.endEditBlock();
}

void ScreenplayTextCorrector::Implementation::correctCharacterContinuedState(int _position,
                                                                             int _charsChanged)
{
    //
    // Определим границы работы алгоритма
    //
    int startPosition = _position;
    int endPosition = _position + _charsChanged;
    if (startPosition == -1) {
        startPosition = 0;
        endPosition = document()->characterCount();
    }

    //
    // Начинаем работу с документом
    //
    TextCursor cursor(document());

    //
    // Расширим выделение
    //
    // ... от начала сцены
    //
    QVector<TextParagraphType> sceneBorders = {
        TextParagraphType::SceneHeading,   TextParagraphType::ActHeading,
        TextParagraphType::ActFooter,      TextParagraphType::SequenceHeading,
        TextParagraphType::SequenceFooter,
    };
    QTextBlock block = document()->findBlock(startPosition);
    while (block != document()->begin()) {
        const auto blockType = TextBlockStyle::forBlock(block);
        if (sceneBorders.contains(blockType)) {
            break;
        }

        block = block.previous();
    }
    //
    // ... и до конца
    //
    {
        QTextBlock endBlock = document()->findBlock(endPosition);
        while (endBlock.isValid() && endBlock != document()->end()) {
            const TextParagraphType blockType = TextBlockStyle::forBlock(endBlock);
            if (sceneBorders.contains(blockType)) {
                break;
            }

            endBlock = endBlock.next();
        }
        endPosition = endBlock.previous().position();
    }

    //
    // Корректируем имена пресонажей в изменённой части документа
    //
    QString lastCharacterName;
    do {
        const auto blockType = TextBlockStyle::forBlock(block);
        //
        // Если дошли до новой сцены, очищаем последнее найдённое имя персонажа
        //
        if (sceneBorders.contains(blockType)) {
            lastCharacterName.clear();
        }
        //
        // Корректируем имя персонажа при необходимости
        //
        else if (blockType == TextParagraphType::Character) {
            const QString characterName = ScreenplayCharacterParser::name(block.text());
            //
            // Если имя текущего персонажа не пусто
            //
            if (!characterName.isEmpty()) {
                //
                // Если не пустое, не второе подряд появление или не точно равен имени персонажа
                // (без лишних символов), удаляем из него вспомогательный текст, если есть
                //
                if (lastCharacterName.isEmpty() || characterName != lastCharacterName
                    || characterName != TextHelper::smartToUpper(block.text())) {
                    QTextBlockFormat characterFormat = block.blockFormat();
                    if (characterFormat.boolProperty(
                            TextBlockStyle::PropertyIsCharacterContinued)) {
                        characterFormat.setProperty(TextBlockStyle::PropertyIsCharacterContinued,
                                                    false);
                        cursor.setPosition(block.position());
                        cursor.setBlockFormat(characterFormat);
                    }
                }
                //
                // Если второе подряд и ещё не настроено, добавляем вспомогательный текст
                //
                else if (characterName == lastCharacterName) {
                    const QString characterState
                        = ScreenplayCharacterParser::extension(block.text());
                    QTextBlockFormat characterFormat = block.blockFormat();
                    if (characterState.isEmpty()
                        && !characterFormat.boolProperty(
                            TextBlockStyle::PropertyIsCharacterContinued)) {
                        characterFormat.setProperty(TextBlockStyle::PropertyIsCharacterContinued,
                                                    true);
                        cursor.setPosition(block.position());
                        cursor.setBlockFormat(characterFormat);
                    }
                }

                lastCharacterName = characterName;
            }
        }

        block = block.next();
    } while (block.isValid() && block.position() < endPosition);
}

void ScreenplayTextCorrector::Implementation::clearCharacterContinuedStateCorrections()
{
    TextCursor cursor(document());
    cursor.beginEditBlock();

    auto block = document()->begin();
    do {
        const auto blockType = TextBlockStyle::forBlock(block);
        if (blockType == TextParagraphType::Character) {
            auto characterFormat = block.blockFormat();
            if (characterFormat.boolProperty(TextBlockStyle::PropertyIsCharacterContinued)) {
                characterFormat.clearProperty(TextBlockStyle::PropertyIsCharacterContinued);
                cursor.setPosition(block.position());
                cursor.setBlockFormat(characterFormat);
            }
        }

        block = block.next();
    } while (block.isValid());

    cursor.endEditBlock();
}

void ScreenplayTextCorrector::Implementation::correctPageBreaks(int _position, int _charsChanged)
{
    //
    // Если изменение происходит в невидимых блоках, то игнорируем его
    //
    if (_position != -1 && _charsChanged != -1) {
        bool hasVisibleBlock = false;
        auto block = q->document()->findBlock(_position);
        while (block.isValid() && block.position() < _position + _charsChanged) {
            if (!block.isVisible()) {
                block = block.next();
                continue;
            }

            hasVisibleBlock = true;
            break;
        }
        if (!hasVisibleBlock) {
            return;
        }
    }

    //
    // Определим высоту страницы
    //
    const QTextFrameFormat rootFrameFormat = document()->rootFrame()->frameFormat();
    //
    const qreal pageWidth = document()->pageSize().width() - rootFrameFormat.leftMargin()
        - rootFrameFormat.rightMargin();
    if (pageWidth < 0) {
        return;
    }
    qreal leftHalfWidth = 0.0;
    qreal rightHalfWidth = 0.0;
    {
        const auto& currentTemplate = TemplatesFacade::screenplayTemplate(q->templateId());
        leftHalfWidth = pageWidth * currentTemplate.leftHalfOfPageWidthPercents() / 100.0
            - currentTemplate.pageSplitterWidth() / 2;
        rightHalfWidth = pageWidth - leftHalfWidth - currentTemplate.pageSplitterWidth();
    }
    auto currentBlockWidth = [this, pageWidth, leftHalfWidth, rightHalfWidth] {
        if (!currentBlockInfo.inTable) {
            return pageWidth;
        }

        if (currentBlockInfo.inFirstColumn) {
            return leftHalfWidth;
        }

        return rightHalfWidth;
    };
    //
    const qreal pageHeight = document()->pageSize().height() - rootFrameFormat.topMargin()
        - rootFrameFormat.bottomMargin();
    if (pageHeight < 0) {
        return;
    }
    //
    // Если размер изменился, необходимо пересчитать все блоки
    //
    if (!qFuzzyCompare(lastDocumentSize.width(), pageWidth)
        || !qFuzzyCompare(lastDocumentSize.height(), pageHeight)) {
        blockItems.clear();
        completedBlockCount = 0;
        lastDocumentSize = QSizeF(pageWidth, pageHeight);
    }

    //
    // При необходимости скорректируем размер модели параметров блоков для дальнейшего использования
    //
    {
        //
        // ... для сравнения, используем минимальный запас в 10 процентов + 200 дополнительных
        //     абзацев для обработки переносов, если некоторые абзацы длинее одной страницы
        //
        const int blocksCount = document()->blockCount() * 1.1 + 200;
        if (blockItems.size() <= blocksCount) {
            blockItems.resize(blocksCount * 2);
        }
    }

    PageBreakPass pass(document(), blockItems, completedBlockCount, _position, _charsChanged);

    //
    // Определим список блоков для принудительной ручной проверки для случая, когда пользователь
    // редактирует текст на границе страниц в разорванном блоке. Это необходимо для того,
    // чтобы корректно обрабатывать изменение текста в предыдущих и следующих за переносом блоках
    //
    auto startPosition = 0;
    auto clearNextBlocksInfo = 0;
    if (_position != -1) {
        auto block = document()->findBlock(_position);
        if (block.blockFormat().boolProperty(TextBlockStyle::PropertyIsBreakCorrectionStart)
            || block.blockFormat().boolProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd)) {
            //
            // ... два вперёд и два назад, включая текущий получается 5
            //
            auto replies = 3;
            for (; replies < 5; ++replies) {
                if (!block.next().isValid()) {
                    break;
                }
                block = block.next();
            }
            //
            // ... сохраняем количество блоков для сброса значения
            //
            do {
                ++clearNextBlocksInfo;
                block = block.previous();
            } while (block.isValid()
                     && (replies-- > 0
                         || block.blockFormat().boolProperty(TextBlockStyle::PropertyIsCorrection)
                         || block.blockFormat().boolProperty(
                             TextBlockStyle::PropertyIsBreakCorrectionStart)
                         || block.blockFormat().boolProperty(
                             TextBlockStyle::PropertyIsBreakCorrectionEnd)));
            startPosition = block.position();
        } else {
            startPosition = _position;
        }
    }

    //
    // Начинаем работу с документом
    //
    TextCursor cursor(document());

    //
    // Идём по каждому блоку документа с начала изменения
    //
    QTextBlock block = document()->findBlock(startPosition);
    //
    // ... определим реальный номер блока
    //     NOTE: делаем это вручную, т.к. QTextDocument не считает скрытые блоки
    //
    currentBlockInfo = {};
    {
        auto topBlock = block;
        while (topBlock.position() > 0) {
            ++currentBlockInfo.number;
            topBlock = topBlock.previous();
        }
    }
    //
    // ... сбрасываем информацию о блоках после того, как определили номер первого из них
    //
    if (clearNextBlocksInfo > 0) {
        for (int delta = 0; delta < clearNextBlocksInfo; ++delta) {
            blockItem(currentBlockInfo.number + delta) = {};
        }
    }
    //
    // ... ищем ближайший рассчитанный блок вне таблицы. Для сдвоенного диалога нужно пройти обе
    //     колонки от общего начала, даже если изменили только вторую
    //
    while (block.position() > 0
           && (!blockItem(currentBlockInfo.number).isValid()
               || TextBlockStyle::forBlock(block) == TextParagraphType::PageSplitter
               || QTextCursor(block).currentTable() != nullptr)) {
        --currentBlockInfo.number;
        block = block.previous();
    }
    //
    // ... значение нижней позиции последнего блока относительно начала страницы
    //
    qreal lastBlockHeight = blockItem(currentBlockInfo.number).isValid()
        ? blockItem(currentBlockInfo.number).top
        : 0.0;
    qreal beforeLastBlockHeight = lastBlockHeight;
    auto setLastBlockHeight = [&lastBlockHeight, &beforeLastBlockHeight](qreal _height) {
        beforeLastBlockHeight = lastBlockHeight;
        lastBlockHeight = _height;
    };

    //
    // В кэше высоты отсчитываются от начала страницы. Чтобы сравнить нижние границы
    // колонок, учитываем и номер страницы относительно начала таблицы. Считаем переходы
    // по уже обработанным блокам, т.к. при удалении декораций можем вернуться назад.
    //
    qreal tableTop = 0;
    int columnStart = 0;
    QPair<int, qreal> firstColumnBottom;
    const auto columnBottom = [&] {
        int page = 0;
        bool atColumnStart = true;
        for (int i = columnStart; i < currentBlockInfo.number; ++i) {
            const auto& item = blockItems.at(i);
            if (!item.isValid()) {
                continue;
            }
            if (qFuzzyIsNull(item.top) && (!atColumnStart || !qFuzzyIsNull(tableTop))) {
                ++page;
            }
            atColumnStart = false;
        }
        //
        // ... после последней строки страницы следующий блок уже начнётся на новой.
        //
        if (!atColumnStart && qFuzzyIsNull(lastBlockHeight)) {
            ++page;
        }
        return qMakePair(page, lastBlockHeight);
    };

    auto* correction = Starc::PageBreakCorrection::current(document());
    bool isFirstChangedBlock = true;
    int consecutiveFineBlocksCount = 0;
    //
    // ... погнали делать корректировки, ограничивая количество обрабатываемых блоков на случай,
    //     если корректировки зациклятся, ведь каждый проход может добавлять блоки декораций
    //
    const int maxBlockNumber = currentBlockInfo.number + document()->blockCount() * 4 + 1000;
    while (block.isValid() && currentBlockInfo.number <= maxBlockNumber) {
        //
        // Если при проверке части документа, у нас подряд идут maxConsecutiveBlocks блоков
        // на правильном месте, то прерываем корректировки (при проверке документа целиком -
        // не учитываем последовательные блоки находящиеся на своих местах)
        //
        if (_charsChanged > 0) {
            //
            // maxConsecutiveBlocks выбран таким образом, чтобы покрывать кейс с максимальным
            // кол-вом блоков на странице
            //
            constexpr int maxConsecutiveBlocks = 40;
            if (consecutiveFineBlocksCount >= maxConsecutiveBlocks && !currentBlockInfo.inTable
                && block.position() >= _position + _charsChanged
                && pass.unchangedBlockCount()) {
                pass.finish(document()->blockCount());
                return;
            }
        }

        //
        // Пропускаем невидимые блоки
        //
        if (!block.isVisible()) {
            isFirstChangedBlock = false;

            blockItem(currentBlockInfo.number) = {};

            block = block.next();
            ++currentBlockInfo.number;
            continue;
        }

        const auto blockFormat = block.blockFormat();
        const auto blockType = TextBlockStyle::forBlock(block);

        //
        // Если вошли в таблицу, или вышли из неё
        //
        if (blockType == TextParagraphType::PageSplitter) {
            if (!currentBlockInfo.inTable) {
                currentBlockInfo.inTable = true;
                currentBlockInfo.inFirstColumn = true;
                tableTop = lastBlockHeight;
                columnStart = currentBlockInfo.number + 1;
                firstColumnBottom = {};
            }
            //
            // Продолжаем за той колонкой, которая заканчивается ниже, т.к. совпадения
            // в одной колонке не гарантируют, что блоки после таблицы не сместились
            //
            else {
                setLastBlockHeight(std::max(firstColumnBottom, columnBottom()).second);
                consecutiveFineBlocksCount = 0;
                currentBlockInfo.inTable = false;
                currentBlockInfo.inFirstColumn = false;
            }

            blockItem(currentBlockInfo.number) = {};

            block = block.next();
            ++currentBlockInfo.number;
            continue;
        }

        //
        // Если в первой колонке внутри таблицы
        //
        if (currentBlockInfo.inTable && currentBlockInfo.inFirstColumn) {
            //
            // Запомним конец первой колонки и начнём вторую с той же высоты
            //
            cursor.setPosition(block.position());
            if (!cursor.inFirstColumn()) {
                currentBlockInfo.inFirstColumn = false;
                firstColumnBottom = columnBottom();
                columnStart = currentBlockInfo.number;
                setLastBlockHeight(tableTop);
            }
        }

        //
        // Для блока, который всегда находится в начале страницы очищаем информацию
        // о высоте предыдущего блока, какой бы она ни была
        //
        if (blockFormat.pageBreakPolicy() == QTextFormat::PageBreak_AlwaysBefore) {
            setLastBlockHeight(0);
        }

        //
        // Определить высоту текущего блока
        //
        const qreal blockLineHeight = blockFormat.lineHeight();
        //
        // ... блок участников мог быть вставлен в той же транзакции, до её завершения
        //     Qt ещё не рассчитал его строки, но они уже занимают место на странице
        //
        if (blockType == TextParagraphType::SceneCharacters && block.layout()->lineCount() == 0) {
            updateBlockLayout(currentBlockWidth(), block);
        }
        const int blockLineCount = block.layout()->lineCount();
        //
        // ... если блок первый на странице, то для него не нужно учитывать верхний отступ
        //
        const qreal blockHeight = qFuzzyCompare(lastBlockHeight, 0.0)
            ? blockLineHeight * blockLineCount + blockFormat.bottomMargin()
            : blockLineHeight * blockLineCount + blockFormat.topMargin()
                + blockFormat.bottomMargin();
        //
        // ... прерываем обработку в случае
        //     - если блок ну ни как не должен быть больше одной страницы размером
        //     - если блок настолько огромный, что не влезает на три страницы
        //
        static const QSet<TextParagraphType> blockWhichCantBeWiderThenHalfOfPage = {
            TextParagraphType::SceneHeading,    TextParagraphType::Shot,
            TextParagraphType::ActHeading,      TextParagraphType::SequenceHeading,
            TextParagraphType::ActFooter,       TextParagraphType::SequenceFooter,
            TextParagraphType::SceneCharacters, TextParagraphType::BeatHeading,
            TextParagraphType::Character,       TextParagraphType::Parenthetical,

        };
        if ((blockHeight >= pageHeight / 2
             && blockWhichCantBeWiderThenHalfOfPage.contains(blockType))
            || blockHeight >= pageHeight * 3) {
            return;
        }
        //
        // ... и высоту одной строки следующего
        //
        qreal nextBlockOneLineHeight = 0;
        {
            auto nextBlock = block.next();
            while (nextBlock.isValid() && !nextBlock.isVisible()) {
                nextBlock = nextBlock.next();
            }
            if (nextBlock.isValid()) {
                const QTextBlockFormat nextBlockFormat = nextBlock.blockFormat();
                nextBlockOneLineHeight = nextBlockFormat.lineHeight() + nextBlockFormat.topMargin();
            }
        }


        //
        // Определим, заканчивается ли блок на последней строке страницы
        //
        const bool atPageEnd =
            // сам блок влезает
            (lastBlockHeight + blockHeight <= pageHeight)
            // и
            && (
                // добавление одной строки перекинет его уже на новую страницу
                lastBlockHeight + blockHeight + blockLineHeight > pageHeight
                // или 1 строка следующего блока уже не влезет на эту страницу
                || lastBlockHeight + blockHeight + nextBlockOneLineHeight > pageHeight);
        //
        // ... или, может попадает на разрыв
        //
        const bool atPageBreak =
            // сам блок не влезает
            (lastBlockHeight + blockHeight > pageHeight)
            // но влезает хотя бы одна строка
            && (lastBlockHeight + blockFormat.topMargin() + blockLineHeight < pageHeight);

        //
        // Проверяем, изменилась ли позиция блока,
        // и что текущий блок это не изменённый блок под курсором
        // и что текущий блок это не пустая декорация в начале страницы
        //
        const auto& cachedBlock = blockItem(currentBlockInfo.number);
        const bool isCorrection = blockFormat.boolProperty(TextBlockStyle::PropertyIsCorrection);
        if (!isCorrection && !currentBlockInfo.inTable
            && !blockFormat.boolProperty(TextBlockStyle::PropertyIsBreakCorrectionStart)
            && !blockFormat.boolProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd)) {
            if (pass.reusePage(block, currentBlockInfo.number, blockHeight, lastBlockHeight,
                               blockType)) {
                return;
            }
            if (correction && !atPageEnd && !atPageBreak) {
                correction->remember(block);
            }
        }
        const bool isBlockEmptyDecorationOnTopOfThePage
            = isCorrection && block.text().isEmpty() && qFuzzyIsNull(cachedBlock.top);
        if (cachedBlock.isValid() && !isBlockEmptyDecorationOnTopOfThePage
            && cachedBlock.isCorrection == isCorrection && cachedBlock.type == blockType
            && qFuzzyCompare(cachedBlock.height, blockHeight)
            && qFuzzyCompare(cachedBlock.top, lastBlockHeight)) {
            //
            // Если не изменилась
            //
            // ... в данном случае блок не может быть на разрыве
            //
            Q_ASSERT_X(atPageBreak == false, Q_FUNC_INFO,
                       "Normally cached blocks can't be placed on page breaks");
            //
            // ... то корректируем позицию
            //
            if (atPageEnd) {
                setLastBlockHeight(0);
            } else if (atPageBreak) {
                setLastBlockHeight(lastBlockHeight + blockHeight - pageHeight);
            } else {
                setLastBlockHeight(lastBlockHeight + blockHeight);
            }
            //
            // ... и переходим к следующему блоку
            //
            block = block.next();
            ++currentBlockInfo.number;
            ++consecutiveFineBlocksCount;
            continue;
        }

        //
        // Если позиция блока изменилась, то работаем по алгоритму корректировки текста
        //
        consecutiveFineBlocksCount = 0;

        //
        // Если это первый из блоков, в котором сменилось расположение или высота, проверяем также
        // ближайшие блоки, чтобы корректно обработать ситуацию, когда в блоке удалили текст
        // и теперь он может быть помещён на предыдущей странице
        //
        if (isFirstChangedBlock && blockItem(currentBlockInfo.number).isValid()) {
            isFirstChangedBlock = false;
            const auto maxDecorationBlocks = 3;
            for (int i = 0; i < maxDecorationBlocks; ++i) {
                const auto previousBlock = findPreviousBlock(block);
                if (!previousBlock.isValid()) {
                    break;
                }

                moveCurrentBlockNumberTo(previousBlock, block);
                block = previousBlock;
                setLastBlockHeight(blockItem(currentBlockInfo.number).top);
            }

            const int topIndex = currentBlockInfo.number;
            const int bottomIndex = topIndex + maxDecorationBlocks;
            for (int index = topIndex; index <= bottomIndex; ++index) {
                if (index >= blockItems.size()) {
                    break;
                }

                blockItem(index) = {};
            }

            continue;
        }


        //
        // Работаем с декорациями
        //
        // ... если блок декорация, то удаляем его
        //
        if (isCorrection) {
            blockItem(currentBlockInfo.number) = {};
            cursor.setPosition(block.position());
            QTextBlockFormat targetBlockFormat;
            auto targetBlockType = blockType;
            TextBlockData* targetBlockData = nullptr;
            auto fillTargetBlockInfo = [&cursor, &targetBlockFormat, &targetBlockType,
                                        &targetBlockData] {
                targetBlockFormat = cursor.blockFormat();
                targetBlockType = TextBlockStyle::forCursor(cursor);
                if (cursor.block().userData() != nullptr) {
                    targetBlockData
                        = new TextBlockData(static_cast<TextBlockData*>(cursor.block().userData()));
                    cursor.block().setUserData(nullptr);
                }
            };
            if (cursor.block().next() != cursor.document()->end()) {
                cursor.movePosition(TextCursor::NextBlock);
                cursor.movePosition(TextCursor::StartOfBlock);
                fillTargetBlockInfo();
                cursor.movePosition(TextCursor::PreviousBlock, TextCursor::KeepAnchor);
                cursor.movePosition(TextCursor::StartOfBlock, TextCursor::KeepAnchor);
            } else if (cursor.block() != cursor.document()->begin()) {
                cursor.movePosition(TextCursor::PreviousBlock);
                cursor.movePosition(TextCursor::EndOfBlock);
                fillTargetBlockInfo();
                cursor.movePosition(TextCursor::NextBlock, TextCursor::KeepAnchor);
                cursor.movePosition(TextCursor::EndOfBlock, TextCursor::KeepAnchor);
            }
            if (cursor.hasSelection()) {
                cursor.deleteChar();
                //
                // ... восстанавливаем формат результирующего блока, т.к. в блоке будет сохранятся
                //     форматирование блока удалённой декорации
                //
                const auto& blockStyle = TemplatesFacade::screenplayTemplate(q->templateId())
                                             .paragraphStyle(targetBlockType);
                cursor.setBlockCharFormat(blockStyle.charFormat());
                cursor.setBlockFormat(targetBlockFormat);
                cursor.block().setUserData(targetBlockData);
            } else {
                auto blockFormat = cursor.blockFormat();
                blockFormat.clearProperty(TextBlockStyle::PropertyIsCorrection);
                cursor.setBlockFormat(blockFormat);
            }
            if (correction) {
                // После склейки здесь уже другой текст, а строки ещё старые.
                correction->invalidate(cursor.block());
            }
            //
            // ... и продолжим с предыдущего блока, т.к. тут мог быть разрыв в реплике например
            //
            block = findPreviousBlock(cursor.block());
            if (!block.isValid()) {
                block = cursor.block();
                continue;
            }
            moveCurrentBlockNumberTo(block, cursor.block());
            lastBlockHeight = blockItem(currentBlockInfo.number).top;
            //
            // ... а также сбрасываем закешированную информацию о предыдущем блоке, чтобы он
            //     пересчитывался со следующими за ним блоками
            //
            blockItem(currentBlockInfo.number) = {};
            continue;
        }
        //
        // ... если в текущем блоке есть разрыв, пробуем его вернуть
        //
        else if (blockFormat.boolProperty(TextBlockStyle::PropertyIsBreakCorrectionStart)
                 || blockFormat.boolProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd)) {
            cursor.setPosition(block.position());

            //
            // Если в конце разрыва, вернёмся к началу
            //
            if (blockFormat.boolProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd)
                && !cursor.atStart()) {
                //
                // Началом может быть элемент с соответствующим флагом, либо простой элемент,
                // в случае, когда было удаление переноса строки между абзацем с переносом и
                // предыдущим
                //
                do {
                    blockItem(currentBlockInfo.number) = {};
                    cursor.movePosition(TextCursor::PreviousBlock);
                    --currentBlockInfo.number;
                    //
                    // ... восстанавливаем последнюю высоту от предыдущего элемента
                    //
                    setLastBlockHeight(blockItem(currentBlockInfo.number).top);
                } while (!cursor.atStart()
                         && cursor.blockFormat().boolProperty(TextBlockStyle::PropertyIsCorrection)
                         && !cursor.blockFormat().boolProperty(
                             TextBlockStyle::PropertyIsBreakCorrectionStart));
            }

            //
            // Начинаем склеивать разрыв
            //
            cursor.movePosition(TextCursor::EndOfBlock);
            do {
                cursor.movePosition(TextCursor::NextBlock, TextCursor::KeepAnchor);
            } while (cursor.blockFormat().boolProperty(TextBlockStyle::PropertyIsCorrection));
            //
            // ... если дошли до конца разрыва, то сшиваем его
            //
            if (cursor.blockFormat().boolProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd)) {
                cursor.insertText(" ");
            }
            //
            // ... а если после начала разрыва идёт другой блок
            //
            else {
                cursor.clearSelection();
                if (cursor.movePosition(QTextCursor::NextBlock)) {
                    //
                    // ... если последующий блок корректировка или конец разрыва, то это кейс,
                    //     когда был нажат энтер в блоке начала разрыва и нужно перенести флаг
                    //     разрыва в следующий за текущим блок
                    //
                    if (cursor.blockFormat().boolProperty(TextBlockStyle::PropertyIsCorrection)
                        || cursor.blockFormat().boolProperty(
                            TextBlockStyle::PropertyIsBreakCorrectionEnd)) {
                        cursor.movePosition(QTextCursor::PreviousBlock);
                        QTextBlockFormat breakStartFormat = cursor.blockFormat();
                        breakStartFormat.setProperty(TextBlockStyle::PropertyIsBreakCorrectionStart,
                                                     true);
                        cursor.setBlockFormat(breakStartFormat);
                    }
                    //
                    // ... в противном случае это был кейс объединения двух блоков и нужно просто
                    // убрать флаги разрыва
                    //
                    else {
                        cursor.movePosition(QTextCursor::PreviousBlock);
                    }

                    cursor.movePosition(TextCursor::PreviousBlock);
                }

                Q_ASSERT(cursor.blockFormat().boolProperty(
                    TextBlockStyle::PropertyIsBreakCorrectionStart));
            }
            //
            // ... очищаем значения обрывов
            //
            QTextBlockFormat cleanFormat = blockFormat;
            cleanFormat.clearProperty(PageTextEdit::PropertyDontShowCursor);
            cleanFormat.clearProperty(TextBlockStyle::PropertyIsBreakCorrectionStart);
            cleanFormat.clearProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd);
            cursor.setBlockFormat(cleanFormat);
            //
            // ... и проработаем текущий блок с начала
            //
            block = cursor.block();
            updateBlockLayout(currentBlockWidth(), block);
            continue;
        }


        //
        // Работаем с переносами
        //
        if (needToCorrectPageBreaks && (atPageEnd || atPageBreak)) {
            switch (blockType) {
            //
            // Если это время и место, кадр или начало папки
            //
            case TextParagraphType::SceneHeading:
            case TextParagraphType::Shot:
            case TextParagraphType::ActHeading:
            case TextParagraphType::SequenceHeading: {
                //
                // Переносим на следующую страницу
                //
                moveCurrentBlockToNextPage(blockFormat, blockHeight, pageHeight,
                                           currentBlockWidth(), cursor, block, lastBlockHeight);

                break;
            }

            //
            // Конец папки распологаем либо только в конце страницы, либо целиком переносим на
            // следующую страницу
            //
            case TextParagraphType::ActFooter:
            case TextParagraphType::SequenceFooter: {
                //
                // Если в конце страницы, оставляем как есть
                //
                if (atPageEnd) {
                    //
                    // Запоминаем параметры текущего блока
                    //
                    blockItem(currentBlockInfo.number++)
                        = BlockInfo{ blockHeight, lastBlockHeight, blockType };
                    //
                    // и идём дальше
                    //
                    setLastBlockHeight(0);
                }
                //
                // В противном случае, просто переносим блок на следующую страницу
                //
                else {
                    moveCurrentBlockToNextPage(blockFormat, blockHeight, pageHeight, pageWidth,
                                               cursor, block, lastBlockHeight);
                }

                break;
            }

            //
            // Если это участники сцены
            //
            case TextParagraphType::SceneCharacters: {
                //
                // Определим предыдущий блок
                //
                QTextBlock previousBlock = findPreviousBlock(block);
                //
                // Если перед ним идёт время и место, переносим его тоже
                //
                if (previousBlock.isValid()
                    && TextBlockStyle::forBlock(previousBlock) == TextParagraphType::SceneHeading) {
                    moveCurrentBlockWithPreviousToNextPage(previousBlock, pageHeight,
                                                           currentBlockWidth(), cursor, block,
                                                           lastBlockHeight);
                }
                //
                // В противном случае,  просто переносим блок на следующую страницу
                //
                else {
                    moveCurrentBlockToNextPage(blockFormat, blockHeight, pageHeight,
                                               currentBlockWidth(), cursor, block, lastBlockHeight);
                }

                break;
            }

            //
            // Если это заголовок бита
            //
            case TextParagraphType::BeatHeading: {
                //
                // Если в конце страницы, то оставляем как есть
                //
                if (atPageEnd) {
                    //
                    // Запоминаем параметры текущего блока
                    //
                    blockItem(currentBlockInfo.number++)
                        = BlockInfo{ blockHeight, lastBlockHeight, blockType };
                    //
                    // и идём дальше
                    //
                    setLastBlockHeight(0);
                }
                //
                // А если на разрыве
                //
                else {
                    //
                    // Определим предыдущий блок
                    //
                    QTextBlock previousBlock = findPreviousBlock(block);
                    //
                    // Если перед ним идёт время и место, переносим его тоже
                    //
                    if (previousBlock.isValid()
                        && TextBlockStyle::forBlock(previousBlock)
                            == TextParagraphType::SceneHeading) {
                        moveCurrentBlockWithPreviousToNextPage(previousBlock, pageHeight,
                                                               currentBlockWidth(), cursor, block,
                                                               lastBlockHeight);
                    }
                    //
                    // В противном случае, просто переносим блок на следующую страницу
                    //
                    else {
                        moveCurrentBlockToNextPage(blockFormat, blockHeight, pageHeight,
                                                   currentBlockWidth(), cursor, block,
                                                   lastBlockHeight);
                    }
                }

                break;
            }

            //
            // Если это имя персонажа
            //
            case TextParagraphType::Character: {
                //
                // Определим предыдущий блок
                //
                QTextBlock previousBlock = findPreviousBlock(block);
                //
                // Если перед ним идёт время и место, переносим его тоже
                //
                if (previousBlock.isValid()
                    && TextBlockStyle::forBlock(previousBlock) == TextParagraphType::SceneHeading) {
                    moveCurrentBlockWithPreviousToNextPage(previousBlock, pageHeight,
                                                           currentBlockWidth(), cursor, block,
                                                           lastBlockHeight);
                }
                //
                // Если перед ним идут участники сцены, то проверим ещё на один блок назад
                //
                else if (previousBlock.isValid()
                         && TextBlockStyle::forBlock(previousBlock)
                             == TextParagraphType::SceneCharacters) {
                    //
                    // Проверяем предыдущий блок
                    //
                    QTextBlock prePreviousBlock = findPreviousBlock(previousBlock);
                    //
                    // Если перед участниками идёт время и место, переносим его тоже
                    //
                    if (prePreviousBlock.isValid()
                        && TextBlockStyle::forBlock(prePreviousBlock)
                            == TextParagraphType::SceneHeading) {
                        moveCurrentBlockWithTwoPreviousToNextPage(prePreviousBlock, previousBlock,
                                                                  pageHeight, currentBlockWidth(),
                                                                  cursor, block, lastBlockHeight);
                    }
                    //
                    // В противном случае просто переносим вместе с участниками
                    //
                    else {
                        moveCurrentBlockWithPreviousToNextPage(previousBlock, pageHeight,
                                                               currentBlockWidth(), cursor, block,
                                                               lastBlockHeight);
                    }
                }
                //
                // В противном случае, просто переносим блок на следующую страницу
                //
                else {
                    moveCurrentBlockToNextPage(blockFormat, blockHeight, pageHeight,
                                               currentBlockWidth(), cursor, block, lastBlockHeight);
                }

                break;
            }


            //
            // Если это ремарка
            //
            case TextParagraphType::Parenthetical: {
                //
                // Определим предыдущий блок
                //
                QTextBlock previousBlock = findPreviousBlock(block);
                //
                // Если перед ним идёт реплика или лирика, то вставляем блок ДАЛЬШЕ
                // и переносим на следующую страницу вставляя ПЕРСОНАЖ (ПРОД.) перед ремаркой
                //
                if (previousBlock.isValid()
                    && (TextBlockStyle::forBlock(previousBlock) == TextParagraphType::Dialogue
                        || TextBlockStyle::forBlock(previousBlock) == TextParagraphType::Lyrics)) {
                    breakDialogue(blockFormat, blockHeight, pageHeight, currentBlockWidth(), cursor,
                                  block, lastBlockHeight);
                }
                //
                // В противном случае, если перед ремаркой идёт персонаж
                //
                else if (previousBlock.isValid()
                         && TextBlockStyle::forBlock(previousBlock)
                             == TextParagraphType::Character) {
                    //
                    // Проверяем предыдущий блок
                    //
                    QTextBlock prePreviousBlock = findPreviousBlock(previousBlock);
                    //
                    // Если перед персонажем идёт время и место, переносим его тоже
                    //
                    if (prePreviousBlock.isValid()
                        && TextBlockStyle::forBlock(prePreviousBlock)
                            == TextParagraphType::SceneHeading) {
                        moveCurrentBlockWithTwoPreviousToNextPage(prePreviousBlock, previousBlock,
                                                                  pageHeight, currentBlockWidth(),
                                                                  cursor, block, lastBlockHeight);
                    }
                    //
                    // В противном случае, если перед персонажем идут участники сцены
                    //
                    else if (prePreviousBlock.isValid()
                             && TextBlockStyle::forBlock(prePreviousBlock)
                                 == TextParagraphType::SceneCharacters) {
                        //
                        // Проверяем предыдущий блок
                        //
                        QTextBlock prePrePreviousBlock = findPreviousBlock(prePreviousBlock);
                        //
                        // Если перед участниками идёт время и место, переносим его тоже
                        //
                        if (prePreviousBlock.isValid()
                            && TextBlockStyle::forBlock(prePreviousBlock)
                                == TextParagraphType::SceneHeading) {
                            moveCurrentBlockWithThreePreviousToNextPage(
                                prePrePreviousBlock, prePreviousBlock, previousBlock, pageHeight,
                                currentBlockWidth(), cursor, block, lastBlockHeight);
                        }
                        //
                        // В противном случае просто переносим вместе с участниками
                        //
                        else {
                            moveCurrentBlockWithTwoPreviousToNextPage(
                                prePreviousBlock, previousBlock, pageHeight, currentBlockWidth(),
                                cursor, block, lastBlockHeight);
                        }
                    }
                    //
                    // В противном случае просто переносим вместе с участниками
                    //
                    else {
                        moveCurrentBlockWithPreviousToNextPage(previousBlock, pageHeight,
                                                               currentBlockWidth(), cursor, block,
                                                               lastBlockHeight);
                    }
                }
                //
                // В противном случае, просто переносим блок на следующую страницу
                //
                else {
                    moveCurrentBlockToNextPage(blockFormat, blockHeight, pageHeight,
                                               currentBlockWidth(), cursor, block, lastBlockHeight);
                }

                break;
            }


            //
            // Если это реплика или лирика и попадает на разрыв
            // - если можно, то оставляем текст так, чтобы он занимал не менее 2 строк,
            //	 добавляем ДАЛЬШЕ и на следующей странице имя персонажа с (ПРОД) и остальной текст
            // - в противном случае
            // -- если перед диалогом идёт имя персонажа, то переносим их вместе на след.
            // -- если перед диалогом идёт ремарка
            // --- если перед ремаркой идёт имя персонажа, то переносим их всех вместе
            // --- если перед ремаркой идёт диалог, то разрываем по ремарке, пишем вместо неё
            //	   ДАЛЬШЕ, а на следующей странице имя персонажа с (ПРОД), ремарку и сам диалог
            //
            case TextParagraphType::Dialogue:
            case TextParagraphType::Lyrics: {
                //
                // Проверяем следующий блок
                //
                QTextBlock nextBlock = findNextContentBlock(block);
                //
                // Если реплика в конце страницы и после ней идёт не ремарка, то оставляем как есть
                //
                if (atPageEnd
                    && (!nextBlock.isValid()
                        || (nextBlock.isValid()
                            && TextBlockStyle::forBlock(nextBlock)
                                != TextParagraphType::Parenthetical))) {
                    //
                    // Запоминаем параметры текущего блока
                    //
                    blockItem(currentBlockInfo.number++)
                        = BlockInfo{ blockHeight, lastBlockHeight, blockType };
                    //
                    // и идём дальше
                    //
                    setLastBlockHeight(0);
                }
                //
                // В противном случае разрываем
                //
                else {
                    //
                    // Если влезает 2 или более строк
                    //
                    const int minPlacedLines = 2;
                    const int linesCanBePlaced
                        = (pageHeight - lastBlockHeight - blockFormat.topMargin())
                        / blockLineHeight;
                    int lineToBreak
                        = linesCanBePlaced - 1; // Резервируем одну строку, под блок (ДАЛЬШЕ)
                    //
                    // ... пробуем разорвать на максимально низкой строке
                    //
                    bool isBreaked = false;
                    while (lineToBreak >= minPlacedLines && !isBreaked) {
                        const QTextLine line = block.layout()->lineAt(
                            lineToBreak - 1); // -1 т.к. нужен индекс, а не порядковый номер
                        const QString lineText
                            = block.text().mid(line.textStart(), line.textLength());
                        const int punctuationIndex = lineText.lastIndexOf(kPunctuationCharacter);
                        //
                        // ... нашлось место, где можно разорвать
                        //
                        if (punctuationIndex != -1) {
                            //
                            // ... разрываем
                            //
                            // +1, т.к. символ пунктуации нужно оставить в текущем блоке
                            cursor.setPosition(block.position() + line.textStart()
                                               + punctuationIndex + 1);
                            insertBlock(currentBlockWidth(), cursor);
                            //
                            // ... запоминаем параметры блока оставшегося в конце страницы
                            //
                            const qreal breakStartBlockHeight = lineToBreak * blockLineHeight
                                + blockFormat.topMargin() + blockFormat.bottomMargin();
                            blockItem(currentBlockInfo.number++)
                                = BlockInfo{ breakStartBlockHeight, lastBlockHeight, blockType };
                            setLastBlockHeight(lastBlockHeight + breakStartBlockHeight);
                            //
                            // ... если после разрыва остался пробел, уберём его
                            //
                            if (cursor.block().text().startsWith(" ")) {
                                cursor.deleteChar();
                            }
                            //
                            // ... помечаем блоки, как разорванные
                            //
                            QTextBlockFormat breakStartFormat = blockFormat;
                            breakStartFormat.setProperty(
                                TextBlockStyle::PropertyIsBreakCorrectionStart, true);
                            cursor.movePosition(TextCursor::PreviousBlock);
                            cursor.setBlockFormat(breakStartFormat);
                            //
                            QTextBlockFormat breakEndFormat = blockFormat;
                            breakEndFormat.setProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd,
                                                       true);
                            cursor.movePosition(TextCursor::NextBlock);
                            cursor.setBlockFormat(breakEndFormat);
                            //
                            // ... обновим лэйаут оторванного блока
                            //
                            block = cursor.block();
                            updateBlockLayout(currentBlockWidth(), block);
                            const qreal breakEndBlockHeight
                                = block.layout()->lineCount() * blockLineHeight
                                + blockFormat.topMargin() + blockFormat.bottomMargin();
                            //
                            // ... и декорируем разрыв диалога по правилам
                            //
                            breakDialogue(blockFormat, breakEndBlockHeight, pageHeight,
                                          currentBlockWidth(), cursor, block, lastBlockHeight);
                            //
                            // ... сохраняем оторванный конец блока и корректируем последнюю высоту
                            //
                            block = block.next();
                            blockItem(currentBlockInfo.number++)
                                = BlockInfo{ breakEndBlockHeight, lastBlockHeight, blockType };
                            setLastBlockHeight(lastBlockHeight + breakEndBlockHeight);
                            //
                            // ... помечаем, что разорвать удалось
                            //
                            isBreaked = true;
                            break;
                        }

                        //
                        // На текущей строке разорвать не удалось, перейдём к предыдущей
                        //
                        --lineToBreak;
                    }

                    //
                    // Разорвать не удалось, переносим целиком
                    //
                    if (!isBreaked) {
                        //
                        // Определим предыдущий блок
                        //
                        QTextBlock previousBlock = findPreviousBlock(block);
                        //
                        // Если перед ним идёт персонаж, переносим его тоже
                        //
                        if (previousBlock.isValid()
                            && TextBlockStyle::forBlock(previousBlock)
                                == TextParagraphType::Character) {
                            //
                            // Проверяем предыдущий блок
                            //
                            QTextBlock prePreviousBlock = findPreviousBlock(previousBlock);
                            //
                            // Если перед именем идёт время и место, переносим его тоже
                            //
                            if (prePreviousBlock.isValid()
                                && TextBlockStyle::forBlock(prePreviousBlock)
                                    == TextParagraphType::SceneHeading) {
                                moveCurrentBlockWithTwoPreviousToNextPage(
                                    prePreviousBlock, previousBlock, pageHeight,
                                    currentBlockWidth(), cursor, block, lastBlockHeight);
                            }
                            //
                            // Если перед именем идут участники сцены
                            //
                            else if (prePreviousBlock.isValid()
                                     && TextBlockStyle::forBlock(prePreviousBlock)
                                         == TextParagraphType::SceneCharacters) {
                                //
                                // Проверяем предыдущий блок
                                //
                                QTextBlock prePrePreviousBlock
                                    = findPreviousBlock(prePreviousBlock);
                                //
                                // Если перед участниками идёт время и место, переносим его тоже
                                //
                                if (prePreviousBlock.isValid()
                                    && TextBlockStyle::forBlock(prePreviousBlock)
                                        == TextParagraphType::SceneHeading) {
                                    moveCurrentBlockWithThreePreviousToNextPage(
                                        prePrePreviousBlock, prePreviousBlock, previousBlock,
                                        pageHeight, currentBlockWidth(), cursor, block,
                                        lastBlockHeight);
                                }
                                //
                                // В противном случае просто переносим вместе с участниками
                                //
                                else {
                                    moveCurrentBlockWithTwoPreviousToNextPage(
                                        prePreviousBlock, previousBlock, pageHeight,
                                        currentBlockWidth(), cursor, block, lastBlockHeight);
                                }
                            }
                            //
                            // В противном случае просто переносим вместе с персонажем
                            //
                            else {
                                moveCurrentBlockWithPreviousToNextPage(previousBlock, pageHeight,
                                                                       currentBlockWidth(), cursor,
                                                                       block, lastBlockHeight);
                            }
                        }
                        //
                        // Если перед ним идёт ремарка, то проверим ещё на один блок назад
                        //
                        else if (previousBlock.isValid()
                                 && TextBlockStyle::forBlock(previousBlock)
                                     == TextParagraphType::Parenthetical) {
                            //
                            // Проверяем предыдущий блок
                            //
                            QTextBlock prePreviousBlock = findPreviousBlock(previousBlock);
                            //
                            // Если перед ремаркой идёт персонаж, переносим его тоже
                            //
                            if (prePreviousBlock.isValid()
                                && TextBlockStyle::forBlock(prePreviousBlock)
                                    == TextParagraphType::Character) {
                                moveCurrentBlockWithTwoPreviousToNextPage(
                                    prePreviousBlock, previousBlock, pageHeight,
                                    currentBlockWidth(), cursor, block, lastBlockHeight);
                            }
                            //
                            // В противном случае разрываем на ремарке
                            //
                            else {
                                const QTextBlockFormat previousBlockFormat
                                    = previousBlock.blockFormat();
                                const qreal previousBlockHeight = previousBlockFormat.lineHeight()
                                        * previousBlock.layout()->lineCount()
                                    + previousBlockFormat.topMargin()
                                    + previousBlockFormat.bottomMargin();
                                setLastBlockHeight(lastBlockHeight - previousBlockHeight);
                                --currentBlockInfo.number;
                                breakDialogue(previousBlockFormat, previousBlockHeight, pageHeight,
                                              currentBlockWidth(), cursor, previousBlock,
                                              lastBlockHeight);

                                block = previousBlock;
                            }
                        }
                        //
                        // В противном случае, просто переносим блок на следующую страницу
                        //
                        else {
                            moveCurrentBlockToNextPage(blockFormat, blockHeight, pageHeight,
                                                       currentBlockWidth(), cursor, block,
                                                       lastBlockHeight);
                        }
                    }
                }

                break;
            }

            //
            // Если это описание действия или любой другой блок, для которого нет собственных правил
            //
            default: {
                //
                // Если в конце страницы, оставляем как есть
                //
                if (atPageEnd) {
                    //
                    // Запоминаем параметры текущего блока
                    //
                    blockItem(currentBlockInfo.number++)
                        = BlockInfo{ blockHeight, lastBlockHeight, blockType };
                    //
                    // и идём дальше
                    //
                    setLastBlockHeight(0);
                }
                //
                // Если на разрыве между страниц
                //
                else {
                    //
                    // Если влезает 2 или более строк
                    //
                    const int minPlacedLines = 2;
                    const int linesCanBePlaced
                        = (pageHeight - lastBlockHeight - blockFormat.topMargin())
                        / blockLineHeight;
                    int lineToBreak = linesCanBePlaced;
                    //
                    // ... пробуем разорвать на максимально низкой строке
                    //
                    bool isBreaked = false;
                    while (lineToBreak >= minPlacedLines && !isBreaked) {
                        const QTextLine line = block.layout()->lineAt(
                            lineToBreak - 1); // -1 т.к. нужен индекс, а не порядковый номер
                        const QString lineText
                            = block.text().mid(line.textStart(), line.textLength());
                        const int punctuationIndex = lineText.lastIndexOf(kPunctuationCharacter);
                        //
                        // ... нашлось место, где можно разорвать
                        //
                        if (punctuationIndex != -1) {
                            //
                            // ... разрываем
                            //
                            // +1, т.к. символ пунктуации нужно оставить в текущем блоке
                            cursor.setPosition(block.position() + line.textStart()
                                               + punctuationIndex + 1);
                            insertBlock(currentBlockWidth(), cursor);
                            //
                            // ... запоминаем параметры блока оставшегося в конце страницы
                            //
                            const qreal breakStartBlockHeight = lineToBreak * blockLineHeight
                                + blockFormat.topMargin() + blockFormat.bottomMargin();
                            blockItem(currentBlockInfo.number++)
                                = BlockInfo{ breakStartBlockHeight, lastBlockHeight, blockType };
                            //
                            // ... если после разрыва остался пробел, уберём его
                            //
                            if (cursor.block().text().startsWith(" ")) {
                                cursor.deleteChar();
                            }
                            //
                            // ... помечаем блоки, как разорванные
                            //
                            QTextBlockFormat breakStartFormat = blockFormat;
                            breakStartFormat.setProperty(
                                TextBlockStyle::PropertyIsBreakCorrectionStart, true);
                            cursor.movePosition(TextCursor::PreviousBlock);
                            cursor.setBlockFormat(breakStartFormat);
                            //
                            QTextBlockFormat breakEndFormat = blockFormat;
                            breakEndFormat.setProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd,
                                                       true);
                            cursor.movePosition(TextCursor::NextBlock);
                            cursor.setBlockFormat(breakEndFormat);
                            //
                            // ... переносим оторванный конец на следующую страницу,
                            //     если на текущую влезает ещё хотя бы одна строка текста
                            //
                            block = cursor.block();
                            const qreal sizeToPageEnd
                                = pageHeight - lastBlockHeight - breakStartBlockHeight;
                            if (sizeToPageEnd >= blockFormat.topMargin() + blockLineHeight) {
                                moveBlockToNextPage(block, sizeToPageEnd, pageHeight,
                                                    currentBlockWidth(), cursor);
                                block = cursor.block();
                            }
                            updateBlockLayout(currentBlockWidth(), block);
                            const qreal breakEndBlockHeight
                                = block.layout()->lineCount() * blockLineHeight
                                + blockFormat.bottomMargin();
                            //
                            // ... запоминаем параметры блока перенесённого на следующую страницу
                            //
                            blockItem(currentBlockInfo.number++)
                                = BlockInfo{ breakEndBlockHeight, 0, blockType };
                            //
                            // ... обозначаем последнюю высоту
                            //
                            setLastBlockHeight(breakEndBlockHeight);
                            //
                            // ... помечаем, что разорвать удалось
                            //
                            isBreaked = true;
                            break;
                        }

                        //
                        // На текущей строке разорвать не удалось, перейдём к предыдущей
                        //
                        --lineToBreak;
                    }

                    //
                    // Разорвать не удалось, переносим целиком
                    //
                    if (!isBreaked) {
                        //
                        // Определим предыдущий блок
                        //
                        QTextBlock previousBlock = findPreviousBlock(block);
                        //
                        // Если перед ним идёт время и место, переносим его тоже
                        //
                        if (previousBlock.isValid()
                            && TextBlockStyle::forBlock(previousBlock)
                                == TextParagraphType::SceneHeading) {
                            moveCurrentBlockWithPreviousToNextPage(previousBlock, pageHeight,
                                                                   currentBlockWidth(), cursor,
                                                                   block, lastBlockHeight);
                        }
                        //
                        // Если перед ним идут участники сцены, то проверим ещё на один блок назад
                        //
                        else if (previousBlock.isValid()
                                 && TextBlockStyle::forBlock(previousBlock)
                                     == TextParagraphType::SceneCharacters) {
                            //
                            // Проверяем предыдущий блок
                            //
                            QTextBlock prePreviousBlock = findPreviousBlock(previousBlock);
                            //
                            // Если перед участниками идёт время и место, переносим его тоже
                            //
                            if (prePreviousBlock.isValid()
                                && TextBlockStyle::forBlock(prePreviousBlock)
                                    == TextParagraphType::SceneHeading) {
                                moveCurrentBlockWithTwoPreviousToNextPage(
                                    prePreviousBlock, previousBlock, pageHeight,
                                    currentBlockWidth(), cursor, block, lastBlockHeight);
                            }
                            //
                            // В противном случае просто переносим вместе с участниками
                            //
                            else {
                                moveCurrentBlockWithPreviousToNextPage(previousBlock, pageHeight,
                                                                       currentBlockWidth(), cursor,
                                                                       block, lastBlockHeight);
                            }
                        }
                        //
                        // В противном случае, просто переносим блок на следующую страницу
                        //
                        else {
                            moveCurrentBlockToNextPage(blockFormat, blockHeight, pageHeight,
                                                       currentBlockWidth(), cursor, block,
                                                       lastBlockHeight);
                        }
                    }
                }

                break;
            }
            }
        }
        //
        // Если блок находится посередине страницы, просто переходим к следующему
        //
        else {
            //
            // Запоминаем параметры текущего блока
            //
            blockItem(currentBlockInfo.number++)
                = BlockInfo{ blockHeight, lastBlockHeight, blockType };
            //
            // и идём дальше
            //
            setLastBlockHeight(lastBlockHeight + blockHeight);
        }

        block = block.next();
    }
    pass.finish(currentBlockInfo.number);
}

void ScreenplayTextCorrector::Implementation::clearPageBreaksCorrections()
{
    TextCursor cursor(document());
    cursor.beginEditBlock();

    auto block = document()->begin();
    do {
        auto blockFormat = block.blockFormat();

        //
        // Разрыв склеиваем
        //
        if (blockFormat.boolProperty(TextBlockStyle::PropertyIsBreakCorrectionStart)) {
            cursor.setPosition(block.position());

            cursor.movePosition(TextCursor::EndOfBlock);
            do {
                cursor.movePosition(TextCursor::NextBlock, TextCursor::KeepAnchor);
            } while (cursor.blockFormat().boolProperty(TextBlockStyle::PropertyIsCorrection));
            if (cursor.blockFormat().boolProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd)) {
                cursor.insertText(" ");
            }

            QTextBlockFormat cleanFormat = blockFormat;
            cleanFormat.clearProperty(PageTextEdit::PropertyDontShowCursor);
            cleanFormat.clearProperty(TextBlockStyle::PropertyIsBreakCorrectionStart);
            cleanFormat.clearProperty(TextBlockStyle::PropertyIsBreakCorrectionEnd);
            cursor.setBlockFormat(cleanFormat);

            block = cursor.block();
            continue;
        }
        //
        // Корректировки удаляем
        //
        else if (blockFormat.boolProperty(TextBlockStyle::PropertyIsCorrection)
                 || blockFormat.boolProperty(TextBlockStyle::PropertyIsCorrectionContinued)
                 || blockFormat.boolProperty(TextBlockStyle::PropertyIsCorrectionCharacter)) {
            cursor.setPosition(block.position());
            cursor.movePosition(TextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            cursor.movePosition(TextCursor::NextCharacter, QTextCursor::KeepAnchor);
            cursor.removeSelectedText();

            block = cursor.block();
            continue;
        }

        block = block.next();
    } while (block.isValid());

    cursor.endEditBlock();
}

void ScreenplayTextCorrector::Implementation::moveCurrentBlockNumberTo(
    const QTextBlock& _previousBlock, const QTextBlock& _block)
{
    Q_ASSERT(_previousBlock.position() <= _block.position());

    auto block = _block;
    while (block != _previousBlock) {
        --currentBlockInfo.number;
        block = block.previous();
    }
}

void ScreenplayTextCorrector::Implementation::moveCurrentBlockWithThreePreviousToNextPage(
    const QTextBlock& _prePrePreviousBlock, const QTextBlock& _prePreviousBlock,
    const QTextBlock& _previousBlock, qreal _pageHeight, qreal _pageWidth, TextCursor& _cursor,
    QTextBlock& _block, qreal& _lastBlockHeight)
{
    //
    // Если текущий блок вместе с предыдущими не поместится и на следующей странице, то переносить
    // их вместе бессмысленно, ведь на следующем проходе всё повторится, поэтому переносим меньше
    // блоков
    //
    if (!fitsOnOnePage({ _prePrePreviousBlock, _prePreviousBlock, _previousBlock, _block },
                       _pageHeight)) {
        moveCurrentBlockWithTwoPreviousToNextPage(_prePreviousBlock, _previousBlock, _pageHeight,
                                                  _pageWidth, _cursor, _block, _lastBlockHeight);
        return;
    }

    moveCurrentBlockNumberTo(_prePrePreviousBlock, _block);

    const QTextBlockFormat previousBlockFormat = _previousBlock.blockFormat();
    const qreal previousBlockHeight
        = previousBlockFormat.lineHeight() * _previousBlock.layout()->lineCount()
        + previousBlockFormat.topMargin() + previousBlockFormat.bottomMargin();
    const QTextBlockFormat prePreviousBlockFormat = _prePreviousBlock.blockFormat();
    const qreal prePreviousBlockHeight
        = prePreviousBlockFormat.lineHeight() * _prePreviousBlock.layout()->lineCount()
        + prePreviousBlockFormat.topMargin() + prePreviousBlockFormat.bottomMargin();
    const QTextBlockFormat prePrePreviousBlockFormat = _prePrePreviousBlock.blockFormat();
    const qreal prePrePreviousBlockHeight
        = prePrePreviousBlockFormat.lineHeight() * _prePrePreviousBlock.layout()->lineCount()
        + prePrePreviousBlockFormat.topMargin() + prePrePreviousBlockFormat.bottomMargin();
    const qreal sizeToPageEnd = _pageHeight - _lastBlockHeight + previousBlockHeight
        + prePreviousBlockHeight + prePrePreviousBlockHeight;
    moveBlockToNextPage(_prePrePreviousBlock, sizeToPageEnd, _pageHeight, _pageWidth, _cursor);
    _block = _cursor.block();
    //
    // Запоминаем параметры блока время и места
    //
    blockItem(currentBlockInfo.number++)
        = BlockInfo{ prePreviousBlockHeight - prePreviousBlockFormat.topMargin(), 0,
                     TextBlockStyle::forBlock(_block) };
    //
    // Обозначаем последнюю высоту, как высоту предпредпредыдущего блока
    //
    _lastBlockHeight = prePrePreviousBlockHeight - prePrePreviousBlockFormat.topMargin();
    //
    // Текущий блок будет обработан, как очередной блок посередине страницы при следующем проходе
    //
}

void ScreenplayTextCorrector::Implementation::moveCurrentBlockWithTwoPreviousToNextPage(
    const QTextBlock& _prePreviousBlock, const QTextBlock& _previousBlock, qreal _pageHeight,
    qreal _pageWidth, TextCursor& _cursor, QTextBlock& _block, qreal& _lastBlockHeight)
{
    //
    // Если текущий блок вместе с предыдущими не поместится и на следующей странице, то переносить
    // их вместе бессмысленно, ведь на следующем проходе всё повторится, поэтому переносим меньше
    // блоков
    //
    if (!fitsOnOnePage({ _prePreviousBlock, _previousBlock, _block }, _pageHeight)) {
        moveCurrentBlockWithPreviousToNextPage(_previousBlock, _pageHeight, _pageWidth, _cursor,
                                               _block, _lastBlockHeight);
        return;
    }

    moveCurrentBlockNumberTo(_prePreviousBlock, _block);

    const QTextBlockFormat previousBlockFormat = _previousBlock.blockFormat();
    const qreal previousBlockHeight
        = previousBlockFormat.lineHeight() * _previousBlock.layout()->lineCount()
        + previousBlockFormat.topMargin() + previousBlockFormat.bottomMargin();
    const QTextBlockFormat prePreviousBlockFormat = _prePreviousBlock.blockFormat();
    const qreal prePreviousBlockHeight
        = prePreviousBlockFormat.lineHeight() * _prePreviousBlock.layout()->lineCount()
        + prePreviousBlockFormat.topMargin() + prePreviousBlockFormat.bottomMargin();
    const qreal sizeToPageEnd
        = _pageHeight - _lastBlockHeight + previousBlockHeight + prePreviousBlockHeight;
    moveBlockToNextPage(_prePreviousBlock, sizeToPageEnd, _pageHeight, _pageWidth, _cursor);
    _block = _cursor.block();
    //
    // Запоминаем параметры блока время и места
    //
    blockItem(currentBlockInfo.number++)
        = BlockInfo{ prePreviousBlockHeight - prePreviousBlockFormat.topMargin(), 0,
                     TextBlockStyle::forBlock(_block) };
    //
    // Обозначаем последнюю высоту, как высоту предпредыдущего блока
    //
    _lastBlockHeight = prePreviousBlockHeight - prePreviousBlockFormat.topMargin();
    //
    // Текущий блок будет обработан, как очередной блок посередине страницы при следующем проходе
    //
}

void ScreenplayTextCorrector::Implementation::moveCurrentBlockWithPreviousToNextPage(
    const QTextBlock& _previousBlock, qreal _pageHeight, qreal _pageWidth, TextCursor& _cursor,
    QTextBlock& _block, qreal& _lastBlockHeight)
{
    //
    // Если текущий блок вместе с предыдущим не поместится и на следующей странице, то переносить их
    // вместе бессмысленно, ведь на следующем проходе всё повторится, поэтому переносим только сам
    // блок
    //
    if (!fitsOnOnePage({ _previousBlock, _block }, _pageHeight)) {
        moveCurrentBlockToNextPage(_block.blockFormat(), middleBlockHeight(_block), _pageHeight,
                                   _pageWidth, _cursor, _block, _lastBlockHeight);
        return;
    }

    moveCurrentBlockNumberTo(_previousBlock, _block);

    const QTextBlockFormat previousBlockFormat = _previousBlock.blockFormat();
    const qreal previousBlockHeight
        = previousBlockFormat.lineHeight() * _previousBlock.layout()->lineCount()
        + previousBlockFormat.topMargin() + previousBlockFormat.bottomMargin();
    const qreal sizeToPageEnd = _pageHeight - _lastBlockHeight + previousBlockHeight;
    moveBlockToNextPage(_previousBlock, sizeToPageEnd, _pageHeight, _pageWidth, _cursor);
    _block = _cursor.block();
    //
    // Запоминаем параметры предыдущего блока
    //
    blockItem(currentBlockInfo.number++)
        = BlockInfo{ previousBlockHeight - previousBlockFormat.topMargin(), 0,
                     TextBlockStyle::forBlock(_block) };
    //
    // Обозначаем последнюю высоту, как высоту предыдущего блока
    //
    _lastBlockHeight = previousBlockHeight - previousBlockFormat.topMargin();
    //
    // Текущий блок будет обработан, как очередной блок посередине страницы при следующем проходе
    //
}

void ScreenplayTextCorrector::Implementation::moveCurrentBlockToNextPage(
    const QTextBlockFormat& _blockFormat, qreal _blockHeight, qreal _pageHeight, qreal _pageWidth,
    TextCursor& _cursor, QTextBlock& _block, qreal& _lastBlockHeight)
{
    if (_blockHeight < _pageHeight) {
        const qreal sizeToPageEnd = _pageHeight - _lastBlockHeight;
        moveBlockToNextPage(_block, sizeToPageEnd, _pageHeight, _pageWidth, _cursor);
        _block = _cursor.block();
    }

    //
    // Запоминаем параметры текущего блока
    //
    blockItem(currentBlockInfo.number++)
        = BlockInfo{ _blockHeight - _blockFormat.topMargin(), 0, TextBlockStyle::forBlock(_block) };

    if (_blockHeight < _pageHeight) {
        //
        // Обозначаем последнюю высоту, как высоту текущего блока
        //
        _lastBlockHeight = _blockHeight - _blockFormat.topMargin();
    } else {
        _lastBlockHeight = _blockHeight;
        while (_lastBlockHeight > _pageHeight) {
            _lastBlockHeight -= _pageHeight;
        }
    }
}

void ScreenplayTextCorrector::Implementation::breakDialogue(const QTextBlockFormat& _blockFormat,
                                                            qreal _blockHeight, qreal _pageHeight,
                                                            qreal _pageWidth, TextCursor& _cursor,
                                                            QTextBlock& _block,
                                                            qreal& _lastBlockHeight)
{
    //
    // Вставить блок
    //
    _cursor.setPosition(_block.position());
    insertBlock(_pageWidth, _cursor);
    updateBlockLayout(_pageWidth, _cursor.block());
    _cursor.movePosition(TextCursor::PreviousBlock);
    //
    // Оформить его, как персонажа, но без отступа сверху
    //
    const auto& moreKeywordStyle = TemplatesFacade::screenplayTemplate(q->templateId())
                                       .paragraphStyle(TextParagraphType::Character);
    QTextBlockFormat moreKeywordFormat = moreKeywordStyle.blockFormat(_cursor.inTable());
    moreKeywordFormat.setTopMargin(0);
    moreKeywordFormat.setProperty(TextBlockStyle::PropertyIsCorrection, true);
    moreKeywordFormat.setProperty(TextBlockStyle::PropertyIsCorrectionContinued, true);
    moreKeywordFormat.setProperty(PageTextEdit::PropertyDontShowCursor, true);
    _cursor.setBlockFormat(moreKeywordFormat);
    _cursor.setBlockCharFormat(moreKeywordStyle.charFormat());
    //
    // Вставить текст ДАЛЬШЕ
    //
    _cursor.insertText(moreTerm());
    _block = _cursor.block();
    updateBlockLayout(_pageWidth, _block);
    const qreal moreBlockHeight = _block.layout()->lineCount() * moreKeywordFormat.lineHeight()
        + moreKeywordFormat.topMargin() + moreKeywordFormat.bottomMargin();
    blockItem(currentBlockInfo.number++)
        = BlockInfo{ moreBlockHeight, _lastBlockHeight, TextBlockStyle::forBlock(_block), true };
    //
    // Перенести текущий блок на следующую страницу, если на текущей влезает
    // ещё хотя бы одна строка текста
    //
    _cursor.movePosition(TextCursor::NextBlock);
    _block = _cursor.block();
    const qreal sizeToPageEnd = _pageHeight - _lastBlockHeight - moreBlockHeight;
    if (sizeToPageEnd >= _blockFormat.topMargin() + _blockFormat.lineHeight()) {
        moveBlockToNextPage(_block, sizeToPageEnd, _pageHeight, _pageWidth, _cursor);
        _block = _cursor.block();
    }
    //
    // Вставить перед текущим блоком декорацию ПЕРСОНАЖ (ПРОД.)
    // и для этого ищём предыдущий блок с именем персонажа
    //
    QTextBlock characterBlock = _block.previous();
    while (characterBlock.isValid()
           && (characterBlock.blockFormat().boolProperty(TextBlockStyle::PropertyIsCorrection)
               || TextBlockStyle::forBlock(characterBlock) != TextParagraphType::Character)) {
        characterBlock = characterBlock.previous();
    }
    //
    // Если нашли блок с именем персонажа
    //
    if (characterBlock.isValid()) {
        //
        // Вставляем блок
        //
        _cursor.setPosition(_block.position());
        insertBlock(_pageWidth, _cursor);
        _cursor.movePosition(TextCursor::PreviousBlock);
        //
        // Оформляем его, как имя персонажа
        //
        QTextBlockFormat characterBlockFormat = characterBlock.blockFormat();
        characterBlockFormat.setProperty(TextBlockStyle::PropertyIsCorrection, true);
        characterBlockFormat.setProperty(TextBlockStyle::PropertyIsCorrectionCharacter, true);
        characterBlockFormat.setProperty(PageTextEdit::PropertyDontShowCursor, true);
        _cursor.setBlockFormat(characterBlockFormat);
        _cursor.setBlockCharFormat(characterBlock.charFormat());
        //
        // И вставляем текст с именем персонажа
        //
        const QString characterName = ScreenplayCharacterParser::name(characterBlock.text());
        _cursor.insertText(characterName + continuedTerm());
        _block = _cursor.block();
        //
        updateBlockLayout(_pageWidth, _block);
        const qreal continuedBlockHeight
            = _block.layout()->lineCount() * characterBlockFormat.lineHeight()
            + characterBlockFormat.bottomMargin();
        blockItem(currentBlockInfo.number++)
            = BlockInfo{ continuedBlockHeight, 0, TextBlockStyle::forBlock(_block), true };
        //
        // Обозначаем последнюю высоту, как высоту предыдущего блока
        //
        _lastBlockHeight = continuedBlockHeight;
        //
        // Текущий блок будет обработан, как очередной блок посередине страницы при следующем
        // проходе
        //
    }
    //
    // А если не нашли то оставляем блок прямо сверху страницы
    //
    else {
        blockItem(currentBlockInfo.number++) = BlockInfo{ _blockHeight - _blockFormat.topMargin(),
                                                          0, TextBlockStyle::forBlock(_block) };
        _lastBlockHeight = _blockHeight - _blockFormat.topMargin();
    }
}

QTextBlock ScreenplayTextCorrector::Implementation::findPreviousBlock(const QTextBlock& _block)
{
    QTextBlock previousBlock = _block.previous();
    while (previousBlock.isValid() && !previousBlock.isVisible()) {
        previousBlock = previousBlock.previous();
    }

    //
    // У каждой колонки своя высота. При пересчёте соседних блоков нельзя
    // возвращаться в другую колонку или повторно обрабатывать разделитель.
    //
    if (!previousBlock.isValid()
        || TextBlockStyle::forBlock(previousBlock) == TextParagraphType::PageSplitter) {
        return {};
    }
    if (currentBlockInfo.inTable && !currentBlockInfo.inFirstColumn) {
        const TextCursor cursor{ QTextCursor(previousBlock) };
        if (cursor.inFirstColumn()) {
            return {};
        }
    }

    return previousBlock;
}

QTextBlock ScreenplayTextCorrector::Implementation::findNextContentBlock(const QTextBlock& _block)
{
    QTextBlock nextBlock = _block.next();
    while (nextBlock.isValid() && !nextBlock.isVisible()
           && nextBlock.blockFormat().boolProperty(TextBlockStyle::PropertyIsCorrection)) {
        nextBlock = nextBlock.next();
    }
    return nextBlock;
}

void ScreenplayTextCorrector::Implementation::moveBlockToNextPage(const QTextBlock& _block,
                                                                  qreal _spaceToPageEnd,
                                                                  qreal _pageHeight,
                                                                  qreal _pageWidth,
                                                                  TextCursor& _cursor)
{
    //
    // Смещаем курсор в начало блока
    //
    _cursor.setPosition(_block.position());
    //
    // Определим сколько пустых блоков нужно вставить
    //
    const QTextBlockFormat format = _block.blockFormat();
    const qreal blockHeight = format.lineHeight() + format.topMargin() + format.bottomMargin();
    const int insertBlockCount = _spaceToPageEnd / blockHeight;
    //
    // Определим формат блоков декорации
    //
    QTextBlockFormat decorationFormat = format;
    auto paragraphType = TextBlockStyle::forBlock(_block);
    switch (paragraphType) {
    case TextParagraphType::SceneHeading: {
        auto screenplay = qobject_cast<ScreenplayTextDocument*>(document());
        Q_ASSERT(screenplay);
        paragraphType = screenplay->isTreatmentDocument()
            ? TextParagraphType::SceneHeadingShadowTreatment
            : TextParagraphType::SceneHeadingShadow;
        break;
    }
    case TextParagraphType::BeatHeading: {
        auto screenplay = qobject_cast<ScreenplayTextDocument*>(document());
        Q_ASSERT(screenplay);
        paragraphType = screenplay->isTreatmentDocument()
            ? TextParagraphType::BeatHeadingShadowTreatment
            : TextParagraphType::BeatHeadingShadow;
        break;
    }
    case TextParagraphType::ActHeading: {
        auto screenplay = qobject_cast<ScreenplayTextDocument*>(document());
        Q_ASSERT(screenplay);
        paragraphType = screenplay->isTreatmentDocument()
            ? TextParagraphType::ActHeadingShadowTreatment
            : TextParagraphType::ActHeadingShadow;
        break;
    }
    case TextParagraphType::SequenceHeading: {
        auto screenplay = qobject_cast<ScreenplayTextDocument*>(document());
        Q_ASSERT(screenplay);
        paragraphType = screenplay->isTreatmentDocument()
            ? TextParagraphType::SequenceHeadingShadowTreatment
            : TextParagraphType::SequenceHeadingShadow;
        break;
    }
    case TextParagraphType::ActFooter:
    case TextParagraphType::SequenceFooter: {
        paragraphType = TextParagraphType::Action;
        break;
    }

    default: {
        break;
    }
    }
    decorationFormat.setProperty(TextBlockStyle::PropertyType, static_cast<int>(paragraphType));
    //
    decorationFormat.setProperty(TextBlockStyle::PropertyIsCorrection, true);
    decorationFormat.setProperty(PageTextEdit::PropertyDontShowCursor, true);
    //
    // Вставляем блоки декорации
    //
    for (int blockIndex = 0; blockIndex < insertBlockCount; ++blockIndex) {
        //
        // Декорируем
        //
        insertBlock(_pageWidth, _cursor);
        _cursor.movePosition(TextCursor::PreviousBlock);
        _cursor.setBlockFormat(decorationFormat);
        //
        // Сохраним данные блока, чтобы перенести их к реальному владельцу
        //
        TextBlockData* blockData = nullptr;
        auto block = _cursor.block();
        if (block.userData() != nullptr) {
            blockData = new TextBlockData(static_cast<TextBlockData*>(block.userData()));
            block.setUserData(nullptr);
        }
        //
        // Запоминаем параметры текущего блока
        //
        blockItem(currentBlockInfo.number++)
            = BlockInfo{ blockHeight, _pageHeight - _spaceToPageEnd + blockIndex * blockHeight,
                         TextBlockStyle::forBlock(block), true };
        //
        // Переведём курсор на блок после декорации
        //
        _cursor.movePosition(TextCursor::NextBlock);
        if (blockData != nullptr) {
            _cursor.block().setUserData(blockData);
        }
    }
}


// ****


QString ScreenplayTextCorrector::continuedTerm()
{
    return QString(" (%1)").arg(
        QApplication::translate("BusinessLogic::ScriptTextCorrector", kContinuedTerm));
}

ScreenplayTextCorrector::ScreenplayTextCorrector(QTextDocument* _document)
    : AbstractTextCorrector(_document)
    , d(new Implementation(this))
{
    Q_ASSERT_X(_document, Q_FUNC_INFO, "Document couldn't be a nullptr");
}

ScreenplayTextCorrector::~ScreenplayTextCorrector() = default;

bool ScreenplayTextCorrector::isBlockVisible(TextParagraphType _type) const
{
    const auto screenplayDocument = qobject_cast<ScreenplayTextDocument*>(document());
    return screenplayDocument->visibleBlocksTypes().contains(_type);
}

void ScreenplayTextCorrector::setCorrectionOptionsImpl(const QStringList& _options)
{
    const auto needToCorrectSceneCharacters = _options.contains("correct-scene-characters");
    const auto needToCorrectCharacterContinuedState
        = _options.contains("correct-character-continued-state");
    const auto needToCorrectPageBreaks = _options.contains("correct-page-breaks");
    if (d->needToCorrectSceneCharacters == needToCorrectSceneCharacters
        && d->needToCorrectCharacterContinuedState == needToCorrectCharacterContinuedState
        && d->needToCorrectPageBreaks == needToCorrectPageBreaks) {
        return;
    }

    d->needToCorrectSceneCharacters = needToCorrectSceneCharacters;
    if (!d->needToCorrectSceneCharacters) {
        d->clearSceneCharactersCorrections();
    }
    d->needToCorrectCharacterContinuedState = needToCorrectCharacterContinuedState;
    if (!d->needToCorrectCharacterContinuedState) {
        d->clearCharacterContinuedStateCorrections();
    }
    d->needToCorrectPageBreaks = needToCorrectPageBreaks;
    if (!d->needToCorrectPageBreaks) {
        d->clearPageBreaksCorrections();
    }

    clear();
    makeCorrections();
}

void ScreenplayTextCorrector::clearImpl()
{
    d->lastDocumentSize = QSizeF();
    d->currentBlockInfo.number = 0;
    d->blockItems.clear();
    d->completedBlockCount = 0;
}

void ScreenplayTextCorrector::makeCorrections(int _position, int _charsChanged)
{
    //
    // Избегаем рекурсии, которая может возникать от того, что корректировка происходит
    // при изменении текста документа, но в то же время корректор сам делает изменения в документе
    //
    const auto canRun = RunOnce::tryRun(Q_FUNC_INFO);
    if (!canRun) {
        return;
    }

    //
    // Сначала корректируем видимость блоков
    //
    makeSoftCorrections(_position, _charsChanged);

    //
    // Затем при необходимости корректируем сам текст
    //
    TextCursor cursor(document());
    cursor.beginEditBlock();

    if (d->needToCorrectSceneCharacters) {
        const auto correctedPositions = d->correctSceneCharacters(_position, _charsChanged);
        _position = correctedPositions.first;
        _charsChanged = correctedPositions.second;
    }

    if (d->needToCorrectCharacterContinuedState) {
        d->correctCharacterContinuedState(_position, _charsChanged);
    }

    // Only a local page-break pass can certify untouched paragraphs.
    // Keep this scope alive through the synchronous contentsChange callbacks.
    const bool pageBreaksOnly = d->needToCorrectPageBreaks && !d->needToCorrectSceneCharacters
        && !d->needToCorrectCharacterContinuedState && _position >= 0 && _charsChanged > 0;
    Starc::PageBreakCorrection correction(pageBreaksOnly ? document() : nullptr);
    if (d->needToCorrectPageBreaks) {
        d->correctPageBreaks(_position, _charsChanged);
    }

    cursor.endEditBlock();
}

void ScreenplayTextCorrector::makeSoftCorrections(int _position, int _charsChanged)
{
    d->updateBlocksVisibility(_position, _charsChanged);
}

} // namespace BusinessLayer
