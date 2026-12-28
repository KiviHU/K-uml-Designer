#include "ui/dialogs/element_form.h"

#include "core/command/model_edits.h"
#include "core/query/query.h"
#include "i18n/translator.h"
#include "ui/panels/selecting.h"
#include "ui/theme/widgets.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <system_error>
#include <type_traits>
#include <utility>

namespace kuml {

namespace {

using K = ElementKind;

// --- Reading and writing one member ------------------------------------------

template <class Data, class T>
void assign(Form& form, ElementId id, T Data::*member, std::type_identity_t<T> value) {
    form.change([=](Transaction& tx) { tx.edit(id).as<Data>().*member = value; });
}

template <class Data>
Form::Flag flag(ElementId id, const char* labelKey, const Data& data, bool Data::*member) {
    return {labelKey, data.*member, [=](Transaction& tx, bool value) { tx.edit(id).as<Data>().*member = value; }};
}

template <class Data>
auto reader(ElementId id, std::string Data::*member) {
    return [=](const Project& p) -> std::optional<std::string> {
        const Element* e = p.find(id);
        const Data* data = e ? e->tryAs<Data>() : nullptr;
        return data ? std::optional(data->*member) : std::nullopt;
    };
}

template <class Data>
TextField memberText(ElementId id, std::string Data::*member) {
    TextField field;
    field.element = id;
    field.read = reader(id, member);
    field.write = [=](Transaction& tx, const std::string& text, const TypeAnswers&) {
        tx.edit(id).as<Data>().*member = text;
    };
    return field;
}

TextField elementText(ElementId id, std::string Element::*member) {
    TextField field;
    field.element = id;
    field.read = [=](const Project& p) -> std::optional<std::string> {
        const Element* e = p.find(id);
        return e ? std::optional(e->*member) : std::nullopt;
    };
    field.write = [=](Transaction& tx, const std::string& text, const TypeAnswers&) { tx.edit(id).*member = text; };
    return field;
}

std::string noProblem(const std::string&) { return {}; }

std::string trimmed(const std::string& text) {
    const std::size_t begin = text.find_first_not_of(" \t\r\n");
    return begin == std::string::npos ? std::string() : text.substr(begin, text.find_last_not_of(" \t\r\n") - begin + 1);
}

// The model stores guards without the brackets, but people type them.
template <class Data>
TextField guardText(ElementId id, std::string Data::*member) {
    TextField field = memberText(id, member);
    field.check = noProblem;
    field.write = [=](Transaction& tx, const std::string& text, const TypeAnswers&) {
        std::string guard = trimmed(text);
        if (guard.size() >= 2 && guard.front() == '[' && guard.back() == ']' && guard.find(']') == guard.size() - 1)
            guard = trimmed(guard.substr(1, guard.size() - 2));
        tx.edit(id).as<Data>().*member = guard;
    };
    return field;
}

std::string multiplicityProblem(const std::string& text) {
    if (trimmed(text).empty()) // not specified
        return {};
    const auto parsed = parseMultiplicity(text);
    return parsed ? std::string() : problemText(parsed.problem, text);
}

template <class Data>
TextField multiplicityText(ElementId id) {
    TextField field;
    field.element = id;
    field.hint = "1, 0..1, *, 1..*, 2..5";
    field.read = [=](const Project& p) -> std::optional<std::string> {
        const Element* e = p.find(id);
        const Data* data = e ? e->tryAs<Data>() : nullptr;
        if (!data)
            return std::nullopt;
        return data->multiplicity ? toUmlText(*data->multiplicity) : std::string();
    };
    field.check = multiplicityProblem;
    field.write = [=](Transaction& tx, const std::string& text, const TypeAnswers&) {
        tx.edit(id).as<Data>().multiplicity = parseMultiplicity(text).value;
    };
    return field;
}

// --- Enumerations ------------------------------------------------------------

const char* key(Visibility v) {
    switch (v) {
    case Visibility::Public: return "properties.visibility.public";
    case Visibility::Private: return "properties.visibility.private";
    case Visibility::Protected: return "properties.visibility.protected";
    case Visibility::Package: return "properties.visibility.package";
    }
    return "";
}
const char* key(ParameterDirection d) {
    switch (d) {
    case ParameterDirection::In: return "properties.direction.in";
    case ParameterDirection::Out: return "properties.direction.out";
    case ParameterDirection::InOut: return "properties.direction.inout";
    case ParameterDirection::Return: return "properties.direction.return";
    }
    return "";
}
const char* key(Navigability n) {
    switch (n) {
    case Navigability::Unspecified: return "properties.navigability.unspecified";
    case Navigability::Navigable: return "properties.navigability.navigable";
    case Navigability::NotNavigable: return "properties.navigability.not_navigable";
    }
    return "";
}
const char* key(Aggregation a) {
    switch (a) {
    case Aggregation::None: return "properties.aggregation.none";
    case Aggregation::Shared: return "properties.aggregation.shared";
    case Aggregation::Composite: return "properties.aggregation.composite";
    }
    return "";
}
const char* key(PseudostateKind k) {
    switch (k) {
    case PseudostateKind::Initial: return "properties.pseudostate.initial";
    case PseudostateKind::DeepHistory: return "properties.pseudostate.deep_history";
    case PseudostateKind::ShallowHistory: return "properties.pseudostate.shallow_history";
    case PseudostateKind::Join: return "properties.pseudostate.join";
    case PseudostateKind::Fork: return "properties.pseudostate.fork";
    case PseudostateKind::Junction: return "properties.pseudostate.junction";
    case PseudostateKind::Choice: return "properties.pseudostate.choice";
    case PseudostateKind::EntryPoint: return "properties.pseudostate.entry_point";
    case PseudostateKind::ExitPoint: return "properties.pseudostate.exit_point";
    case PseudostateKind::Terminate: return "properties.pseudostate.terminate";
    }
    return "";
}
const char* key(TransitionKind k) {
    switch (k) {
    case TransitionKind::External: return "properties.transition.external";
    case TransitionKind::Internal: return "properties.transition.internal";
    case TransitionKind::Local: return "properties.transition.local";
    }
    return "";
}
const char* key(TriggerKind k) {
    switch (k) {
    case TriggerKind::Call: return "properties.trigger.call";
    case TriggerKind::Signal: return "properties.trigger.signal";
    case TriggerKind::Change: return "properties.trigger.change";
    case TriggerKind::Time: return "properties.trigger.time";
    case TriggerKind::Any: return "properties.trigger.any";
    }
    return "";
}
const char* key(MessageSort s) {
    switch (s) {
    case MessageSort::SynchCall: return "properties.message.sync";
    case MessageSort::AsynchCall: return "properties.message.async";
    case MessageSort::AsynchSignal: return "properties.message.signal";
    case MessageSort::CreateMessage: return "properties.message.create";
    case MessageSort::DeleteMessage: return "properties.message.delete";
    case MessageSort::Reply: return "properties.message.reply";
    }
    return "";
}
const char* key(InteractionOperator o) {
    switch (o) {
    case InteractionOperator::Alt: return "properties.operator.alt";
    case InteractionOperator::Opt: return "properties.operator.opt";
    case InteractionOperator::Loop: return "properties.operator.loop";
    case InteractionOperator::Par: return "properties.operator.par";
    case InteractionOperator::Break: return "properties.operator.break";
    }
    return "";
}

template <class E>
std::vector<std::string> names(const std::vector<E>& values) {
    std::vector<std::string> result;
    for (const E value : values)
        result.emplace_back(tr(key(value)));
    return result;
}

template <class E>
void enumField(Form& form, const char* labelKey, E current, const std::vector<E>& values,
               const std::function<void(E)>& choose) {
    const auto index = static_cast<std::size_t>(std::ranges::find(values, current) - values.begin());
    form.options(labelKey, index, names(values), [&](std::size_t i) { choose(values[i]); });
}

void visibilityField(Form& form, const Element& e) {
    enumField<Visibility>(form, "properties.visibility", e.visibility,
                          {Visibility::Public, Visibility::Private, Visibility::Protected, Visibility::Package},
                          [&](Visibility v) {
                              form.change([id = e.id, v](Transaction& tx) { tx.edit(id).visibility = v; });
                          });
}

// --- Lists of elements to choose from ----------------------------------------

Choice choiceFor(const Project& project, const Element& e) {
    const std::string name = displayName(project, e.id);
    return {e.id, name.empty() ? typeName(e.kind) : name, qualifiedName(project, e.owner)};
}

template <class Accept>
std::vector<Choice> choicesWhere(const Project& project, Accept&& accept) {
    std::vector<Choice> choices;
    for (const auto& [id, element] : project.elements())
        if (accept(element))
            choices.push_back(choiceFor(project, element));
    return choices;
}

// Operations are shown with their parameters, as names may be overloaded.
std::vector<Choice> operationChoices(const Project& project, const std::vector<ElementId>& operations) {
    std::vector<Choice> choices;
    for (const ElementId id : operations) {
        const Element& e = project.get(id);
        std::string text = toUmlText(project, id);
        if (const std::size_t name = text.find(' '); name != std::string::npos) // without the visibility
            text.erase(0, name + 1);
        choices.push_back({id, text, qualifiedName(project, e.owner)});
    }
    return choices;
}

ElementId nearest(const Project& project, ElementId id, std::initializer_list<K> kinds) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (std::ranges::find(kinds, e->kind) != kinds.end())
            return e->id;
    return {};
}

bool canOwnOperations(const Project& project, ElementId id) {
    const Element* e = project.find(id);
    return e && (e->kind == K::Class || e->kind == K::Interface || e->kind == K::DataType || e->kind == K::Enumeration);
}

// Lets a chooser create an operation of `owner` from its UML text. `use` puts
// the new element where the chooser belongs, in the same undo step.
void offerNewOperation(Form& form, Chooser& chooser, ElementId owner, std::function<void(Transaction&, ElementId)> use) {
    if (!canOwnOperations(form.project(), owner))
        return;
    chooser.createKey = "properties.new_operation";
    chooser.createHint = tr("properties.hint.operation");
    chooser.create = [&form, owner, use = std::move(use)](const std::string& text) -> std::string {
        const auto parsed = parseOperation(text);
        if (!parsed)
            return problemText(parsed.problem, text);
        if (const auto open = openTypes(form.project(), {}, *parsed.value); !open.empty())
            return tr(open.front().candidates.empty() ? "properties.type.unknown" : "properties.type.ambiguous",
                      {{"name", open.front().name}});
        form.change([=, operation = *parsed.value](Transaction& tx) {
            const ElementId created = tx.create(K::Operation, owner).id;
            applyUmlText(tx, created, operation);
            use(tx, created);
        });
        return {};
    };
}

void offerNewClassifier(Form& form, Chooser& chooser, const char* labelKey, K kind, ElementId beside,
                        std::function<void(Transaction&, ElementId)> use) {
    const ElementId found = nearest(form.project(), beside, {K::Package});
    const ElementId package = found ? found : form.project().root();
    chooser.createKey = labelKey;
    chooser.create = [&form, kind, package, use = std::move(use)](const std::string& text) -> std::string {
        const std::string name = trimmed(text);
        if (name.empty())
            return tr("properties.name_required");
        form.change([=](Transaction& tx) { use(tx, tx.create(kind, package, name).id); });
        return {};
    };
}

template <class Data>
Chooser typeChooser(Form& form, ElementId id, ElementId current, ElementId Data::*member) {
    Chooser chooser;
    chooser.current = current;
    chooser.choices = [&form] {
        return choicesWhere(form.project(), [](const Element& e) { return isTypeKind(e.kind); });
    };
    chooser.choose = [=, &form](ElementId type) { assign(form, id, member, type); };
    offerNewClassifier(form, chooser, "properties.new_class", K::Class, id,
                       [=](Transaction& tx, ElementId type) { tx.edit(id).as<Data>().*member = type; });
    return chooser;
}

template <class Data>
Chooser elementChooser(Form& form, ElementId id, ElementId current, ElementId Data::*member,
                       std::vector<K> kinds) {
    Chooser chooser;
    chooser.current = current;
    chooser.choices = [&form, id, kinds = std::move(kinds)] {
        return choicesWhere(form.project(), [&](const Element& e) {
            return e.id != id && std::ranges::find(kinds, e.kind) != kinds.end();
        });
    };
    chooser.choose = [=, &form](ElementId chosen) { assign(form, id, member, chosen); };
    return chooser;
}

// --- Small buttons -----------------------------------------------------------

float square() { return ImGui::GetFrameHeight(); }

bool crossButton(const char* id) {
    return ImGui::Button((std::string("\xC3\x97###") + id).c_str(), {square(), square()});
}

// Up, down and delete for entry `index` of `count`.
enum class RowAction : std::uint8_t { None, Up, Down, Erase };

float rowButtonsWidth() { return 3.0f * (square() + ImGui::GetStyle().ItemInnerSpacing.x); }

RowAction rowButtons(std::size_t index, std::size_t count) {
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    RowAction action = RowAction::None;
    ImGui::SameLine(0.0f, spacing);
    ImGui::BeginDisabled(index == 0);
    if (ImGui::ArrowButton("up", ImGuiDir_Up))
        action = RowAction::Up;
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", tr("properties.move_up"));
    ImGui::SameLine(0.0f, spacing);
    ImGui::BeginDisabled(index + 1 >= count);
    if (ImGui::ArrowButton("down", ImGuiDir_Down))
        action = RowAction::Down;
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", tr("properties.move_down"));
    ImGui::SameLine(0.0f, spacing);
    if (crossButton("erase"))
        action = RowAction::Erase;
    return action;
}

// What else a deletion affects, so that nobody has to find out afterwards.
void eraseTooltip(const Project& project, ElementId id) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        return;
    std::string text = tr("properties.erase");
    const Usages usages = findUsages(project, id);
    std::size_t listed = 0;
    for (const ElementId user : usages.elements) {
        const Element& e = project.get(user);
        const std::string name = displayName(project, user);
        text += listed == 0 ? std::string("\n") + tr("properties.used_by") : std::string();
        if (++listed > 8) {
            text += "\n...";
            break;
        }
        text += "\n  " + typeName(e.kind) + (name.empty() ? "" : " " + name);
    }
    ImGui::SetTooltip("%s", text.c_str());
}

