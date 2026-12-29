#include "canvas/router.h"

#include "canvas/node_edit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <queue>
#include <tuple>

namespace kuml {

namespace {

constexpr float kClearance = 12.0f;  // wanted distance from nodes
constexpr float kKeep = 10.0f;       // a line this far from every node stays
constexpr float kHalf = 5.0f;        // where kClearance does not fit
constexpr float kTight = 2.0f;       // for narrow gaps
constexpr float kTurnCost = 40.0f;   // a corner is as bad as this much length
constexpr float kSamePlace = 0.5f;   // grid lines closer than this are one
constexpr std::size_t kMaxSteps = 600000; // of one search

// Directions of a step. Opposite ones differ in the lowest bit.
enum Direction : int { East, West, South, North };
constexpr int kDx[] = {1, -1, 0, 0};
constexpr int kDy[] = {0, 0, 1, -1};

constexpr NodeSide kSides[] = {NodeSide::Right, NodeSide::Left, NodeSide::Bottom, NodeSide::Top};
constexpr int kOutward[] = {East, West, South, North}; // of kSides

bool covers(const Rect& outer, const Rect& inner) {
    return outer.contains(inner.min()) && outer.contains(inner.max());
}

// The insides overlap; touching does not count.
bool overlaps(const Rect& a, const Rect& b) {
    return a.min().x < b.max().x && b.min().x < a.max().x && a.min().y < b.max().y && b.min().y < a.max().y;
}

bool segmentCrosses(Vec2 a, Vec2 b, const Rect& rect) {
    const Rect inner = grow(rect, -kSamePlace);
    if (inner.size.x <= 0.0f || inner.size.y <= 0.0f)
        return false;
    // Liang-Barsky: the part of a + t (b - a) inside the rectangle.
    const Vec2 d = b - a;
    const float p[] = {-d.x, d.x, -d.y, d.y};
    const float q[] = {a.x - inner.min().x, inner.max().x - a.x, a.y - inner.min().y, inner.max().y - a.y};
    float enter = 0.0f;
    float leave = 1.0f;
    for (int i = 0; i < 4; ++i) {
        if (p[i] == 0.0f) {
            if (q[i] <= 0.0f)
                return false;
            continue;
        }
        const float t = q[i] / p[i];
        if (p[i] < 0.0f)
            enter = std::max(enter, t);
        else
            leave = std::min(leave, t);
    }
    return enter < leave;
}

// The nodes a line between these ends has to avoid.
std::vector<Rect> relevant(const EdgeShape& edge, const std::vector<Obstacle>& nodes) {
    const Rect& s = edge.source.bounds;
    const Rect& t = edge.target.bounds;
    const bool nested = covers(s, t) || covers(t, s);
    std::vector<Rect> result;
    std::vector<Rect> holders;    // containers that are no obstacles
    std::vector<Rect> containers; // those that may still become one of them
    for (const Obstacle& node : nodes) {
        const Rect& r = node.bounds;
        if (r == s || r == t)
            continue;
        const bool holds = covers(r, s) || covers(r, t);
        // What lies inside an end only matters if the other end is in there too.
        const bool inside = covers(s, r) || covers(t, r);
        if (holds || (inside ? !nested : overlaps(r, s) || overlaps(r, t))) {
            if (holds && node.container)
                holders.push_back(r);
            continue;
        }
        if (node.container)
            containers.push_back(r);
        else
            result.push_back(r);
    }
    for (const Rect& end : {s, t})
        if (std::any_of(nodes.begin(), nodes.end(),
                        [&](const Obstacle& n) { return n.container && n.bounds == end; }))
            holders.push_back(end);

    // Partitions next to each other: same top and height, or same left and width.
    const auto near = [](float a, float b) { return std::abs(a - b) <= 1.0f; };
    const auto beside = [&](const Rect& a, const Rect& b) {
        const bool row = near(a.min().y, b.min().y) && near(a.max().y, b.max().y) &&
                         (near(a.max().x, b.min().x) || near(b.max().x, a.min().x));
        const bool column = near(a.min().x, b.min().x) && near(a.max().x, b.max().x) &&
                            (near(a.max().y, b.min().y) || near(b.max().y, a.min().y));
        return row || column;
    };
    for (std::size_t i = 0; i < holders.size(); ++i) {
        const Rect holder = holders[i];
        const auto joined = std::partition(containers.begin(), containers.end(),
                                           [&](const Rect& r) { return !beside(r, holder); });
        holders.insert(holders.end(), joined, containers.end());
        containers.erase(joined, containers.end());
    }
    result.insert(result.end(), containers.begin(), containers.end());
    return result;
}

bool clear(const Points& route, const std::vector<Rect>& obstacles) {
    return std::none_of(obstacles.begin(), obstacles.end(), [&](const Rect& r) { return crosses(route, r); });
}

// Far enough from every node, with room for the marks at the ends.
bool comfortable(const EdgeShape& edge, const Points& route, const std::vector<Rect>& obstacles) {
    if (route.size() > 2) {
        if (length({route[0], route[1]}) < edge.sourceStub - kSamePlace ||
            length({route[route.size() - 2], route.back()}) < edge.targetStub - kSamePlace)
            return false;
    }
    return std::none_of(obstacles.begin(), obstacles.end(),
                        [&](const Rect& r) { return crosses(route, grow(r, kKeep)); });
}

void uniqueSorted(std::vector<float>& values) {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end(),
                             [](float a, float b) { return std::abs(a - b) <= kSamePlace; }),
                 values.end());
}

