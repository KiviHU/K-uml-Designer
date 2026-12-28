#include "core/query/query.h"

#include "core/model/fields.h"
#include "core/query/hierarchy.h"

#include <algorithm>
#include <initializer_list>
#include <string_view>
#include <utility>

namespace kuml {

// --- Classes and operations --------------------------------------------------

std::vector<ElementId> directGenerals(const Project& project, ElementId classifier) {
    return Hierarchy(project).directGenerals(classifier);
}

std::vector<ElementId> allGenerals(const Project& project, ElementId classifier) {
    return Hierarchy(project).allGenerals(classifier);
}

namespace {

bool contains(const std::vector<ElementId>& ids, ElementId id) {
    return std::ranges::find(ids, id) != ids.end();
}

// Two operations override each other if name and parameters agree. The return
// type is left out, as overriding may specialise it.
struct Signature {
    std::string name;
    std::vector<std::pair<ElementId, ParameterDirection>> parameters;
    friend bool operator==(const Signature&, const Signature&) = default;
};

Signature signatureOf(const Project& project, const Element& operation) {
    Signature signature{operation.name, {}};
    for (const ElementId id : operation.children) {
        const Element* child = project.find(id);
        const auto* parameter = child ? child->tryAs<ParameterData>() : nullptr;
        if (parameter && parameter->direction != ParameterDirection::Return)
            signature.parameters.emplace_back(parameter->type, parameter->direction);
    }
    return signature;
}

ElementId nearestPackage(const Project& project, ElementId id) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (e->kind == ElementKind::Package)
            return e->id;
    return {};
}

} // namespace

std::vector<ElementId> accessibleOperations(const Project& project, ElementId sender, ElementId receiver) {
    if (!project.find(receiver))
        return {};
    const Hierarchy hierarchy(project);

    // Every candidate, most specific class first and interfaces last.
    struct Candidate {
        const Element* operation;
        std::size_t level; // index into `owners`
        Signature signature;
    };
    std::vector<ElementId> owners = hierarchy.allSupertypes(receiver);
    owners.insert(owners.begin(), receiver);
    std::vector<std::vector<ElementId>> supertypes;
    std::vector<Candidate> candidates;
    for (std::size_t level = 0; level < owners.size(); ++level) {
        supertypes.push_back(hierarchy.allSupertypes(owners[level]));
        for (const ElementId id : project.get(owners[level]).children) {
            const Element* child = project.find(id);
            if (child && child->kind == ElementKind::Operation)
                candidates.push_back({child, level, signatureOf(project, *child)});
        }
    }

    // In a generalization cycle both owners are above each other; the one nearer
    // to the receiver wins then.
    const auto overrides = [&](const Candidate& a, const Candidate& b) {
        return a.level != b.level && a.signature == b.signature &&
               contains(supertypes[a.level], owners[b.level]) &&
               (a.level < b.level || !contains(supertypes[b.level], owners[a.level]));
    };
    const std::vector<ElementId> senderGenerals = hierarchy.allGenerals(sender);
    const ElementId senderPackage = nearestPackage(project, sender);
    const auto visible = [&](const Candidate& c) {
        const ElementId owner = owners[c.level];
        switch (c.operation->visibility) {
        case Visibility::Public: return true;
        case Visibility::Package: return senderPackage && senderPackage == nearestPackage(project, owner);
        case Visibility::Protected: return sender == owner || contains(senderGenerals, owner);
        case Visibility::Private: return sender == owner;
        }
        return false;
    };

    // Overriding is resolved before visibility, so that a private override does
    // not uncover the public operation it replaces.
    std::vector<const Candidate*> accessible;
    for (const Candidate& c : candidates) {
        if (!visible(c) || std::ranges::any_of(candidates, [&](const Candidate& o) { return overrides(o, c); }))
            continue;
        // Unrelated parents can declare the same operation, for example a
        // superclass and an interface. The receiver has only one of them.
        const bool listed = std::ranges::any_of(accessible, [&](const Candidate* other) {
            return other->level != c.level && other->signature == c.signature;
        });
        if (!listed)
            accessible.push_back(&c);
    }
    std::vector<ElementId> result;
    for (const Candidate* c : accessible)
        result.push_back(c->operation->id);
    return result;
}

