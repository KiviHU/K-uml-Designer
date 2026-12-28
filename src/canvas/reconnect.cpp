#include "canvas/reconnect.h"

namespace kuml {

namespace {

// The field that holds this end, for the kinds that store both ends themselves.
template <class Data>
bool setEnd(Element& element, EdgeSide side, ElementId value) {
    if (auto* data = std::get_if<Data>(&element.data)) {
        (side == EdgeSide::Source ? data->source : data->target) = value;
        return true;
    }
    return false;
}

bool reconnectAssociation(Transaction& tx, const AssociationData& data, EdgeSide side, ElementId from,
                          ElementId to) {
    const ElementId end = data.memberEnds[side == EdgeSide::Source ? 0 : 1];
    const ElementId opposite = data.memberEnds[side == EdgeSide::Source ? 1 : 0];
    const Project& project = tx.project();
    if (!project.find(end) || !project.get(end).tryAs<PropertyData>())
        return false;
    tx.edit(end).as<PropertyData>().type = to;
    // An end may be owned by the classifier at the opposite end; if that was the
    // one we leave, the property moves along (11.5).
    if (const Element* property = project.find(opposite); property && property->owner == from)
        tx.move(opposite, to);
    return true;
}

bool reconnectMessage(Transaction& tx, const MessageData& data, EdgeSide side, ElementId to) {
    const ElementId event = side == EdgeSide::Source ? data.sendEvent : data.receiveEvent;
    const Element* occurrence = tx.project().find(event);
    if (!occurrence || !occurrence->tryAs<OccurrenceData>())
        return false;
    tx.edit(event).as<OccurrenceData>().covered = to;
    return true;
}

} // namespace

bool reconnect(Transaction& tx, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) {
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    const auto edgeIt = views.edges.find(edge);
    const auto nodeIt = views.nodes.find(node);
    if (edgeIt == views.edges.end() || nodeIt == views.nodes.end())
        return false;
    const ElementId id = edgeIt->second.element;
    const Element* element = project.find(id);
    if (!element)
        return false;
    const ElementId to = nodeIt->second.element;
    const auto oldNode = views.nodes.find(side == EdgeSide::Source ? edgeIt->second.source : edgeIt->second.target);
    const ElementId from = oldNode == views.nodes.end() ? ElementId{} : oldNode->second.element;

    bool changed = false;
    if (const auto* association = element->tryAs<AssociationData>()) {
        const AssociationData data = *association;
        changed = reconnectAssociation(tx, data, side, from, to);
    } else if (const auto* message = element->tryAs<MessageData>()) {
        const MessageData data = *message;
        changed = reconnectMessage(tx, data, side, to);
    } else if (element->tryAs<RelationshipData>() || element->tryAs<ExtendData>() ||
               element->tryAs<TransitionData>() || element->tryAs<ActivityEdgeData>()) {
        Element& e = tx.edit(id);
        changed = setEnd<RelationshipData>(e, side, to) || setEnd<ExtendData>(e, side, to) ||
                  setEnd<TransitionData>(e, side, to) || setEnd<ActivityEdgeData>(e, side, to);
        // Generalization, Include and Extend can be owned by their source.
        if (side == EdgeSide::Source && from && e.owner == from)
            tx.move(id, to);
    }
    if (!changed)
        return false;
    EdgeView& view = tx.edit(diagram).edges.at(edge);
    (side == EdgeSide::Source ? view.source : view.target) = node;
    return true;
}

bool canReconnect(Project& project, const DiagramType& type, DiagramId diagram, ViewId edge, EdgeSide side,
                  ViewId node) {
    const Diagram& views = project.get(diagram);
    const auto it = views.edges.find(edge);
    if (it == views.edges.end() || !views.nodes.contains(node))
        return false;
    const EdgeView view = it->second;
    const Element* element = project.find(view.element);
    if (!element || !isRelationship(element->kind))
        return false;
    const ElementKind kind = element->kind;
    const ViewId source = side == EdgeSide::Source ? node : view.source;
    const ViewId target = side == EdgeSide::Target ? node : view.target;
    if (!views.nodes.contains(source) || !views.nodes.contains(target))
        return false;

    for (const Tool& tool : type.tools()) {
        if (!tool.isEdge)
            continue;
        Transaction trial(project); // never committed
        trial.edit(diagram).edges.erase(edge);
        trial.eraseSubtree(view.element);
        const auto& nodes = project.get(diagram).nodes;
        const EdgeRequest request{tool.id, source, target, nodes.at(source).bounds.center(),
                                  nodes.at(target).bounds.center()};
        if (!type.canConnect(project, project.get(diagram), request))
            continue;
        const ViewId created = type.createEdge(trial, diagram, request);
        const auto& edges = project.get(diagram).edges;
        const auto createdIt = edges.find(created);
        if (createdIt == edges.end())
            continue;
        const Element* same = project.find(createdIt->second.element);
        if (same && same->kind == kind)
            return true;
    }
    return false;
}

bool DiagramType::canReconnect(Project& project, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) const {
    return kuml::canReconnect(project, *this, diagram, edge, side, node);
}

bool DiagramType::reconnect(Transaction& tx, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) const {
    return kuml::reconnect(tx, diagram, edge, side, node);
}

} // namespace kuml