std::size_t indexOf(const std::vector<float>& values, float v) {
    const auto it = std::lower_bound(values.begin(), values.end(), v - kSamePlace);
    return static_cast<std::size_t>(it - values.begin());
}

// A place where the line may leave or reach an end.
struct Port {
    Vec2 border;
    Vec2 start; // one clearance away, a point of the grid
    NodeSide side = NodeSide::Right;
    int outward = East;
    float cost = 0.0f;
};

// The ports of one end. `inward` is set for a node that encloses the other end.
// `extra` adds a port for every coordinate that lies on a side.
void addPorts(std::vector<Port>& ports, const NodeOutline& node, const Rect& other, float lane, float reach,
              bool inward, const std::array<std::vector<float>, 2>* extra) {
    for (int i = 0; i < 4; ++i) {
        const NodeSide side = kSides[i];
        const bool vertical = i < 2;
        const auto [low, high] = portRange(node, side);
        const Vec2 centre = node.bounds.center();
        const float middle = vertical ? centre.y : centre.x;
        const float from = vertical ? std::max(node.bounds.min().y, other.min().y)
                                    : std::max(node.bounds.min().x, other.min().x);
        const float to = vertical ? std::min(node.bounds.max().y, other.max().y)
                                  : std::min(node.bounds.max().x, other.max().x);
        std::vector<float> at{std::clamp(middle + lane, low, high)};
        if (from < to) // straight opposite the other end
            at.push_back(std::clamp((from + to) * 0.5f + lane, low, high));
        if (extra)
            for (const float v : (*extra)[vertical ? 1 : 0])
                if (v >= low && v <= high)
                    at.push_back(v);
        uniqueSorted(at);
        const int direction = inward ? kOutward[i] ^ 1 : kOutward[i];
        for (const float v : at) {
            Port port;
            port.border = sidePort(node, side, v);
            const float edge = i == 0   ? node.bounds.max().x
                               : i == 1 ? node.bounds.min().x
                               : i == 2 ? node.bounds.max().y
                                        : node.bounds.min().y;
            const float out = edge + static_cast<float>(kDx[direction] + kDy[direction]) * reach;
            port.start = vertical ? Vec2{out, v} : Vec2{v, out};
            port.side = side;
            port.outward = direction;
            port.cost = 0.3f * std::abs(v - middle - lane); // the middle looks best
            ports.push_back(port);
        }
    }
}