// --- Lists of owned elements -------------------------------------------------

struct MemberList {
    const char* titleKey;
    const char* addKey;
    K kind;
    std::string hint;
    // For an entry, or without an id for the empty line that adds one.
    std::function<TextField(ElementId)> field;
    std::string newName; // for the button
};

// The children that a list shows. Association ends belong to their line.
std::vector<ElementId> members(const Project& project, const Element& owner, K kind) {
    std::vector<ElementId> result;
    for (const ElementId id : owner.children) {
        const Element* child = project.find(id);
        if (!child || child->kind != kind)
            continue;
        if (const auto* p = child->tryAs<PropertyData>(); p && p->association)
            continue;
        if (const auto* p = child->tryAs<ParameterData>(); p && p->direction == ParameterDirection::Return)
            continue;
        result.push_back(id);
    }
    return result;
}

std::string freeName(const Project& project, ElementId owner, const std::string& base) {
    for (int i = 1;; ++i) {
        const std::string name = base + std::to_string(i);
        const auto& children = project.get(owner).children;
        if (std::ranges::none_of(children, [&](ElementId id) { return project.get(id).name == name; }))
            return name;
    }
}

FontStyle lookOf(const Element& e) {
    const auto* op = e.tryAs<OperationData>();
    return op && op->isAbstract ? FontStyle::Italic : FontStyle::Regular;
}

