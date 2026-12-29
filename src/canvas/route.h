#pragma once

// The geometry of lines between nodes. Pure functions without ImGui.
//
// An EdgeView stores only the corners the user placed (`bends`). The full line,
// here called the route, is computed from them and the outlines of both nodes:
// route[0] and route.back() lie on the borders, everything between is a corner.
// Corner and segment numbers in this file are indices into the route; segment i
// runs from route[i] to route[i + 1].

#include "core/geometry.h"
#include "core/view/diagram.h"
#include "layout/node_content.h"

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace kuml {

using Points = std::vector<Vec2>;

struct NodeOutline {
    Rect bounds;
    NodeShape shape = NodeShape::Rectangle;
    friend bool operator==(const NodeOutline&, const NodeOutline&) = default;
};

struct EdgeShape {
    NodeOutline source;
    NodeOutline target;
    bool selfLoop = false; // both ends on the same node
    RouteStyle style = RouteStyle::Orthogonal;
    Points bends;
    // Sideways offset of a line without bends, so that several lines between the
    // same two nodes do not lie on top of each other. Loops grow by it.
    float lane = 0.0f;
    // Shortest first and last segment that still holds the marks of that end.
    float sourceStub = 0.0f;
    float targetStub = 0.0f;
};

enum class NodeSide { Left, Right, Top, Bottom };

// The point on a side of the node at `at`: a y for Left and Right, else an x.
Vec2 sidePort(const NodeOutline& node, NodeSide side, float at);
// The part of a side where new lines attach, as {low, high}.
std::pair<float, float> portRange(const NodeOutline& node, NodeSide side);

// Where the ray from the centre of the node towards `toward` crosses its border.
Vec2 borderPoint(const NodeOutline& node, Vec2 toward);

// The full line, at least two points. In Orthogonal style every segment is
// horizontal or vertical, whatever the bends are: missing corners are added.
Points computeRoute(const EdgeShape& edge);

// Each of the following returns the new bends. Corners that end up on a straight
// line are merged.
Points moveCorner(const EdgeShape& edge, std::size_t corner, Vec2 to);
// Orthogonal: shifts the segment sideways, its neighbours follow.
// Free: inserts a new corner at `to`.
Points moveSegment(const EdgeShape& edge, std::size_t segment, Vec2 to);
Points removeCorner(const EdgeShape& edge, std::size_t corner);
Points convertStyle(const EdgeShape& edge, RouteStyle style);
// Keeps the line attached after one or both nodes have moved or changed size.
Points followNodes(const EdgeShape& before, const NodeOutline& source, const NodeOutline& target);

// Removes duplicate points and corners on a straight line.
Points simplify(const Points& points, float tolerance = 0.5f);

// --- Positions along a line --------------------------------------------------

float length(const Points& points);
struct LinePosition {
    Vec2 point;
    Vec2 direction{1.0f, 0.0f}; // unit vector towards the target
};
LinePosition positionAt(const Points& points, float t); // t is 0..1 of the length

struct LineHit {
    std::size_t segment = 0;
    float t = 0.0f; // 0..1 of the whole length
    Vec2 point;     // the closest point on the line
    float distance = 0.0f;
};
LineHit closestPoint(const Points& points, Vec2 to);

// --- Handles -----------------------------------------------------------------

enum class EdgeHandleKind { Source, Target, Corner, Middle };
struct EdgeHandle {
    EdgeHandleKind kind = EdgeHandleKind::Corner;
    std::size_t index = 0; // of the corner, or of the segment for Middle
    Vec2 position;
};
// Segments shorter than minSegment get no middle handle, as it would cover the
// handles of the corners.
std::vector<EdgeHandle> edgeHandles(const Points& route, float minSegment);
std::optional<EdgeHandle> hitHandle(const std::vector<EdgeHandle>& handles, Vec2 at, float radius);

// Aligns a dragged corner or segment with its neighbours, so that small steps
// disappear, or else with the grid. A grid of 0 means no grid.
Vec2 snapCorner(const Points& route, std::size_t corner, Vec2 to, float grid, float tolerance);
Vec2 snapSegment(const Points& route, std::size_t segment, Vec2 to, float grid, float tolerance);

} // namespace kuml
