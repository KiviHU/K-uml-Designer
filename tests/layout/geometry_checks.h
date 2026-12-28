#pragma once

#include "core/project.h"
#include "layout/layout.h"

#include <doctest/doctest.h>

#include <map>

namespace kuml {

inline void applyTo(Diagram& diagram, const NodeBounds& nodes) {
    for (const auto& [id, bounds] : nodes)
        diagram.nodes.at(id).bounds = bounds;
}

inline void applyTo(Diagram& diagram, const ArrangeResult& result) {
    applyTo(diagram, result.nodes);
    for (const auto& [id, bends] : result.bends)
        diagram.edges.at(id).bends = bends;
}

// No two siblings overlap and every node lies inside its parent.
inline void checkNesting(const Diagram& diagram) {
    std::size_t overlaps = 0;
    std::size_t outside = 0;
    for (auto a = diagram.nodes.begin(); a != diagram.nodes.end(); ++a) {
        const Rect& r = a->second.bounds;
        for (auto b = std::next(a); b != diagram.nodes.end(); ++b)
            overlaps += a->second.parent == b->second.parent && r.intersects(b->second.bounds);
        if (const auto parent = diagram.nodes.find(a->second.parent); parent != diagram.nodes.end())
            outside += !(parent->second.bounds.contains(r.min()) && parent->second.bounds.contains(r.max()));
    }
    CHECK(overlaps == 0);
    CHECK(outside == 0);
}

} // namespace kuml