bool isStatic(const Element& e) {
    if (const auto* op = e.tryAs<OperationData>())
        return op->isStatic;
    const auto* p = e.tryAs<PropertyData>();
    return p && p->isStatic;
}

void moveMember(Form& form, ElementId id, ElementId neighbour) {
    form.change([=](Transaction& tx) {
        const Element& element = tx.project().get(id);
        const std::vector<ElementId>& siblings = tx.project().get(element.owner).children;
        const auto at = std::ranges::find(siblings, neighbour);
        if (at == siblings.end())
            throw std::invalid_argument("the list has changed");
        tx.move(id, element.owner, static_cast<std::size_t>(at - siblings.begin()));
    });
}

void listProblem(Form& form) {
    ImGui::PushTextWrapPos(0.0f); // a list is as wide as the window
    form.problemOf("##text");
    ImGui::PopTextWrapPos();
}

void memberList(Form& form, const Element& owner, const MemberList& list) {
    form.section(list.titleKey);
    ImGui::PushID(list.titleKey);
    const Project& project = form.project();
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const float textWidth = std::max(ImGui::GetContentRegionAvail().x - square() - spacing - rowButtonsWidth(),
                                     ImGui::GetFontSize() * 5.0f);
    const std::vector<ElementId> ids = members(project, owner, list.kind);
    std::set<ElementId>& expanded = form.state().expanded;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const Element& e = project.get(ids[i]);
        ImGui::PushID(std::to_string(e.id.value).c_str());
        const bool open = expanded.contains(e.id);
        if (ImGui::ArrowButton("details", open ? ImGuiDir_Down : ImGuiDir_Right)) {
            if (open)
                expanded.erase(e.id);
            else
                expanded.insert(e.id);
        }
        ImGui::SetItemTooltip("%s", tr("properties.details"));
        ImGui::SameLine(0.0f, spacing);
        const TextField field = list.field(e.id);
        ImGui::PushFont(fontFor(lookOf(e)), 0.0f);
        form.textControl("##text", field, textWidth);
        if (isStatic(e)) { // 9.4.4: static features are underlined
            const float left = ImGui::GetItemRectMin().x + ImGui::GetStyle().FramePadding.x;
            const float width = ImGui::CalcTextSize(field.read(project).value_or("").c_str()).x;
            const float right = std::min(left + width, ImGui::GetItemRectMax().x - ImGui::GetStyle().FramePadding.x);
            const float y = ImGui::GetItemRectMax().y - ImGui::GetStyle().FramePadding.y;
            ImGui::GetWindowDrawList()->AddLine({left, y}, {right, y}, ImGui::GetColorU32(ImGuiCol_Text));
        }
        ImGui::PopFont();
        switch (rowButtons(i, ids.size())) {
        case RowAction::Up: moveMember(form, e.id, ids[i - 1]); break;
        case RowAction::Down: moveMember(form, e.id, ids[i + 1]); break;
        case RowAction::Erase: form.change([id = e.id](Transaction& tx) { eraseElement(tx, id); }); break;
        case RowAction::None: break;
        }
        eraseTooltip(project, e.id);
        listProblem(form);
        if (open) {
            ImGui::Indent();
            drawElementForm(form, e.id);
            ImGui::Unindent();
            ImGui::Separator();
        }
        ImGui::PopID();
    }

    // The last line adds an entry from its text; the button one to fill in later.
    TextField add = list.field({});
    add.element = owner.id;
    add.hint = list.hint;
    add.staysFocused = true;
    const std::string label = std::string(tr(list.addKey)) + "###add";
    const float button = ImGui::CalcTextSize(tr(list.addKey)).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    const float full = ImGui::GetContentRegionAvail().x;
    const bool oneLine = full - button - spacing >= ImGui::GetFontSize() * 8.0f;
    ImGui::PushID("new");
    form.textControl("##text", add, oneLine ? full - button - spacing : full);
    if (oneLine)
        ImGui::SameLine(0.0f, spacing);
    if (ImGui::Button(label.c_str()) && !form.state().addedByClick)
        form.change([owner = owner.id, kind = list.kind, base = list.newName](Transaction& tx) {
            const std::string name = base.empty() ? std::string() : freeName(tx.project(), owner, base);
            tx.create(kind, owner, name);
        });
    listProblem(form);
    ImGui::PopID();
    ImGui::PopID();
    form.startGrid();
}

// A field for a whole attribute, operation or parameter in UML notation.
template <class Parsed>
TextField umlText(ElementId owner, K kind, ElementId id, UmlTextResult<Parsed> (*parse)(std::string_view)) {
    TextField field;
    field.element = id ? id : owner;
    field.read = [=](const Project& p) -> std::optional<std::string> {
        if (!p.find(id ? id : owner))
            return std::nullopt;
        return id ? toUmlText(p, id) : std::string();
    };
    field.check = [=](const std::string& text) {
        const auto parsed = parse(text);
        return parsed ? std::string() : problemText(parsed.problem, text);
    };
    field.openTypes = [=](const Project& p, const std::string& text) { return openTypes(p, id, *parse(text).value); };
    field.write = [=](Transaction& tx, const std::string& text, const TypeAnswers& answers) {
        applyUmlText(tx, id ? id : tx.create(kind, owner).id, *parse(text).value, answers);
    };
    return field;
}

TextField nameInList(ElementId owner, K kind, ElementId id) {
    TextField field;
    field.element = id ? id : owner;
    field.read = [=](const Project& p) -> std::optional<std::string> {
        const Element* e = p.find(id ? id : owner);
        return !e ? std::nullopt : std::optional(id ? e->name : std::string());
    };
    field.check = [](const std::string& text) {
        return trimmed(text).empty() ? std::string(tr("properties.name_required")) : std::string();
    };
    field.write = [=](Transaction& tx, const std::string& text, const TypeAnswers&) {
        (id ? tx.edit(id) : tx.create(kind, owner)).name = trimmed(text);
    };
    return field;
}

void attributeList(Form& form, const Element& e) {
    memberList(form, e,
               {"properties.attributes", "properties.add_attribute", K::Property, tr("properties.hint.attribute"),
                [owner = e.id](ElementId id) { return umlText<ParsedProperty>(owner, K::Property, id, parseProperty); },
                "attribute"});
}

void operationList(Form& form, const Element& e) {
    memberList(form, e,
               {"properties.operations", "properties.add_operation", K::Operation, tr("properties.hint.operation"),
                [owner = e.id](ElementId id) { return umlText<ParsedOperation>(owner, K::Operation, id, parseOperation); },
                "operation"});
}

void parameterList(Form& form, const Element& e) {
    memberList(form, e,
               {"properties.parameters", "properties.add_parameter", K::Parameter, tr("properties.hint.parameter"),
                [owner = e.id](ElementId id) { return umlText<ParsedParameter>(owner, K::Parameter, id, parseParameter); },
                "parameter"});
}

void nameList(Form& form, const Element& e, const char* titleKey, const char* addKey, K kind, const char* base) {
    memberList(form, e,
               {titleKey, addKey, kind, {}, [owner = e.id, kind](ElementId id) { return nameInList(owner, kind, id); }, base});
}

