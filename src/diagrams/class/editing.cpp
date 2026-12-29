#include "core/command/model_edits.h"
#include "core/query/hierarchy.h"
#include "diagrams/class/class_diagram.h"
#include "diagrams/class/links.h"
#include "i18n/translator.h"
#include "validate/rules/class/class_edits.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

namespace {

using K = ElementKind;

struct NodeTool {
    const char* id;
    const char* labelKey;
    K kind;
    const char* nameKey; // the default name, for a comment its text
};
constexpr NodeTool kNodeTools[] = {
    {"class.class", "element.Class", K::Class, "diagram_class.default.class"},
    {"class.interface", "element.Interface", K::Interface, "diagram_class.default.interface"},
    {"class.enumeration", "element.Enumeration", K::Enumeration, "diagram_class.default.enumeration"},
    {"class.datatype", "element.DataType", K::DataType, "diagram_class.default.datatype"},
    {"class.signal", "element.Signal", K::Signal, "diagram_class.default.signal"},
    {"class.package", "element.Package", K::Package, "diagram_class.default.package"},
    {"class.comment", "element.Comment", K::Comment, "diagram_class.default.comment"},
};

// Comment stands for the line of a comment, which has no element.
struct EdgeTool {
    const char* id;
    const char* labelKey;
    K kind;
    Aggregation aggregation = Aggregation::None;
};
constexpr EdgeTool kEdgeTools[] = {
    {"class.association", "element.Association", K::Association},
    {"class.aggregation", "diagram_class.tool.aggregation", K::Association, Aggregation::Shared},
    {"class.composition", "diagram_class.tool.composition", K::Association, Aggregation::Composite},
    {"class.generalization", "element.Generalization", K::Generalization},
    {"class.realization", "element.InterfaceRealization", K::InterfaceRealization},
    {"class.dependency", "element.Dependency", K::Dependency},
    {"class.anchor", "diagram_class.tool.anchor", K::Comment},
};

const EdgeTool* findEdgeTool(const std::string& id) {
    const auto* it = std::ranges::find_if(kEdgeTools, [&](const EdgeTool& tool) { return id == tool.id; });
    return it == std::ranges::end(kEdgeTools) ? nullptr : it;
}

bool contains(const std::vector<ElementId>& ids, ElementId id) { return std::ranges::find(ids, id) != ids.end(); }

ElementId nearestPackage(const Project& project, ElementId id) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (e->kind == K::Package)
            return e->id;
    return project.root();
}

bool isInside(const Project& project, ElementId id, ElementId ancestor) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (e->id == ancestor)
            return true;
    return false;
}

// 9.9.4, maySpecializeType: only a general of the same or a more general kind.
bool maySpecialize(K specific, K general) {
    if (!isClassBox(specific))
        return false;
    return specific == general ||
           (general == K::DataType && (specific == K::Enumeration || specific == K::PrimitiveType));
}

// The generalization or realization between two elements, if the model has it.
ElementId existingLink(const Project& project, K kind, ElementId source, ElementId target) {
    for (const auto& [id, element] : project.elements())
        if (element.kind == kind && element.as<RelationshipData>() == RelationshipData{source, target})
            return id;
    return {};
}

bool canGeneralize(const Project& project, const Element& specific, const Element& general, bool severalSuperclasses) {
    const auto* parent = general.tryAs<ClassifierData>();
    if (specific.id == general.id || !maySpecialize(specific.kind, general.kind) || !parent || parent->isLeaf)
        return false;
    const Hierarchy hierarchy(project);
    const auto isClass = [&](ElementId id) { return project.get(id).kind == K::Class; };
    if (!severalSuperclasses && specific.kind == K::Class &&
        std::ranges::any_of(hierarchy.directGenerals(specific.id), isClass))
        return false; // CLS-01
    return !contains(hierarchy.allGenerals(general.id), specific.id);
}

// The ends of a comment line, the comment first, whichever way it was drawn.
std::optional<std::pair<const NodeView*, const NodeView*>> anchorEnds(const Project& project, const NodeView& source,
                                                                      const NodeView& target) {
    const auto isComment = [&](const NodeView& node) { return project.get(node.element).kind == K::Comment; };
    if (source.element == target.element)
        return std::nullopt;
    if (isComment(source))
        return std::pair{&source, &target};
    if (isComment(target))
        return std::pair{&target, &source};
    return std::nullopt;
}

