#include "core/command/model_edits.h"

#include "core/model/fields.h"

#include <algorithm>
#include <array>
#include <concepts>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace kuml {

namespace {

using Ids = std::set<ElementId>;

void addSubtree(const Project& project, ElementId top, Ids& erased) {
    std::vector<ElementId> open{top};
    while (!open.empty()) {
        const Element* element = project.find(open.back());
        open.pop_back();
        if (element && erased.insert(element->id).second)
            open.insert(open.end(), element->children.begin(), element->children.end());
    }
}

ElementId enclosingInteraction(const Project& project, ElementId id) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (e->kind == ElementKind::Interaction)
            return e->id;
    return {};
}

// The Property behind a lifeline if it exists only for this lifeline. Lifelines
// in `erased` no longer count as other users.
ElementId hiddenProperty(const Project& project, const Element& lifeline, const Ids& erased = {}) {
    const ElementId id = lifeline.as<LifelineData>().represents;
    const Element* property = project.find(id);
    if (!property || property->kind != ElementKind::Property ||
        property->owner != enclosingInteraction(project, lifeline.id))
        return {};
    for (const auto& [otherId, other] : project.elements()) {
        const auto* line = other.tryAs<LifelineData>();
        if (line && otherId != lifeline.id && line->represents == id && !erased.contains(otherId))
            return {};
    }
    return id;
}

// A malformed file may list anything as an end, so this looks twice.
bool isEndOf(const Project& project, ElementId end, ElementId association) {
    const Element* property = project.find(end);
    const auto* data = property ? property->tryAs<PropertyData>() : nullptr;
    return data && (!data->association || data->association == association);
}

// Whether a remaining element cannot exist without one of the erased ones.
bool goesWith(const Project& project, const Element& element, const Ids& erased) {
    const auto gone = [&](ElementId id) { return erased.contains(id); };
    const auto missing = [&](ElementId id) { return !project.find(id) || gone(id); };
    switch (element.kind) {
    case ElementKind::Property:
        return gone(element.as<PropertyData>().association);
    case ElementKind::Association:
        return std::ranges::any_of(element.as<AssociationData>().memberEnds, [&](ElementId end) {
            const Element* property = project.find(end);
            const auto* data = property ? property->tryAs<PropertyData>() : nullptr;
            return gone(end) || (data && gone(data->type));
        });
    case ElementKind::Message: {
        const auto& m = element.as<MessageData>();
        return gone(m.sendEvent) || gone(m.receiveEvent);
    }
    case ElementKind::MessageOccurrence: {
        const auto& o = element.as<OccurrenceData>();
        return gone(o.covered) || gone(o.message);
    }
    case ElementKind::DestructionOccurrence: // may exist without a message (17.12.6)
        return gone(element.as<OccurrenceData>().covered);
    case ElementKind::ExecutionSpecification: {
        const auto& e = element.as<ExecutionData>();
        return gone(e.covered) ||
               ((gone(e.start) || gone(e.finish)) && missing(e.start) && missing(e.finish));
    }
    default:
        break;
    }
    if (const auto* d = element.tryAs<RelationshipData>())
        return gone(d->source) || gone(d->target);
    if (const auto* d = element.tryAs<ExtendData>())
        return gone(d->source) || gone(d->target);
    if (const auto* d = element.tryAs<TransitionData>())
        return gone(d->source) || gone(d->target);
    if (const auto* d = element.tryAs<ActivityEdgeData>())
        return gone(d->source) || gone(d->target);
    return false;
}

void clearReferences(ElementData& data, const Ids& erased) {
    const auto gone = [&](ElementId id) { return erased.contains(id); };
    std::visit(
        [&](auto& alternative) {
            visitFields(alternative, [&](const char*, auto& field) {
                using F = std::remove_cvref_t<decltype(field)>;
                if constexpr (std::same_as<F, ElementId>) {
                    if (gone(field))
                        field = {};
                } else if constexpr (std::same_as<F, std::vector<ElementId>>) {
                    std::erase_if(field, gone);
                } else if constexpr (std::same_as<F, std::array<ElementId, 2>>) {
                    std::ranges::replace_if(field, gone, ElementId{});
                } else if constexpr (std::same_as<F, std::vector<Trigger>>) {
                    std::erase_if(field, [&](const Trigger& t) { return gone(t.event); });
                }
            });
        },
        data);
}