// Several references of one element, for example the subjects of a use case.
template <class Data>
void referenceList(Form& form, const char* labelKey, const Element& e, std::vector<ElementId> Data::*member,
                   const char* emptyKey, std::function<std::vector<Choice>()> choices) {
    const std::vector<ElementId>& ids = e.as<Data>().*member;
    form.beginField(labelKey);
    ImGui::BeginGroup();
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    for (const ElementId id : ids) {
        ImGui::PushID(std::to_string(id.value).c_str());
        if (crossButton("remove"))
            form.change([=, from = e.id](Transaction& tx) { std::erase(tx.edit(from).as<Data>().*member, id); });
        ImGui::SetItemTooltip("%s", tr("properties.remove"));
        ImGui::SameLine(0.0f, spacing);
        ImGui::AlignTextToFramePadding();
        const std::string name = displayName(form.project(), id);
        ImGui::TextUnformatted(!form.project().find(id) ? tr("properties.missing") : name.empty() ? "-" : name.c_str());
        ImGui::PopID();
    }
    Chooser chooser;
    chooser.allowNone = false;
    chooser.emptyKey = emptyKey;
    chooser.choices = [&ids, choices = std::move(choices)] {
        std::vector<Choice> all = choices();
        std::erase_if(all, [&](const Choice& c) { return std::ranges::find(ids, c.id) != ids.end(); });
        return all;
    };
    chooser.choose = [&form, member, from = e.id](ElementId id) {
        form.change([=](Transaction& tx) { (tx.edit(from).as<Data>().*member).push_back(id); });
    };
    form.chooserControl("##add", chooser, form.controlWidth());
    ImGui::EndGroup();
    form.endField();
}

// --- Structure ---------------------------------------------------------------

void packageField(Form& form, const Element& e) {
    const Project& project = form.project();
    Chooser chooser;
    chooser.current = e.owner;
    chooser.allowNone = false;
    chooser.choices = [&project, id = e.id] {
        return choicesWhere(project, [&](const Element& p) {
            if (p.kind != K::Package)
                return false;
            for (const Element* up = &p; up; up = project.find(up->owner))
                if (up->id == id) // not into itself
                    return false;
            return true;
        });
    };
    chooser.choose = [&form, id = e.id](ElementId package) {
        form.change([=](Transaction& tx) { tx.move(id, package); });
    };
    form.chooser("properties.package", chooser);
}

void classifierForm(Form& form, const Element& e) {
    visibilityField(form, e);
    packageField(form, e);
    const auto& data = e.as<ClassifierData>();
    std::vector<Form::Flag> flags;
    // An interface is abstract by definition, and these have no instances of their own.
    if (e.kind != K::Interface && e.kind != K::PrimitiveType && e.kind != K::Enumeration)
        flags.push_back(flag(e.id, "properties.abstract", data, &ClassifierData::isAbstract));
    flags.push_back(flag(e.id, "properties.leaf", data, &ClassifierData::isLeaf));
    form.flags(flags);
    if (e.kind == K::Enumeration)
        nameList(form, e, "properties.literals", "properties.add_literal", K::EnumerationLiteral, "literal");
    if (canOwnOperations(form.project(), e.id) || e.kind == K::Signal)
        attributeList(form, e);
    if (canOwnOperations(form.project(), e.id))
        operationList(form, e);
}

void propertyFlags(Form& form, ElementId id, const PropertyData& p, bool withStatic) {
    std::vector<Form::Flag> flags;
    if (withStatic)
        flags.push_back(flag(id, "properties.static", p, &PropertyData::isStatic));
    flags.push_back(flag(id, "properties.read_only", p, &PropertyData::isReadOnly));
    flags.push_back(flag(id, "properties.derived", p, &PropertyData::isDerived));
    flags.push_back(flag(id, "properties.ordered", p, &PropertyData::isOrdered));
    flags.push_back(flag(id, "properties.unique", p, &PropertyData::isUnique));
    form.flags(flags);
}

// One end of an association. The class at an end is changed by moving the line.
void associationEnd(Form& form, const Element& association, std::size_t index) {
    const Project& project = form.project();
    const auto& ends = association.as<AssociationData>().memberEnds;
    const Element* end = project.find(ends[index]);
    const Element* other = project.find(ends[1 - index]);
    const auto* data = end ? end->tryAs<PropertyData>() : nullptr;
    const auto* otherData = other ? other->tryAs<PropertyData>() : nullptr;
    ImGui::PushID(index == 0 ? "first" : "second");
    if (!data) {
        form.section("properties.end");
        form.hint("properties.end_missing");
        ImGui::PopID();
        return;
    }
    const ElementId id = end->id;
    const std::string type = displayName(project, data->type);
    ImGui::Spacing();
    ImGui::SeparatorText(tr("properties.end_at", {{"class", type.empty() ? "-" : type}}).c_str());
    form.startGrid();
    form.text("properties.role", elementText(id, &Element::name));
    form.text("properties.multiplicity", multiplicityText<PropertyData>(id));
    enumField<Navigability>(form, "properties.navigability", data->navigability,
                            {Navigability::Unspecified, Navigability::Navigable, Navigability::NotNavigable},
                            [&](Navigability n) { assign(form, id, &PropertyData::navigability, n); });
    // 11.5.4: the diamond is drawn at the end opposite to the property that is
    // marked. Here it belongs to the end where the user sees it.
    if (otherData)
        enumField<Aggregation>(form, "properties.aggregation", otherData->aggregation,
                               {Aggregation::None, Aggregation::Shared, Aggregation::Composite},
                               [&, to = other->id](Aggregation a) { assign(form, to, &PropertyData::aggregation, a); });
    visibilityField(form, *end);

    // 11.5.3: an end belongs to the association or to the class at the other end.
    const Element* opposite = otherData ? project.find(otherData->type) : nullptr;
    const bool ownedByLine = end->owner == association.id;
    std::vector<ElementId> owners{association.id};
    std::vector<std::string> ownerNames{tr("properties.owner.association")};
    if (opposite && (canOwnOperations(project, opposite->id) || opposite->kind == K::Signal)) {
        owners.push_back(opposite->id);
        ownerNames.push_back(tr("properties.owner.class", {{"class", opposite->name}}));
    }
    if (!ownedByLine && std::ranges::find(owners, end->owner) == owners.end()) {
        owners.push_back(end->owner);
        ownerNames.push_back(displayName(project, end->owner));
    }
    const auto current = static_cast<std::size_t>(std::ranges::find(owners, end->owner) - owners.begin());
    form.options("properties.owner", current, ownerNames, [&](std::size_t i) {
        form.change([id, owner = owners[i]](Transaction& tx) { tx.move(id, owner); });
    });
    propertyFlags(form, id, *data, false);
    ImGui::PopID();
}

void associationForm(Form& form, const Element& e) {
    visibilityField(form, e);
    form.flags({flag(e.id, "properties.derived", e.as<AssociationData>(), &AssociationData::isDerived)});
    associationEnd(form, e, 0);
    associationEnd(form, e, 1);
    form.startGrid();
}

void propertyForm(Form& form, const Element& e) {
    const auto& p = e.as<PropertyData>();
    const Element* association = form.project().find(p.association);
    if (association && association->kind == K::Association) { // both ends make sense only together
        form.info("element.Association", displayName(form.project(), association->id));
        const auto& ends = association->as<AssociationData>().memberEnds;
        associationEnd(form, *association, ends[1] == e.id ? 1 : 0);
        form.startGrid();
        return;
    }
    form.chooser("properties.type", typeChooser(form, e.id, p.type, &PropertyData::type));
    const Element* owner = form.project().find(e.owner);
    if (owner && owner->kind == K::Interaction) // the part behind a lifeline
        return;
    form.text("properties.multiplicity", multiplicityText<PropertyData>(e.id));
    form.text("properties.default", memberText(e.id, &PropertyData::defaultValue));
    visibilityField(form, e);
    propertyFlags(form, e.id, p, true);
}