MenuAction newFeature(const char* labelKey, const char* nameKey, K kind, ElementId owner) {
    return {labelKey, [=](Transaction& tx) {
                const Element* element = tx.project().find(owner);
                if (!element)
                    return false;
                const bool hidden = element->kind == K::Class && kind == K::Property;
                Element& created = tx.create(kind, owner, freeChildName(tx.project(), owner, tr(nameKey)));
                created.visibility = hidden ? Visibility::Private : Visibility::Public;
                return true;
            }};
}

} // namespace

std::vector<Tool> ClassDiagramType::tools() const {
    std::vector<Tool> tools;
    for (const NodeTool& tool : kNodeTools)
        tools.push_back({tool.id, tool.labelKey, false});
    for (const EdgeTool& tool : kEdgeTools)
        tools.push_back({tool.id, tool.labelKey, true});
    return tools;
}

// --- Nodes -------------------------------------------------------------------

ViewId ClassDiagramType::createNode(Transaction& tx, DiagramId diagram, const std::string& toolId, Vec2 position,
                                    ViewId parent) const {
    const auto* tool = std::ranges::find_if(kNodeTools, [&](const NodeTool& t) { return toolId == t.id; });
    if (tool == std::ranges::end(kNodeTools))
        return {};
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    const NodeView* outer = findNode(views, parent);
    const Element* package = outer ? project.find(outer->element) : nullptr;
    if (!package || package->kind != K::Package)
        parent = {};
    const ElementId owner = parent ? package->id : nearestPackage(project, views.context);

    ElementId element;
    if (tool->kind == K::Comment) {
        Element& comment = tx.create(K::Comment, owner);
        comment.as<CommentData>().body = tr(tool->nameKey);
        element = comment.id;
    } else {
        element = tx.create(tool->kind, owner, freeChildName(project, owner, tr(tool->nameKey))).id;
    }
    NodeView& view = tx.addNode(diagram, element, {position, {}}, parent);
    // A package is made to put something in.
    view.bounds.size = tool->kind == K::Package ? Vec2{240.0f, 160.0f} : describe(project, view).minSize;
    return view.id;
}

ViewId ClassDiagramType::dropElement(Transaction& tx, DiagramId diagram, ElementId id, Vec2 position) const {
    const Project& project = tx.project();
    const Element* element = project.find(id);
    if (!element || id == project.root())
        return {};
    const Diagram& views = project.get(diagram);

    if (const auto ends = endsOf(project, *element)) { // a line: needs both nodes
        for (const auto& [view, edge] : views.edges)
            if (edge.element == id)
                return view;
        const NodeView* source = firstNodeOf(views, ends->first);
        const NodeView* target = firstNodeOf(views, ends->second);
        return source && target ? tx.addEdge(diagram, id, source->id, target->id).id : ViewId{};
    }
    if (!isClassNode(element->kind))
        return {};
    if (const NodeView* shown = firstNodeOf(views, id)) // the canvas selects it
        return shown->id;

    // Showing an element never moves it in the model, so it only goes into the
    // node of a package that it belongs to.
    const NodeView* parent = nullptr;
    for (const auto& [view, node] : views.nodes) {
        const Element* package = project.find(node.element);
        if (package && package->kind == K::Package && node.bounds.contains(position) &&
            isInside(project, id, package->id) && (!parent || isInside(project, package->id, parent->element)))
            parent = &node;
    }
    NodeView& view = tx.addNode(diagram, id, {position, {}}, parent ? parent->id : ViewId{});
    view.bounds.size = describe(project, view).minSize;
    const ViewId created = view.id;
    showMissingLines(tx, diagram, created);
    return created;
}

bool ClassDiagramType::reparent(Transaction& tx, DiagramId diagram, ViewId node, ViewId parent) const {
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    const NodeView* view = findNode(views, node);
    const Element* element = view ? project.find(view->element) : nullptr;
    if (!element || !element->owner || !isClassNode(element->kind))
        return false;
    ElementId package = nearestPackage(project, views.context);
    if (parent) {
        const NodeView* outer = findNode(views, parent);
        const Element* target = outer ? project.find(outer->element) : nullptr;
        if (!target || target->kind != K::Package)
            return false;
        package = target->id;
    }
    // The same package may be shown a second time, inside of itself.
    if (isInside(project, package, element->id) || (view->parent == parent && element->owner == package))
        return false;
    if (element->owner != package)
        tx.move(element->id, package);
    tx.edit(diagram).nodes.at(node).parent = parent;
    return true;
}

