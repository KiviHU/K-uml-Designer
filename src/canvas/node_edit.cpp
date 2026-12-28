#include "canvas/node_edit.h"

#include <algorithm>
#include <map>

namespace kuml {

Rect unite(const Rect& a, const Rect& b) {
    const Vec2 low{std::min(a.min().x, b.min().x), std::min(a.min().y, b.min().y)};
    const Vec2 high{std::max(a.max().x, b.max().x), std::max(a.max().y, b.max().y)};
    return {low, high - low};
}

Rect grow(const Rect& r, float by) { return {r.pos - Vec2{by, by}, r.size + Vec2{2 * by, 2 * by}}; }

Rect rectFromCorners(Vec2 a, Vec2 b) { return unite({a, {}}, {b, {}}); }

namespace {

std::map<ViewId, std::vector<ViewId>> childrenByParent(const Diagram& diagram) {
    std::map<ViewId, std::vector<ViewId>> children;
    for (const auto& [id, node] : diagram.nodes)
        children[diagram.nodes.contains(node.parent) ? node.parent : ViewId{}].push_back(id);
    return children;
}

} // namespace

std::set<ViewId> withDescendants(const Diagram& diagram, const std::set<ViewId>& nodes) {
    const auto children = childrenByParent(diagram);
    std::set<ViewId> result;
    std::vector<ViewId> open;
    for (const ViewId id : nodes)
        if (diagram.nodes.contains(id))
            open.push_back(id);
    while (!open.empty()) {
        const ViewId id = open.back();
        open.pop_back();
        if (!result.insert(id).second)
            continue; // also ends a cycle in a broken file
        if (const auto it = children.find(id); it != children.end())
            open.insert(open.end(), it->second.begin(), it->second.end());
    }
    return result;
}

std::vector<ViewId> drawingOrder(const Diagram& diagram) {
    const auto children = childrenByParent(diagram);
    std::vector<ViewId> order;
    std::set<ViewId> seen;
    const auto add = [&](const std::vector<ViewId>& ids) {
        for (const ViewId id : ids)
            if (seen.insert(id).second)
                order.push_back(id);
    };
    if (const auto roots = children.find(ViewId{}); roots != children.end())
        add(roots->second);
    for (std::size_t i = 0; i < order.size(); ++i)
        if (const auto it = children.find(order[i]); it != children.end())
            add(it->second);
    // Nodes whose parents form a cycle are not reachable; show them anyway.
    for (const auto& [id, node] : diagram.nodes)
        add({id});
    return order;
}

Vec2 handlePosition(const Rect& bounds, ResizeHandle handle) {
    const Vec2 c = bounds.center();
    return {c.x + static_cast<float>(handle.x) * bounds.size.x * 0.5f,
            c.y + static_cast<float>(handle.y) * bounds.size.y * 0.5f};
}

Rect resize(const Rect& bounds, ResizeHandle handle, Vec2 delta, Vec2 minSize, float grid,
            const std::optional<Rect>& keepInside) {
    Vec2 low = bounds.min();
    Vec2 high = bounds.max();
    const auto axis = [&](int side, float& lo, float& hi, float d, float minimum, float keepLow, float keepHigh) {
        if (side < 0)
            lo = std::min({snapToGrid(lo + d, grid), hi - minimum, keepLow});
        else if (side > 0)
            hi = std::max({snapToGrid(hi + d, grid), lo + minimum, keepHigh});
    };
    const Rect keep = keepInside.value_or(Rect{bounds.center(), {}});
    const bool any = keepInside.has_value();
    axis(handle.x, low.x, high.x, delta.x, minSize.x, any ? keep.min().x : high.x, any ? keep.max().x : low.x);
    axis(handle.y, low.y, high.y, delta.y, minSize.y, any ? keep.min().y : high.y, any ? keep.max().y : low.y);
    return {low, high - low};
}

} // namespace kuml
