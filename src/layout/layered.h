#pragma once

// Internal to src/layout: layered drawing of one flat graph, top to bottom.
// It knows nothing about UML; arrange.cpp translates diagrams into graphs.
//
// The steps are the usual ones (Sugiyama): break cycles, assign layers, order
// each layer to avoid crossings, assign coordinates, route the lines.

#include "core/geometry.h"

#include <vector>

namespace kuml {

inline constexpr float kNodeGap = 40.0f;  // between neighbours in a layer
inline constexpr float kLayerGap = 60.0f; // between layers, more if many lines pass

// Where an edge touches a node. A node may stand for a container, so the line
// can lead to something nested in it.
struct GraphEnd {
    int node = 0;
    int port = 0;        // ends with the same port share `width`
    float offset = 0.0f; // centre of the port, from the centre of the node
    float width = 0.0f;
};

struct GraphEdge {
    GraphEnd upper, lower;   // `upper` should be placed above `lower`
    bool strong = false;     // never turned around to break a cycle of other edges
    bool orthogonal = true;  // otherwise sloped lines are fine
};

struct Graph {
    std::vector<Vec2> nodes; // sizes
    std::vector<GraphEdge> edges;
};

// Fixed layers, for graphs that have to line up with each other. Rows may be
// empty; distances between them are kLayerGap.
struct GraphRows {
    std::vector<int> row;      // per node
    std::vector<float> height; // per row
};

struct GraphLayout {
    std::vector<Vec2> positions;          // top left corners, starting at (0, 0)
    std::vector<std::vector<Vec2>> bends; // per edge, from upper to lower
    Vec2 size;
};

// The layer of every node, starting at 0. Self connections are ignored.
std::vector<int> assignLayers(const Graph& graph);

GraphLayout layoutGraph(const Graph& graph, const GraphRows* rows = nullptr);

} // namespace kuml