// A* over the grid of all node edges. Empty if there is no way.
Points search(const EdgeShape& edge, const std::vector<Rect>& obstacles, const std::optional<Rect>& window,
              float c, bool allPorts, bool stubs = true) {
    const Rect& s = edge.source.bounds;
    const Rect& t = edge.target.bounds;
    const bool sInside = covers(t, s);
    const bool tInside = covers(s, t);

    // The ends block their own inside, unless the line runs in there.
    std::vector<Rect> blocking;
    blocking.reserve(obstacles.size() + 2);
    for (const Rect& r : obstacles)
        blocking.push_back(grow(r, c));
    if (!tInside)
        blocking.push_back(grow(s, c));
    if (!sInside)
        blocking.push_back(grow(t, c));

    std::array<std::vector<float>, 2> lines; // x and y
    auto& [xs, ys] = lines;
    const auto addRect = [&](const Rect& r) {
        xs.insert(xs.end(), {r.min().x, r.max().x});
        ys.insert(ys.end(), {r.min().y, r.max().y});
    };
    for (const Rect& r : blocking)
        addRect(r);
    addRect(grow(s, tInside ? -c : c));
    addRect(grow(t, sInside ? -c : c));
    if (window)
        addRect(*window);
    else
        addRect(grow(unite(s, t), 4 * c));
    // Halfway between the ends, so that steps are centred.
    for (const auto& [a0, a1, b0, b1, axis] : {std::tuple{s.min().x, s.max().x, t.min().x, t.max().x, 0},
                                               std::tuple{s.min().y, s.max().y, t.min().y, t.max().y, 1}})
        if (std::max(a0, b0) > std::min(a1, b1))
            lines[static_cast<std::size_t>(axis)].push_back((std::max(a0, b0) + std::min(a1, b1)) * 0.5f);

    std::vector<Port> starts;
    std::vector<Port> goals;
    const std::array<std::vector<float>, 2> grid = lines;
    const float startOut = stubs ? std::max(c, edge.sourceStub) : c;
    const float goalOut = stubs ? std::max(c, edge.targetStub) : c;
    addPorts(starts, edge.source, t, edge.lane, startOut, tInside, allPorts ? &grid : nullptr);
    addPorts(goals, edge.target, s, edge.lane, goalOut, sInside, allPorts ? &grid : nullptr);
    for (const auto* ports : {&starts, &goals})
        for (const Port& port : *ports) {
            xs.push_back(port.start.x);
            ys.push_back(port.start.y);
        }
    if (window) { // nothing outside: nodes there have not been looked at
        std::erase_if(xs, [&](float x) { return x < window->min().x - kSamePlace || x > window->max().x + kSamePlace; });
        std::erase_if(ys, [&](float y) { return y < window->min().y - kSamePlace || y > window->max().y + kSamePlace; });
    }
    uniqueSorted(xs);
    uniqueSorted(ys);
    const std::size_t nx = xs.size();
    const std::size_t ny = ys.size();
    if (nx < 2 || ny < 2 || nx * ny > 2000000)
        return {};

    // Which steps between neighbouring points run through a node.
    std::vector<std::uint8_t> blockedEast(nx * ny, 0);
    std::vector<std::uint8_t> blockedSouth(nx * ny, 0);
    for (const Rect& r : blocking) {
        const std::size_t left = indexOf(xs, r.min().x);
        const std::size_t top = indexOf(ys, r.min().y);
        const auto inside = [](float v, float low, float high) {
            return v > low + kSamePlace && v < high - kSamePlace;
        };
        for (std::size_t j = top; j < ny && ys[j] < r.max().y; ++j)
            for (std::size_t i = left > 0 ? left - 1 : 0; i + 1 < nx && xs[i] < r.max().x - kSamePlace; ++i)
                if (inside(ys[j], r.min().y, r.max().y) && xs[i + 1] > r.min().x + kSamePlace)
                    blockedEast[j * nx + i] = 1;
        for (std::size_t i = left; i < nx && xs[i] < r.max().x; ++i)
            for (std::size_t j = top > 0 ? top - 1 : 0; j + 1 < ny && ys[j] < r.max().y - kSamePlace; ++j)
                if (inside(xs[i], r.min().x, r.max().x) && ys[j + 1] > r.min().y + kSamePlace)
                    blockedSouth[j * nx + i] = 1;
    }

    // The vertex of a port, if the line can get there from the border.
    const auto vertexOf = [&](const Port& port) -> std::optional<std::size_t> {
        const std::size_t i = indexOf(xs, port.start.x);
        const std::size_t j = indexOf(ys, port.start.y);
        if (i >= nx || j >= ny || std::abs(xs[i] - port.start.x) > kSamePlace ||
            std::abs(ys[j] - port.start.y) > kSamePlace)
            return std::nullopt;
        for (const Rect& r : obstacles)
            if (segmentCrosses(port.border, port.start, r))
                return std::nullopt;
        return j * nx + i;
    };

    const std::size_t states = nx * ny * 4;
    constexpr float kInfinite = std::numeric_limits<float>::max();
    std::vector<float> cost(states, kInfinite);
    std::vector<std::size_t> parent(states, states);
    std::vector<std::size_t> startPort(states, 0);
    std::vector<std::pair<std::size_t, std::size_t>> goalAt; // vertex, port
    Rect goalArea{};
    for (std::size_t k = 0; k < goals.size(); ++k)
        if (const auto v = vertexOf(goals[k])) {
            const Rect point{goals[k].start, {}};
            goalArea = goalAt.empty() ? point : unite(goalArea, point);
            goalAt.emplace_back(*v, k);
        }
    if (goalAt.empty())
        return {};
    std::sort(goalAt.begin(), goalAt.end());

    const auto estimate = [&](std::size_t v) {
        const float x = xs[v % nx];
        const float y = ys[v / nx];
        return std::max({goalArea.min().x - x, x - goalArea.max().x, 0.0f}) +
               std::max({goalArea.min().y - y, y - goalArea.max().y, 0.0f});
    };
    // Ordered by estimate, then by the longer way behind, then by number: the
    // result never depends on chance. State `states` stands for "arrived".
    using Entry = std::tuple<float, float, std::size_t>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
    for (std::size_t k = 0; k < starts.size(); ++k)
        if (const auto v = vertexOf(starts[k])) {
            const std::size_t state = *v * 4 + static_cast<std::size_t>(starts[k].outward);
            if (starts[k].cost < cost[state]) {
                cost[state] = starts[k].cost;
                startPort[state] = k;
                open.emplace(cost[state] + estimate(*v), -cost[state], state);
            }
        }

    float best = kInfinite;
    std::size_t last = states;
    std::size_t lastPort = 0;
    std::size_t steps = 0;
    while (!open.empty() && steps++ < kMaxSteps) {
        const auto [total, negated, state] = open.top();
        open.pop();
        if (state == states)
            break;
        const float g = -negated;
        if (g > cost[state])
            continue;
        const std::size_t v = state / 4;
        const int direction = static_cast<int>(state % 4);
        for (auto it = std::lower_bound(goalAt.begin(), goalAt.end(), std::pair{v, std::size_t{0}});
             it != goalAt.end() && it->first == v; ++it) {
            const Port& port = goals[it->second];
            const int wanted = port.outward ^ 1;
            if ((direction ^ 1) == wanted) // turning back would shorten the last piece
                continue;
            const float done = g + port.cost + (direction == wanted ? 0.0f : kTurnCost);
            if (done < best) {
                best = done;
                last = state;
                lastPort = it->second;
                open.emplace(done, -done, states);
            }
        }
        const std::size_t i = v % nx;
        const std::size_t j = v / nx;
        for (int d = 0; d < 4; ++d) {
            if (d == (direction ^ 1))
                continue;
            if ((d == East && (i + 1 >= nx || blockedEast[v])) || (d == West && (i == 0 || blockedEast[v - 1])) ||
                (d == South && (j + 1 >= ny || blockedSouth[v])) || (d == North && (j == 0 || blockedSouth[v - nx])))
                continue;
            const std::size_t ni = d == East ? i + 1 : d == West ? i - 1 : i;
            const std::size_t nj = d == South ? j + 1 : d == North ? j - 1 : j;
            const std::size_t next = (nj * nx + ni) * 4 + static_cast<std::size_t>(d);
            const float ng = g + std::abs(xs[ni] - xs[i]) + std::abs(ys[nj] - ys[j]) +
                             (d == direction ? 0.0f : kTurnCost);
            if (ng < cost[next]) {
                cost[next] = ng;
                parent[next] = state;
                startPort[next] = startPort[state];
                open.emplace(ng + estimate(nj * nx + ni), -ng, next);
            }
        }
    }
    if (last == states)
        return {};

    Points route;
    for (std::size_t state = last; state < states; state = parent[state]) {
        const std::size_t v = state / 4;
        route.push_back({xs[v % nx], ys[v / nx]});
    }
    std::reverse(route.begin(), route.end());
    // The border points follow the grid, whose lines may be merged ones: every
    // piece stays straight.
    const auto border = [](const NodeOutline& node, const Port& port, Vec2 vertex) {
        const bool sideways = port.side == NodeSide::Left || port.side == NodeSide::Right;
        return sidePort(node, port.side, sideways ? vertex.y : vertex.x);
    };
    const Vec2 first = border(edge.source, starts[startPort[last]], route.front());
    const Vec2 end = border(edge.target, goals[lastPort], route.back());
    route.insert(route.begin(), first);
    route.push_back(end);
    return simplify(route);
}

} // namespace