void parameterForm(Form& form, const Element& e) {
    const auto& p = e.as<ParameterData>();
    if (p.direction != ParameterDirection::Return)
        enumField<ParameterDirection>(form, "properties.direction", p.direction,
                                      {ParameterDirection::In, ParameterDirection::Out, ParameterDirection::InOut},
                                      [&](ParameterDirection d) { assign(form, e.id, &ParameterData::direction, d); });
    form.chooser("properties.type", typeChooser(form, e.id, p.type, &ParameterData::type));
    form.text("properties.multiplicity", multiplicityText<ParameterData>(e.id));
    if (p.direction != ParameterDirection::Return)
        form.text("properties.default", memberText(e.id, &ParameterData::defaultValue));
}

// The result of an operation is a parameter, which comes and goes as needed.
void editResult(Transaction& tx, ElementId operation, const std::function<void(ParameterData&)>& edit) {
    ElementId id = returnParameter(tx.project(), operation);
    if (!id) {
        Element& created = tx.create(K::Parameter, operation);
        created.as<ParameterData>().direction = ParameterDirection::Return;
        id = created.id;
    }
    auto& result = tx.edit(id).as<ParameterData>();
    edit(result);
    if (!result.type && !result.multiplicity)
        eraseElement(tx, id);
}

void operationForm(Form& form, const Element& e) {
    const auto& data = e.as<OperationData>();
    visibilityField(form, e);
    const Element* result = form.project().find(returnParameter(form.project(), e.id));

    Chooser type;
    type.current = result ? result->as<ParameterData>().type : ElementId{};
    type.choices = [&form] {
        return choicesWhere(form.project(), [](const Element& c) { return isTypeKind(c.kind); });
    };
    const auto setType = [operation = e.id](Transaction& tx, ElementId chosen) {
        editResult(tx, operation, [&](ParameterData& p) { p.type = chosen; });
    };
    type.choose = [&form, setType](ElementId chosen) {
        form.change([=](Transaction& tx) { setType(tx, chosen); });
    };
    offerNewClassifier(form, type, "properties.new_class", K::Class, e.id, setType);
    form.chooser("properties.return_type", type);

    TextField multiplicity;
    multiplicity.element = e.id;
    multiplicity.hint = "1, 0..1, *, 1..*, 2..5";
    multiplicity.read = [id = e.id](const Project& p) -> std::optional<std::string> {
        if (!p.find(id))
            return std::nullopt;
        const Element* r = p.find(returnParameter(p, id));
        const auto* d = r ? r->tryAs<ParameterData>() : nullptr;
        return d && d->multiplicity ? toUmlText(*d->multiplicity) : std::string();
    };
    multiplicity.check = multiplicityProblem;
    multiplicity.write = [id = e.id](Transaction& tx, const std::string& text, const TypeAnswers&) {
        editResult(tx, id, [&](ParameterData& p) { p.multiplicity = parseMultiplicity(text).value; });
    };
    form.text("properties.return_multiplicity", multiplicity);
    form.flags({flag(e.id, "properties.static", data, &OperationData::isStatic),
                flag(e.id, "properties.abstract", data, &OperationData::isAbstract),
                flag(e.id, "properties.query", data, &OperationData::isQuery),
                flag(e.id, "properties.leaf", data, &OperationData::isLeaf)});
    parameterList(form, e);
}

void commentForm(Form& form, const Element& e) {
    TextField body = memberText(e.id, &CommentData::body);
    body.multiline = true;
    form.text("properties.body", body);
}

// The two sides of a line, which are changed by moving its ends.
void endsInfo(Form& form, ElementId source, ElementId target) {
    const auto name = [&](ElementId id) {
        const Element* e = form.project().find(id);
        return !e ? std::string() : e->name.empty() ? typeName(e->kind) : e->name;
    };
    form.info("properties.from", name(source));
    form.info("properties.to", name(target));
}

// --- Use cases ---------------------------------------------------------------

void useCaseForm(Form& form, const Element& e) {
    visibilityField(form, e);
    packageField(form, e);
    referenceList(form, "properties.subjects", e, &UseCaseData::subjects, "properties.no_match", [&form] {
        return choicesWhere(form.project(), [](const Element& c) { return isTypeKind(c.kind) && c.kind != K::Actor; });
    });
    nameList(form, e, "properties.extension_points", "properties.add_extension_point", K::ExtensionPoint,
             "extension point ");
}

void extendForm(Form& form, const Element& e) {
    const auto& data = e.as<ExtendData>();
    endsInfo(form, data.source, data.target);
    form.text("properties.condition", memberText(e.id, &ExtendData::condition));
    // 18.1.3: they belong to the extended use case.
    referenceList(form, "properties.extension_points", e, &ExtendData::extensionPoints,
                  "properties.no_extension_points", [&form, target = data.target] {
                      return choicesWhere(form.project(), [&](const Element& c) {
                          return c.kind == K::ExtensionPoint && c.owner == target;
                      });
                  });
}

// --- Behaviors ---------------------------------------------------------------

void behaviorForm(Form& form, const Element& e) {
    const auto& data = e.as<BehaviorData>();
    form.chooser("properties.context", elementChooser(form, e.id, data.context, &BehaviorData::context, {K::Class}));
    form.chooser("properties.specifies",
                 elementChooser(form, e.id, data.specifies, &BehaviorData::specifies, {K::UseCase, K::Operation}));
    if (e.kind != K::StateMachine) // of an activity they feed its parameter nodes
        parameterList(form, e);
}

void stateForm(Form& form, const Element& e) {
    form.text("properties.entry", memberText(e.id, &StateData::entry));
    form.text("properties.do", memberText(e.id, &StateData::doActivity));
    form.text("properties.exit", memberText(e.id, &StateData::exit));
    form.chooser("properties.submachine", elementChooser(form, e.id, e.as<StateData>().submachine,
                                                         &StateData::submachine, {K::StateMachine}));
}

void pseudostateForm(Form& form, const Element& e) {
    using P = PseudostateKind;
    enumField<P>(form, "properties.kind", e.as<PseudostateData>().kind,
                 {P::Initial, P::Choice, P::Junction, P::Fork, P::Join, P::ShallowHistory, P::DeepHistory, P::EntryPoint,
                  P::ExitPoint, P::Terminate},
                 [&](P kind) { assign(form, e.id, &PseudostateData::kind, kind); });
}

// The class whose operations a behavior can use.
ElementId contextClass(const Project& project, ElementId id) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner)) {
        if (const auto* behavior = e->tryAs<BehaviorData>(); behavior && project.find(behavior->context))
            return behavior->context;
        if (e->kind == K::Class)
            return e->id;
    }
    return {};
}

