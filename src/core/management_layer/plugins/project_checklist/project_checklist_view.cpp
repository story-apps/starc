#include "project_checklist_view.h"

#include <business_layer/model/project/project_information_model.h>
#include <interfaces/management_layer/i_document_manager.h>
#include <ui/design_system/design_system.h>
#include <ui/widgets/button/button.h>
#include <ui/widgets/card/card.h>
#include <ui/widgets/check_box/check_box.h>
#include <ui/widgets/combo_box/combo_box.h>
#include <ui/widgets/dialog/dialog.h>
#include <ui/widgets/floating_tool_bar/floating_tool_bar.h>
#include <ui/widgets/icon_button/icon_button.h>
#include <ui/widgets/label/label.h>
#include <ui/widgets/text_field/text_field.h>
#include <utils/helpers/color_helper.h>
#include <utils/helpers/ui_helper.h>

#include <QAction>
#include <QBoxLayout>
#include <QPointer>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QStringListModel>
#include <QTimer>

#include <algorithm>
#include <functional>
#include <initializer_list>


namespace Ui {

namespace {
using Category = BusinessLayer::ComplianceCategory;
using Rule = BusinessLayer::ComplianceRule;
using Type = BusinessLayer::ComplianceRuleType;
using Checklist = BusinessLayer::ComplianceChecklist;
using Model = BusinessLayer::ProjectInformationModel;
using Action = std::function<void()>;

enum class Bounds { None, Minimum, Maximum, Range };

struct Condition {
    QString text;
    Bounds bounds;
    bool percent = false;
};

Condition condition(Type _type)
{
    switch (_type) {
    case Type::TotalDuration:
        return { ProjectChecklistView::tr("Screenplay duration (sec)"), Bounds::Range };
    case Type::ScenesCount:
        return { ProjectChecklistView::tr("Number of scenes"), Bounds::Range };
    case Type::SceneDuration:
        return { ProjectChecklistView::tr("Scene duration (sec)"), Bounds::Range };
    case Type::CharacterShouldSpeakInEveryScene:
        return { ProjectChecklistView::tr("Characters speak in each scene they appear in"),
                 Bounds::None };
    case Type::SceneMaxCharactersCount:
        return { ProjectChecklistView::tr("Characters per scene"), Bounds::Maximum };
    case Type::PrimaryLocationsPercent:
        return { ProjectChecklistView::tr("Scenes in primary locations (%)"),
                 Bounds::Minimum, true };
    case Type::SecondaryLocationsCount:
        return { ProjectChecklistView::tr("Additional locations"), Bounds::Maximum };
    case Type::SecondaryLocationsSceneCount:
        return { ProjectChecklistView::tr("Scenes per additional location"), Bounds::Minimum };
    case Type::SecondaryLocationsNightScenePercent:
        return { ProjectChecklistView::tr("Night scenes in additional locations (%)"),
                 Bounds::Maximum, true };
    case Type::LongScenes:
        return { ProjectChecklistView::tr("Long scenes by duration (%)"), Bounds::Minimum, true };
    case Type::TotalPages:
        return { ProjectChecklistView::tr("Screenplay pages"), Bounds::Range };
    case Type::ScenesDistributionByLocationsAndCharacters:
        return { ProjectChecklistView::tr("Storyline share of pages (%)"), Bounds::Range, true };
    case Type::LongScenesByLocationsAndCharacters:
        return { ProjectChecklistView::tr("Long scenes in storyline (%)"), Bounds::Minimum, true };
    default:
        return {};
    }
}

QString description(const Rule& _rule)
{
    const auto info = condition(_rule.type);
    QString text = info.text;
    if (!_rule.lineName.isEmpty()) {
        text += " · " + _rule.lineName;
    }
    if (_rule.type == Type::LongScenes) {
        text += " · " + ProjectChecklistView::tr("from %1 sec").arg(_rule.thresholdSeconds);
    }
    switch (info.bounds) {
    case Bounds::Minimum:
        return text + QString(" ≥ %1").arg(_rule.minimumValue);
    case Bounds::Maximum:
        return text + QString(" ≤ %1").arg(_rule.maximumValue);
    case Bounds::Range:
        if (_rule.type == Type::TotalDuration && _rule.minimumValue % 60 == 0
            && _rule.maximumValue % 60 == 0) {
            return ProjectChecklistView::tr("Screenplay duration · %1–%2 min")
                .arg(_rule.minimumValue / 60).arg(_rule.maximumValue / 60);
        }
        return text + QString(" · %1–%2").arg(_rule.minimumValue).arg(_rule.maximumValue);
    default:
        return text;
    }
}

template<typename T = Subtitle2Label>
T* label(const QString& _text, const Action& _action = {})
{
    auto result = new T;
    result->setText(_text);
    result->setBackgroundColor(Qt::transparent);
    result->setTextColor(DesignSystem::color().onBackground());
    result->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
    if (_action) {
        result->setClickable(true);
        QObject::connect(result, &AbstractLabel::clicked, result, _action);
    }
    return result;
}

IconButton* icon(const QString& _glyph, const QString& _hint, const Action& _action)
{
    auto result = new IconButton;
    result->setIcon(_glyph);
    result->setToolTip(_hint);
    result->setAccessibleName(_hint);
    result->setBackgroundColor(Qt::transparent);
    result->setTextColor(DesignSystem::color().onBackground());
    QObject::connect(result, &IconButton::clicked, result, _action);
    return result;
}

Button* button(const QString& _text, const Action& _action, bool _critical = false)
{
    auto result = new Button;
    result->setText(_text);
    result->setAccessibleName(_text);
    UiHelper::initColorsFor(result, _critical ? UiHelper::DialogCritical : UiHelper::DialogAccept);
    QObject::connect(result, &Button::clicked, result, _action);
    return result;
}

template<typename T = TextField>
T* field(const QString& _label, const QString& _text = {})
{
    auto result = new T;
    result->setLabel(_label);
    result->setAccessibleName(_label);
    result->setDefaultMarginsEnabled(false);
    result->setBackgroundColor(DesignSystem::color().onBackground());
    result->setTextColor(DesignSystem::color().onBackground());
    result->setText(_text);
    return result;
}

ComboBox* choice(const QString& _label, const QStringList& _values, int _selected)
{
    auto result = field<ComboBox>(_label);
    result->setPopupBackgroundColor(DesignSystem::color().background());
    result->setModel(new QStringListModel(_values, result));
    result->setCurrentIndex(result->model()->index(qMax(0, _selected), 0));
    return result;
}

QStringList names(TextField* _field)
{
    QStringList values;
    for (const auto& line : _field->text().split('\n')) {
        const auto value = line.trimmed();
        if (!value.isEmpty() && !values.contains(value, Qt::CaseInsensitive)) {
            values.append(value);
        }
    }
    return values;
}

TextField* namesField(bool _locations, const QStringList& _values)
{
    auto result = field(_locations ? ProjectChecklistView::tr("Locations")
                                   : ProjectChecklistView::tr("Characters"),
                        _values.join('\n'));
    result->setEnterMakesNewLine(true);
    result->setHelper(
        _locations ? ProjectChecklistView::tr("One per line. Use * at the end for a prefix.")
                   : ProjectChecklistView::tr("One name per line"));
    return result;
}

// Новые объекты и перенос между категориями требуют явного подтверждения.
// Для существующих объектов используем ту же валидацию при каждом изменении.
void addSaveButton(QVBoxLayout* _layout, const QString& _title, bool _live,
                   std::initializer_list<TextField*> _fields,
                   const std::function<void(bool)>& _apply, CheckBox* _strict = nullptr)
{
    auto done = button(_title, [_apply] { _apply(true); });
    if (_live) {
        auto hint = label<Body2Label>(ProjectChecklistView::tr("Changes are saved automatically"));
        hint->setTextColor(ColorHelper::transparent(hint->textColor(), 0.65));
        _layout->addWidget(hint);
        // Старые поля могут ждать deleteLater после смены категории или закрытия формы.
        auto edited = [done, _apply] {
            if (!done->isHidden()) {
                _apply(false);
            }
        };
        for (auto input : _fields) {
            // У ComboBox смена пункта клавишами также меняет текст поля.
            if (input) {
                QObject::connect(input, &TextField::textChanged, done, edited);
            }
        }
        if (_strict) {
            QObject::connect(_strict, &CheckBox::checkedChanged, done, edited);
        }
    }
    _layout->addWidget(done, 0, Qt::AlignRight);
}

bool number(TextField* _field, int& _value, bool _finish, int _min = 0, int _max = 999999)
{
    bool ok = false;
    _value = _field->text().trimmed().toInt(&ok);
    if (!ok || _value < _min || _value > _max) {
        _field->setError(
            ProjectChecklistView::tr("Enter an integer from %1 to %2").arg(_min).arg(_max));
        if (_finish) {
            _field->setFocus();
        }
        return false;
    }
    _field->clearError();
    return true;
}

QVBoxLayout* column(QScrollArea* _area)
{
    return static_cast<QVBoxLayout*>(_area->widget()->layout());
}

void clear(QLayout* _layout)
{
    while (auto item = _layout->takeAt(0)) {
        if (auto widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        } else if (item->layout()) {
            clear(item->layout());
        }
        delete item;
    }
}

QHBoxLayout* row(QVBoxLayout* _parent)
{
    auto result = UiHelper::makeHBoxLayout();
    _parent->addLayout(result);
    return result;
}
} // namespace


class ProjectChecklistView::Implementation
{
public:
    explicit Implementation(ProjectChecklistView* _q);