bool crosses(const Points& route, const Rect& rect) {
    for (std::size_t i = 1; i < route.size(); ++i)
        if (segmentCrosses(route[i - 1], route[i], rect))
            return true;
    return false;
}

Points routeAround(const EdgeShape& edge, const std::vector<Obstacle>& nodes, RouteArea* searched) {
    RouteArea area;
    Points route = computeRoute(edge);
    if (!edge.bends.empty() || edge.selfLoop || edge.style != RouteStyle::Orthogonal) {
        if (searched)
            *searched = area;
        return route;
    }
    const std::vector<Rect> obstacles = relevant(edge, nodes);
    if (!comfortable(edge, route, obstacles)) {
        // The sides of a pair of lines go around at different distances.
        const float wide = edge.lane >= 0.0f ? kClearance + edge.lane : kClearance + kHalf - edge.lane;
        const Rect ends = unite(edge.source.bounds, edge.target.bounds);
        // A line that is merely close is only worth a slightly longer way.
        const bool through = !clear(route, obstacles);
        const float longest = through ? std::numeric_limits<float>::max() : 1.3f * length(route) + 60.0f;
        bool found = false;
        float tried = 0.0f; // the result depends on the nodes this near
        // Near the line first: cheaper, and far changes cannot move the line.
        for (const auto& [margin, c] : {std::pair{120.0f, wide}, std::pair{480.0f, wide}, std::pair{120.0f, kHalf}}) {
            const Rect window = grow(ends, margin);
            tried = std::max(tried, margin);
            std::vector<Rect> near;
            for (const Rect& r : obstacles)
                if (overlaps(grow(r, wide), window))
                    near.push_back(r);
            Points around = search(edge, near, window, c, false);
            if (!around.empty() && length(around) <= longest) {
                route = std::move(around);
                area.window = grow(ends, tried);
                found = true;
                break;
            }
        }
        if (!found && !through) {
            area.window = grow(ends, 480.0f);
        } else if (!found) {
            area.everything = true;
            // Less and less room, at last also with a short first and last piece.
            for (const auto& [c, allPorts, stubs] :
                 {std::tuple{wide, false, true}, std::tuple{kHalf, false, true}, std::tuple{kTight, false, true},
                  std::tuple{kTight, true, false}}) {
                Points around = search(edge, obstacles, std::nullopt, c, allPorts, stubs);
                if (!around.empty()) {
                    route = std::move(around);
                    break;
                }
            }
        }
    }
    if (searched)
        *searched = area;
    return route;
}

