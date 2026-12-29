#pragma once

// Questions about activities and the conversion of their elements, shared by the
// rules and the activity diagram. Models may be damaged: ids can be missing or
// belong to other kinds of elements.

#include "core/command/transaction.h"
#include "validate/rules/common/references.h"

#include <algorithm>
#include <map>
#include <string>
#include <type_traits>
#include <vector>

namespace kuml::activity {

inline bool isObjectNode(const Element* element) {
    return element && (element->kind == ElementKind::ObjectNode || element->kind == ElementKind::ActivityParameterNode);
}

inline bool isAction(const Element* element) {
    return element && (element->kind == ElementKind::Action || element->kind == ElementKind::CallOperationAction);
}

inline bool isFinal(const Element* element) {
    return element && (element->kind == ElementKind::ActivityFinalNode || element->kind == ElementKind::FlowFinalNode);
}

inline bool isControlNode(const Element* element) {
    if (!element)
        return false;
    switch (element->kind) {
    case ElementKind::InitialNode: case ElementKind::ActivityFinalNode: case ElementKind::FlowFinalNode:
    case ElementKind::DecisionNode: case ElementKind::MergeNode: case ElementKind::ForkNode: case ElementKind::JoinNode:
        return true;
    default:
        return false;
    }
}

// What a flow can connect (15.2.3.2).
inline bool isActivityNode(const Element* element) {
    return isAction(element) || isObjectNode(element) || isControlNode(element);
}

// The nearest activity around the element, or the element itself.
inline ElementId activityOf(const Project& project, ElementId id) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (e->kind == ElementKind::Activity)
            return e->id;
    return {};
}

inline const ActivityEdgeData* flowOf(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element ? element->tryAs<ActivityEdgeData>() : nullptr;
}

// The flows at every node.
struct Flows {
    using Ids = std::vector<ElementId>;
    std::map<ElementId, Ids> incoming, outgoing;

    explicit Flows(const Project& project) {
        for (const auto& [id, element] : project.elements())
            if (const auto* flow = element.tryAs<ActivityEdgeData>()) {
                outgoing[flow->source].push_back(id);
                incoming[flow->target].push_back(id);
            }
    }
    const Ids& into(ElementId node) const { return at(incoming, node); }
    const Ids& from(ElementId node) const { return at(outgoing, node); }

private:
    static const Ids& at(const std::map<ElementId, Ids>& side, ElementId node) {
        static const Ids none;
        const auto it = side.find(node);
        return it == side.end() ? none : it->second;
    }
};

// The kind of an element cannot be changed. This puts a new element of the other
// kind in its place, which takes over its texts, data, references and views.
inline ElementId replaceKind(Transaction& tx, ElementId id, ElementKind kind) {
    const Project& project = tx.project();
    const Element old = project.get(id);
    const auto& siblings = project.get(old.owner).children;
    const auto index = static_cast<std::size_t>(std::find(siblings.begin(), siblings.end(), id) - siblings.begin());
    Element& created = tx.create(kind, old.owner, old.name, index);
    const ElementId replacement = created.id;
    created.visibility = old.visibility;
    created.stereotype = old.stereotype;
    created.documentation = old.documentation;
    if (created.data.index() == old.data.index())
        created.data = old.data;
    for (const ElementId child : old.children)
        tx.move(child, replacement);

    std::vector<ElementId> referring;
    for (const auto& [other, element] : project.elements()) {
        bool found = false;
        forEachReference(element.data, [&](const char*, const auto& field) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(field)>, ElementId>)
                found = found || field == id;
            else
                found = found || std::find(field.begin(), field.end(), id) != field.end();
        });
        if (found)
            referring.push_back(other);
    }
    for (const ElementId other : referring)
        forEachReference(tx.edit(other).data, [&](const char*, auto& field) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(field)>, ElementId>) {
                if (field == id)
                    field = replacement;
            } else {
                std::replace(field.begin(), field.end(), id, replacement);
            }
        });

    std::vector<DiagramId> showing;
    for (const auto& [diagramId, diagram] : project.diagrams()) {
        const auto shows = [&](const auto& view) { return view.second.element == id; };
        if (std::any_of(diagram.nodes.begin(), diagram.nodes.end(), shows) ||
            std::any_of(diagram.edges.begin(), diagram.edges.end(), shows))
            showing.push_back(diagramId);
    }
    for (const DiagramId diagramId : showing) {
        Diagram& diagram = tx.edit(diagramId);
        for (auto& [view, node] : diagram.nodes)
            if (node.element == id)
                node.element = replacement;
        for (auto& [view, edge] : diagram.edges)
            if (edge.element == id)
                edge.element = replacement;
    }
    tx.eraseSubtree(id);
    return replacement;
}

} // namespace kuml::activity
