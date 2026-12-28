#pragma once

// Moving and resizing nodes. Pure functions without ImGui.

#include "core/geometry.h"
#include "core/view/diagram.h"

#include <array>
#include <cmath>
#include <optional>
#include <set>
#include <vector>

namespace kuml {

inline float snapToGrid(float v, float grid) { return grid > 0.0f ? std::round(v / grid) * grid : v; }
inline Vec2 snapToGrid(Vec2 v, float grid) { return {snapToGrid(v.x, grid), snapToGrid(v.y, grid)}; }

Rect unite(const Rect& a, const Rect& b);
Rect grow(const Rect& r, float by);
Rect rectFromCorners(Vec2 a, Vec2 b);

// The given nodes and everything nested in them. Views that are not nodes of
// the diagram are left out.
std::set<ViewId> withDescendants(const Diagram& diagram, const std::set<ViewId>& nodes);

// All nodes, enclosing ones before the nodes inside them.
std::vector<ViewId> drawingOrder(const Diagram& diagram);

// The eight handles around a selected node: -1, 0 or 1 per axis.
struct ResizeHandle {
    int x = 0;
    int y = 0;
    friend bool operator==(const ResizeHandle&, const ResizeHandle&) = default;
};
inline constexpr std::array<ResizeHandle, 8> kResizeHandles{
    {{-1, -1}, {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}}};
Vec2 handlePosition(const Rect& bounds, ResizeHandle handle);

// Drags the sides named by the handle by `delta`; the other sides stay in place.
// `keepInside` is never cut off, for instance the children of a container.
Rect resize(const Rect& bounds, ResizeHandle handle, Vec2 delta, Vec2 minSize, float grid,
            const std::optional<Rect>& keepInside = std::nullopt);

} // namespace kuml
