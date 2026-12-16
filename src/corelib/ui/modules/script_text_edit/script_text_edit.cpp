#include "script_text_edit.h"

#include <business_layer/document/text/text_cursor.h>
#include <business_layer/document/text/text_document.h>
#include <business_layer/templates/text_template.h>
#include <domain/starcloud_api.h>
#include <ui/design_system/design_system.h>
#include <utils/helpers/color_helper.h>
#include <utils/helpers/text_helper.h>
#include <utils/tools/debouncer.h>

#include <QAbstractItemModel>
#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QRegularExpression>
#include <QSet>
#include <QTextTable>

using BusinessLayer::TextBlockStyle;
using BusinessLayer::TextParagraphType;


namespace Ui {

class ScriptTextEdit::Implementation
{
public:
    Implementation(ScriptTextEdit* _q);


    ScriptTextEdit* q = nullptr;

    /**
     * @brief Показывать автодополения в пустых блоках
     */
    bool showSuggestionsInEmptyBlocks = true;

    /**
     * @brief Последнее положение мыши
     */
    QPoint lastMousePos;

    /**
     * @brief Состояние редактора
     */
    struct {
        QTextCursor cursor;
        QTextCursor viewportAnchor;
        int viewportAnchorTop = 0;
        int horizontalScroll = 0;
        QMetaObject::Connection modelRebuildConnection;
        bool modelWasRebuilt = false;
        QString text;
        int position = 0;
        int selectionAnchor = 0;
        int viewportAnchorPosition = 0;
    } editingState;

