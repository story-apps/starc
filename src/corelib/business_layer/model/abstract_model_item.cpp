#include "abstract_model_item.h"

#include <utils/shugar.h>

#include <QVector>


namespace BusinessLayer {

namespace {
constexpr int kInvalidIndex = -1;
}

class AbstractModelItem::Implementation
{
public:
    ~Implementation();

    /**
     * @brief Обновить индекты детей начиная с заданного
     */
    void updateChildRows(int _from);


    /**
     * @brief Родительский элемент
     */
    AbstractModelItem* parent = nullptr;

    /**
     * @brief Индекс в родителе
     * @note Используется для кратного ускорения получения индекса элемента, т.к. вместо перебора
     *       всех элементов, будет использоваться сразу же его индекс
     */
    int rowInParent = kInvalidIndex;

    /**
     * @brief Список элементов детей
     */
    QVector<AbstractModelItem*> children;

    /**
     * @brief Изменён ли элемент
     */
    bool changed = false;
};

AbstractModelItem::Implementation::~Implementation()
{
    qDeleteAll(children);
}

void AbstractModelItem::Implementation::updateChildRows(int _from)
{
    for (int row = _from; row < children.size(); ++row) {
        //
        // Элемент может уже принадлежать новому дереву в то время, как старое дерево обновляется
        //
        if (children[row]->d->parent && children[row]->d->parent->d.data() == this) {
            children[row]->d->rowInParent = row;
        }
    }
}


// ****


AbstractModelItem::AbstractModelItem()
    : d(new Implementation)
{
}

AbstractModelItem::~AbstractModelItem()
{
    qDeleteAll(d->children);
    d->children.clear();
};

void AbstractModelItem::prependItem(AbstractModelItem* _item)
{
    prependItems({ _item });
}

void AbstractModelItem::prependItems(const QVector<AbstractModelItem*>& _items)
{
    insertItems(0, _items);
}

void AbstractModelItem::appendItem(AbstractModelItem* _item)
{
    appendItems({ _item });
}

void AbstractModelItem::appendItems(const QVector<AbstractModelItem*>& _items)
{
    insertItems(d->children.size(), _items);
}

void AbstractModelItem::insertItem(int _index, AbstractModelItem* _item)
{
    insertItems(_index, { _item });
}

void AbstractModelItem::insertItems(int _index, const QVector<AbstractModelItem*>& _items)
{
    QVector<AbstractModelItem*> inserted;
    inserted.reserve(_items.size());

    //
    // Формируем список элементов для вставки
    //
    for (auto item : _items) {
        if (item->parent() == this) {
            continue;
        }

        item->d->parent = this;
        inserted.append(item);
    }
    //
    // Если есть что вставить
    //
    if (!inserted.isEmpty()) {
        //
        // ... сдвигаем все последующие элементы разом, формируя окно для вставки новых элементов
        //
        d->children.insert(_index, inserted.size(), nullptr);
        //
        // ... вкладываем новые дочерние элементы по местам
        //
        int insertionIndex = _index;
        for (auto item : inserted) {
            d->children[insertionIndex++] = item;
        }
        //
        // ... обновим индексы новых детей
        //
        d->updateChildRows(_index);

        setChanged(true);
    }
}

void AbstractModelItem::removeItem(AbstractModelItem* _item)
{
    const auto itemIndex = rowOfChild(_item);

    removeItems(itemIndex, itemIndex);
}

void AbstractModelItem::removeItems(int _fromIndex, int _toIndex)
{
    if (_fromIndex > _toIndex) {
        setChanged(true);
        return;
    }

    //
    // Формируем список элементов на удаление
    //
    QVector<AbstractModelItem*> removedItems;
    const auto first = d->children.begin() + _fromIndex;
    const auto last = d->children.begin() + _toIndex + 1;
    const auto removed = std::remove_if(first, last, [this, &removedItems](auto item) {
        if (item->parent() != this) {
            return false;
        }

        removedItems.append(item);
        return true;
    });

    //
    // Сдвигаем хвост один раз, сохраняя элементы, уже перенесённые в другое дерево
    //
    d->children.erase(removed, last);
    for (auto item : reversed(removedItems)) {
        delete item;
    }

    d->updateChildRows(_fromIndex);
    setChanged(true);
}

void AbstractModelItem::takeItem(AbstractModelItem* _item)
{
    const auto itemIndex = rowOfChild(_item);
    takeItems(itemIndex, itemIndex);
}

void AbstractModelItem::takeItems(int _fromIndex, int _toIndex)
{
    if (_fromIndex > _toIndex) {
        setChanged(true);
        return;
    }

    //
    // Формируем список элементов на удаление
    //
    const auto first = d->children.begin() + _fromIndex;
    const auto last = d->children.begin() + _toIndex + 1;
    const auto removed = std::remove_if(first, last, [this](auto item) {
        if (item->parent() != this) {
            return false;
        }
        item->setParent(nullptr);
        return true;
    });

    //
    // Сдвигаем хвост один раз, сохраняя элементы, уже перенесённые в другое дерево
    //
    d->children.erase(removed, last);

    d->updateChildRows(_fromIndex);
    setChanged(true);
}

bool AbstractModelItem::hasParent() const
{
    return d->parent != nullptr;
}

AbstractModelItem* AbstractModelItem::parent() const
{
    return d->parent;
}

void AbstractModelItem::setParent(AbstractModelItem* _parent)
{
    d->parent = _parent;
    d->rowInParent = kInvalidIndex;
}

bool AbstractModelItem::isChildOf(AbstractModelItem* _parent) const
{
    auto parent = this->parent();
    while (parent != nullptr) {
        if (parent == _parent) {
            return true;
        }

        parent = parent->parent();
    }
    return false;
}

bool AbstractModelItem::hasChildren() const
{
    return !d->children.isEmpty();
}

int AbstractModelItem::childCount() const
{
    return d->children.count();
}

bool AbstractModelItem::hasChild(AbstractModelItem* _child, bool _recursively) const
{
    if (_child == nullptr) {
        return false;
    }

    if (rowOfChild(_child) != kInvalidIndex) {
        return true;
    }

    if (!_recursively) {
        return false;
    }

    //
    // Рекурсивный поиск
    //
    for (auto child : std::as_const(d->children)) {
        if (child->hasChild(_child, _recursively)) {
            return true;
        }
    }

    return false;
}

int AbstractModelItem::rowOfChild(AbstractModelItem* _child) const
{
    if (_child == nullptr) {
        return kInvalidIndex;
    }

    const auto row = _child->d->rowInParent;
    if (row >= 0 && row < d->children.size() && d->children.at(row) == _child) {
        return row;
    }

    //
    // setParent() может сбросить индекс элемент при временной смене родительского элемента без
    // изменения списка дочерних элементов, в таких случаях ищем индекс напрямую в списке
    //
    const auto actualRow = d->children.indexOf(_child);
    if (_child->d->parent == this) {
        _child->d->rowInParent = actualRow;
    }
    return actualRow;
}

void AbstractModelItem::sortChildren(
    const std::function<bool(AbstractModelItem*, AbstractModelItem*)>& _sorter)
{
    std::sort(d->children.begin(), d->children.end(), _sorter);

    //
    // Пересчитываем индексы элементов после сортировки
    //
    d->updateChildRows(0);
}

AbstractModelItem* AbstractModelItem::childAt(int _index) const
{
    return d->children.value(_index, nullptr);
}

bool AbstractModelItem::isChanged() const
{
    return d->changed;
}

void AbstractModelItem::setChanged(bool _changed)
{
    d->changed = _changed;

    if (_changed) {
        //
        // Сначала обрабатываем собственное изменение элемента
        //
        handleChange();

        //
        // А потом уже изменение его родителя, которое будет учитывать текущее изменение тоже
        //
        if (d->parent != nullptr) {
            d->parent->setChanged(_changed);
        }
    }
}

bool AbstractModelItem::isFilterAccepted(const QString& _text, bool _isCaseSensitive,
                                         int _filterType) const
{
    Q_UNUSED(_text)
    Q_UNUSED(_isCaseSensitive)
    Q_UNUSED(_filterType)
    return false;
}

} // namespace BusinessLayer