void RouteCache::update(std::map<ViewId, Obstacle> nodes) {
    std::vector<Rect> changed;
    bool container = false;
    const auto mark = [&](const Obstacle& o) {
        changed.push_back(o.bounds);
        container |= o.container;
    };
    for (const auto& [id, node] : nodes) {
        const auto old = nodes_.find(id);
        if (old == nodes_.end()) {
            mark(node);
        } else if (old->second != node) {
            mark(old->second);
            mark(node);
        }
    }
    for (const auto& [id, node] : nodes_)
        if (!nodes.contains(id))
            mark(node);
    if (changed.empty())
        return;
    nodes_ = std::move(nodes);
    list_.clear();
    for (const auto& [id, node] : nodes_)
        list_.push_back(node);
    // A container may join or leave a row of partitions far away.
    if (container) {
        entries_.clear();
        return;
    }
    std::erase_if(entries_, [&](const auto& item) {
        const Entry& entry = item.second;
        if (entry.area.everything)
            return true;
        return std::any_of(changed.begin(), changed.end(), [&](const Rect& r) {
            const Rect wide = grow(r, kClearance * 3);
            return entry.area.window ? overlaps(wide, *entry.area.window) : crosses(entry.route, wide);
        });
    });
}

const Points& RouteCache::route(ViewId edge, const EdgeShape& shape) {
    Entry& entry = entries_[edge];
    const bool same = !entry.route.empty() && entry.shape.source == shape.source &&
                      entry.shape.target == shape.target && entry.shape.lane == shape.lane &&
                      entry.shape.sourceStub == shape.sourceStub && entry.shape.targetStub == shape.targetStub;
    if (!same) {
        entry.shape = shape;
        entry.route = routeAround(shape, list_, &entry.area);
        ++computed_;
    }
    return entry.route;
}

} // namespace kuml