    /**
     * @brief Курсоры соавторов
     */
    QVector<Domain::CursorInfo> collaboratorsCursorInfo;
    QVector<Domain::CursorInfo> pendingCollaboratorsCursorInfo;
    Debouncer collaboratorCursorInfoUpdateDebouncer;
};

ScriptTextEdit::Implementation::Implementation(ScriptTextEdit* _q)
    : q(_q)
    , collaboratorCursorInfoUpdateDebouncer(500)
{
    connect(&collaboratorCursorInfoUpdateDebouncer, &Debouncer::gotWork, q, [this] {
        std::swap(collaboratorsCursorInfo, pendingCollaboratorsCursorInfo);
        q->update();
    });
}


// ****


ScriptTextEdit::ScriptTextEdit(QWidget* _parent)
    : BaseTextEdit(_parent)
    , d(new Implementation(this))
{
}

ScriptTextEdit::~ScriptTextEdit() = default;

bool ScriptTextEdit::showSuggestionsInEmptyBlocks() const
{
    return d->showSuggestionsInEmptyBlocks;
}

void ScriptTextEdit::setShowSuggestionsInEmptyBlocks(bool _show)
{
    d->showSuggestionsInEmptyBlocks = _show;
}

QStringList ScriptTextEdit::characterSuggestions(const QAbstractItemModel* _characters,
                                                 TextParagraphType _boundary,
                                                 QString (*_name)(const QString&),
                                                 const QStringList& _commonCharacters,
                                                 QStringList (*_sceneCharacters)(const QString&)) const
{
    QStringList names;
    QSet<QString> seen;
    auto appendName = [&names, &seen](const QString& _name) {
        if (!seen.contains(_name)) {
            seen.insert(_name);
            names.append(_name);
        }
    };

    // Обход блоков не требует вычисления позиции курсора в каждой ячейке.
    for (auto block = textCursor().block().previous(); block.isValid(); block = block.previous()) {
        const auto type = TextBlockStyle::forBlock(block);
        if (type == _boundary) {
            break;
        }
        if (type == TextParagraphType::SceneCharacters && _sceneCharacters) {
            for (const auto& name : _sceneCharacters(block.text())) {
                appendName(name);
            }
            continue;
        }
        if (type != TextParagraphType::Character) {
            continue;
        }
        const auto name = _name(block.text());
        if (name.isEmpty() || seen.contains(name) || _commonCharacters.contains(name)) {
            continue;
        }
        seen.insert(name);
        // Собеседника последнего говорившего предлагаем первым.
        if (names.size() == 1) {
            names.prepend(name);
        } else {
            names.append(name);
        }
    }

    if (_characters) {
        for (int row = 0; row < _characters->rowCount(); ++row) {
            appendName(_characters->index(row, 0).data().toString());
        }
    }
    for (const auto& name : _commonCharacters) {
        appendName(name);
    }
    return names;
}

void ScriptTextEdit::insertScriptParagraph(BusinessLayer::TextDocument& _document,
                                           TextParagraphType _type, const QTextCursor& _cursor,
                                           bool _placeDialoguesInTable)
{
    // Перед вставкой выходим из таблицы, сохранив остаток реплики при разбиении.
    QString mimeDataToMove;
    if (BusinessLayer::TextCursor cursor = _cursor; cursor.inTable()) {
        Q_ASSERT(!cursor.inFirstColumn());
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        if (cursor.hasSelection()) {
            mimeDataToMove = _document.mimeFromSelection(cursor.selectionStart(),
                                                         cursor.selectionEnd());
            cursor.removeSelectedText();
        }
        cursor.movePosition(QTextCursor::NextBlock);
        Q_ASSERT(!cursor.inTable());
        setTextCursorForced(cursor);
    }

    // На время изменения заголовка снимаем изоляцию.
    static const QSet<TextParagraphType> headerTypes = {
        TextParagraphType::SceneHeading,    TextParagraphType::BeatHeading,
        TextParagraphType::PageHeading,     TextParagraphType::PanelHeading,
        TextParagraphType::SequenceHeading, TextParagraphType::SequenceFooter,
        TextParagraphType::ActHeading,      TextParagraphType::ActFooter,
    };
    const bool needReisolate = _document.visibleTopLeveLItem().isValid()
        && (headerTypes.contains(TextBlockStyle::forBlock(textCursor().block()))
            || headerTypes.contains(_type));
    if (needReisolate) {
        _document.setVisibleTopLevelItem({});
    }

    const bool dialogueTable = _placeDialoguesInTable
        && (_type == TextParagraphType::Character || _type == TextParagraphType::Dialogue);
    const bool insertEmptyTable = dialogueTable && !textCursor().hasSelection()
        && textCursor().atBlockEnd();
    if (insertEmptyTable) {
        setTextCursor(_document.addDialogueTable(textCursor(), _type));
    } else {
        _document.addParagraph(_type, textCursor());
    }

    if (needReisolate) {
        _document.setVisibleTopLevelItem(_document.itemIndex(textCursor().block()));
    }

    // Когда новый абзац уже содержит текст, переносим его вместе с форматированием.
    if (dialogueTable && !insertEmptyTable) {
        const auto position = textCursor().position();
        _document.splitParagraph(textCursor());
        auto cursor = textCursor();
        cursor.setPosition(position + 1);
        setTextCursor(cursor);
        if (_type == TextParagraphType::Dialogue) {
            _document.setParagraphType(TextParagraphType::Character, cursor);
        }
        cursor.movePosition(QTextCursor::NextBlock);
        _document.setParagraphType(TextParagraphType::Dialogue, cursor);
        if (_type == TextParagraphType::Dialogue) {
            setTextCursor(cursor);
        }
    }

    if (!mimeDataToMove.isEmpty()) {
        _document.insertFromMime(textCursor().position(), mimeDataToMove);
    }
}

static QTextBlock firstDialogueBlock(const QTextCursor& _cursor)
{
    if (const auto table = _cursor.currentTable()) {
        return table->firstCursorPosition().block();
    }

    // В одноколоночном шаблоне цвет видимой части реплики задаёт имя над ней.
    const auto topBlock = _cursor.block();
    for (auto block = topBlock; block.isValid(); block = block.previous()) {
        const auto type = TextBlockStyle::forBlock(block);
        if (type == TextParagraphType::Character) {
            return block;
        }
        if (type != TextParagraphType::Dialogue && type != TextParagraphType::Parenthetical
            && type != TextParagraphType::Lyrics) {
            break;
        }
    }
    return topBlock;
}

QTextBlock ScriptTextEdit::firstBlockForDialoguePainting() const
{
    return firstDialogueBlock(cursorForPositionReimpl(viewport()->mapFromParent(QPoint(0, 0))));
}

ScriptTextEdit::PaintBlocks ScriptTextEdit::blocksForPainting() const
{
    // В межстрочном промежутке Qt может выбрать следующую строку, когда
    // над ней ещё видна часть предыдущего абзаца и его декораций.
    const auto top = viewport()->mapFromParent(QPoint(0, -fontMetrics().height()));
    auto first = firstDialogueBlock(cursorForPositionReimpl(top));
    // Подпись скрытого бита рисуется на первом видимом абзаце после него.
    const auto previous = first.previous();
    if (previous.isValid() && !previous.isVisible()
        && TextBlockStyle::forBlock(previous) == TextParagraphType::BeatHeading) {
        first = previous;
    }

    const auto bottom = cursorForPositionReimpl(
        viewport()->mapFromParent(QPoint(0, viewport()->height())));
    auto last = bottom.block();
    // Вторая колонка параллельного диалога тоже может быть видна.
    if (const auto table = bottom.currentTable()) {
        last = table->lastCursorPosition().block();
    }
    return { first, last.next() };
}

void ScriptTextEdit::movePastHiddenBlocks()
{
    auto cursor = textCursor();
    auto block = cursor.block();
    for (auto next = block.next(); next.isValid() && !next.isVisible(); next = next.next()) {
        block = next;
    }
    if (block != cursor.block()) {
        cursor.setPosition(block.position() + block.length() - 1);
        // Это позиция вставки за скрытым текстом. Обычная установка курсора
        // перенесёт его назад в видимый абзац и нарушит порядок текста.
        const auto scroll = verticalScroll();
        setTextCursorForced(cursor);
        setVerticalScroll(scroll);
    }
}

void ScriptTextEdit::moveBackToVisibleBlock()
{
    auto cursor = textCursor();
    auto block = cursor.block();
    while (block.isValid() && !block.isVisible()) {
        block = block.previous();
    }
    if (block.isValid() && block != cursor.block()) {
        cursor.setPosition(block.position() + block.length() - 1);
        setTextCursorAndKeepScrollBars(cursor);
    }
}

void ScriptTextEdit::setTextCursorAndKeepScrollBars(const QTextCursor& _cursor)
{
    //
    // При позиционировании курсора в невидимый блок, Qt откидывает прокрутку в самый верх, поэтому
    // перед редактированием документа запомним прокрутку, а после завершения редактирования
    // восстановим значения полос прокрутки
    //
    const auto verticalScrollValue = verticalScroll();
    const auto horizontalScrollValue = horizontalScroll();

    //
    // Задаём курсор
    //
    setTextCursor(_cursor);

    //
    // Восстанавливаем значения полос прокрутки
    //
    setVerticalScroll(verticalScrollValue);
    setHorizontalScroll(horizontalScrollValue);
}

void ScriptTextEdit::setCollaboratorsCursors(const QVector<Domain::CursorInfo>& _cursors)
{
    d->pendingCollaboratorsCursorInfo = _cursors;
    d->collaboratorCursorInfoUpdateDebouncer.orderWork();
}

void ScriptTextEdit::saveEditingState()
{
    //
    // Живые курсоры отслеживают все изменения пакета, включая сдвиги в предыдущих абзацах
    //
    d->editingState.cursor = textCursor();
    d->editingState.viewportAnchor = textCursor();
    d->editingState.viewportAnchor.clearSelection();
    if (!viewport()->rect().intersects(cursorRect(d->editingState.viewportAnchor))) {
        //
        // ... пользователь мог прокрутить документ, оставив курсор за пределами экрана
        //
        d->editingState.viewportAnchor = cursorForPosition(QPoint(0, 0));
    }
    d->editingState.viewportAnchorTop = cursorRect(d->editingState.viewportAnchor).top();
    d->editingState.horizontalScroll = horizontalScroll();

    d->editingState.modelWasRebuilt = false;
    disconnect(d->editingState.modelRebuildConnection);
    if (auto textDocument = qobject_cast<BusinessLayer::TextDocument*>(document())) {
        d->editingState.modelRebuildConnection = connect(
            textDocument, &BusinessLayer::TextDocument::documentAboutToBeRebuilt, this, [this] {
                if (d->editingState.modelWasRebuilt) {
                    return;
                }

                //
                // Большие патчи сбрасывают модель целиком, поэтому в этом случае на нужен снимок
                // документа, иначе живые курсоры не переживут очистку QTextDocument
                //
                d->editingState.modelWasRebuilt = true;
                d->editingState.text = document()->toRawText();
                d->editingState.position = d->editingState.cursor.position();
                d->editingState.selectionAnchor = d->editingState.cursor.anchor();
                d->editingState.viewportAnchorPosition = d->editingState.viewportAnchor.position();
            });
    }
}

void ScriptTextEdit::restoreEditingState()
{
    if (d->editingState.cursor.isNull() || d->editingState.cursor.document() != document()) {
        return;
    }

    if (auto textDocument = qobject_cast<BusinessLayer::TextDocument*>(document())) {
        textDocument->finishDelayedCorrections();
    }
    disconnect(d->editingState.modelRebuildConnection);
    if (d->editingState.modelWasRebuilt) {
        const auto positions
            = TextHelper::mapTextPositions(d->editingState.text, document()->toRawText(),
                                           {
                                               d->editingState.selectionAnchor,
                                               d->editingState.position,
                                               d->editingState.viewportAnchorPosition,
                                           });
        d->editingState.cursor.setPosition(positions.at(0));
        d->editingState.cursor.setPosition(positions.at(1), QTextCursor::KeepAnchor);
        d->editingState.viewportAnchor.setPosition(positions.at(2));
        d->editingState.text.clear();
    }
    setTextCursor(d->editingState.cursor);

    //
    // Завершаем ленивую раскладку перед вычислением смещения и границ прокрутки
    //
    document()->documentLayout()->documentSize();
    const auto offset
        = cursorRect(d->editingState.viewportAnchor).top() - d->editingState.viewportAnchorTop;
    setVerticalScroll(verticalScroll() + offset);
    setHorizontalScroll(d->editingState.horizontalScroll);

    d->editingState = {};
}

void ScriptTextEdit::updateCollaboratorsCursors(int _position, int _charsRemoved, int _charsAdded)
{
    for (auto& collaboratorCursor : d->collaboratorsCursorInfo) {
        int collaboratorCursorPosition = collaboratorCursor.cursorData.toInt();
        if (collaboratorCursorPosition >= _position) {
            collaboratorCursorPosition += _charsAdded - _charsRemoved;
            collaboratorCursor.cursorData = QByteArray::number(collaboratorCursorPosition);
        }
    }

    d->collaboratorCursorInfoUpdateDebouncer.abortWork();
}

void ScriptTextEdit::paintCollaboratorsCursors(QPainter& _painter, const QUuid& _documentUuid,
                                               const QTextBlock& _topBlock,
                                               const QTextBlock& _bottomBlock) const
{
    if (!d->collaboratorsCursorInfo.isEmpty()) {
        for (const auto& cursorInfo : std::as_const(d->collaboratorsCursorInfo)) {
            //
            // Пропускаем курсоры из других документов
            //
            if (cursorInfo.documentUuid != _documentUuid) {
                continue;
            }

            //
            // Пропускаем курсоры, которые находятся за пределами экрана
            //
            const auto cursorPosition = cursorInfo.cursorData.toInt();
            if (_bottomBlock.isValid()
                && (cursorPosition < _topBlock.position()
                    || cursorPosition > (_bottomBlock.position() + _bottomBlock.length()))) {
                continue;
            }


            BusinessLayer::TextCursor cursor(document());
            cursor.setPosition(cursorPosition);
            if (!cursor.block().isVisible()) {
                continue;
            }

            const auto cursorR = cursorRect(cursor).adjusted(-DesignSystem::layout().px(), 0,
                                                             DesignSystem::layout().px(), 0);
            const auto backgroundColor = ColorHelper::forText(cursorInfo.name);

            //
            // ... рисуем его
            //
            _painter.fillRect(cursorR, backgroundColor);

            //
            // ... выводим имя соавтора, если курсор мыши около курсора соавтора
            //
            if (cursorR.adjusted(-DesignSystem::layout().px4(), 0, DesignSystem::layout().px4(), 0)
                    .contains(d->lastMousePos)) {
                _painter.setFont(DesignSystem::font().subtitle2());
                const QRect usernameRect(cursorR.left() - DesignSystem::layout().px4(),
                                         cursorR.top() - DesignSystem::layout().px24(),
                                         TextHelper::fineTextWidth(cursorInfo.name, _painter.font())
                                             + DesignSystem::layout().px12(),
                                         DesignSystem::layout().px24());
                _painter.setPen(Qt::NoPen);
                _painter.setBrush(backgroundColor);
                _painter.drawRoundedRect(usernameRect, DesignSystem::button().borderRadius(),
                                         DesignSystem::button().borderRadius());
                _painter.setPen(ColorHelper::contrasted(backgroundColor));
                _painter.drawText(usernameRect, Qt::AlignCenter, cursorInfo.name);
            }
        }
    }
}

void ScriptTextEdit::mouseMoveEvent(QMouseEvent* _event)
{
    d->lastMousePos = _event->pos();

    BaseTextEdit::mouseMoveEvent(_event);
}

bool ScriptTextEdit::keyPressEventReimpl(QKeyEvent* _event)
{
    //
    // Стандартно обрабатываем в базовом классе
    //
    const bool isEventHandled = BaseTextEdit::keyPressEventReimpl(_event);
    //
    // ... если это было вырезание и курсор остался в пустом контейнере таблицы, то нужно его
    //     удалить, чтобы он не оставлял за собой артефакта в виде открывающего/закрывающего блока
    //
    if (_event == QKeySequence::Cut) {
        auto cursor = textCursor();
        if (cursor.block().text().isEmpty()
            && BusinessLayer::TextBlockStyle::forCursor(cursor)
                == BusinessLayer::TextParagraphType::PageSplitter) {
            if (!cursor.atStart()) {
                cursor.deletePreviousChar();
                cursor.movePosition(QTextCursor::PreviousCharacter);
            } else {
                cursor.deleteChar();
                cursor.movePosition(QTextCursor::NextCharacter);
            }
            setTextCursor(cursor);
        }
    }

    return isEventHandled;
}

bool ScriptTextEdit::updateEnteredText(const QKeyEvent* _event)
{
    //
    // Ничего не делаем, если текст пуст,
    // или нажат хотя бы один из модификаторов делающих нажатие шорткатом
    //
    if (_event->text().isEmpty() || _event->modifiers().testFlag(Qt::ControlModifier)
        || _event->modifiers().testFlag(Qt::AltModifier)
        || _event->modifiers().testFlag(Qt::MetaModifier)) {
        return false;
    }

    //
    // Получим значения
    //
    const auto eventText = _event->text();
    // ... курсора
    QTextCursor cursor = textCursor();
    // ... блок текста в котором находится курсор
    QTextBlock currentBlock = cursor.block();
    // ... текст блока
    QString currentBlockText = currentBlock.text();
    // ... текст до курсора
    QString cursorBackwardText = currentBlockText.left(cursor.positionInBlock());
    // ... текст после курсора
    QString cursorForwardText = currentBlockText.mid(cursor.positionInBlock());
    // ... стиль шрифта блока
    QTextCharFormat currentCharFormat = currentBlock.charFormat();

    //
    // Определяем необходимость установки верхнего регистра для первого символа блока
    //
    if (currentCharFormat.boolProperty(TextBlockStyle::PropertyIsFirstUppercase)
        && cursorBackwardText != " " && cursorBackwardText == eventText
        && eventText[0] != TextHelper::smartToUpper(eventText[0])) {
        //
        // Сформируем правильное представление строки
        //
        QString correctedText = eventText;
        correctedText[0] = TextHelper::smartToUpper(correctedText[0]);

        //
        // Стираем предыдущий введённый текст
        //
        cursor.beginEditBlock();
        for (int repeats = 0; repeats < eventText.length(); ++repeats) {
            cursor.deletePreviousChar();
        }

        //
        // Выводим необходимый
        //
        cursor.insertText(correctedText);
        setTextCursorAndKeepScrollBars(cursor);
        cursor.endEditBlock();

        return true;
    }

    //
    // Если перед нами конец предложения
    // и не сокращение
    // и после курсора нет текста (для ремарки допустима скобка)
    //
    static QRegularExpression endOfSentenceRx;
    endOfSentenceRx.setPattern(
        QString("([.]|[?]|[!]|[…]) %1$").arg(TextHelper::toRxEscaped(eventText)));
    if (cursorBackwardText.contains(endOfSentenceRx) && cursorForwardText.isEmpty()
        && eventText[0] != TextHelper::smartToUpper(eventText[0])) {
        //
        // Сделаем первую букву заглавной
        //
        QString correctedText = eventText;
        correctedText[0] = TextHelper::smartToUpper(correctedText[0]);

        //
        // Стираем предыдущий введённый текст
        //
        cursor.beginEditBlock();
        for (int repeats = 0; repeats < eventText.length(); ++repeats) {
            cursor.deletePreviousChar();
        }

        //
        // Выводим необходимый
        //
        cursor.insertText(correctedText);
        setTextCursorAndKeepScrollBars(cursor);
        cursor.endEditBlock();

        return true;
    }

    return BaseTextEdit::updateEnteredText(_event);
}

} // namespace Ui