ElementId lifelineClass(const Project& project, ElementId lifeline) {
    const Element* line = project.find(lifeline);
    const auto* data = line ? line->tryAs<LifelineData>() : nullptr;
    const Element* part = data ? project.find(data->represents) : nullptr;
    const auto* property = part ? part->tryAs<PropertyData>() : nullptr;
    return property && project.find(property->type) ? property->type : ElementId{};
}

// --- Usages ------------------------------------------------------------------

Usages findUsages(const Project& project, ElementId element) {
    Usages usages;
    if (!element)
        return usages;
    for (const auto& [id, other] : project.elements()) {
        bool refers = false;
        visitReferences(other, [&](const char*, ElementId target) { refers |= target == element; });
        if (refers)
            usages.elements.push_back(id);
    }
    const auto shows = [&](const auto& entry) { return entry.second.element == element; };
    for (const auto& [id, diagram] : project.diagrams())
        if (diagram.context == element || std::ranges::any_of(diagram.nodes, shows) ||
            std::ranges::any_of(diagram.edges, shows))
            usages.diagrams.push_back(id);
    return usages;
}

// --- UML text ----------------------------------------------------------------

namespace {

const char* visibilitySymbol(Visibility visibility) {
    switch (visibility) {
    case Visibility::Public: return "+";
    case Visibility::Private: return "-";
    case Visibility::Protected: return "#";
    case Visibility::Package: return "~";
    }
    return "+";
}

std::string nameOf(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element ? element->name : std::string{};
}

std::string join(const std::vector<std::string>& parts, std::string_view separator) {
    std::string text;
    for (const std::string& part : parts) {
        if (!text.empty())
            text += separator;
        text += part;
    }
    return text;
}

// Appends with a space between, unless one side is empty.
void append(std::string& text, const std::string& more) {
    if (!text.empty() && !more.empty())
        text += ' ';
    text += more;
}

// ": Type[0..1]", or as much of it as is known.
std::string typeText(const Project& project, ElementId type, const std::optional<Multiplicity>& multiplicity) {
    std::string text = nameOf(project, type);
    if (multiplicity)
        text += '[' + toUmlText(*multiplicity) + ']';
    return text.empty() ? text : ": " + text;
}

// 9.5.4
std::string propertyText(const Project& project, const Element& element) {
    const auto& p = element.as<PropertyData>();
    std::string text = visibilitySymbol(element.visibility);
    append(text, (p.isDerived ? "/" : "") + element.name);
    append(text, typeText(project, p.type, p.multiplicity));
    if (!p.defaultValue.empty())
        append(text, "= " + p.defaultValue);
    std::vector<std::string> modifiers;
    if (p.isReadOnly)
        modifiers.emplace_back("readOnly");
    if (p.isOrdered)
        modifiers.emplace_back("ordered");
    if (!p.isUnique)
        modifiers.emplace_back("nonunique");
    if (!modifiers.empty())
        append(text, '{' + join(modifiers, ", ") + '}');
    return text;
}

// 9.4.4
std::string parameterText(const Project& project, const Element& element) {
    const auto& p = element.as<ParameterData>();
    std::string text;
    if (p.direction == ParameterDirection::Out)
        text = "out";
    else if (p.direction == ParameterDirection::InOut)
        text = "inout";
    append(text, element.name);
    append(text, typeText(project, p.type, p.multiplicity));
    if (!p.defaultValue.empty())
        append(text, "= " + p.defaultValue);
    return text;
}

// 9.6.4
std::string operationText(const Project& project, const Element& element) {
    std::vector<std::string> parameters;
    std::string result;
    for (const ElementId id : element.children) {
        const Element* child = project.find(id);
        const auto* p = child ? child->tryAs<ParameterData>() : nullptr;
        if (!p)
            continue;
        if (p->direction == ParameterDirection::Return)
            result = typeText(project, p->type, p->multiplicity);
        else
            parameters.push_back(parameterText(project, *child));
    }
    std::string text = visibilitySymbol(element.visibility);
    append(text, element.name + '(' + join(parameters, ", ") + ')');
    append(text, result);
    if (element.as<OperationData>().isQuery)
        append(text, "{query}");
    return text;
}

// The keyword, unless the user has already typed one of the allowed ones.
std::string withKeyword(const std::string& expression, std::initializer_list<std::string_view> keywords) {
    if (expression.empty())
        return {};
    for (const std::string_view keyword : keywords)
        if (expression.starts_with(keyword) && expression.substr(keyword.size()).starts_with(' '))
            return expression;
    return std::string(*keywords.begin()) + ' ' + expression;
}

// 13.3.4
std::string triggerText(const Project& project, const Trigger& trigger) {
    switch (trigger.kind) {
    case TriggerKind::Call: case TriggerKind::Signal: return nameOf(project, trigger.event);
    case TriggerKind::Change: return withKeyword(trigger.expression, {"when"});
    case TriggerKind::Time: return withKeyword(trigger.expression, {"after", "at"});
    case TriggerKind::Any: return "all";
    }
    return {};
}

std::string guardText(const std::string& guard) { return guard.empty() ? guard : '[' + guard + ']'; }

// 14.2.4.8
std::string transitionText(const Project& project, const TransitionData& t) {
    std::vector<std::string> triggers;
    for (const Trigger& trigger : t.triggers)
        if (std::string text = triggerText(project, trigger); !text.empty())
            triggers.push_back(std::move(text));
    std::string text = join(triggers, ", ");
    append(text, guardText(t.guard));
    if (!t.effect.empty())
        append(text, "/ " + t.effect);
    return text;
}

// 17.4.4. The name is that of the signature, if there is one.
std::string messageText(const Project& project, const Element& element) {
    const auto& m = element.as<MessageData>();
    std::string text = nameOf(project, m.signature);
    if (text.empty())
        text = element.name;
    const bool call = m.sort == MessageSort::SynchCall || m.sort == MessageSort::AsynchCall;
    if (!m.arguments.empty() || (call && !text.empty()))
        text += '(' + join(m.arguments, ", ") + ')';
    return text;
}

// 17.3.4.1
std::string lifelineText(const Project& project, const Element& element) {
    const auto& line = element.as<LifelineData>();
    std::string text = element.name.empty() ? nameOf(project, line.represents) : element.name;
    if (!line.selector.empty())
        text += '[' + line.selector + ']';
    append(text, typeText(project, lifelineClass(project, element.id), {}));
    return text;
}

} // namespace

