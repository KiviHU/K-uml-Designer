#pragma once

// Sizing and arranging nodes. Implemented by task E. The functions only
// compute; the caller applies the result in a Transaction.

#include "core/project.h"
#include "layout/node_content.h"

#include <functional>
#include <map>
#include <vector>

namespace kuml {

using DescribeNode = std::function<NodeContent(const NodeView&)>;
using NodeBounds = std::map<ViewId, Rect>; // only nodes that change

inline constexpr float kNodePadding = 8.0f;

// The smallest size at which every line fits without wrapping.
Vec2 fitSize(const NodeContent& content, const ITextMeasurer& measurer);

// "Fit to content" for the given nodes; an empty list means all of them.
// Works from the inside out and grows enclosing containers.
NodeBounds fitToContent(const Diagram& diagram, const std::vector<ViewId>& nodes,
                        const DescribeNode& describe, const ITextMeasurer& measurer);

// Pushes overlapping nodes apart and moves as little as possible.
NodeBounds resolveOverlaps(const Diagram& diagram, float gap = 20.0f);

struct ArrangeResult {
    NodeBounds nodes;
    std::map<ViewId, std::vector<Vec2>> bends;
};
// Layered arrangement for class, use case, state and activity diagrams.
ArrangeResult arrange(const Diagram& diagram);

} // namespace kuml
