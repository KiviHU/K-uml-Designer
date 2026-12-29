#include "diagrams/usecase/usecase_model.h"

#include "canvas/node_bounds.h"

#include <algorithm>
#include <map>

namespace kuml::usecase {

namespace {

using K = ElementKind;

constexpr float kBeside = 40.0f; // between a boundary and what was moved out of it
constexpr float kBelow = 20.0f;

bool has(const std::vector<ElementId>& ids, ElementId id) { return std::ranges::find(ids, id) != ids.end(); }

bool takesPart(const Project& project, ElementId id) {
    return findKind(project, id, K::Actor) || findKind(project, id, K::UseCase);
}

std::optional<std::pair<ElementId, ElementId>> storedEnds(const Element& element) {
    if (const auto* link = element.tryAs<RelationshipData>())
        return std::pair{link->source, link->target};
    if (const auto* extend = element.tryAs<ExtendData>())
        return std::pair{extend->source, extend->target};
    return std::nullopt;
}

} // namespace

const Element* findKind(const Project& project, ElementId id, ElementKind kind) {
    const Element* element = project.find(id);
    return element && element->kind == kind ? element : nullptr;
}

bool isSubjectKind(ElementKind kind) { return isClassBox(kind); }

ElementId nearestPackage(const Project& project, ElementId id) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (e->kind == K::Package)
            return e->id;
    return project.root();
}

// --- Subjects ----------------------------------------------------------------

const Element* elementOf(const Project& project, const NodeView* node) {
    return node ? project.find(node->element) : nullptr;
}

const NodeView* findBoundary(const Project& project, const Diagram& diagram, ViewId node) {
    const NodeView* view = findNode(diagram, node);
    const Element* element = elementOf(project, view);
    return element && isSubjectKind(element->kind) ? view : nullptr;
}

const NodeView* boundaryAt(const Project& project, const Diagram& diagram, Vec2 position) {
    const NodeView* found = nullptr;
    for (const auto& [id, node] : diagram.nodes)
        if (node.bounds.contains(position) && findBoundary(project, diagram, id))
            found = &node;
    return found;
}

bool hasSubject(const Project& project, ElementId useCase, ElementId subject) {
    const Element* element = findKind(project, useCase, K::UseCase);
    return element && has(element->as<UseCaseData>().subjects, subject);
}

void addSubject(Transaction& tx, ElementId useCase, ElementId subject) {
    if (findKind(tx.project(), useCase, K::UseCase) && !hasSubject(tx.project(), useCase, subject))
        tx.edit(useCase).as<UseCaseData>().subjects.push_back(subject);
}

void removeSubject(Transaction& tx, ElementId useCase, ElementId subject) {
    if (hasSubject(tx.project(), useCase, subject))
        std::erase(tx.edit(useCase).as<UseCaseData>().subjects, subject);
}

Rect freePlace(const Diagram& diagram, Rect wanted, const std::set<ViewId>& ignored) {
    // Every step passes at least one node, so there cannot be more of them.
    for (std::size_t step = 0; step <= diagram.nodes.size(); ++step) {
        const auto blocking = std::ranges::find_if(diagram.nodes, [&](const auto& entry) {
            return !ignored.contains(entry.first) && entry.second.bounds.intersects(wanted);
        });
        if (blocking == diagram.nodes.end())
            break;
        wanted.pos.y = blocking->second.bounds.max().y + kBelow;
    }
    return wanted;
}

void moveBeside(Transaction& tx, DiagramId diagram, const DiagramType& type, ViewId node, ViewId boundary) {
    const Diagram& views = tx.project().get(diagram);
    const NodeView* view = findNode(views, node);
    const NodeView* outer = findNode(views, boundary);
    if (!view || !outer)
        return;
    Rect place = view->bounds;
    const bool left = place.center().x < outer->bounds.center().x;
    place.pos.x = left ? outer->bounds.min().x - kBeside - place.size.x : outer->bounds.max().x + kBeside;
    setNodeBounds(tx, diagram, type, {{node, freePlace(views, place, {node})}});
}

void tidyNesting(Transaction& tx, DiagramId diagram, const DiagramType& type) {
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    std::vector<ViewId> wrong;
    for (const auto& [id, node] : views.nodes) {
        const NodeView* outer = findBoundary(project, views, node.parent);
        if (node.parent && (!outer || !hasSubject(project, node.element, outer->element)))
            wrong.push_back(id);
    }
    for (const ViewId id : wrong) {
        const NodeView node = *findNode(views, id);
        tx.edit(diagram).nodes.at(id).parent = {};
        // Drawn inside, it would still seem to belong to the subject.
        const NodeView* outer = findBoundary(project, views, node.parent);
        if (outer && findKind(project, node.element, K::UseCase) && outer->bounds.intersects(node.bounds))
            moveBeside(tx, diagram, type, id, node.parent);
    }
}

// --- Relationships -----------------------------------------------------------

std::vector<ElementId> extensionPointsOf(const Project& project, ElementId useCase) {
    std::vector<ElementId> points;
    if (const Element* element = findKind(project, useCase, K::UseCase))
        for (const ElementId child : element->children)
            if (findKind(project, child, K::ExtensionPoint))
                points.push_back(child);
    return points;
}

