#include "layout/hierarchy.h"
#include "layout/layout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>

namespace kuml {

namespace {

constexpr float kInfinity = std::numeric_limits<float>::infinity();

// The free position closest to where `node` is now, at least `gap` away from
// every obstacle and not left of or above `limit`. The best position is either
// unchanged in x or touches an obstacle, so only those columns are examined.
Vec2 nearestFree(const Rect& node, const std::vector<Rect>& obstacles, float gap, Vec2 limit) {
    std::vector<float> columns{std::max(node.pos.x, limit.x)};
    for (const Rect& o : obstacles) {
        // Whole units, so that rounding errors cannot leave a tiny overlap.
        const float left = std::floor(o.pos.x - gap - node.size.x);
        if (left >= limit.x)
            columns.push_back(left);
        columns.push_back(std::max(limit.x, std::ceil(o.max().x + gap)));
    }
    std::sort(columns.begin(), columns.end(), [&](float a, float b) {
        const float da = std::abs(a - node.pos.x);
        const float db = std::abs(b - node.pos.x);
        return da != db ? da < db : a < b;
    });
    columns.erase(std::unique(columns.begin(), columns.end()), columns.end());

    Vec2 best = node.pos;
    float bestDistance = kInfinity;
    std::vector<std::pair<float, float>> blocked; // forbidden y, open intervals
    for (const float x : columns) {
        const float dx = std::abs(x - node.pos.x);
        if (dx >= bestDistance)
            break;
        blocked.clear();
        for (const Rect& o : obstacles)
            if (x > o.pos.x - gap - node.size.x && x < o.max().x + gap)
                blocked.emplace_back(std::floor(o.pos.y - gap - node.size.y), std::ceil(o.max().y + gap));
        std::sort(blocked.begin(), blocked.end());

        const float start = std::max(node.pos.y, limit.y);
        float up = start;
        float down = start;
        for (const auto& [low, high] : blocked)
            if (low < down && down < high)
                down = high;
        // Going up needs the intervals by their upper end.
        std::sort(blocked.begin(), blocked.end(), [](auto a, auto b) { return a.second > b.second; });
        for (const auto& [low, high] : blocked)
            if (low < up && up < high)
                up = low;
        for (const float y : {down, up}) {
            const float distance = std::hypot(dx, y - node.pos.y);
            if (y >= limit.y && distance < bestDistance) {
                bestDistance = distance;
                best = {x, y};
            }
        }
    }
    return best;
}

// Moves siblings until none of them overlap, and records how far each one went.
void separate(const std::vector<int>& siblings, std::vector<Rect>& bounds, std::vector<Vec2>& shift,
              float gap, Vec2 limit) {
    const auto overlaps = [&](int a, int b) { return bounds[a].intersects(bounds[b]); };
    std::vector<int> order = siblings;
    std::vector<int> conflicts(bounds.size(), 0);
    for (std::size_t i = 0; i < siblings.size(); ++i)
        for (std::size_t j = i + 1; j < siblings.size(); ++j)
            if (overlaps(siblings[i], siblings[j])) {
                ++conflicts[siblings[i]];
                ++conflicts[siblings[j]];
            }
    // Nodes without a conflict stay, then the largest ones.
    const auto area = [&](int i) { return bounds[i].size.x * bounds[i].size.y; };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        const bool freeA = conflicts[a] == 0;
        const bool freeB = conflicts[b] == 0;
        return freeA != freeB ? freeA : area(a) > area(b);
    });

    std::vector<Rect> placed;
    std::vector<int> movers;
    for (const int i : order) {
        const bool stays = conflicts[i] == 0 || std::none_of(placed.begin(), placed.end(), [&](const Rect& other) {
            return bounds[i].intersects(other);
        });
        if (stays)
            placed.push_back(bounds[i]);
        else
            movers.push_back(i);
    }
    for (const int i : movers) {
        const Vec2 pos = nearestFree(bounds[i], placed, gap, limit);
        shift[i] = pos - bounds[i].pos;
        bounds[i].pos = pos;
        placed.push_back(bounds[i]);
    }
}

} // namespace

NodeBounds resolveOverlaps(const Diagram& diagram, float gap) {
    if (diagram.kind == DiagramKind::Sequence)
        return {};
    gap = std::isfinite(gap) ? std::max(gap, 0.0f) : 0.0f;

    const Hierarchy tree(diagram);
    std::vector<Rect> before;
    for (const NodeView* node : tree.nodes)
        before.push_back(saneRect(node->bounds));

    // Inside out: `bounds` and `shift` ignore the movement of ancestors until the end.
    std::vector<Rect> bounds = before;
    std::vector<Vec2> shift(tree.size());
    for (auto it = tree.topDown.rbegin(); it != tree.topDown.rend(); ++it) {
        const std::vector<int>& children = tree.children[*it];
        if (children.empty())
            continue;
        // Nothing moves above the topmost child, because the header is there.
        Vec2 limit{kInfinity, kInfinity};
        for (const int child : children)
            limit = {std::min(limit.x, before[child].pos.x), std::min(limit.y, before[child].pos.y)};
        separate(children, bounds, shift, gap, limit);

        Vec2 low = bounds[*it].min();
        Vec2 high = bounds[*it].max();
        for (const int child : children) {
            const Rect& c = bounds[child];
            const float margin = c == before[child] ? 0.0f : kNodePadding;
            if (c.pos.x < low.x)
                low.x = c.pos.x - kNodePadding;
            if (c.pos.y < low.y)
                low.y = c.pos.y - kNodePadding;
            if (c.max().x + margin > high.x)
                high.x = c.max().x + kNodePadding;
            if (c.max().y + margin > high.y)
                high.y = c.max().y + kNodePadding;
        }
        if (low != bounds[*it].min() || high != bounds[*it].max())
            bounds[*it] = {low, high - low};
    }
    separate(tree.roots, bounds, shift, gap, {-kInfinity, -kInfinity});

    NodeBounds result;
    for (const int i : tree.topDown) {
        if (const int parent = tree.parent[i]; parent != Hierarchy::kNone) {
            bounds[i].pos = bounds[i].pos + shift[parent];
            shift[i] = shift[i] + shift[parent];
        }
        if (bounds[i] != tree.nodes[i]->bounds)
            result.emplace(tree.nodes[i]->id, bounds[i]);
    }
    return result;
}

} // namespace kuml