    void refresh();
    void reloadChecklist();
    void showCategories();
    void showCategory(int _index);
    void showRule(QVBoxLayout* _layout, int _category, int _index);
    void updateWidth();
    QVBoxLayout* openPanel(const QString& _title);
    void closePanel();
    void editCategory(int _index = -1);
    void editValues(int _index);
    void editLine(int _category, int _index = -1);
    void editRule(int _category, int _index = -1);
    void confirm(const QString& _title, const Action& _action);
    void save(bool _finish = true);

    ProjectChecklistView* q;
    QPointer<Model> model;
    Checklist checklist;
    bool editable = false;
    bool publishing = false;
    QTimer flushTimer;
    int revision = 0;
    QSet<int> collapsed;
    QPointer<Widget> selectedRule;
    int selectedCategory = -1;
    int selectedIndex = -1;
    Widget* main;
    QHBoxLayout* tools;
    TextField* search;
    QScrollArea* list;
    Widget* panel;
    QScrollArea* form;
};

ProjectChecklistView::Implementation::Implementation(ProjectChecklistView* _q)
    : q(_q)
    , main(new Widget(q))
    , tools(UiHelper::makeHBoxLayout())
    , search(new TextField(main))
    , list(UiHelper::createScrollArea(main))
    , panel(new Widget(q))
    , form(UiHelper::createScrollArea(panel))
{
    // При непрерывном вводе таймер модели всё время перезапускается.
    // Ограничиваем ожидание следующего патча, не отправляя каждый символ отдельно.
    flushTimer.setSingleShot(true);
    flushTimer.setInterval(600);
    connect(&flushTimer, &QTimer::timeout, q, [this] {
        if (model) {
            model->saveChanges();
        }
        showCategories();
    });

    auto layout = UiHelper::makeHBoxLayout();
    q->setLayout(layout);
    layout->addWidget(main, 1);
    layout->addWidget(panel);
    auto content = UiHelper::makeVBoxLayout();
    main->setLayout(content);
    content->addLayout(tools);
    content->addWidget(search);
    content->addWidget(list, 1);
    auto side = UiHelper::makeVBoxLayout();
    panel->setLayout(side);
    side->addWidget(form);
    panel->hide();
    search->hide();
    search->setTrailingIcon(u8"\U000f0156");
    connect(search, &TextField::trailingIconPressed, q, [this] {
        search->clear();
        search->hide();
    });
    connect(search, &TextField::textChanged, q, [this] { showCategories(); });
}

void ProjectChecklistView::Implementation::refresh()
{
    ++revision;
    flushTimer.stop();
    closePanel();
    checklist = model ? model->complianceChecklist() : Checklist{};
    clear(tools);
    auto toolbar = new FloatingToolBar;
    toolbar->setCurtain(true);
    toolbar->setBackgroundColor(DesignSystem::color().primary());
    toolbar->setTextColor(DesignSystem::color().onPrimary());
    auto addAction = [toolbar](const QString& _icon, const QString& _text, const Action& _action) {
        auto action = new QAction(_text, toolbar);
        action->setIconText(_icon);
        action->setToolTip(_text);
        connect(action, &QAction::triggered, toolbar, _action);
        toolbar->addAction(action);
    };
    if (editable && model) {
        addAction(u8"\U000f054c", tr("Undo"), [this] { model->undo(); });
        addAction(u8"\U000f044e", tr("Redo"), [this] { model->redo(); });
        auto separator = new QAction(toolbar);
        separator->setSeparator(true);
        toolbar->addAction(separator);
        addAction(u8"\U000f0415", tr("Add rule"), [this] {
            if (checklist.categories.isEmpty()) {
                editCategory();
            } else {
                editRule(0);
            }
        });
        addAction(u8"\U000f0257", tr("Add category"), [this] { editCategory(); });
    }
    addAction(u8"\U000f0349", tr("Search"), [this] {
        search->setVisible(search->isHidden());
        if (search->isHidden()) {
            search->clear();
        } else {
            search->setFocus();
        }
    });
    tools->addWidget(toolbar, 0, Qt::AlignHCenter);
    search->setLabel(tr("Search"));
    showCategories();
}

void ProjectChecklistView::Implementation::reloadChecklist()
{
    if (publishing) {
        return;
    }
    const auto category = selectedCategory;
    const auto index = selectedIndex;
    const auto scroll = form->verticalScrollBar()->value();
    // После удаления или перестановки правил тот же индекс может указывать
    // уже на другое правило. Оставляем карточку открытой при правке её полей.
    const auto& updated = model->complianceChecklist();
    auto canRestoreRule = [&] {
        if (index < 0 || category >= updated.categories.size()) {
            return false;
        }
        const auto& before = checklist.categories.at(category);
        const auto& after = updated.categories.at(category);
        if (before.type != after.type || before.name != after.name
            || before.rules.size() != after.rules.size()) {
            return false;
        }
        for (int i = 0; i < before.rules.size(); ++i) {
            if (i != index && !(before.rules.at(i) == after.rules.at(i))) {
                return false;
            }
        }
        return true;
    };
    const bool restore = canRestoreRule();
    ++revision;
    flushTimer.stop();
    checklist = updated;
    if (restore) {
        editRule(category, index);
        form->verticalScrollBar()->setValue(scroll);
    } else {
        closePanel();
    }
    showCategories();
}

void ProjectChecklistView::Implementation::showCategories()
{
    auto layout = column(list);
    clear(layout);
    const auto filter = search->text().trimmed();
    for (int i = 0; i < checklist.categories.size(); ++i) {
        const auto& group = checklist.categories.at(i);
        QStringList keywords = { group.name };
        keywords += group.values;
        for (const auto& line : group.lines) {
            keywords << line.name << line.locations << line.characters;
        }
        for (const auto& rule : group.rules) {
            keywords << rule.name << description(rule);
        }
        if (filter.isEmpty() || !keywords.filter(filter, Qt::CaseInsensitive).isEmpty()) {
            showCategory(i);
        }
    }
    if (!layout->count()) {
        auto hint = label<Body1Label>(filter.isEmpty() ? tr("No rules yet") : tr("No matches"));
        hint->setTextColor(DesignSystem::color().onSurface());
        layout->addStretch();
        layout->addWidget(hint, 0, Qt::AlignCenter);
    }
    if (editable && model) {
        layout->addWidget(button(tr("Add category"), [this] { editCategory(); }), 0,
                          Qt::AlignCenter);
    }
    layout->addStretch();
}

void ProjectChecklistView::Implementation::showCategory(int _index)
{
    const auto& group = checklist.categories.at(_index);
    auto card = new Card;
    card->setBackgroundColor(DesignSystem::color().background());
    auto layout = UiHelper::makeVBoxLayout();
    const int margin = DesignSystem::compactLayout().px16();
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->setSpacing(DesignSystem::compactLayout().px8());
    card->setContentLayout(layout);
    column(list)->addWidget(card);

    const bool folded = collapsed.contains(_index);
    auto toggle = [this, _index, folded] {
        if (folded) {
            collapsed.remove(_index);
        } else {
            collapsed.insert(_index);
        }
        showCategories();
    };
    auto header = row(layout);
    header->addWidget(icon(folded ? u8"\U000f0140" : u8"\U000f0143", group.name, toggle));
    header->addWidget(label<H6Label>(group.name, toggle), 1);
    if (editable) {
        header->addWidget(icon(u8"\U000f03eb", tr("Edit category"),
                               [this, _index] { editCategory(_index); }));
    }
    auto count = label<Body2Label>(tr("Rules: %1").arg(group.rules.size()));
    count->setTextColor(ColorHelper::transparent(count->textColor(), 0.6));
    header->addWidget(count);
    if (folded) {
        return;
    }

    if (group.type != Category::General) {
        auto values = row(layout);
        const auto title = group.type == Category::Lines ? tr("Storylines")
            : group.type == Category::Locations ? tr("Primary locations") : tr("Main characters");
        values->addWidget(label(title), 1);
        if (editable) {
            if (group.type == Category::Lines) {
                values->addWidget(
                    button(tr("Add storyline"), [this, _index] { editLine(_index); }));
            } else {
                values->addWidget(button(tr("Configure"), [this, _index] { editValues(_index); }));
            }
        }
        if (!group.values.isEmpty()) {
            auto summary = label<Body2Label>(group.values.join('\n'));
            summary->setTextColor(ColorHelper::transparent(summary->textColor(), 0.7));
            layout->addWidget(summary);
        }
        for (int i = 0; i < group.lines.size(); ++i) {
            const auto& line = group.lines.at(i);
            auto entry = row(layout);
            auto edit = [this, _index, i] { editLine(_index, i); };
            const auto counts = tr("%1 characters, %2 locations")
                                    .arg(line.characters.size())
                                    .arg(line.locations.size());
            auto text = label<Body2Label>(line.name + " · " + counts,
                                          editable ? Action(edit) : Action{});
            text->setTextColor(ColorHelper::transparent(text->textColor(), 0.75));
            entry->addWidget(text, 1);
            if (editable) {
                entry->addWidget(icon(u8"\U000f03eb", tr("Edit storyline"), edit));
            }
        }
    }

    auto title = row(layout);
    title->addWidget(label(tr("Rules")), 1);
    if (editable) {
        title->addWidget(button(tr("Add rule"), [this, _index] { editRule(_index); }));
    }
    if (group.rules.isEmpty()) {
        auto hint = label<Body2Label>(tr("No rules yet"));
        hint->setTextColor(ColorHelper::transparent(hint->textColor(), 0.6));
        layout->addWidget(hint);
    }
    for (int i = 0; i < group.rules.size(); ++i) {
        showRule(layout, _index, i);
    }
}

void ProjectChecklistView::Implementation::showRule(QVBoxLayout* _layout, int _category, int _index)
{
    const auto& rules = checklist.categories.at(_category).rules;
    const auto& rule = rules.at(_index);
    auto container = new Widget;
    container->setBackgroundColor(Qt::transparent);
    auto entry = UiHelper::makeHBoxLayout();
    const int padding = DesignSystem::compactLayout().px8();
    entry->setContentsMargins(padding, 0, 0, 0);
    container->setLayout(entry);
    _layout->addWidget(container);
    auto labels = UiHelper::makeVBoxLayout();
    labels->setSpacing(DesignSystem::layout().px4());
    entry->addLayout(labels, 1);
    Action edit;
    if (editable) {
        auto highlight = [this, container] {
            selectedRule = container;
            selectedRule->setBackgroundColor(ColorHelper::transparent(
                DesignSystem::color().accent(), DesignSystem::focusBackgroundOpacity()));
        };
        edit = [this, _category, _index, highlight] {
            editRule(_category, _index);
            highlight();
        };
        if (selectedCategory == _category && selectedIndex == _index) {
            highlight();
        }
    }
    const auto summary = description(rule);
    labels->addWidget(label(rule.name.isEmpty() ? summary : rule.name, edit));
    if (!rule.name.isEmpty()) {
        auto hint = label<Body2Label>(summary, edit);
        hint->setTextColor(ColorHelper::transparent(hint->textColor(), 0.65));
        labels->addWidget(hint);
    }
    if (rule.isStrict) {
        auto flag = new IconsSmallLabel;
        flag->setAlignment(Qt::AlignCenter);
        flag->setBackgroundColor(Qt::transparent);
        flag->setIcon(u8"\U000f023b");
        flag->setTextColor(DesignSystem::color().error());
        flag->setToolTip(tr("Strict rule"));
        entry->addWidget(flag, 0, Qt::AlignVCenter);
    }
    if (editable) {
        auto move = [this, _category, _index](int _delta) {
            checklist.categories[_category].rules.move(_index, _index + _delta);
            save();
        };
        if (rules.size() > 1) {
            auto up = icon(u8"\U000f005d", tr("Move up"), [move] { move(-1); });
            auto down = icon(u8"\U000f0045", tr("Move down"), [move] { move(1); });
            up->setEnabled(_index > 0);
            down->setEnabled(_index + 1 < rules.size());
            entry->addWidget(up);
            entry->addWidget(down);
        }
        entry->addWidget(icon(u8"\U000f03eb", tr("Edit rule"), edit));
    }
}

void ProjectChecklistView::Implementation::updateWidth()
{
    const int width = qRound(352 * DesignSystem::scaleFactor());
    const bool narrow = q->width() < width + qRound(420 * DesignSystem::scaleFactor());
    main->setVisible(panel->isHidden() || !narrow);
    panel->setMinimumWidth(narrow ? 0 : width);
    panel->setMaximumWidth(narrow ? QWIDGETSIZE_MAX : width);
}

QVBoxLayout* ProjectChecklistView::Implementation::openPanel(const QString& _title)
{
    closePanel();
    auto layout = column(form);
    auto header = row(layout);
    header->addWidget(icon(u8"\U000f0156", tr("Close"), [this] { closePanel(); }));
    header->addWidget(label<Subtitle1Label>(_title), 1);
    panel->show();
    updateWidth();
    form->verticalScrollBar()->setValue(0);
    return layout;
}

void ProjectChecklistView::Implementation::closePanel()
{
    selectedCategory = selectedIndex = -1;
    if (selectedRule) {
        selectedRule->setBackgroundColor(Qt::transparent);
        selectedRule.clear();
    }
    panel->hide();
    clear(column(form));
    updateWidth();
}

void ProjectChecklistView::Implementation::confirm(const QString& _title, const Action& _action)
{
    auto dialog = new Dialog(q->topLevelWidget());
    dialog->showDialog({}, _title, { { 0, tr("Cancel"), Dialog::RejectButton },
                                     { 1, tr("Delete"), Dialog::AcceptCriticalButton } });
    connect(dialog, &Dialog::finished, q,
            [this, dialog, _action, version = revision](const Dialog::ButtonInfo& _button) {
                dialog->hideDialog();
                if (_button.id == 1 && version == revision && editable && model) {
                    _action();
                }
            });
    connect(dialog, &Dialog::disappeared, dialog, &Dialog::deleteLater);
}

void ProjectChecklistView::Implementation::save(bool _finish)
{
    if (!model || !editable) {
        return;
    }
    {
        // Не закрываем форму в ответ на собственное изменение модели.
        QScopedValueRollback<bool> guard(publishing, true);
        model->setComplianceChecklist(checklist);
    }
    if (_finish) {
        flushTimer.stop();
        model->saveChanges();
        closePanel();
        showCategories();
    } else if (!flushTimer.isActive()) {
        flushTimer.start();
    }
}

void ProjectChecklistView::Implementation::editCategory(int _index)
{
    const auto group = checklist.categories.value(_index);
    auto layout = openPanel(_index < 0 ? tr("Add category") : tr("Edit category"));
    auto name = field(tr("Category name"), group.name);
    auto type = choice(tr("Category type"),
                       { tr("General requirements"), tr("Characters"), tr("Locations"),
                         tr("Storylines") }, group.type);
    type->setReadOnly(_index >= 0);
    layout->addWidget(name);
    layout->addWidget(type);
    auto apply = [this, _index, name, type](bool _finish) {
        const auto title = name->text().trimmed();
        if (title.isEmpty()) {
            name->setError(tr("Enter a name"));
            return;
        }
        for (int i = 0; i < checklist.categories.size(); ++i) {
            const auto& other = checklist.categories.at(i).name;
            if (i != _index && other.compare(title, Qt::CaseInsensitive) == 0) {
                name->setError(tr("This name is already in use"));
                return;
            }
        }
        name->clearError();
        if (_index < 0) {
            Category category;
            category.name = title;
            category.type = static_cast<Category::Type>(type->currentIndex().row());
            checklist.categories.append(category);
        } else {
            checklist.categories[_index].name = title;
        }
        save(_finish);
    };
    addSaveButton(layout, tr("Save category"), _index >= 0, { name }, apply);
    if (_index >= 0) {
        layout->addWidget(button(tr("Delete category"), [this, _index] {
            confirm(tr("Delete the category and all its rules?"), [this, _index] {
                checklist.categories.removeAt(_index);
                collapsed.clear();
                save();
            });
        }, true), 0, Qt::AlignRight);
    }
    layout->addStretch();
    name->setFocus();
}

void ProjectChecklistView::Implementation::editValues(int _index)
{
    const auto& group = checklist.categories.at(_index);
    const bool locations = group.type == Category::Locations;
    auto layout = openPanel(locations ? tr("Primary locations") : tr("Main characters"));
    auto values = namesField(locations, group.values);
    layout->addWidget(values);
    auto apply = [this, _index, values](bool _finish) {
        auto& category = checklist.categories[_index];
        const auto entries = names(values);
        const bool required = std::any_of(
            category.rules.cbegin(), category.rules.cend(),
            [](const Rule& rule) { return rule.type != Type::SceneMaxCharactersCount; });
        if (entries.isEmpty() && required) {
            values->setError(tr("Add at least one entry"));
            return;
        }
        values->clearError();
        category.values = entries;
        save(_finish);
    };
    addSaveButton(layout, tr("Save"), true, { values }, apply);
    layout->addStretch();
    values->setFocus();
}

void ProjectChecklistView::Implementation::editLine(int _category, int _index)
{
    const auto& group = checklist.categories.at(_category);
    const auto line = group.lines.value(_index);
    auto layout = openPanel(_index < 0 ? tr("Add storyline") : tr("Edit storyline"));
    auto name = field(tr("Storyline name"), line.name);
    auto locations = namesField(true, line.locations);
    auto characters = namesField(false, line.characters);
    auto threshold = field(tr("Long scene threshold (eighths of a page)"),
                           QString::number(line.thresholdEighths));
    layout->addWidget(name);
    layout->addWidget(locations);
    layout->addWidget(characters);
    layout->addWidget(threshold);
    auto apply = [=](bool _finish) {
        BusinessLayer::ComplianceLine edited;
        edited.name = name->text().trimmed();
        edited.locations = names(locations);
        edited.characters = names(characters);
        auto& category = checklist.categories[_category];
        auto otherNames = category.lineNames();
        if (_index >= 0) {
            otherNames.removeAt(_index);
        }
        if (edited.name.isEmpty() || otherNames.contains(edited.name, Qt::CaseInsensitive)) {
            name->setError(edited.name.isEmpty() ? tr("Enter a name")
                                                 : tr("This name is already in use"));
            return;
        }
        name->clearError();
        if (edited.locations.isEmpty() && edited.characters.isEmpty()) {
            locations->setError(tr("Add a location or character"));
            return;
        }
        locations->clearError();
        if (!number(threshold, edited.thresholdEighths, _finish, 1)) {
            return;
        }
        if (_index < 0) {
            category.lines.append(edited);
        } else {
            for (auto& rule : category.rules) {
                if (rule.lineName == category.lines.at(_index).name) {
                    rule.lineName = edited.name;
                }
            }
            category.lines[_index] = edited;
        }
        save(_finish);
    };
    addSaveButton(layout, tr("Save storyline"), _index >= 0,
                  { name, locations, characters, threshold }, apply);
    if (_index >= 0) {
        layout->addWidget(button(tr("Delete storyline"), [=] {
            const auto& group = checklist.categories.at(_category);
            const auto& line = group.lines.at(_index);
            for (const auto& rule : group.rules) {
                if (rule.lineName == line.name) {
                    name->setError(tr("Reassign or delete this storyline’s rules first"));
                    return;
                }
            }
            confirm(tr("Delete “%1”?").arg(line.name), [this, _category, _index] {
                checklist.categories[_category].lines.removeAt(_index);
                save();
            });
        }, true), 0, Qt::AlignRight);
    }
    layout->addStretch();
    name->setFocus();
}

void ProjectChecklistView::Implementation::editRule(int _category, int _index)
{
    const auto& group = checklist.categories.at(_category);
    const auto original = group.rules.value(_index);
    auto layout = openPanel(_index < 0 ? tr("Add rule") : tr("Edit rule"));
    selectedCategory = _category;
    selectedIndex = _index;
    QStringList groups;
    QVector<int> indices;
    for (int i = 0; i < checklist.categories.size(); ++i) {
        const auto& candidate = checklist.categories.at(i);
        if (_index < 0 || candidate.type == group.type) {
            groups.append(candidate.name);
            indices.append(i);
        }
    }
    auto category = choice(tr("Category"), groups, indices.indexOf(_category));
    auto name = field(tr("Rule name"), original.name);
    auto strict = new CheckBox;
    strict->setText(tr("Strict rule"));
    strict->setAccessibleName(tr("Strict rule"));
    strict->setChecked(original.isStrict);
    strict->setBackgroundColor(DesignSystem::color().background());
    strict->setTextColor(DesignSystem::color().onBackground());
    layout->addWidget(category);
    layout->addWidget(name);
    layout->addWidget(strict);

    auto parameters = UiHelper::makeVBoxLayout();
    parameters->setSpacing(DesignSystem::compactLayout().px16());
    layout->addLayout(parameters);
    auto configure = [=] {
        clear(parameters);
        const auto original = checklist.categories.at(_category).rules.value(_index);
        const int target = indices.value(category->currentIndex().row(), _category);
        const auto& destination = checklist.categories.at(target);
        auto types = Category::ruleTypes(destination.type);
        QStringList conditions;
        for (auto type : types) {
            if (type == Type::TotalDuration) {
                conditions.append(tr("Screenplay duration"));
            } else if (type == Type::SceneDuration) {
                conditions.append(tr("Scene duration"));
            } else {
                conditions.append(condition(type).text);
            }
        }
        if (destination.type == Category::Lines && destination.lines.isEmpty()) {
            parameters->addWidget(
                button(tr("Add storyline"), [this, target] { editLine(target); }));
            return;
        }
        auto type = choice(tr("Condition"), conditions, types.indexOf(original.type));
        type->setUseContentsWidth(true);
        parameters->addWidget(type);
        ComboBox* line = nullptr;
        if (destination.type == Category::Lines) {
            const auto storylines = destination.lineNames();
            line = choice(tr("Storyline"), storylines, storylines.indexOf(original.lineName));
            parameters->addWidget(line);
        }
        const bool inMinutes = original.type == Type::TotalDuration
            && original.minimumValue % 60 == 0 && original.maximumValue % 60 == 0;
        auto units = choice(tr("Time unit"), { tr("Seconds"), tr("Minutes") }, inMinutes ? 1 : 0);
        parameters->addWidget(units);
        auto threshold = field(tr("Long scene threshold (sec)"),
                               QString::number(original.thresholdSeconds));
        parameters->addWidget(threshold);
        auto limits = row(parameters);
        limits->setSpacing(DesignSystem::layout().px8());
        const int unit = inMinutes ? 60 : 1;
        auto minimum = field(tr("Minimum"), QString::number(original.minimumValue / unit));
        auto maximum = field(tr("Maximum"), QString::number(original.maximumValue / unit));
        limits->addWidget(minimum);
        limits->addWidget(maximum);

        TextField* values = nullptr;
        Body2Label* shared = nullptr;
        if (destination.type == Category::Locations || destination.type == Category::Characters) {
            values = namesField(destination.type == Category::Locations, destination.values);
            values->setLabel(destination.type == Category::Locations ? tr("Primary locations")
                                                                      : tr("Main characters"));
            parameters->addWidget(values);
            shared = label<Body2Label>(tr("Shared by all rules in this category"));
            parameters->addWidget(shared);
        }
        auto updateFields = [=] {
            const auto selected = types.value(type->currentIndex().row());
            const auto bounds = condition(selected).bounds;
            minimum->setVisible(bounds == Bounds::Minimum || bounds == Bounds::Range);
            maximum->setVisible(bounds == Bounds::Maximum || bounds == Bounds::Range);
            units->setVisible(selected == Type::TotalDuration || selected == Type::SceneDuration);
            threshold->setVisible(selected == Type::LongScenes);
            if (values) {
                values->setVisible(selected != Type::SceneMaxCharactersCount);
                shared->setVisible(selected != Type::SceneMaxCharactersCount);
            }
        };
        connect(type, &TextField::textChanged, type, updateFields);
        updateFields();

        auto apply = [=](bool _finish) {
            Rule rule;
            rule.type = types.value(type->currentIndex().row());
            rule.name = name->text().trimmed();
            rule.isStrict = strict->isChecked();
            const auto info = condition(rule.type);
            const int limit = info.percent ? 100 : 999999;
            if (!minimum->isHidden() && !number(minimum, rule.minimumValue, _finish, 0, limit)) {
                return;
            }
            if (!maximum->isHidden() && !number(maximum, rule.maximumValue, _finish, 0, limit)) {
                return;
            }
            if (info.bounds == Bounds::Range && rule.maximumValue < rule.minimumValue) {
                maximum->setError(tr("Maximum is below minimum"));
                return;
            }
            if (!units->isHidden() && units->currentIndex().row() == 1) {
                rule.minimumValue *= 60;
                rule.maximumValue *= 60;
            }
            if (rule.type == Type::LongScenes
                && !number(threshold, rule.thresholdSeconds, _finish, 1)) {
                return;
            }
            if (line) {
                rule.lineName = line->currentText();
            }
            auto& destination = checklist.categories[target];
            if (values && !values->isHidden()) {
                const auto entries = names(values);
                if (entries.isEmpty()) {
                    values->setError(tr("Add at least one entry"));
                    return;
                }
                values->clearError();
                destination.values = entries;
            }
            if (_index >= 0 && target == _category) {
                destination.rules[_index] = rule;
            } else {
                if (_index >= 0) {
                    checklist.categories[_category].rules.removeAt(_index);
                }
                destination.rules.append(rule);
            }
            collapsed.remove(target);
            save(_finish);
        };
        addSaveButton(parameters, tr("Save rule"), _index >= 0 && target == _category,
                      { name, type, line, units, threshold, minimum, maximum, values }, apply, strict);
    };
    connect(category, &TextField::textChanged, category, configure);
    configure();
    if (_index >= 0) {
        layout->addWidget(button(tr("Delete rule"), [=] {
            const auto& original = checklist.categories.at(_category).rules.at(_index);
            const auto title = original.name.isEmpty() ? description(original) : original.name;
            confirm(tr("Delete “%1”?").arg(title), [this, _category, _index] {
                checklist.categories[_category].rules.removeAt(_index);
                save();
            });
        }, true), 0, Qt::AlignRight);
    }
    layout->addStretch();
    name->setFocus();
}


// ****


ProjectChecklistView::ProjectChecklistView(QWidget* _parent)
    : Widget(_parent)
    , d(new Implementation(this))
{
}

ProjectChecklistView::~ProjectChecklistView() = default;

QWidget* ProjectChecklistView::asQWidget()
{
    return this;
}

void ProjectChecklistView::setModel(Model* _model)
{
    if (d->model == _model) {
        return;
    }
    if (d->model) {
        d->model->disconnect(this);
    }
    d->model = _model;
    d->collapsed.clear();
    d->search->clear();
    if (_model) {
        connect(_model, &Model::complianceChecklistChanged, this,
                [this] { d->reloadChecklist(); });
        connect(_model, &Model::contentsChanged, this, [this] {
            if (d->flushTimer.isActive()) {
                d->flushTimer.stop();
                d->showCategories();
            }
        });
        connect(_model, &Model::modelReset, this, [this] { d->refresh(); });
        connect(_model, &QObject::destroyed, this, [this] { d->refresh(); });
    }
    d->refresh();
}

void ProjectChecklistView::setEditingMode(ManagementLayer::DocumentEditingMode _mode)
{
    const bool editable = _mode == ManagementLayer::DocumentEditingMode::Edit;
    if (d->editable != editable) {
        d->editable = editable;
        d->refresh();
    }
}

void ProjectChecklistView::updateTranslations()
{
    d->refresh();
}

void ProjectChecklistView::designSystemChangeEvent(DesignSystemChangeEvent* _event)
{
    Widget::designSystemChangeEvent(_event);
    setBackgroundColor(DesignSystem::color().surface());
    d->main->setBackgroundColor(DesignSystem::color().surface());
    d->panel->setBackgroundColor(DesignSystem::color().background());
    d->search->setBackgroundColor(DesignSystem::color().onSurface());
    d->search->setTextColor(DesignSystem::color().onSurface());
    const int margin = DesignSystem::compactLayout().px16();
    for (auto area : { d->list, d->form }) {
        column(area)->setContentsMargins(margin, margin, margin, margin);
        column(area)->setSpacing(area == d->list ? 0 : margin);
    }
    d->refresh();
}

void ProjectChecklistView::resizeEvent(QResizeEvent* _event)
{
    Widget::resizeEvent(_event);
    d->updateWidth();
}

} // namespace Ui