// --- Lines -------------------------------------------------------------------

bool ClassDiagramType::canConnect(const Project& project, const Diagram& diagram, const EdgeRequest& request) const {
    const EdgeTool* tool = findEdgeTool(request.toolId);
    const NodeView* from = findNode(diagram, request.source);
    const NodeView* to = findNode(diagram, request.target);
    const Element* source = from ? project.find(from->element) : nullptr;
    const Element* target = to ? project.find(to->element) : nullptr;
    if (!tool || !source || !target || !isClassNode(source->kind) || !isClassNode(target->kind))
        return false;
    switch (tool->kind) {
    case K::Association:
        return isClassBox(source->kind) && isClassBox(target->kind);
    case K::Generalization: case K::InterfaceRealization:
        // Drawing a line that exists, but is not shown here, only shows it.
        if (const ElementId existing = existingLink(project, tool->kind, source->id, target->id))
            return !isShown(diagram, existing);
        return tool->kind == K::Generalization ? canGeneralize(project, *source, *target, severalSuperclasses_)
                                               : source->kind == K::Class && target->kind == K::Interface;
    case K::Dependency:
        return source->id != target->id && source->kind != K::Comment && target->kind != K::Comment;
    case K::Comment: {
        const auto ends = anchorEnds(project, *from, *to);
        return ends && !isAnchorShown(diagram, ends->first->element, ends->second->element);
    }
    default:
        return false;
    }
}

ViewId ClassDiagramType::createEdge(Transaction& tx, DiagramId diagram, const EdgeRequest& request) const {
    const Project& project = tx.project();
    if (!canConnect(project, project.get(diagram), request))
        return {};
    const EdgeTool& tool = *findEdgeTool(request.toolId);
    const NodeView from = *findNode(project.get(diagram), request.source);
    const NodeView to = *findNode(project.get(diagram), request.target);
    const ElementId source = from.element;
    const ElementId target = to.element;
    ElementId element;
    switch (tool.kind) {
    case K::Comment: {
        const auto ends = anchorEnds(project, from, to);
        const NodeView& comment = *ends->first;
        const NodeView& annotated = *ends->second;
        if (!isAnnotated(project, comment.element, annotated.element))
            tx.edit(comment.element).as<CommentData>().annotatedElements.push_back(annotated.element);
        return tx.addEdge(diagram, {}, comment.id, annotated.id).id;
    }
    case K::Association:
        element = createAssociation(tx, nearestPackage(project, source), source, target);
        if (tool.aggregation != Aggregation::None) {
            const ElementId part = project.get(element).as<AssociationData>().memberEnds[1];
            tx.edit(part).as<PropertyData>().aggregation = tool.aggregation;
        }
        break;
    case K::Dependency: { // belongs to a package, the other two to their source
        Element& created = tx.create(K::Dependency, nearestPackage(project, source));
        created.as<RelationshipData>() = {source, target};
        element = created.id;
        break;
    }
    default:
        element = existingLink(project, tool.kind, source, target);
        if (!element) {
            Element& created = tx.create(tool.kind, source);
            created.as<RelationshipData>() = {source, target};
            element = created.id;
        }
        break;
    }
    return tx.addEdge(diagram, element, from.id, to.id).id;
}

bool ClassDiagramType::canReconnect(Project& project, DiagramId diagram, ViewId edge, EdgeSide side,
                                    ViewId node) const {
    const Diagram& views = project.get(diagram);
    const auto it = views.edges.find(edge);
    if (it == views.edges.end())
        return false;
    const NodeView* source = findNode(views, side == EdgeSide::Source ? node : it->second.source);
    const NodeView* target = findNode(views, side == EdgeSide::Target ? node : it->second.target);
    const Element* from = source ? project.find(source->element) : nullptr;
    const Element* to = target ? project.find(target->element) : nullptr;
    if (!from || !to)
        return false;
    if (!it->second.element) // a comment line keeps its direction
        return from->kind == K::Comment && isClassNode(to->kind) && from->id != to->id &&
               !isAnnotated(project, from->id, to->id);
    // createEdge() would show an existing line instead of making a second one.
    const Element* element = project.find(it->second.element);
    if (element && (element->kind == K::Generalization || element->kind == K::InterfaceRealization)) {
        const ElementId existing = existingLink(project, element->kind, from->id, to->id);
        if (existing && existing != element->id)
            return false;
    }
    return DiagramType::canReconnect(project, diagram, edge, side, node);
}

