#include "diagrams/class/links.h"

#include <algorithm>
#include <set>

namespace kuml {

bool isClassBox(ElementKind kind) {
    using K = ElementKind;
    switch (kind) {
    case K::Class: case K::Interface: case K::DataType: case K::PrimitiveType: case K::Enumeration: case K::Signal:
        return true;
    default:
        return false;
    }
}

bool isClassNode(ElementKind kind) {
    return isClassBox(kind) || kind == ElementKind::Package || kind == ElementKind::Comment;
}

std::optional<std::pair<ElementId, ElementId>> endsOf(const Project& project, const Element& relationship) {
    switch (relationship.kind) {
    case ElementKind::Association: {
        const auto& ends = relationship.as<AssociationData>().memberEnds;
        const Element* first = project.find(ends[0]);
        const Element* second = project.find(ends[1]);
        const auto* source = first ? first->tryAs<PropertyData>() : nullptr;
        const auto* target = second ? second->tryAs<PropertyData>() : nullptr;
        if (!source || !target || !project.find(source->type) || !project.find(target->type))
            return std::nullopt;
        return std::pair{source->type, target->type};
    }
    case ElementKind::Generalization: case ElementKind::InterfaceRealization: case ElementKind::Dependency: {
        const auto& link = relationship.as<RelationshipData>();
        if (!project.find(link.source) || !project.find(link.target))
            return std::nullopt;
        return std::pair{link.source, link.target};
    }
    default:
        return std::nullopt;
    }
}

bool isAnnotated(const Project& project, ElementId comment, ElementId element) {
    const Element* note = project.find(comment);
    const auto* data = note ? note->tryAs<CommentData>() : nullptr;
    return data && std::ranges::find(data->annotatedElements, element) != data->annotatedElements.end();
}

const NodeView* findNode(const Diagram& diagram, ViewId id) {
    const auto it = diagram.nodes.find(id);
    return it == diagram.nodes.end() ? nullptr : &it->second;
}

const NodeView* firstNodeOf(const Diagram& diagram, ElementId element) {
    for (const auto& [id, node] : diagram.nodes)
        if (node.element == element)
            return &node;
    return nullptr;
}

bool isShown(const Diagram& diagram, ElementId relationship) {
    return std::ranges::any_of(diagram.edges, [&](const auto& entry) { return entry.second.element == relationship; });
}

bool isAnchorShown(const Diagram& diagram, ElementId comment, ElementId element) {
    return std::ranges::any_of(diagram.edges, [&](const auto& entry) {
        const NodeView* source = findNode(diagram, entry.second.source);
        const NodeView* target = findNode(diagram, entry.second.target);
        return !entry.second.element && source && target && source->element == comment && target->element == element;
    });
}

std::vector<MissingLine> missingLines(const Project& project, const Diagram& diagram, ViewId node) {
    std::vector<MissingLine> lines;
    const NodeView* view = findNode(diagram, node);
    const Element* element = view ? project.find(view->element) : nullptr;
    if (!element)
        return lines;

    std::set<ElementId> shown;
    for (const auto& [id, edge] : diagram.edges)
        shown.insert(edge.element);
    // An element may have several nodes; the given one is meant for its own.
    const auto nodeOf = [&](ElementId id) {
        const NodeView* found = id == element->id ? view : firstNodeOf(diagram, id);
        return found ? found->id : ViewId{};
    };
    for (const auto& [id, candidate] : project.elements()) {
        if (!isRelationship(candidate.kind) || shown.contains(id))
            continue;
        const auto ends = endsOf(project, candidate);
        if (!ends || (ends->first != element->id && ends->second != element->id))
            continue;
        const ViewId source = nodeOf(ends->first);
        const ViewId target = nodeOf(ends->second);
        if (source && target)
            lines.push_back({id, source, target});
    }

    const auto addAnchor = [&](const NodeView& comment, ElementId annotated, ViewId target) {
        if (target && target != comment.id && !isAnchorShown(diagram, comment.element, annotated))
            lines.push_back({{}, comment.id, target});
    };
    if (const auto* comment = element->tryAs<CommentData>()) {
        std::set<ElementId> seen; // a damaged file may list one twice
        for (const ElementId annotated : comment->annotatedElements)
            if (seen.insert(annotated).second)
                addAnchor(*view, annotated, nodeOf(annotated));
    }
    std::set<ElementId> comments;
    for (const auto& [id, other] : diagram.nodes)
        if (other.element != element->id && isAnnotated(project, other.element, element->id) &&
            comments.insert(other.element).second)
            addAnchor(other, element->id, node);
    return lines;
}

void showMissingLines(Transaction& tx, DiagramId diagram, ViewId node) {
    for (const MissingLine& line : missingLines(tx.project(), tx.project().get(diagram), node))
        tx.addEdge(diagram, line.element, line.source, line.target);
}

} // namespace kuml