std::string toUmlText(const Multiplicity& multiplicity) {
    const std::string upper = multiplicity.upper ? std::to_string(*multiplicity.upper) : "*";
    if (multiplicity.upper ? *multiplicity.upper == multiplicity.lower : multiplicity.lower == 0)
        return upper;
    return std::to_string(multiplicity.lower) + ".." + upper;
}

std::string toUmlText(const Project& project, ElementId id) {
    using K = ElementKind;
    const Element* element = project.find(id);
    if (!element)
        return {};
    switch (element->kind) {
    case K::Property: return propertyText(project, *element);
    case K::Parameter: return parameterText(project, *element);
    case K::Operation: return operationText(project, *element);
    case K::Transition: return transitionText(project, element->as<TransitionData>());
    case K::Message: return messageText(project, *element);
    case K::Lifeline: return lifelineText(project, *element);
    case K::Comment: return element->as<CommentData>().body;
    case K::InteractionOperand: return guardText(element->as<OperandData>().guard);
    case K::ObjectNode: case K::ActivityParameterNode: {
        std::string text = element->name;
        append(text, typeText(project, element->as<ObjectNodeData>().type, {}));
        return text;
    }
    case K::ControlFlow: case K::ObjectFlow: { // 15.2.4
        const auto& flow = element->as<ActivityEdgeData>();
        std::string text = guardText(flow.guard);
        if (!flow.weight.empty())
            append(text, "{weight=" + flow.weight + '}');
        return text;
    }
    default: return element->name;
    }
}

std::string qualifiedName(const Project& project, ElementId id) {
    std::string text;
    for (const Element* e = project.find(id); e && e->owner; e = project.find(e->owner)) {
        if (e->name.empty())
            continue;
        text = text.empty() ? e->name : e->name + "::" + text;
    }
    return text;
}

} // namespace kuml
