#include "canvas/node_bounds.h"
#include "core/command/model_edits.h"
#include "diagrams/class/class_diagram.h"
#include "diagrams/usecase/usecase_diagram.h"
#include "diagrams/usecase/usecase_model.h"
#include "i18n/translator.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

namespace kuml {

using namespace usecase;

namespace {

using K = ElementKind;

// The boundary is made to put something in.
constexpr Vec2 kBoundarySize{320.0f, 260.0f};

struct NodeTool {
    const char* id;
    const char* labelKey;
    K kind;
    const char* nameKey;
};
constexpr NodeTool kNodeTools[] = {
    {"usecase.actor", "element.Actor", K::Actor, "diagram_usecase.default.actor"},
    {"usecase.usecase", "element.UseCase", K::UseCase, "diagram_usecase.default.usecase"},
    {"usecase.subject", "diagram_usecase.tool.subject", K::Class, "diagram_usecase.default.subject"},
};

struct EdgeTool {
    const char* id;
    const char* labelKey;
    K kind;
};
constexpr EdgeTool kEdgeTools[] = {
    {"usecase.association", "element.Association", K::Association},
    {"usecase.include", "element.Include", K::Include},
    {"usecase.extend", "element.Extend", K::Extend},
    {"usecase.generalization", "element.Generalization", K::Generalization},
};

const EdgeTool* findEdgeTool(const std::string& id) {
    const auto* it = std::ranges::find_if(kEdgeTools, [&](const EdgeTool& tool) { return id == tool.id; });
    return it == std::ranges::end(kEdgeTools) ? nullptr : it;
}

bool isLeaf(const Element& element) {
    const auto* classifier = element.tryAs<ClassifierData>();
    return classifier && classifier->isLeaf;
}

bool isInside(const Rect& outer, const Rect& inner) {
    return outer.contains(inner.min()) && outer.contains(inner.max());
}

} // namespace

std::vector<Tool> UseCaseDiagramType::tools() const {
    std::vector<Tool> tools;
    for (const NodeTool& tool : kNodeTools)
        tools.push_back({tool.id, tool.labelKey, false});
    for (const EdgeTool& tool : kEdgeTools)
        tools.push_back({tool.id, tool.labelKey, true});
    return tools;
}

// --- Nodes -------------------------------------------------------------------

ViewId UseCaseDiagramType::createNode(Transaction& tx, DiagramId diagram, const std::string& toolId, Vec2 position,
                                      ViewId parent) const {
    const auto* tool = std::ranges::find_if(kNodeTools, [&](const NodeTool& t) { return toolId == t.id; });
    if (tool == std::ranges::end(kNodeTools))
        return {};
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    const NodeView* boundary = findBoundary(project, views, parent);
    const ElementId subject = boundary ? boundary->element : ElementId{};

    const ElementId owner = nearestPackage(project, views.context);
    const ElementId element = tx.create(tool->kind, owner, freeChildName(project, owner, tr(tool->nameKey))).id;
    NodeView& view = tx.addNode(diagram, element, {position, {}});
    view.bounds.size = tool->kind == K::Class ? kBoundarySize : describe(project, view).minSize;
    const ViewId created = view.id;
    const Rect bounds = view.bounds;

    if (tool->kind == K::UseCase && boundary) {
        view.parent = parent;
        addSubject(tx, element, subject);
    } else if (tool->kind == K::Actor && boundary) {
        moveBeside(tx, diagram, *this, created, parent);
    } else if (tool->kind == K::Class) {
        // Drawn around use cases that are not in another boundary yet.
        for (auto& [id, node] : tx.edit(diagram).nodes)
            if (!node.parent && findKind(project, node.element, K::UseCase) && isInside(bounds, node.bounds)) {
                node.parent = created;
                addSubject(tx, node.element, element);
            }
    }
    return created;
}

ViewId UseCaseDiagramType::dropElement(Transaction& tx, DiagramId diagram, ElementId id, Vec2 position) const {
    const Project& project = tx.project();
    const Element* element = project.find(id);
    if (!element)
        return {};
    const Diagram& views = project.get(diagram);

    if (isRelationship(element->kind)) { // needs both nodes
        const auto ends = lineEnds(project, *element);
        if (!ends)
            return {};
        for (const auto& [view, edge] : views.edges)
            if (edge.element == id)
                return view;
        const NodeView* source = firstNodeOf(views, ends->first);
        const NodeView* target = firstNodeOf(views, ends->second);
        return source && target ? tx.addEdge(diagram, id, source->id, target->id).id : ViewId{};
    }
    const K kind = element->kind;
    if (kind != K::Actor && kind != K::UseCase && kind != K::Comment && !isSubjectKind(kind))
        return {};

    const NodeView* outer = boundaryAt(project, views, position);
    const ViewId boundary = outer ? outer->id : ViewId{};
    const ElementId subject = outer ? outer->element : ElementId{};
    if (const NodeView* shown = firstNodeOf(views, id)) {
        // A use case may be shown once in every boundary (18.1.4).
        const bool elsewhere = kind == K::UseCase && boundary &&
                               std::ranges::all_of(views.nodes, [&](const auto& entry) {
                                   const NodeView& node = entry.second;
                                   return node.element != id || (node.parent && node.parent != boundary);
                               });
        if (!elsewhere)
            return shown->id; // the canvas selects it
    }

    NodeView& view = tx.addNode(diagram, id, {position, {}});
    view.bounds.size = isSubjectKind(kind) ? kBoundarySize : describe(project, view).minSize;
    const ViewId created = view.id;
    const Rect bounds = view.bounds;
    if (kind == K::UseCase && boundary) {
        view.parent = boundary;
        addSubject(tx, id, subject);
    } else if (kind == K::Actor && boundary) {
        moveBeside(tx, diagram, *this, created, boundary);
    } else if (isSubjectKind(kind)) {
        // Showing a class does not change the model, so only its own use cases.
        for (auto& [other, node] : tx.edit(diagram).nodes)
            if (!node.parent && hasSubject(project, node.element, id) && isInside(bounds, node.bounds))
                node.parent = created;
    }
    drawMissingLines(tx, diagram, created);
    return created;
}

bool UseCaseDiagramType::reparent(Transaction& tx, DiagramId diagram, ViewId node, ViewId parent) const {
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    const NodeView* view = findNode(views, node);
    const Element* element = elementOf(project, view);
    const NodeView* inner = findBoundary(project, views, parent);
    if (!element || (parent && !inner))
        return false;
    if (element->kind == K::Actor && inner) {
        moveBeside(tx, diagram, *this, node, parent);
        return true;
    }
    if (element->kind != K::UseCase)
        return false;
    const ElementId useCase = element->id;
    const ElementId subject = inner ? inner->element : ElementId{};
    if (view->parent == parent && (!inner || hasSubject(project, useCase, subject)))
        return false;

    const NodeView* outer = findBoundary(project, views, view->parent);
    const ElementId lost = outer ? outer->element : ElementId{};
    tx.edit(diagram).nodes.at(node).parent = parent;
    if (inner)
        addSubject(tx, useCase, subject);
    if (lost && lost != subject) {
        removeSubject(tx, useCase, lost);
        // It may be drawn inside the old subject elsewhere, too.
        std::vector<DiagramId> others;
        for (const auto& [id, other] : project.diagrams())
            if (other.kind == DiagramKind::UseCase && firstNodeOf(other, useCase))
                others.push_back(id);
        for (const DiagramId id : others)
            tidyNesting(tx, id, *this);
    }
    return true;
}

void UseCaseDiagramType::normalize(Transaction& tx, DiagramId diagram) const {
    ClassDiagramType().normalize(tx, diagram); // the lines of comments
    tidyNesting(tx, diagram, *this);
    tidyLines(tx, diagram);
}

// --- Lines -------------------------------------------------------------------

bool UseCaseDiagramType::canConnect(const Project& project, const Diagram& diagram,
                                    const EdgeRequest& request) const {
    const EdgeTool* tool = findEdgeTool(request.toolId);
    const Element* source = elementOf(project, findNode(diagram, request.source));
    const Element* target = elementOf(project, findNode(diagram, request.target));
    if (!tool || !source || !target || source->id == target->id)
        return false;
    const bool useCases = source->kind == K::UseCase && target->kind == K::UseCase;
    switch (tool->kind) {
    case K::Association:
        return (source->kind == K::Actor && target->kind == K::UseCase) ||
               (source->kind == K::UseCase && target->kind == K::Actor);
    case K::Extend: // several are possible, each with its own condition
        return useCases;
    case K::Include: case K::Generalization:
        if (!useCases && (tool->kind == K::Include || source->kind != K::Actor || target->kind != K::Actor))
            return false;
        // Drawing a line that exists, but is not shown here, only shows it.
        if (hasLink(project, tool->kind, source->id, target->id))
            return static_cast<bool>(hiddenLink(project, diagram, tool->kind, source->id, target->id));
        return !isLeaf(*target) && !reaches(project, tool->kind, target->id, source->id);
    default:
        return false;
    }
}

ViewId UseCaseDiagramType::createEdge(Transaction& tx, DiagramId diagram, const EdgeRequest& request) const {
    const Project& project = tx.project();
    if (!canConnect(project, project.get(diagram), request))
        return {};
    const K kind = findEdgeTool(request.toolId)->kind;
    const ElementId source = findNode(project.get(diagram), request.source)->element;
    const ElementId target = findNode(project.get(diagram), request.target)->element;
    if (const ElementId hidden = hiddenLink(project, project.get(diagram), kind, source, target)) {
        const bool reversed = lineEnds(project, project.get(hidden))->first != source;
        return tx.addEdge(diagram, hidden, reversed ? request.target : request.source,
                          reversed ? request.source : request.target)
            .id;
    }
    ElementId element;
    if (kind == K::Association) {
        element = createAssociation(tx, nearestPackage(project, source), source, target);
    } else { // the others belong to their source (18.2.2, 18.2.4, 9.9.7)
        Element& created = tx.create(kind, source);
        element = created.id;
        if (auto* extend = std::get_if<ExtendData>(&created.data)) {
            extend->source = source;
            extend->target = target;
            adaptExtensionPoints(tx, element);
        } else {
            created.as<RelationshipData>() = {source, target};
        }
    }
    return tx.addEdge(diagram, element, request.source, request.target).id;
}

bool UseCaseDiagramType::canReconnect(Project& project, DiagramId diagram, ViewId edge, EdgeSide side,
                                      ViewId node) const {
    const Diagram& views = project.get(diagram);
    const auto it = views.edges.find(edge);
    if (it == views.edges.end())
        return false;
    const Element* from = elementOf(project, findNode(views, side == EdgeSide::Source ? node : it->second.source));
    const Element* to = elementOf(project, findNode(views, side == EdgeSide::Target ? node : it->second.target));
    if (!from || !to)
        return false;
    if (!it->second.element) // a comment line keeps its direction
        return from->kind == K::Comment && from->id != to->id && !isAnnotated(project, from->id, to->id);
    // createEdge() would show an existing line instead of making a second one.
    const Element* element = project.find(it->second.element);
    if (element && (element->kind == K::Include || element->kind == K::Generalization) &&
        hasLink(project, element->kind, from->id, to->id, element->id))
        return false;
    return DiagramType::canReconnect(project, diagram, edge, side, node);
}

bool UseCaseDiagramType::reconnect(Transaction& tx, DiagramId diagram, ViewId edge, EdgeSide side,
                                   ViewId node) const {
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    const auto it = views.edges.find(edge);
    if (it == views.edges.end())
        return false;
    const ElementId element = it->second.element;
    if (!element)
        return ClassDiagramType().reconnect(tx, diagram, edge, side, node);
    if (!DiagramType::reconnect(tx, diagram, edge, side, node))
        return false;
    adaptExtensionPoints(tx, element);
    for (const DiagramId other : diagramsShowing(project, element))
        if (other != diagram)
            tidyLines(tx, other);
    return true;
}

} // namespace kuml
