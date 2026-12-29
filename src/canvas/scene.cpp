#include "canvas/scene.h"

#include "canvas/edge_ends.h"

#include <algorithm>
#include <map>
#include <utility>

namespace kuml {

namespace {

constexpr float kLineRadius = 5.0f; // pixels
constexpr float kHandleRadius = 7.0f;
constexpr float kMinHandleSegment = 24.0f;
constexpr float kLaneGap = 14.0f; // between parallel lines
constexpr float kShortestStub = 10.0f;
constexpr float kLabelReach = 160.0f; // how far placeLabels() moves a label

// The first and last segment are longer than the marks on them.
float stub(float marks) { return std::max(kShortestStub, marks + 4.0f); }

// Sideways offsets for lines without bends that join the same two nodes.
std::map<ViewId, float> lanes(const Diagram& diagram, const std::map<ViewId, NodeOutline>& outlines) {
    std::map<std::pair<ViewId, ViewId>, std::vector<ViewId>> pairs;
    for (const auto& [id, view] : diagram.edges)
        if (view.bends.empty() && view.style == RouteStyle::Orthogonal && outlines.contains(view.source) &&
            outlines.contains(view.target))
            pairs[std::minmax(view.source, view.target)].push_back(id);
    std::map<ViewId, float> result;
    for (const auto& [ends, edges] : pairs) {
        if (edges.size() < 2)
            continue;
        const bool loop = ends.first == ends.second;
        const Vec2 a = outlines.at(ends.first).bounds.size;
        const Vec2 b = outlines.at(ends.second).bounds.size;
        const float side = std::min({a.x, a.y, b.x, b.y});
        const float count = static_cast<float>(edges.size());
        const float gap = loop ? kLaneGap : std::min(kLaneGap, side / count);
        for (std::size_t i = 0; i < edges.size(); ++i) {
            const float index = static_cast<float>(i);
            result[edges[i]] = gap * (loop ? index : index - (count - 1.0f) * 0.5f);
        }
    }
    return result;
}

} // namespace

const SceneNode* Scene::node(ViewId id) const {
    const auto it = std::find_if(nodes.begin(), nodes.end(), [&](const SceneNode& n) { return n.id == id; });
    return it == nodes.end() ? nullptr : &*it;
}

const SceneEdge* Scene::edge(ViewId id) const {
    const auto it = std::find_if(edges.begin(), edges.end(), [&](const SceneEdge& e) { return e.id == id; });
    return it == edges.end() ? nullptr : &*it;
}

std::optional<Rect> Scene::bounds() const {
    std::optional<Rect> all;
    const auto add = [&](const Rect& r) { all = all ? unite(*all, r) : r; };
    for (const SceneNode& n : nodes)
        add(n.outline.bounds);
    for (const SceneEdge& e : edges) {
        add(e.bounds);
        for (const PlacedLabel& label : e.labels)
            add(label.bounds);
    }
    return all;
}

Scene buildScene(const Project& project, const Diagram& diagram, const DiagramType& type,
                 const ITextMeasurer& measurer, RouteCache* cache) {
    // Callers without their own cache, such as the overview, draw every frame
    // too. Sharing one is safe: it checks all that a route depends on.
    static thread_local RouteCache shared;
    RouteCache& routes = cache ? *cache : shared;
    Scene scene;
    std::map<ViewId, NodeOutline> outlines;
    for (const ViewId id : drawingOrder(diagram)) {
        const NodeView& view = diagram.nodes.at(id);
        const NodeContent content = type.describe(project, view);
        const NodeOutline outline{view.bounds, content.shape};
        outlines.emplace(id, outline);
        scene.nodes.push_back({id, outline, content.minSize, content.isContainer});
    }
    std::map<ViewId, Obstacle> obstacles;
    for (const SceneNode& node : scene.nodes)
        obstacles.emplace(node.id, Obstacle{node.outline.bounds, node.isContainer});
    routes.update(std::move(obstacles));
    const std::map<ViewId, float> offsets = lanes(diagram, outlines);
    for (const auto& [id, view] : diagram.edges) {
        SceneEdge edge;
        edge.id = id;
        const auto source = outlines.find(view.source);
        const auto target = outlines.find(view.target);
        if (source != outlines.end())
            edge.shape.source = source->second;
        if (target != outlines.end())
            edge.shape.target = target->second;
        edge.shape.selfLoop = view.source == view.target;
        edge.shape.style = view.style;
        edge.shape.bends = view.bends;
        if (const auto lane = offsets.find(id); lane != offsets.end())
            edge.shape.lane = lane->second;
        edge.appearance = type.edgeAppearance(project, view);
        const EdgeAppearance& look = edge.appearance;
        edge.shape.sourceStub = stub(markLength(look.source, look.sourceExtra));
        edge.shape.targetStub = stub(markLength(look.target, look.targetExtra));
        if (auto fixed = type.fixedRoute(project, diagram, view); fixed && fixed->size() >= 2) {
            edge.fixed = true;
            edge.route = std::move(*fixed);
        } else if (source != outlines.end() && target != outlines.end()) {
            edge.route = view.bends.empty() && !edge.shape.selfLoop && view.style == RouteStyle::Orthogonal
                             ? routes.route(id, edge.shape)
                             : computeRoute(edge.shape);
        } else {
            continue;
        }
        std::vector<LabelRequest> requests;
        for (EdgeLabel& label : type.edgeLabels(project, view)) {
            const Vec2 size = measurer.measure(label.text, FontStyle::Regular);
            requests.push_back({label.role, std::move(label.text), size});
        }
        // Labels stay off the end nodes, but not off one that encloses the other.
        std::vector<Rect> avoid;
        const Rect& s = edge.shape.source.bounds;
        const Rect& t = edge.shape.target.bounds;
        for (const auto& [end, other] : {std::pair{source, t}, std::pair{target, s}})
            if (end != outlines.end()) {
                const Rect& r = end->second.bounds;
                if (r == other || !(r.contains(other.min()) && r.contains(other.max())))
                    avoid.push_back(r);
            }
        // Nor on other nodes or on the line itself, such as inside a loop. The
        // nodes of a fixed route, like lifelines, are meant to be crossed.
        if (!requests.empty() && !edge.fixed) {
            Rect around{edge.route.front(), {}};
            for (std::size_t i = 0; i < edge.route.size(); ++i) {
                around = unite(around, {edge.route[i], {}});
                if (i > 0)
                    avoid.push_back(grow(unite({edge.route[i - 1], {}}, {edge.route[i], {}}), 0.5f));
            }
            around = grow(around, kLabelReach);
            for (const SceneNode& node : scene.nodes)
                if (!node.isContainer && node.outline.bounds.intersects(around) &&
                    node.id != view.source && node.id != view.target)
                    avoid.push_back(node.outline.bounds);
        }
        edge.labels = placeLabels(edge.route, requests, view.labels, avoid);
        edge.bounds = {edge.route.front(), {}};
        for (const Vec2 p : edge.route)
            edge.bounds = unite(edge.bounds, {p, {}});
        scene.edges.push_back(std::move(edge));
    }
    return scene;
}

EdgeShape editShape(const SceneEdge& edge) {
    EdgeShape shape = edge.shape;
    if (!shape.bends.empty() || shape.selfLoop || shape.style != RouteStyle::Orthogonal || edge.route.size() < 3)
        return shape;
    if (computeRoute(shape) != edge.route)
        shape.bends.assign(edge.route.begin() + 1, edge.route.end() - 1);
    return shape;
}

std::vector<EdgeHandle> visibleHandles(const SceneEdge& edge, float pixel) {
    std::vector<EdgeHandle> handles = edgeHandles(edge.route, kMinHandleSegment * pixel);
    if (edge.fixed)
        std::erase_if(handles, [](const EdgeHandle& h) {
            return h.kind == EdgeHandleKind::Corner || h.kind == EdgeHandleKind::Middle;
        });
    return handles;
}

const SceneNode* nodeAt(const Scene& scene, Vec2 at) {
    for (auto it = scene.nodes.rbegin(); it != scene.nodes.rend(); ++it)
        if (it->outline.bounds.contains(at))
            return &*it;
    return nullptr;
}

Hit hitTest(const Scene& scene, const std::set<ViewId>& selected, Vec2 at, float pixel) {
    Hit hit;
    for (const SceneEdge& edge : scene.edges) {
        if (!selected.contains(edge.id))
            continue;
        if (const auto handle = hitHandle(visibleHandles(edge, pixel), at, kHandleRadius * pixel)) {
            hit.kind = HitKind::EdgeHandle;
            hit.view = edge.id;
            hit.handle = *handle;
            return hit;
        }
    }
    if (selected.size() == 1) {
        if (const SceneNode* node = scene.node(*selected.begin())) {
            for (const ResizeHandle handle : kResizeHandles) {
                const Vec2 d = handlePosition(node->outline.bounds, handle) - at;
                if (std::max(std::abs(d.x), std::abs(d.y)) <= kHandleRadius * pixel) {
                    hit.kind = HitKind::ResizeHandle;
                    hit.view = node->id;
                    hit.resize = handle;
                    return hit;
                }
            }
        }
    }
    for (auto edge = scene.edges.rbegin(); edge != scene.edges.rend(); ++edge) {
        for (const PlacedLabel& label : edge->labels) {
            if (label.bounds.contains(at)) {
                hit.kind = HitKind::Label;
                hit.view = edge->id;
                hit.role = label.role;
                return hit;
            }
        }
    }
    float best = kLineRadius * pixel;
    for (const SceneEdge& edge : scene.edges) {
        if (!grow(edge.bounds, best).contains(at))
            continue;
        const LineHit line = closestPoint(edge.route, at);
        if (line.distance <= best) {
            best = line.distance;
            hit.kind = HitKind::Edge;
            hit.view = edge.id;
            hit.line = line;
        }
    }
    if (hit.kind == HitKind::Edge)
        return hit;
    if (const SceneNode* node = nodeAt(scene, at)) {
        hit.kind = HitKind::Node;
        hit.view = node->id;
    }
    return hit;
}

} // namespace kuml