bool isInside(const Project& project, ElementId id, ElementId ancestor) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (e->id == ancestor)
            return true;
    return false;
}

} // namespace

// --- Elements ----------------------------------------------------------------

std::set<ElementId> elementsErasedWith(const Project& project, const std::set<ElementId>& elements) {
    Ids erased;
    for (const ElementId id : elements)
        addSubtree(project, id, erased);

    // Each addition can drag in more: lifeline, occurrence, message, occurrence.
    for (std::size_t before = 0; before != erased.size();) {
        before = erased.size();
        for (const auto& [id, element] : project.elements()) {
            if (erased.contains(id)) {
                if (const auto* association = element.tryAs<AssociationData>())
                    for (const ElementId end : association->memberEnds) {
                        if (isEndOf(project, end, id))
                            addSubtree(project, end, erased);
                    }
                else if (element.kind == ElementKind::Lifeline)
                    addSubtree(project, hiddenProperty(project, element, erased), erased);
            } else if (goesWith(project, element, erased)) {
                addSubtree(project, id, erased);
            }
        }
    }
    return erased;
}

void eraseElements(Transaction& tx, const std::set<ElementId>& elements) {
    const Project& project = tx.project();
    if (elements.contains(project.root()))
        throw std::invalid_argument("the root package cannot be erased");
    const Ids erased = elementsErasedWith(project, elements);
    if (erased.empty())
        return;

    // Views first: which nested views go depends on the ownership of elements.
    std::vector<DiagramId> lostDiagrams;
    std::vector<std::pair<DiagramId, std::set<ViewId>>> lostViews;
    for (const auto& [id, diagram] : project.diagrams()) {
        if (erased.contains(diagram.context)) {
            lostDiagrams.push_back(id);
            continue;
        }
        std::set<ViewId> views;
        const auto collect = [&](const auto& map) {
            for (const auto& [viewId, view] : map)
                if (erased.contains(view.element))
                    views.insert(viewId);
        };
        collect(diagram.nodes);
        collect(diagram.edges);
        if (!views.empty())
            lostViews.emplace_back(id, std::move(views));
    }
    for (const auto& [diagram, views] : lostViews)
        eraseViews(tx, diagram, views);
    for (const DiagramId id : lostDiagrams)
        tx.erase(id);

    std::vector<ElementId> referring;
    for (const auto& [id, element] : project.elements()) {
        if (erased.contains(id))
            continue;
        bool refers = false;
        visitReferences(element, [&](const char*, ElementId target) { refers |= erased.contains(target); });
        if (refers)
            referring.push_back(id);
    }
    for (const ElementId id : referring)
        clearReferences(tx.edit(id).data, erased);

    for (const ElementId id : erased)
        if (project.find(id)) // not yet erased with its owner
            tx.eraseSubtree(id);
}

// --- Views -------------------------------------------------------------------

void eraseViews(Transaction& tx, DiagramId diagramId, const std::set<ViewId>& views) {
    const Project& project = tx.project();
    const Diagram* current = project.find(diagramId);
    if (!current)
        return;
    std::set<ViewId> erased;
    for (const ViewId id : views)
        if (current->nodes.contains(id) || current->edges.contains(id))
            erased.insert(id);
    if (erased.empty())
        return;

    for (std::size_t before = 0; before != erased.size();) {
        before = erased.size();
        for (const auto& [id, node] : current->nodes) {
            const auto parent = current->nodes.find(node.parent);
            if (parent != current->nodes.end() && erased.contains(node.parent) &&
                isInside(project, node.element, parent->second.element))
                erased.insert(id);
        }
        for (const auto& [id, edge] : current->edges)
            if (erased.contains(edge.source) || erased.contains(edge.target))
                erased.insert(id);
    }

    Diagram& diagram = tx.edit(diagramId);
    for (auto& [id, node] : diagram.nodes) {
        if (erased.contains(id))
            continue;
        std::set<ViewId> seen; // the enclosing nodes may form a cycle
        while (erased.contains(node.parent)) {
            const auto parent = diagram.nodes.find(node.parent);
            const bool usable = parent != diagram.nodes.end() && seen.insert(node.parent).second;
            node.parent = usable ? parent->second.parent : ViewId{};
        }
    }
    for (const ViewId id : erased) {
        diagram.nodes.erase(id);
        diagram.edges.erase(id);
    }
}