void triggerRow(Form& form, const Element& e, std::size_t index) {
    const Project& project = form.project();
    const std::vector<Trigger>& triggers = e.as<TransitionData>().triggers;
    const Trigger& trigger = triggers[index];
    const ElementId id = e.id;
    const ElementId owner = contextClass(project, id);
    // Triggers have no identity of their own, so every change looks whether the
    // list is still the one on the screen.
    const auto edit = [id, index, before = triggers](Transaction& tx, const std::function<void(Trigger&)>& change) {
        auto& now = tx.edit(id).as<TransitionData>().triggers;
        if (now != before)
            throw std::invalid_argument("the triggers have changed");
        change(now[index]);
    };

    ImGui::PushID(static_cast<int>(index));
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const std::vector<TriggerKind> kinds{TriggerKind::Call, TriggerKind::Signal, TriggerKind::Change, TriggerKind::Time,
                                         TriggerKind::Any};
    const std::vector<std::string> kindNames = names(kinds);
    float kindWidth = 0;
    for (const std::string& name : kindNames)
        kindWidth = std::max(kindWidth, comboWidth(name.c_str()));
    const float available = ImGui::GetContentRegionAvail().x;
    const float rest = available - kindWidth - spacing - rowButtonsWidth();
    const bool oneLine = rest >= ImGui::GetFontSize() * 9.0f;

    auto current = static_cast<std::size_t>(std::ranges::find(kinds, trigger.kind) - kinds.begin());
    if (form.optionsControl("##kind", current, kindNames, oneLine ? kindWidth : available - rowButtonsWidth()))
        form.change([=, kind = kinds[current]](Transaction& tx) {
            edit(tx, [&](Trigger& t) { t = {kind, {}, {}}; });
        });
    const auto detail = [&](float width) {
        if (trigger.kind == TriggerKind::Call || trigger.kind == TriggerKind::Signal) {
            const bool call = trigger.kind == TriggerKind::Call;
            const auto setEvent = [=](Transaction& tx, ElementId event) {
                edit(tx, [&](Trigger& t) { t.event = event; });
            };
            Chooser chooser;
            chooser.current = trigger.event;
            chooser.emptyKey = call ? "properties.no_operations" : "properties.no_signals";
            chooser.choices = [&project, call, owner] {
                if (call)
                    return operationChoices(project, accessibleOperations(project, owner, owner));
                return choicesWhere(project, [](const Element& s) { return s.kind == K::Signal; });
            };
            chooser.choose = [&form, setEvent](ElementId event) {
                form.change([=](Transaction& tx) { setEvent(tx, event); });
            };
            if (call)
                offerNewOperation(form, chooser, owner, setEvent);
            else
                offerNewClassifier(form, chooser, "properties.new_signal", K::Signal, id, setEvent);
            form.chooserControl("##event", chooser, width);
        } else if (trigger.kind == TriggerKind::Any) {
            ImGui::Dummy({width, square()});
        } else {
            TextField field;
            field.element = id;
            field.hint = tr(trigger.kind == TriggerKind::Time ? "properties.hint.time" : "properties.hint.change");
            field.read = [id, index](const Project& p) -> std::optional<std::string> {
                const Element* t = p.find(id);
                const auto* data = t ? t->tryAs<TransitionData>() : nullptr;
                return data && index < data->triggers.size() ? std::optional(data->triggers[index].expression) : std::nullopt;
            };
            field.write = [id, index](Transaction& tx, const std::string& text, const TypeAnswers&) {
                tx.edit(id).as<TransitionData>().triggers.at(index).expression = text;
            };
            form.textControl("##expression", field, width);
        }
    };
    if (oneLine) {
        ImGui::SameLine(0.0f, spacing);
        detail(rest);
    }
    const RowAction action = rowButtons(index, triggers.size());
    ImGui::SetItemTooltip("%s", tr("properties.erase"));
    if (!oneLine && trigger.kind != TriggerKind::Any)
        detail(available);
    if (action != RowAction::None)
        form.change([id, index, action, before = triggers](Transaction& tx) {
            auto& now = tx.edit(id).as<TransitionData>().triggers;
            if (now != before)
                throw std::invalid_argument("the triggers have changed");
            if (action == RowAction::Erase)
                now.erase(now.begin() + static_cast<std::ptrdiff_t>(index));
            else
                std::swap(now[index], now[action == RowAction::Up ? index - 1 : index + 1]);
        });
    ImGui::PopID();
}

void transitionForm(Form& form, const Element& e) {
    const auto& data = e.as<TransitionData>();
    endsInfo(form, data.source, data.target);
    form.text("properties.guard", guardText(e.id, &TransitionData::guard));
    form.text("properties.effect", memberText(e.id, &TransitionData::effect));
    enumField<TransitionKind>(form, "properties.kind", data.kind,
                              {TransitionKind::External, TransitionKind::Internal, TransitionKind::Local},
                              [&](TransitionKind kind) { assign(form, e.id, &TransitionData::kind, kind); });
    form.section("properties.triggers");
    ImGui::PushID("triggers");
    for (std::size_t i = 0; i < data.triggers.size(); ++i)
        triggerRow(form, e, i);
    if (ImGui::Button((std::string(tr("properties.add_trigger")) + "###add").c_str()))
        form.change([id = e.id](Transaction& tx) { tx.edit(id).as<TransitionData>().triggers.emplace_back(); });
    ImGui::PopID();
    form.startGrid();
}

void actionForm(Form& form, const Element& e) {
    const auto& data = e.as<ActionData>();
    if (e.kind != K::CallOperationAction) {
        TextField body = memberText(e.id, &ActionData::body);
        body.multiline = true;
        form.text("properties.action_body", body);
        return;
    }
    const Project& project = form.project();
    Chooser chooser;
    chooser.current = data.operation;
    chooser.emptyKey = "properties.no_operations";
    const ElementId caller = contextClass(project, e.id);
    chooser.choices = [&project, caller] {
        std::set<ElementId> operations; // inherited ones are found several times
        for (const auto& [id, element] : project.elements())
            if (isTypeKind(element.kind) && !element.children.empty())
                for (const ElementId operation : accessibleOperations(project, caller, id))
                    operations.insert(operation);
        return operationChoices(project, {operations.begin(), operations.end()});
    };
    chooser.choose = [&form, id = e.id](ElementId operation) { assign(form, id, &ActionData::operation, operation); };
    offerNewOperation(form, chooser, caller,
                      [id = e.id](Transaction& tx, ElementId op) { tx.edit(id).as<ActionData>().operation = op; });
    form.chooser("properties.operation", chooser);
}

void objectNodeForm(Form& form, const Element& e) {
    const auto& data = e.as<ObjectNodeData>();
    form.chooser("properties.type", typeChooser(form, e.id, data.type, &ObjectNodeData::type));
    if (e.kind != K::ActivityParameterNode)
        return;
    Chooser chooser;
    chooser.current = data.parameter;
    chooser.emptyKey = "properties.no_parameters";
    chooser.choices = [&form, activity = e.owner] {
        return choicesWhere(form.project(),
                            [&](const Element& p) { return p.kind == K::Parameter && p.owner == activity; });
    };
    chooser.choose = [&form, id = e.id](ElementId p) { assign(form, id, &ObjectNodeData::parameter, p); };
    form.chooser("properties.parameter", chooser);
}

void flowForm(Form& form, const Element& e) {
    const auto& data = e.as<ActivityEdgeData>();
    endsInfo(form, data.source, data.target);
    form.text("properties.guard", guardText(e.id, &ActivityEdgeData::guard));
    form.text("properties.weight", memberText(e.id, &ActivityEdgeData::weight));
}

// --- Interactions ------------------------------------------------------------

void lifelineForm(Form& form, const Element& e) {
    const Project& project = form.project();
    Chooser chooser;
    chooser.current = lifelineClass(project, e.id);
    chooser.choices = [&project] {
        return choicesWhere(project, [](const Element& c) { return isTypeKind(c.kind); });
    };
    chooser.choose = [&form, id = e.id](ElementId type) {
        form.change([=](Transaction& tx) {
            if (type)
                setLifelineClass(tx, id, type);
            else
                clearLifelineClass(tx, id);
        });
    };
    offerNewClassifier(form, chooser, "properties.new_class", K::Class, e.id,
                       [id = e.id](Transaction& tx, ElementId type) { setLifelineClass(tx, id, type); });
    form.chooser("properties.class", chooser);
    form.text("properties.selector", memberText(e.id, &LifelineData::selector));
}

