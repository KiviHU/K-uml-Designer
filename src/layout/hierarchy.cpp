#include "layout/hierarchy.h"

#include <cmath>
#include <cstdint>

namespace kuml {

Hierarchy::Hierarchy(const Diagram& diagram) {
    for (const auto& [id, node] : diagram.nodes) {
        index.emplace(id, static_cast<int>(nodes.size()));
        nodes.push_back(&node);
    }
    parent.assign(size(), kNone);
    children.resize(size());
    for (std::size_t i = 0; i < size(); ++i)
        if (const auto it = index.find(nodes[i]->parent); it != index.end())
            parent[i] = it->second;

    // Follow the parents of every node; meeting the current path is a cycle.
    std::vector<std::uint8_t> state(size(), 0); // 0 new, 1 on the path, 2 done
    for (std::size_t i = 0; i < size(); ++i) {
        std::vector<int> path;
        int at = static_cast<int>(i);
        while (at != kNone && state[at] == 0) {
            state[at] = 1;
            path.push_back(at);
            at = parent[at];
        }
        if (at != kNone && state[at] == 1)
            parent[path.back()] = kNone;
        for (const int done : path)
            state[done] = 2;
    }

    for (std::size_t i = 0; i < size(); ++i)
        (parent[i] == kNone ? roots : children[parent[i]]).push_back(static_cast<int>(i));
    topDown = roots;
    for (std::size_t i = 0; i < topDown.size(); ++i) {
        const std::vector<int>& next = children[topDown[i]];
        topDown.insert(topDown.end(), next.begin(), next.end());
    }
}

Rect saneRect(const Rect& rect) {
    const auto finite = [](float v) { return std::isfinite(v) ? v : 0.0f; };
    const auto size = [&](float v) { return v > 0.0f ? finite(v) : 0.0f; };
    return {{finite(rect.pos.x), finite(rect.pos.y)}, {size(rect.size.x), size(rect.size.y)}};
}

} // namespace kuml
