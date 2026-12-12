#include "characters_model.h"

#include "character_model.h"

#include <domain/document_object.h>
#include <utils/diff_match_patch/diff_match_patch_controller.h>
#include <utils/helpers/string_helper.h>
#include <utils/helpers/text_helper.h>

#include <QDomDocument>
#include <QPointF>
#include <QScopedValueRollback>


namespace BusinessLayer {

namespace {
const QLatin1String kDocumentKey("document");
const QLatin1String kCharactersGroupKey("group");
const QLatin1String kCharacterKey("character");
const QLatin1String kIdKey("id");
const QLatin1String kNameKey("name");
const QLatin1String kDescriptionKey("description");
const QLatin1String kRectKey("rect");
const QLatin1String kPositionKey("position");
const QLatin1String kLineTypeKey("line");
const QLatin1String kColorKey("color");

// Схема может загрузиться раньше документов отдельных персонажей. Её состав и порядок
// нельзя восстанавливать по списку уже загруженных моделей.
struct CharactersLayout {
    QStringList names;
    QHash<QString, QPointF> positions;
};

CharactersLayout readLayout(const QDomElement& _document)
{
    CharactersLayout layout;
    for (auto node = _document.firstChildElement(kCharacterKey); !node.isNull();
         node = node.nextSiblingElement(kCharacterKey)) {
        const auto name = TextHelper::fromHtmlEscaped(node.attribute(kNameKey));
        layout.names.append(name);
        const auto position = node.attribute(kPositionKey).split(';');
        if (position.size() == 2) {
            layout.positions.insert(name, QPointF(position.first().toDouble(),
                                                  position.last().toDouble()));
        }
    }
    return layout;
}
} // namespace


class CharactersModel::Implementation
{
public:
    QVector<CharactersGroup> charactersGroups;
    QVector<CharacterModel*> characterModels;
    CharactersLayout layout;
    bool isAttachingCharacter = false;
};


// ****


bool CharactersGroup::isValid() const
{
    return !id.isNull();
}

bool CharactersGroup::operator==(const CharactersGroup& _other) const
{
    return id == _other.id && rect == _other.rect && name == _other.name
        && description == _other.description && lineType == _other.lineType
        && color == _other.color;
}

bool CharactersGroup::operator!=(const CharactersGroup& _other) const
{
    return !(*this == _other);
}


// ****


CharactersModel::CharactersModel(QObject* _parent)
    : AbstractModel(
          {
              kDocumentKey,
              kCharactersGroupKey,
              kCharacterKey,
              kIdKey,
              kNameKey,
              kDescriptionKey,
              kRectKey,
              kPositionKey,
              kLineTypeKey,
              kColorKey,
          },
          _parent)
    , d(new Implementation)
{
    connect(this, &CharactersModel::charactersGroupAdded, this,
            &CharactersModel::updateDocumentContent);
    connect(this, &CharactersModel::charactersGroupChanged, this,
            &CharactersModel::updateDocumentContent);
    connect(this, &CharactersModel::charactersGroupRemoved, this,
            &CharactersModel::updateDocumentContent);
    connect(this, &CharactersModel::characterPositionChanged, this,
            &CharactersModel::updateDocumentContent);
}

void CharactersModel::attachCharacterModel(CharacterModel* _characterModel)
{
    // Сцена может сообщить о перемещении при создании карточки в обработчике rowsInserted.
    // До загрузки схемы это лишь временная позиция.
    QScopedValueRollback attaching(d->isAttachingCharacter, true);
    addCharacterModel(_characterModel);
}

void CharactersModel::addCharacterModel(CharacterModel* _characterModel)
{
    if (_characterModel == nullptr || _characterModel->name().isEmpty()) {
        return;
    }

    const auto name = _characterModel->name();
    if (!d->isAttachingCharacter && !d->layout.names.contains(name)) {
        d->layout.names.append(name);
        updateDocumentContent();
    }

    if (d->characterModels.contains(_characterModel)) {
        return;
    }

    const int itemRowIndex = rowCount();
    beginInsertRows({}, itemRowIndex, itemRowIndex);
    d->characterModels.append(_characterModel);
    endInsertRows();

    connect(_characterModel, &CharacterModel::nameChanged, this, &CharactersModel::renameCharacter);
}

void CharactersModel::renameCharacter(const QString& _newName, const QString& _oldName)
{
    const auto index = d->layout.names.indexOf(_oldName);
    if (index < 0) {
        return;
    }

    if (d->layout.names.contains(_newName)) {
        d->layout.names.removeAt(index);
        d->layout.positions.remove(_oldName);
    } else {
        d->layout.names[index] = _newName;
        if (d->layout.positions.contains(_oldName)) {
            d->layout.positions.insert(_newName, d->layout.positions.take(_oldName));
        }
    }
    updateDocumentContent();
}

void CharactersModel::removeCharacterModel(CharacterModel* _characterModel, const QString& _oldName)
{
    const int itemRowIndex = d->characterModels.indexOf(_characterModel);
    if (itemRowIndex == -1) {
        return;
    }

    beginRemoveRows({}, itemRowIndex, itemRowIndex);
    d->characterModels.remove(itemRowIndex);
    const auto name = _oldName.isEmpty() ? _characterModel->name() : _oldName;
    if (!exists(name)) {
        d->layout.names.removeAll(name);
    }
    endRemoveRows();

    disconnect(_characterModel, &CharacterModel::nameChanged, this,
               &CharactersModel::renameCharacter);
}

void CharactersModel::createCharacter(const QString& _name, const QByteArray& _content)
{
    if (_name.simplified().isEmpty()) {
        return;
    }

    if (exists(_name)) {
        return;
    }

    emit createCharacterRequested(_name, _content);
}

void CharactersModel::moveCharacter(const QString& _name, int _index)
{
    if (_name.simplified().isEmpty()) {
        return;
    }

    const auto nameCorrected = TextHelper::smartToUpper(_name.trimmed());
    for (int index = 0; index < d->characterModels.size(); ++index) {
        auto characterModel = d->characterModels[index];
        if (characterModel->name() == nameCorrected) {
            //
            // Если перемещение происходит вниз списка, то корректируем целевой индекс
            //
            const int indexCorrected = index < _index ? _index - 1 : _index;
            if (index == indexCorrected) {
                break;
            }

            if (indexCorrected < 0 || indexCorrected >= d->characterModels.size()) {
                return;
            }
            const auto from = d->layout.names.indexOf(nameCorrected);
            const auto to = d->layout.names.indexOf(d->characterModels.at(indexCorrected)->name());
            if (from >= 0 && to >= 0) {
                d->layout.names.move(from, to);
                updateDocumentContent();
            }
            d->characterModels.move(index, indexCorrected);
            break;
        }
    }
}

bool CharactersModel::exists(const QString& _name) const
{
    const auto nameCorrected = TextHelper::smartToUpper(_name.trimmed());
    for (const auto character : std::as_const(d->characterModels)) {
        if (character->name() == nameCorrected) {
            return true;
        }
    }

    return false;
}

CharacterModel* CharactersModel::character(const QUuid& _uuid) const
{
    for (const auto character : std::as_const(d->characterModels)) {
        if (character->document()->uuid() == _uuid) {
            return character;
        }
    }

    return nullptr;
}

CharacterModel* CharactersModel::character(const QString& _name) const
{
    const auto nameCorrected = TextHelper::smartToUpper(_name.trimmed());
    for (const auto character : std::as_const(d->characterModels)) {
        if (character->name() == nameCorrected) {
            return character;
        }
    }

    return nullptr;
}

CharacterModel* CharactersModel::character(int _row) const
{
    if (0 <= _row && _row < d->characterModels.size()) {
        return d->characterModels.at(_row);
    }

    return nullptr;
}

QVector<CharacterModel*> CharactersModel::characters(const QString& _name) const
{
    QVector<CharacterModel*> characters;
    const auto nameCorrected = TextHelper::smartToUpper(_name.trimmed());
    for (const auto character : std::as_const(d->characterModels)) {
        if (character->name() == nameCorrected) {
            characters.append(character);
        }
    }
    return characters;
}

void CharactersModel::createCharactersGroup(const QUuid& _groupId)
{
    CharactersGroup group{ _groupId };
    group.name = tr("New group");
    d->charactersGroups.append(group);
    emit charactersGroupAdded(group);
}

void CharactersModel::updateCharactersGroup(const CharactersGroup& _group)
{
    for (auto& group : d->charactersGroups) {
        if (group.id != _group.id) {
            continue;
        }

        if (group != _group) {
            group = _group;
            emit charactersGroupChanged(group);
        }
        return;
    }
}

void CharactersModel::removeCharactersGroup(const QUuid& _groupId)
{
    for (int index = 0; index < d->charactersGroups.size(); ++index) {
        if (d->charactersGroups[index].id != _groupId) {
            continue;
        }

        auto group = d->charactersGroups.takeAt(index);
        emit charactersGroupRemoved(group);
        return;
    }
}

QVector<CharactersGroup> CharactersModel::charactersGroups() const
{
    return d->charactersGroups;
}

QPointF CharactersModel::characterPosition(const QString& _name,
                                           const QPointF& _defaultPosition) const
{
    return d->layout.positions.value(_name, _defaultPosition);
}

void CharactersModel::setCharacterPosition(const QString& _name, const QPointF& _position)
{
    if (d->isAttachingCharacter) {
        return;
    }

    const auto current = d->layout.positions.constFind(_name);
    if (current != d->layout.positions.cend() && current.value() == _position) {
        return;
    }

    if (current == d->layout.positions.cend() && !d->layout.names.contains(_name)) {
        d->layout.names.append(_name);
    }
    d->layout.positions[_name] = _position;
    emit characterPositionChanged(_name, _position);
}

QModelIndex CharactersModel::index(int _row, int _column, const QModelIndex& _parent) const
{
    if (_row < 0 || _row > rowCount(_parent) || _column < 0 || _column > columnCount(_parent)
        || (_parent.isValid() && (_parent.column() != 0))) {
        return {};
    }

    return createIndex(_row, _column, d->characterModels.at(_row));
}

QModelIndex CharactersModel::parent(const QModelIndex& _child) const
{
    Q_UNUSED(_child);
    return {};
}

int CharactersModel::columnCount(const QModelIndex& _parent) const
{
    Q_UNUSED(_parent)
    return 1;
}

int CharactersModel::rowCount(const QModelIndex& _parent) const
{
    Q_UNUSED(_parent)
    return d->characterModels.size();
}

Qt::ItemFlags CharactersModel::flags(const QModelIndex& _index) const
{
    Q_UNUSED(_index)
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QVariant CharactersModel::data(const QModelIndex& _index, int _role) const
{
    if (!_index.isValid()) {
        return {};
    }

    if (_index.row() >= d->characterModels.size()) {
        return {};
    }

    switch (_role) {
    case Qt::DisplayRole:
    case Qt::EditRole: {
        return d->characterModels.at(_index.row())->name();
    }

    default: {
        return {};
    }
    }
}

CharactersModel::~CharactersModel() = default;

void CharactersModel::initDocument()
{
    if (document() == nullptr) {
        return;
    }

    QDomDocument domDocument;
    domDocument.setContent(document()->content());
    const auto documentNode = domDocument.firstChildElement(kDocumentKey);

    //
    // Считываем информацию о группах персонажей
    //
    auto charactersGroupNode = documentNode.firstChildElement(kCharactersGroupKey);
    while (!charactersGroupNode.isNull() && charactersGroupNode.nodeName() == kCharactersGroupKey) {
        CharactersGroup group;
        group.id = QUuid::fromString(charactersGroupNode.attribute(kIdKey));
        group.name = TextHelper::fromHtmlEscaped(charactersGroupNode.attribute(kNameKey));
        group.description
            = TextHelper::fromHtmlEscaped(charactersGroupNode.attribute(kDescriptionKey));
        group.rect = rectFromString(charactersGroupNode.attribute(kRectKey));
        group.lineType = charactersGroupNode.attribute(kLineTypeKey).toInt();
        if (charactersGroupNode.hasAttribute(kColorKey)) {
            group.color = charactersGroupNode.attribute(kColorKey);
        }
        d->charactersGroups.append(group);

        charactersGroupNode = charactersGroupNode.nextSiblingElement();
    }

    //
    // Считываем информацию о персонажах
    //
    if (!document()->content().isEmpty()) {
        d->layout = readLayout(documentNode);
    }
    int characterIndex = 0;
    for (const auto& name : std::as_const(d->layout.names)) {
        for (int index = characterIndex; index < d->characterModels.size(); ++index) {
            if (d->characterModels.at(index)->name() == name) {
                d->characterModels.move(index, characterIndex++);
                break;
            }
        }
    }
}

void CharactersModel::clearDocument()
{
    for (auto character : std::as_const(d->characterModels)) {
        disconnect(character, &CharacterModel::nameChanged, this, &CharactersModel::renameCharacter);
    }
    d.reset(new Implementation);
}

QByteArray CharactersModel::toXml() const
{
    if (document() == nullptr) {
        return {};
    }

    QByteArray xml = "<?xml version=\"1.0\"?>\n";
    xml += QString("<%1 mime-type=\"%2\" version=\"1.0\">\n")
               .arg(kDocumentKey, Domain::mimeTypeFor(document()->type()))
               .toUtf8();
    for (const auto& group : std::as_const(d->charactersGroups)) {
        xml += QString("<%1 %2=\"%3\" %4=\"%5\" %6=\"%7\" %8=\"%9\" %10=\"%11\" %12/>\n")
                   .arg(kCharactersGroupKey, kIdKey, group.id.toString(), kNameKey,
                        TextHelper::toHtmlEscaped(group.name), kDescriptionKey,
                        TextHelper::toHtmlEscaped(group.description), kRectKey,
                        toString(group.rect), kLineTypeKey, QString::number(group.lineType),
                        (group.color.isValid()
                             ? QString("%1=\"%2\"").arg(kColorKey, group.color.name())
                             : QString()))
                   .toUtf8();
    }
    for (const auto& name : std::as_const(d->layout.names)) {
        xml += QString("<%1 %2=\"%3\"")
                   .arg(kCharacterKey, kNameKey, TextHelper::toHtmlEscaped(name))
                   .toUtf8();
        const auto position = d->layout.positions.constFind(name);
        if (position != d->layout.positions.cend()) {
            xml += QString(" %1=\"%2;%3\"")
                       .arg(kPositionKey, QString::number(position->x()),
                            QString::number(position->y()))
                       .toUtf8();
        }
        xml += "/>\n";
    }
    xml += QString("</%1>").arg(kDocumentKey).toUtf8();
    return xml;
}

ChangeCursor CharactersModel::applyPatch(const QByteArray& _patch)
{
    //
    // Применяем изменения
    //
    const auto newContent = dmpController().applyPatch(toXml(), _patch);

    //
    // Cчитываем изменённые данные
    //
    QDomDocument domDocument;
    if (!domDocument.setContent(newContent)) {
        return {};
    }
    const auto documentNode = domDocument.firstChildElement(kDocumentKey);
    if (documentNode.isNull()) {
        return {};
    }
    //
    // Группы персонажей
    //
    auto charactersGroupNode = documentNode.firstChildElement(kCharactersGroupKey);
    QVector<CharactersGroup> newCharactersGroups;
    while (!charactersGroupNode.isNull() && charactersGroupNode.nodeName() == kCharactersGroupKey) {
        CharactersGroup group;
        group.id = QUuid::fromString(charactersGroupNode.attribute(kIdKey));
        group.name = TextHelper::fromHtmlEscaped(charactersGroupNode.attribute(kNameKey));
        group.description
            = TextHelper::fromHtmlEscaped(charactersGroupNode.attribute(kDescriptionKey));
        group.rect = rectFromString(charactersGroupNode.attribute(kRectKey));
        group.lineType = charactersGroupNode.attribute(kLineTypeKey).toInt();
        if (charactersGroupNode.hasAttribute(kColorKey)) {
            group.color = charactersGroupNode.attribute(kColorKey);
        }
        newCharactersGroups.append(group);

        charactersGroupNode = charactersGroupNode.nextSiblingElement();
    }
    //
    // ... корректируем текущие группы
    //
    for (int groupIndex = 0; groupIndex < d->charactersGroups.size(); ++groupIndex) {
        const auto& group = d->charactersGroups.at(groupIndex);
        //
        // ... если такая группа осталось актуальной, то оставим её в списке текущих
        //     и удалим из списка новых
        //
        if (newCharactersGroups.contains(group)) {
            newCharactersGroups.removeAll(group);
        }
        //
        // ... если такой группы нет в списке новых, то удалим её из списка текущих
        //
        else {
            removeCharactersGroup(group.id);
            --groupIndex;
        }
    }
    //
    // ... добавляем новые группы
    //
    for (const auto& group : newCharactersGroups) {
        createCharactersGroup(group.id);
        updateCharactersGroup(group);
    }
    //
    // Положения персонажей
    //
    const auto oldPositions = d->layout.positions;
    d->layout = readLayout(documentNode);
    for (const auto& name : std::as_const(d->layout.names)) {
        if (!d->layout.positions.contains(name)) {
            continue;
        }
        const auto position = d->layout.positions.value(name);
        if (!oldPositions.contains(name) || oldPositions.value(name) != position) {
            emit characterPositionChanged(name, position);
        }
    }

    return {};
}

} // namespace BusinessLayer