// The hidden property behind a lifeline has the same name (17.4.3).
TextField lifelineName(ElementId id) {
    TextField field = elementText(id, &Element::name);
    field.write = [id](Transaction& tx, const std::string& text, const TypeAnswers&) {
        const Project& project = tx.project();
        const std::string before = project.get(id).name;
        const ElementId part = project.get(id).as<LifelineData>().represents;
        tx.edit(id).name = text;
        const Element* property = project.find(part);
        const Element* owner = property ? project.find(property->owner) : nullptr;
        if (!owner || owner->kind != K::Interaction || property->name != before)
            return;
        const Usages usages = findUsages(project, part);
        if (usages.elements.size() == 1) // otherwise it is shared
            tx.edit(part).name = text;
    };
    return field;
}

ElementId coveredBy(const Project& project, ElementId occurrence) {
    const Element* e = project.find(occurrence);
    const auto* data = e ? e->tryAs<OccurrenceData>() : nullptr;
    return data ? data->covered : ElementId{};
}

ElementId interactionOf(const Project& project, ElementId id) { return nearest(project, id, {K::Interaction}); }

void messageForm(Form& form, const Element& e) {
    using S = MessageSort;
    const Project& project = form.project();
    const auto& data = e.as<MessageData>();
    const ElementId from = coveredBy(project, data.sendEvent);
    const ElementId to = coveredBy(project, data.receiveEvent);
    const auto lifeline = [&](ElementId id) { return id ? toUmlText(project, id) : std::string(); };
    form.info("properties.from", lifeline(from));
    form.info("properties.to", lifeline(to));

    // A delete message ends at a destruction, all others at an ordinary
    // occurrence (17.4.4), so a change between them needs another end.
    const Element* receive = project.find(data.receiveEvent);
    const bool destroys = receive && receive->kind == K::DestructionOccurrence;
    std::vector<S> sorts = destroys ? std::vector<S>{S::DeleteMessage}
                                    : std::vector<S>{S::SynchCall, S::AsynchCall, S::AsynchSignal, S::CreateMessage, S::Reply};
    if (std::ranges::find(sorts, data.sort) == sorts.end())
        sorts.push_back(data.sort);
    enumField<S>(form, "properties.sort", data.sort, sorts, [&](S sort) {
        form.change([id = e.id, sort](Transaction& tx) {
            const Element* signature = tx.project().find(tx.project().get(id).as<MessageData>().signature);
            auto& m = tx.edit(id).as<MessageData>();
            m.sort = sort;
            // 17.12.18: a signal message has a signal, calls and replies have an
            // operation, and the others have nothing.
            const bool fits = sort == S::AsynchSignal ? signature && signature->kind == K::Signal
                                                      : sort != S::CreateMessage && sort != S::DeleteMessage &&
                                                            signature && signature->kind == K::Operation;
            if (!fits)
                m.signature = {};
            if (sort != S::Reply)
                m.replyTo = {};
        });
    });

    const auto setSignature = [id = e.id](Transaction& tx, ElementId chosen) {
        const Element* signature = tx.project().find(chosen);
        Element& message = tx.edit(id);
        message.as<MessageData>().signature = chosen;
        if (signature)
            message.name = signature->name; // 17.12.18: both have the same name
    };
    if (data.sort == S::Reply) {
        Chooser call;
        call.current = data.replyTo;
        call.emptyKey = "properties.no_calls";
        call.choices = [&project, id = e.id, from, to] { // calls in the other direction
            const ElementId interaction = interactionOf(project, id);
            std::vector<Choice> choices;
            for (const auto& [other, element] : project.elements()) {
                const auto* m = element.tryAs<MessageData>();
                if (m && (m->sort == S::SynchCall || m->sort == S::AsynchCall) &&
                    interactionOf(project, other) == interaction && coveredBy(project, m->sendEvent) == to &&
                    coveredBy(project, m->receiveEvent) == from)
                    choices.push_back({other, toUmlText(project, other), {}});
            }
            return choices;
        };
        call.choose = [&form, setSignature, id = e.id](ElementId chosen) {
            form.change([=](Transaction& tx) {
                const Element* c = tx.project().find(chosen);
                setSignature(tx, c ? c->as<MessageData>().signature : ElementId{}); // that of its call
                tx.edit(id).as<MessageData>().replyTo = chosen;
            });
        };
        form.chooser("properties.reply_to", call);
        form.info("properties.operation", displayName(project, data.signature));
    } else if (data.sort == S::AsynchSignal) {
        Chooser signal;
        signal.current = data.signature;
        signal.emptyKey = "properties.no_signals";
        signal.choices = [&project] {
            return choicesWhere(project, [](const Element& s) { return s.kind == K::Signal; });
        };
        signal.choose = [&form, setSignature](ElementId s) {
            form.change([=](Transaction& tx) { setSignature(tx, s); });
        };
        offerNewClassifier(form, signal, "properties.new_signal", K::Signal, e.id, setSignature);
        form.chooser("properties.signal", signal);
    } else if (data.sort == S::SynchCall || data.sort == S::AsynchCall) {
        const ElementId sender = lifelineClass(project, from);
        const ElementId receiver = lifelineClass(project, to);
        Chooser operation;
        operation.current = data.signature;
        operation.emptyKey = receiver ? "properties.no_operations" : "properties.no_receiver_class";
        operation.choices = [&project, sender, receiver] {
            return operationChoices(project, accessibleOperations(project, sender, receiver));
        };
        operation.choose = [&form, setSignature](ElementId op) {
            form.change([=](Transaction& tx) { setSignature(tx, op); });
        };
        offerNewOperation(form, operation, receiver, setSignature);
        form.chooser("properties.operation", operation);
    }

    if (!project.find(data.signature)) // otherwise its name is shown (17.4.4)
        form.text("properties.name", elementText(e.id, &Element::name));
    if (data.sort != S::DeleteMessage) {
        TextField arguments;
        arguments.element = e.id;
        arguments.check = noProblem;
        const auto joined = [](const std::vector<std::string>& parts) {
            std::string text;
            for (std::size_t i = 0; i < parts.size(); ++i)
                text += (i == 0 ? "" : ", ") + parts[i];
            return text;
        };
        arguments.read = [id = e.id, joined](const Project& p) -> std::optional<std::string> {
            const Element* m = p.find(id);
            const auto* d = m ? m->tryAs<MessageData>() : nullptr;
            return d ? std::optional(joined(d->arguments)) : std::nullopt;
        };
        arguments.write = [id = e.id](Transaction& tx, const std::string& text, const TypeAnswers&) {
            tx.edit(id).as<MessageData>().arguments = splitArguments(text);
        };
        if (const Element* signature = project.find(data.signature)) { // what the operation expects
            std::vector<std::string> expected;
            for (const ElementId id : signature->children) {
                const Element* child = project.find(id);
                const auto* p = child ? child->tryAs<ParameterData>() : nullptr;
                using D = ParameterDirection; // 17.12.18: which ones a request and a reply carry
                const bool carried = p ? p->direction == D::InOut || (p->direction == D::In) != (data.sort == S::Reply)
                                       : child && child->kind == K::Property;
                if (carried)
                    expected.push_back(child->name.empty() ? "..." : child->name);
            }
            arguments.hint = joined(expected);
        }
        form.text("properties.arguments", arguments);
    }
}

// Empty if the text is not a natural number of a usable size.
std::optional<std::uint64_t> natural(const std::string& text) {
    std::uint64_t value = 0;
    const char* const end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, value);
    return error == std::errc() && stop == end ? std::optional(value) : std::nullopt;
}