// --- Lifelines ---------------------------------------------------------------

namespace {

const Element& requireLifeline(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    if (!element || element->kind != ElementKind::Lifeline)
        throw std::invalid_argument("not a lifeline");
    return *element;
}

void requireClassifier(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    if (!element || !isClassifier(element->kind))
        throw std::invalid_argument("not a classifier");
}

} // namespace

void setLifelineClass(Transaction& tx, ElementId lifeline, ElementId classifier) {
    const Project& project = tx.project();
    const Element& line = requireLifeline(project, lifeline);
    requireClassifier(project, classifier);
    ElementId property = hiddenProperty(project, line);
    if (!property) {
        const ElementId interaction = enclosingInteraction(project, lifeline);
        if (!interaction)
            throw std::invalid_argument("the lifeline is not in an interaction");
        property = tx.create(ElementKind::Property, interaction, line.name).id;
        tx.edit(lifeline).as<LifelineData>().represents = property;
    }
    tx.edit(property).as<PropertyData>().type = classifier;
}

void clearLifelineClass(Transaction& tx, ElementId lifeline) {
    const ElementId property = hiddenProperty(tx.project(), requireLifeline(tx.project(), lifeline));
    if (property)
        tx.edit(property).as<PropertyData>().type = {};
    else
        tx.edit(lifeline).as<LifelineData>().represents = {};
}

// --- Associations ------------------------------------------------------------

ElementId createAssociation(Transaction& tx, ElementId owner, ElementId first, ElementId second,
                            std::string name) {
    requireClassifier(tx.project(), first);
    requireClassifier(tx.project(), second);
    const ElementId association = tx.create(ElementKind::Association, owner, std::move(name)).id;
    const auto end = [&](ElementId type) {
        Element& property = tx.create(ElementKind::Property, association);
        property.as<PropertyData>().type = type;
        property.as<PropertyData>().association = association;
        return property.id;
    };
    const ElementId firstEnd = end(first);
    const ElementId secondEnd = end(second);
    tx.edit(association).as<AssociationData>().memberEnds = {firstEnd, secondEnd};
    return association;
}

std::string freeChildName(const Project& project, ElementId owner, const std::string& base) {
    std::set<std::string> used;
    if (const Element* element = project.find(owner))
        for (const ElementId id : element->children)
            if (const Element* child = project.find(id))
                used.insert(child->name);
    std::string name = base;
    for (int i = 2; used.contains(name); ++i)
        name = base + std::to_string(i);
    return name;
}

DiagramId createDiagramFor(Transaction& tx, DiagramKind kind, ElementId place, const std::string& name) {
    const Project& project = tx.project();
    const auto nearest = [&](auto&& matches) {
        for (const Element* e = project.find(place); e; e = project.find(e->owner))
            if (matches(e->kind))
                return e->id;
        return ElementId{};
    };
    std::optional<ElementKind> behavior;
    switch (kind) {
    case DiagramKind::Class: case DiagramKind::UseCase: break;
    case DiagramKind::StateMachine: behavior = ElementKind::StateMachine; break;
    case DiagramKind::Activity: behavior = ElementKind::Activity; break;
    case DiagramKind::Sequence: behavior = ElementKind::Interaction; break;
    }
    ElementId context;
    if (!behavior) {
        context = nearest([](ElementKind k) { return k == ElementKind::Package; });
    } else if (context = nearest([&](ElementKind k) { return k == *behavior; }); !context) {
        const ElementId owner =
            nearest([](ElementKind k) { return k == ElementKind::Package || k == ElementKind::Class; });
        const bool ofClass = owner && project.get(owner).kind == ElementKind::Class;
        Element& created = tx.create(*behavior, owner ? owner : project.root(), name);
        if (ofClass)
            created.as<BehaviorData>().context = owner;
        context = created.id;
        if (kind == DiagramKind::StateMachine)
            tx.create(ElementKind::Region, context); // a state machine needs at least one
    }
    return tx.createDiagram(kind, context ? context : project.root(), name).id;
}

} // namespace kuml
