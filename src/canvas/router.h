#pragma once

// Orthogonal routes around nodes, for lines the user has not bent. A route is a
// pure function of the two ends, the lane and the nodes near the line, so it
// does not depend on the order or history of changes. Pure functions without
// ImGui.

#include "canvas/route.h"

#include <cstddef>
#include <map>
#include <set>

namespace kuml {

struct Obstacle {
    Rect bounds;
    bool container = false;
    friend bool operator==(const Obstacle&, const Obstacle&) = default;
};

// The route of a line without bends. It keeps a distance from nodes where there
// is room, and its first and last piece hold the marks (EdgeShape's stubs).
// `nodes` may include the ends themselves: nodes that contain or overlap an end
// are no obstacles, and neither are containers that stand in a row with such a
// one, like activity partitions. Falls back to computeRoute() if there is no way
// around. `searched` receives the area whose nodes decided the result; it is
// empty if computeRoute() already kept its distance, and everything if the whole
// diagram was searched.
struct RouteArea {
    std::optional<Rect> window;
    bool everything = false;
};
Points routeAround(const EdgeShape& edge, const std::vector<Obstacle>& nodes, RouteArea* searched = nullptr);

// Whether a piece of the line runs through the inside of the rectangle.
bool crosses(const Points& route, const Rect& rect);

// Remembers routes and recomputes only those a change can affect.
class RouteCache {
public:
    // Call with all nodes of the diagram before asking for routes.
    void update(std::map<ViewId, Obstacle> nodes);
    const Points& route(ViewId edge, const EdgeShape& shape);
    std::size_t computed() const { return computed_; } // routes computed so far

private:
    struct Entry {
        EdgeShape shape;
        Points route;
        RouteArea area;
    };
    std::map<ViewId, Obstacle> nodes_;
    std::vector<Obstacle> list_;
    std::map<ViewId, Entry> entries_;
    std::size_t computed_ = 0;
};

} // namespace kuml
