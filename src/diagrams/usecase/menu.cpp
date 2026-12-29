#include "core/command/model_edits.h"
#include "diagrams/class/class_diagram.h"
#include "diagrams/usecase/usecase_diagram.h"
#include "diagrams/usecase/usecase_model.h"
#include "i18n/translator.h"

#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

using namespace usecase;

namespace {

using K = ElementKind;

constexpr float kGap = 40.0f;      // to the element a new one is made for
constexpr float kSideGap = 120.0f; // room for the text of the line
constexpr float kHeader = 50.0f;   // below the name of a boundary

std::string key(const char* name) { return std::string("diagram_usecase.menu.") + name; }

ElementId addExtensionPoint(Transaction& tx, ElementId useCase) {
    return tx.create(K::ExtensionPoint, useCase,
                     freeChildName(tx.project(), useCase, tr("diagram_usecase.default.extension_point")))
        .id;
}

// The first place for a use case in a boundary.
Rect placeInside(const Diagram& diagram, const NodeView& boundary, Vec2 size) {
    return freePlace(diagram, {boundary.bounds.pos + Vec2{kGap, kHeader}, size}, {boundary.id});
}

// A new use case with a line to or from the given node. In a boundary it is put
// below the node, as the boundary can grow there; otherwise beside it.
bool addRelated(Transaction& tx, const UseCaseDiagramType& type, DiagramId diagram, ViewId node, const char* tool,
                bool fromNew) {
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    const NodeView* view = findNode(views, node);
    const Element* element = elementOf(project, view);
    if (!element)
        return false;
    const NodeView* boundary = findBoundary(project, views, view->parent);
    const Vec2 size{140.0f, 60.0f};
    Rect place;
    if (boundary) {
        place = freePlace(views, {{view->bounds.min().x, view->bounds.max().y + kGap}, size}, {boundary->id});
    } else {
        if (element->kind == K::Actor)
            for (const auto& [id, other] : views.nodes)
                if (!boundary)
                    boundary = findBoundary(project, views, id);
        place = boundary
                    ? placeInside(views, *boundary, size)
                    : freePlace(views, {{view->bounds.max().x + kSideGap, view->bounds.min().y}, size}, {});
    }
    const ViewId created = type.createNode(tx, diagram, "usecase.usecase", place.pos, boundary ? boundary->id : ViewId{});
    return static_cast<bool>(
        type.createEdge(tx, diagram, {tool, fromNew ? created : node, fromNew ? node : created, {}, {}}));
}

// The use cases of a subject that are not drawn in its boundary.
std::vector<ElementId> useCasesOutside(const Project& project, const Diagram& diagram, ViewId boundary) {
    std::vector<ElementId> result;
    const NodeView* view = findBoundary(project, diagram, boundary);
    if (!view)
        return result;
    std::set<ElementId> inside;
    for (const auto& [id, node] : diagram.nodes)
        if (node.parent == boundary)
            inside.insert(node.element);
    for (const auto& [id, element] : project.elements())
        if (hasSubject(project, id, view->element) && !inside.contains(id))
            result.push_back(id);
    return result;
}

bool showUseCases(Transaction& tx, const UseCaseDiagramType& type, DiagramId diagram, ViewId boundary) {
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    const std::vector<ElementId> outside = useCasesOutside(project, views, boundary);
    for (const ElementId id : outside) {
        const NodeView& outer = *findNode(views, boundary);
        // One that stands alone moves in; one in another boundary gets a second node.
        ViewId node;
        for (const auto& [view, other] : views.nodes)
            if (other.element == id && !other.parent)
                node = view;
        if (!node) {
            const Vec2 size = type.describe(project, {{}, id, {}, {}}).minSize;
            node = tx.addNode(diagram, id, placeInside(views, outer, size), boundary).id;
        } else {
            const Rect place = placeInside(views, outer, findNode(views, node)->bounds.size);
            NodeView& moved = tx.edit(diagram).nodes.at(node);
            moved.bounds = place;
            moved.parent = boundary;
            for (auto& [edge, line] : tx.edit(diagram).edges)
                if (line.source == node || line.target == node)
                    line.bends.clear();
        }
        drawMissingLines(tx, diagram, node);
    }
    return !outside.empty();
}

bool canSwap(const Project& project, const Element& element) {
    const auto ends = lineEnds(project, element);
    if (!ends || ends->first == ends->second)
        return false;
    if (element.kind == K::Extend)
        return true;
    if (element.kind != K::Include && element.kind != K::Generalization)
        return false;
    const auto* general = project.get(ends->first).tryAs<ClassifierData>();
    // Another way from the source to the target would close a cycle.
    const bool leaf = element.kind == K::Generalization && general && general->isLeaf;
    return !leaf && !reaches(project, element.kind, ends->first, ends->second, element.id);
}

bool swapEnds(Transaction& tx, ElementId id) {
    const Project& project = tx.project();
    const Element* element = project.find(id);
    if (!element || !canSwap(project, *element))
        return false;
    const auto [source, target] = *lineEnds(project, *element);
    const bool owned = element->owner == source;
    Element& changed = tx.edit(id);
    if (auto* extend = std::get_if<ExtendData>(&changed.data)) {
        extend->source = target;
        extend->target = source;
    } else {
        changed.as<RelationshipData>() = {target, source};
    }
    if (owned)
        tx.move(id, target);
    adaptExtensionPoints(tx, id);
    for (const DiagramId diagram : diagramsShowing(project, id))
        for (auto& [view, edge] : tx.edit(diagram).edges)
            if (edge.element == id) {
                std::swap(edge.source, edge.target);
                std::ranges::reverse(edge.bends);
                for (LabelView& label : edge.labels)
                    label.anchorT = 1.0f - label.anchorT;
            }
    return true;
}

// One entry for each extension point of the extended use case.
void addExtensionPointChoice(const Project& project, const Element& extend, std::vector<MenuAction>& actions) {
    const ExtendData& data = extend.as<ExtendData>();
    const ElementId id = extend.id;
    std::map<std::string, int> used;
    for (const ElementId point : extensionPointsOf(project, data.target)) {
        std::string name = project.get(point).name;
        if (const int count = ++used[name]; count > 1) // the menu needs different texts
            name += " (" + std::to_string(count) + ')';
        const bool chosen = std::ranges::find(data.extensionPoints, point) != data.extensionPoints.end();
        // A finished text instead of a key: tr() returns it unchanged.
        actions.push_back({tr("diagram_usecase.menu.use_point", {{"point", name}}),
                           [=](Transaction& tx) {
                               const Element* element = findKind(tx.project(), id, K::Extend);
                               if (!element || !tx.project().find(point))
                                   return false;
                               auto& points = tx.edit(id).as<ExtendData>().extensionPoints;
                               if (std::erase(points, point) == 0)
                                   points.push_back(point);
                               return true;
                           },
                           true, chosen});
    }
    if (findKind(project, data.target, K::UseCase))
        actions.push_back({key("new_point_here"), [=](Transaction& tx) {
                               const Element* element = findKind(tx.project(), id, K::Extend);
                               const ElementId target = element ? element->as<ExtendData>().target : ElementId{};
                               if (!findKind(tx.project(), target, K::UseCase))
                                   return false;
                               const ElementId point = addExtensionPoint(tx, target);
                               tx.edit(id).as<ExtendData>().extensionPoints.push_back(point);
                               return true;
                           }});
}

} // namespace