// 17.6.4: how often a loop runs.
TextField loopBound(ElementId id, bool lower) {
    const auto member = lower ? &OperandData::minInt : &OperandData::maxInt;
    TextField field = memberText(id, member);
    field.hint = lower ? "0" : "*";
    field.check = [lower](const std::string& typed) {
        const std::string text = trimmed(typed);
        const bool valid = text.empty() || natural(text) || (!lower && text == "*");
        return valid ? std::string() : std::string(tr("properties.loop_bound"));
    };
    field.write = [=](Transaction& tx, const std::string& text, const TypeAnswers&) {
        tx.edit(id).as<OperandData>().*member = trimmed(text);
    };
    return field;
}

void operandFields(Form& form, ElementId id, const OperandData& data, bool loop) {
    form.text("properties.guard", guardText(id, &OperandData::guard));
    if (!loop)
        return;
    form.text("properties.loop_min", loopBound(id, true));
    form.text("properties.loop_max", loopBound(id, false));
    const auto least = natural(data.minInt);
    const auto most = natural(data.maxInt);
    if (least && most && *most < *least)
        form.hint("properties.loop_reversed");
}

void operandForm(Form& form, const Element& e) {
    const Element* fragment = form.project().find(e.owner);
    const auto* data = fragment ? fragment->tryAs<CombinedFragmentData>() : nullptr;
    operandFields(form, e.id, e.as<OperandData>(), data && data->interactionOperator == InteractionOperator::Loop);
}

void fragmentForm(Form& form, const Element& e) {
    using O = InteractionOperator;
    const Project& project = form.project();
    const O current = e.as<CombinedFragmentData>().interactionOperator;
    enumField<O>(form, "properties.operator", current, {O::Alt, O::Opt, O::Loop, O::Par, O::Break}, [&](O chosen) {
        form.change([id = e.id, chosen](Transaction& tx) {
            tx.edit(id).as<CombinedFragmentData>().interactionOperator = chosen;
            if (chosen == O::Loop)
                return;
            for (const ElementId child : std::vector(tx.project().get(id).children)) // only a loop has bounds
                if (tx.project().get(child).kind == K::InteractionOperand) {
                    auto& operand = tx.edit(child).as<OperandData>();
                    operand.minInt.clear();
                    operand.maxInt.clear();
                }
        });
    });

    const std::vector<ElementId> operands = members(project, e, K::InteractionOperand);
    const bool several = current == O::Alt || current == O::Par; // 17.12.3: the others have exactly one
    if (!several && operands.size() > 1)
        form.hint("properties.one_operand");
    ImGui::PushID("operands");
    for (std::size_t i = 0; i < operands.size(); ++i) {
        const Element& operand = project.get(operands[i]);
        ImGui::PushID(std::to_string(operand.id.value).c_str());
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("properties.operand_number", {{"number", std::to_string(i + 1)}}).c_str());
        switch (rowButtons(i, operands.size())) {
        case RowAction::Up: moveMember(form, operand.id, operands[i - 1]); break;
        case RowAction::Down: moveMember(form, operand.id, operands[i + 1]); break;
        case RowAction::Erase: form.change([id = operand.id](Transaction& tx) { eraseElement(tx, id); }); break;
        case RowAction::None: break;
        }
        ImGui::SetItemTooltip("%s", tr("properties.erase_operand"));
        form.startGrid();
        operandFields(form, operand.id, operand.as<OperandData>(), current == O::Loop);
        ImGui::PopID();
    }
    if ((several || operands.empty()) &&
        ImGui::Button((std::string(tr("properties.add_operand")) + "###add").c_str()))
        form.change([id = e.id](Transaction& tx) { tx.create(K::InteractionOperand, id); });
    ImGui::PopID();
    form.startGrid();
}

// --- All kinds ---------------------------------------------------------------

// Comment and Generalization are no NamedElement (7.8.2, 9.9.7). An occurrence
// is shown by its message, and a message by its operation or signal.
bool hasName(K kind) {
    switch (kind) {
    case K::Comment: case K::Generalization: case K::Message: case K::MessageOccurrence:
    case K::DestructionOccurrence: case K::ExecutionSpecification:
        return false;
    default:
        return true;
    }
}

void specificFields(Form& form, const Element& e) {
    if (isTypeKind(e.kind)) {
        classifierForm(form, e);
        return;
    }
    switch (e.kind) {
    case K::Package:
        if (e.owner) {
            visibilityField(form, e);
            packageField(form, e);
        }
        break;
    case K::Comment: commentForm(form, e); break;
    case K::Property: propertyForm(form, e); break;
    case K::Operation: operationForm(form, e); break;
    case K::Parameter: parameterForm(form, e); break;
    case K::Association: associationForm(form, e); break;
    case K::Generalization: case K::InterfaceRealization: case K::Dependency: case K::Include:
        endsInfo(form, e.as<RelationshipData>().source, e.as<RelationshipData>().target);
        break;
    case K::UseCase: useCaseForm(form, e); break;
    case K::Extend: extendForm(form, e); break;
    case K::StateMachine: case K::Activity: case K::Interaction: behaviorForm(form, e); break;
    case K::State: stateForm(form, e); break;
    case K::Pseudostate: pseudostateForm(form, e); break;
    case K::Transition: transitionForm(form, e); break;
    case K::Action: case K::CallOperationAction: actionForm(form, e); break;
    case K::ObjectNode: case K::ActivityParameterNode: objectNodeForm(form, e); break;
    case K::ActivityPartition:
        form.chooser("properties.represents",
                     elementChooser(form, e.id, e.as<PartitionData>().represents, &PartitionData::represents,
                                    {K::Class, K::Interface, K::Actor}));
        break;
    case K::ControlFlow: case K::ObjectFlow: flowForm(form, e); break;
    case K::Lifeline: lifelineForm(form, e); break;
    case K::Message: messageForm(form, e); break;
    case K::CombinedFragment: fragmentForm(form, e); break;
    case K::InteractionOperand: operandForm(form, e); break;
    case K::InteractionUse:
        form.chooser("properties.refers_to", elementChooser(form, e.id, e.as<InteractionUseData>().refersTo,
                                                            &InteractionUseData::refersTo, {K::Interaction}));
        break;
    default: break; // only the common fields
    }
}

} // namespace

void drawElementForm(Form& form, ElementId id) {
    const Element* e = form.project().find(id);
    if (!e)
        return;
    ImGui::PushID(std::to_string(id.value).c_str());
    form.startGrid();
    const auto* property = e->tryAs<PropertyData>();
    const bool isEnd = property && property->association; // has a role instead
    if (hasName(e->kind) && !isEnd)
        form.text("properties.name", e->kind == K::Lifeline ? lifelineName(id) : elementText(id, &Element::name));
    specificFields(form, *e);
    form.text("properties.stereotype", elementText(id, &Element::stereotype));
    TextField documentation = elementText(id, &Element::documentation);
    documentation.multiline = true;
    form.text("properties.documentation", documentation);
    ImGui::PopID();
}

void drawDiagramForm(Form& form, DiagramId id) {
    const Diagram* diagram = form.project().find(id);
    if (!diagram)
        return;
    ImGui::PushID(("diagram" + std::to_string(id.value)).c_str());
    form.startGrid();
    TextField name;
    name.read = [id](const Project& p) -> std::optional<std::string> {
        const Diagram* d = p.find(id);
        return d ? std::optional(d->name) : std::nullopt;
    };
    name.write = [id](Transaction& tx, const std::string& text, const TypeAnswers&) { tx.edit(id).name = text; };
    form.text("properties.name", name);
    const Element* shown = form.project().find(diagram->context);
    form.info("properties.shows", shown ? displayName(form.project(), shown->id) : std::string());
    ImGui::PopID();
}

} // namespace kuml