bool ClassDiagramType::reconnect(Transaction& tx, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) const {
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    const auto it = views.edges.find(edge);
    if (it == views.edges.end())
        return false;
    if (it->second.element)
        return DiagramType::reconnect(tx, diagram, edge, side, node);

    const NodeView* oldSource = findNode(views, it->second.source);
    const NodeView* oldTarget = findNode(views, it->second.target);
    const NodeView* source = side == EdgeSide::Source ? findNode(views, node) : oldSource;
    const NodeView* target = side == EdgeSide::Target ? findNode(views, node) : oldTarget;
    if (!oldSource || !oldTarget || !source || !target)
        return false;
    const ElementId oldComment = oldSource->element;
    const ElementId oldAnnotated = oldTarget->element;
    const ElementId comment = source->element;
    const ElementId annotated = target->element;
    const Element* note = project.find(comment);
    if (!note || note->kind != K::Comment)
        return false;
    if (isAnnotated(project, oldComment, oldAnnotated))
        std::erase(tx.edit(oldComment).as<CommentData>().annotatedElements, oldAnnotated);
    if (!isAnnotated(project, comment, annotated))
        tx.edit(comment).as<CommentData>().annotatedElements.push_back(annotated);
    EdgeView& view = tx.edit(diagram).edges.at(edge);
    (side == EdgeSide::Source ? view.source : view.target) = node;
    return true;
}

void ClassDiagramType::normalize(Transaction& tx, DiagramId diagram) const {
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    std::vector<ViewId> stale;
    for (const auto& [id, edge] : views.edges) {
        if (edge.element)
            continue;
        const NodeView* source = findNode(views, edge.source);
        const NodeView* target = findNode(views, edge.target);
        if (!source || !target || !isAnnotated(project, source->element, target->element))
            stale.push_back(id);
    }
    for (const ViewId id : stale)
        tx.edit(diagram).edges.erase(id);
}

// --- Menu --------------------------------------------------------------------

std::vector<MenuAction> ClassDiagramType::menuActions(const Project& project, const Diagram& diagram,
                                                      ViewId view) const {
    std::vector<MenuAction> actions;
    const DiagramId diagramId = diagram.id;
    if (const auto it = diagram.edges.find(view); it != diagram.edges.end()) {
        const ElementId element = it->second.element;
        if (!element) {
            actions.push_back({"diagram_class.menu.detach_comment", [=](Transaction& tx) {
                                   const Diagram* views = tx.project().find(diagramId);
                                   if (!views || !views->edges.contains(view))
                                       return false;
                                   const EdgeView edge = views->edges.at(view);
                                   const NodeView* source = findNode(*views, edge.source);
                                   const NodeView* target = findNode(*views, edge.target);
                                   if (source && target &&
                                       isAnnotated(tx.project(), source->element, target->element)) {
                                       const ElementId annotated = target->element;
                                       std::erase(tx.edit(source->element).as<CommentData>().annotatedElements,
                                                  annotated);
                                   }
                                   tx.edit(diagramId).edges.erase(view);
                                   return true;
                               }});
        } else if (canBecomeRealization(project, element)) {
            actions.push_back({"diagram_class.menu.to_realization",
                               [=](Transaction& tx) { return convertToRealization(tx, element); }});
        }
        return actions;
    }

    const NodeView* node = findNode(diagram, view);
    const Element* element = node ? project.find(node->element) : nullptr;
    if (!element)
        return actions;
    const K kind = element->kind;
    if (kind == K::Enumeration)
        actions.push_back(newFeature("diagram_class.menu.new_literal", "diagram_class.default.literal",
                                     K::EnumerationLiteral, element->id));
    else if (isClassBox(kind))
        actions.push_back(newFeature("diagram_class.menu.new_attribute", "diagram_class.default.attribute",
                                     K::Property, element->id));
    if (kind == K::Class || kind == K::Interface || kind == K::DataType)
        actions.push_back(newFeature("diagram_class.menu.new_operation", "diagram_class.default.operation",
                                     K::Operation, element->id));
    if (isClassNode(kind))
        actions.push_back({"diagram_class.menu.show_lines",
                           [=](Transaction& tx) {
                               const Diagram* views = tx.project().find(diagramId);
                               if (!views || missingLines(tx.project(), *views, view).empty())
                                   return false;
                               showMissingLines(tx, diagramId, view);
                               return true;
                           },
                           !missingLines(project, diagram, view).empty()});
    return actions;
}

} // namespace kuml