void adaptExtensionPoints(Transaction& tx, ElementId extend) {
    const Element* element = findKind(tx.project(), extend, K::Extend);
    if (!element)
        return;
    const ExtendData& data = element->as<ExtendData>();
    const std::vector<ElementId> available = extensionPointsOf(tx.project(), data.target);
    std::vector<ElementId> points = data.extensionPoints;
    std::erase_if(points, [&](ElementId point) { return !has(available, point); });
    if (points.empty() && available.size() == 1)
        points = available;
    if (points != data.extensionPoints)
        tx.edit(extend).as<ExtendData>().extensionPoints = std::move(points);
}

bool reaches(const Project& project, ElementKind kind, ElementId from, ElementId to, ElementId except) {
    std::multimap<ElementId, ElementId> links;
    for (const auto& [id, element] : project.elements())
        if (element.kind == kind && id != except)
            if (const auto ends = storedEnds(element))
                links.insert(*ends);
    std::set<ElementId> seen;
    std::vector<ElementId> open{from};
    while (!open.empty()) {
        const ElementId next = open.back();
        open.pop_back();
        const auto [first, last] = links.equal_range(next);
        for (auto it = first; it != last; ++it) {
            if (it->second == to)
                return true;
            if (seen.insert(it->second).second)
                open.push_back(it->second);
        }
    }
    return false;
}

bool hasLink(const Project& project, ElementKind kind, ElementId source, ElementId target, ElementId except) {
    return std::ranges::any_of(project.elements(), [&](const auto& entry) {
        return entry.second.kind == kind && entry.first != except &&
               storedEnds(entry.second) == std::pair{source, target};
    });
}

ElementId hiddenLink(const Project& project, const Diagram& diagram, ElementKind kind, ElementId a, ElementId b) {
    for (const auto& [id, element] : project.elements()) {
        if (element.kind != kind)
            continue;
        const auto ends = lineEnds(project, element);
        if (!ends || isShown(diagram, id))
            continue;
        if (*ends == std::pair{a, b} || (kind == K::Association && *ends == std::pair{b, a}))
            return id;
    }
    return {};
}

std::optional<std::pair<ElementId, ElementId>> lineEnds(const Project& project, const Element& relationship) {
    switch (relationship.kind) {
    case K::Include: case K::Extend: {
        const auto ends = storedEnds(relationship);
        return findKind(project, ends->first, K::UseCase) && findKind(project, ends->second, K::UseCase)
                   ? ends
                   : std::nullopt;
    }
    case K::Association: case K::Dependency: case K::Generalization: {
        const auto ends = endsOf(project, relationship);
        return ends && (takesPart(project, ends->first) || takesPart(project, ends->second)) ? ends : std::nullopt;
    }
    default:
        return std::nullopt;
    }
}

std::vector<MissingLine> undrawnLines(const Project& project, const Diagram& diagram, ViewId node) {
    // The class diagram knows all but the two kinds of clause 18.
    std::vector<MissingLine> lines = missingLines(project, diagram, node);
    std::erase_if(lines, [&](const MissingLine& line) {
        const Element* element = project.find(line.element);
        return element && !lineEnds(project, *element);
    });
    const NodeView* view = findNode(diagram, node);
    if (!elementOf(project, view))
        return lines;
    std::set<ElementId> shown;
    for (const auto& [id, edge] : diagram.edges)
        shown.insert(edge.element);
    for (const auto& [id, element] : project.elements()) {
        if ((element.kind != K::Include && element.kind != K::Extend) || shown.contains(id))
            continue;
        const auto ends = lineEnds(project, element);
        if (!ends || (ends->first != view->element && ends->second != view->element))
            continue;
        const NodeView* source = ends->first == view->element ? view : firstNodeOf(diagram, ends->first);
        const NodeView* target = ends->second == view->element ? view : firstNodeOf(diagram, ends->second);
        if (source && target)
            lines.push_back({id, source->id, target->id});
    }
    return lines;
}

void drawMissingLines(Transaction& tx, DiagramId diagram, ViewId node) {
    for (const MissingLine& line : undrawnLines(tx.project(), tx.project().get(diagram), node))
        tx.addEdge(diagram, line.element, line.source, line.target);
}

void tidyLines(Transaction& tx, DiagramId diagram) {
    const Project& project = tx.project();
    const Diagram& views = project.get(diagram);
    struct Move {
        ViewId edge, source, target;
    };
    std::vector<Move> moves;
    for (const auto& [id, edge] : views.edges) {
        const Element* element = project.find(edge.element);
        const auto ends = element ? lineEnds(project, *element) : std::nullopt;
        if (!ends)
            continue;
        const auto attached = [&](ViewId view, ElementId end) {
            const NodeView* node = findNode(views, view);
            if (!node || node->element != end)
                node = firstNodeOf(views, end);
            return node ? node->id : ViewId{};
        };
        const Move move{id, attached(edge.source, ends->first), attached(edge.target, ends->second)};
        if (move.source != edge.source || move.target != edge.target)
            moves.push_back(move);
    }
    for (const Move& move : moves) {
        auto& edges = tx.edit(diagram).edges;
        if (!move.source || !move.target) {
            edges.erase(move.edge);
            continue;
        }
        EdgeView& edge = edges.at(move.edge);
        edge.source = move.source;
        edge.target = move.target;
        edge.bends.clear();
    }
}

std::vector<DiagramId> diagramsShowing(const Project& project, ElementId relationship) {
    std::vector<DiagramId> result;
    for (const auto& [id, diagram] : project.diagrams())
        if (diagram.kind == DiagramKind::UseCase && isShown(diagram, relationship))
            result.push_back(id);
    return result;
}

} // namespace kuml::usecase
