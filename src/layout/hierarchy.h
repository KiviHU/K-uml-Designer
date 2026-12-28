#pragma once

// Internal to src/layout: the nesting of nodes, by index instead of id.

#include "core/view/diagram.h"

#include <cstddef>
#include <map>
#include <vector>

namespace kuml {

struct Hierarchy {
    static constexpr int kNone = -1;

    std::vector<const NodeView*> nodes; // in the order of their ids
    std::map<ViewId, int> index;
    std::vector<int> parent; // kNone for top level nodes
    std::vector<std::vector<int>> children;
    std::vector<int> roots;
    std::vector<int> topDown; // every parent comes before its children

    // A missing parent, or one that would close a cycle, counts as none.
    explicit Hierarchy(const Diagram& diagram);

    std::size_t size() const { return nodes.size(); }
};

// Sizes from a file may be negative or not a number.
Rect saneRect(const Rect& rect);

} // namespace kuml