std::vector<MenuAction> UseCaseDiagramType::menuActions(const Project& project, const Diagram& diagram,
                                                        ViewId view) const {
    std::vector<MenuAction> actions;
    const DiagramId diagramId = diagram.id;
    if (const auto it = diagram.edges.find(view); it != diagram.edges.end()) {
        if (!it->second.element)
            return ClassDiagramType().menuActions(project, diagram, view); // of a comment
        const Element* element = project.find(it->second.element);
        if (!element)
            return actions;
        const ElementId id = element->id;
        if (element->kind == K::Extend)
            addExtensionPointChoice(project, *element, actions);
        if (element->kind == K::Extend || element->kind == K::Include || element->kind == K::Generalization)
            actions.push_back({key("swap_ends"), [=](Transaction& tx) { return swapEnds(tx, id); },
                               canSwap(project, *element)});
        return actions;
    }

    const Element* element = elementOf(project, findNode(diagram, view));
    if (!element)
        return actions;
    const auto related = [&](const char* name, const char* tool, bool fromNew) {
        actions.push_back({key(name), [=](Transaction& tx) {
                               return tx.project().find(diagramId) &&
                                      addRelated(tx, UseCaseDiagramType(), diagramId, view, tool, fromNew);
                           }});
    };
    if (element->kind == K::UseCase) {
        actions.push_back({key("new_extension_point"), [id = element->id](Transaction& tx) {
                               return findKind(tx.project(), id, K::UseCase) &&
                                      static_cast<bool>(addExtensionPoint(tx, id));
                           }});
        related("new_included", "usecase.include", false);
        related("new_extending", "usecase.extend", true);
    } else if (element->kind == K::Actor) {
        related("new_usecase", "usecase.association", false);
    } else if (isSubjectKind(element->kind)) {
        actions.push_back({key("show_usecases"),
                           [=](Transaction& tx) {
                               return tx.project().find(diagramId) &&
                                      showUseCases(tx, UseCaseDiagramType(), diagramId, view);
                           },
                           !useCasesOutside(project, diagram, view).empty()});
    }
    actions.push_back({key("show_lines"),
                       [=](Transaction& tx) {
                           const Diagram* views = tx.project().find(diagramId);
                           if (!views || undrawnLines(tx.project(), *views, view).empty())
                               return false;
                           drawMissingLines(tx, diagramId, view);
                           return true;
                       },
                       !undrawnLines(project, diagram, view).empty()});
    return actions;
}

} // namespace kuml
