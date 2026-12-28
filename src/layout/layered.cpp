#include "layout/layered.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace kuml {

namespace {

constexpr float kLineGap = 16.0f;     // between a line and its neighbours in a layer
constexpr float kPortGap = 16.0f;     // between lines that leave the same node
constexpr float kPortArea = 0.7f;     // part of the width that lines may use
constexpr float kTrackGap = 12.0f;    // between horizontal pieces in one gap
constexpr float kLoopSize = 20.0f;    // how far a self connection sticks out
constexpr float kInfinity = std::numeric_limits<float>::infinity();

bool isLoop(const GraphEdge& edge) { return edge.upper.node == edge.lower.node; }

// --- Layers --------------------------------------------------------------------

struct Link {
    int from, to;
    bool strong;
};

// Strong links that close a cycle of strong links become ordinary ones.
void weakenStrongCycles(std::size_t nodeCount, std::vector<Link>& links) {
    std::vector<std::vector<std::size_t>> out(nodeCount);
    for (std::size_t i = 0; i < links.size(); ++i)
        if (links[i].strong)
            out[links[i].from].push_back(i);
    std::vector<std::uint8_t> state(nodeCount, 0); // 0 new, 1 on the path, 2 done
    for (std::size_t root = 0; root < nodeCount; ++root) {
        if (state[root] != 0)
            continue;
        std::vector<std::pair<int, std::size_t>> path{{static_cast<int>(root), 0}};
        state[root] = 1;
        while (!path.empty()) {
            auto& [node, next] = path.back();
            if (next == out[node].size()) {
                state[node] = 2;
                path.pop_back();
                continue;
            }
            Link& link = links[out[node][next++]];
            if (state[link.to] == 1) {
                link.strong = false;
            } else if (state[link.to] == 0) {
                state[link.to] = 1;
                path.emplace_back(link.to, 0);
            }
        }
    }
}

// Lists the nodes so that most links point forwards, and all strong ones do.
std::vector<int> linearOrder(std::size_t nodeCount, const std::vector<Link>& links) {
    std::vector<std::vector<std::size_t>> out(nodeCount);
    std::vector<int> strongIn(nodeCount, 0), in(nodeCount, 0), outCount(nodeCount, 0);
    std::vector<std::size_t> reachedBy(nodeCount, links.size()); // the first link from a listed node
    for (std::size_t i = 0; i < links.size(); ++i) {
        out[links[i].from].push_back(i);
        strongIn[links[i].to] += links[i].strong;
        ++in[links[i].to];
        ++outCount[links[i].from];
    }
    std::set<int> ready;
    std::vector<bool> placed(nodeCount, false);
    for (std::size_t i = 0; i < nodeCount; ++i)
        if (in[i] == 0)
            ready.insert(static_cast<int>(i));

    std::vector<int> order;
    while (order.size() < nodeCount) {
        int next = -1;
        if (!ready.empty()) {
            next = *ready.begin();
            ready.erase(ready.begin());
        } else {
            // Only cycles are left. Prefer a node that the flow has already
            // reached, then one with few links to turn around, then the oldest link.
            const auto score = [&](int i) {
                return std::tuple(reachedBy[i] < links.size(), outCount[i] - in[i], links.size() - reachedBy[i]);
            };
            for (int i = 0; i < static_cast<int>(nodeCount); ++i)
                if (!placed[i] && strongIn[i] == 0 && (next < 0 || score(i) > score(next)))
                    next = i;
        }
        placed[next] = true;
        order.push_back(next);
        for (const std::size_t i : out[next]) {
            const Link& link = links[i];
            strongIn[link.to] -= link.strong;
            reachedBy[link.to] = std::min(reachedBy[link.to], i);
            if (--in[link.to] == 0 && !placed[link.to])
                ready.insert(link.to);
        }
    }
    return order;
}

// --- The graph with lines split into one piece per layer -----------------------

struct Vertex {
    int layer = 0;
    int node = -1;     // -1: a line passing through the layer
    float left = 0;    // extent on both sides of x
    float right = 0;
    float x = 0;
    std::vector<int> up, down; // neighbours in the adjacent layers
};

struct Path {
    std::size_t edge;
    bool turned;           // runs from lower to upper
    std::vector<int> stops; // vertices from top to bottom, both ends included
    float topX = 0, bottomX = 0; // where it touches the end nodes
};

class Drawing {
public:
    Drawing(const Graph& graph, const std::vector<int>& layerOf, const GraphRows* rows);
    GraphLayout run();

private:
    const GraphEnd& topEnd(const Path& p) const {
        return p.turned ? graph_.edges[p.edge].lower : graph_.edges[p.edge].upper;
    }
    const GraphEnd& bottomEnd(const Path& p) const {
        return p.turned ? graph_.edges[p.edge].upper : graph_.edges[p.edge].lower;
    }
    float separation(const Vertex& a, const Vertex& b) const {
        return a.right + b.left + (a.node >= 0 && b.node >= 0 ? kNodeGap : kLineGap);
    }

    void order();
    long long crossings() const;
    void sweep(bool downwards);
    void place();
    void placeLayer(std::vector<int>& layer, const std::vector<double>& wish, const std::vector<double>& weight);
    void straighten();
    void assignPorts();
    void avoidSharedColumns();
    void route(GraphLayout& result);

    const Graph& graph_;
    const GraphRows* rows_;
    std::vector<Vertex> vertices_; // the nodes come first, with the same index
    std::vector<std::vector<int>> layers_;
    std::vector<int> position_; // of a vertex in its layer
    std::vector<Path> paths_;
    std::vector<int> loops_; // self connections per node
};

Drawing::Drawing(const Graph& graph, const std::vector<int>& layerOf, const GraphRows* rows)
    : graph_(graph), rows_(rows), loops_(graph.nodes.size(), 0) {
    for (const GraphEdge& edge : graph.edges)
        loops_[edge.upper.node] += isLoop(edge);
    std::size_t layerCount = rows ? rows->height.size() : 0;
    for (std::size_t i = 0; i < graph.nodes.size(); ++i) {
        Vertex v;
        v.layer = layerOf[i];
        v.node = static_cast<int>(i);
        v.left = v.right = graph.nodes[i].x / 2;
        if (loops_[i] > 0)
            v.right += kLoopSize + kTrackGap * static_cast<float>(loops_[i] - 1);
        layerCount = std::max(layerCount, static_cast<std::size_t>(v.layer) + 1);
        vertices_.push_back(v);
    }
    for (std::size_t i = 0; i < graph.edges.size(); ++i) {
        const GraphEdge& edge = graph.edges[i];
        const int upper = layerOf[edge.upper.node];
        const int lower = layerOf[edge.lower.node];
        if (upper == lower)
            continue; // a self connection, or fixed rows
        Path path{i, upper > lower, {}, 0, 0};
        path.stops.push_back(topEnd(path).node);
        for (int layer = std::min(upper, lower) + 1; layer < std::max(upper, lower); ++layer) {
            path.stops.push_back(static_cast<int>(vertices_.size()));
            Vertex v;
            v.layer = layer;
            vertices_.push_back(v);
        }
        path.stops.push_back(bottomEnd(path).node);
        for (std::size_t s = 0; s + 1 < path.stops.size(); ++s) {
            vertices_[path.stops[s]].down.push_back(path.stops[s + 1]);
            vertices_[path.stops[s + 1]].up.push_back(path.stops[s]);
        }
        paths_.push_back(std::move(path));
    }
    layers_.resize(layerCount);
    position_.resize(vertices_.size());
}

long long Drawing::crossings() const {
    long long total = 0;
    std::vector<int> tree, targets;
    for (std::size_t layer = 0; layer + 1 < layers_.size(); ++layer) {
        // Count inversions between the ends of lines, with a Fenwick tree.
        const std::size_t width = layers_[layer + 1].size();
        tree.assign(width + 1, 0);
        int seen = 0;
        for (const int v : layers_[layer]) {
            targets.clear();
            for (const int w : vertices_[v].down)
                targets.push_back(position_[w]);
            for (const int t : targets) {
                int before = 0;
                for (std::size_t k = static_cast<std::size_t>(t) + 1; k > 0; k -= k & (~k + 1))
                    before += tree[k];
                total += seen - before;
            }
            for (const int t : targets) {
                for (std::size_t k = static_cast<std::size_t>(t) + 1; k <= width; k += k & (~k + 1))
                    ++tree[k];
                ++seen;
            }
        }
    }
    return total;
}

void Drawing::sweep(bool downwards) {
    std::vector<double> key(vertices_.size());
    for (std::size_t step = 1; step < layers_.size(); ++step) {
        std::vector<int>& layer = layers_[downwards ? step : layers_.size() - 1 - step];
        for (const int v : layer) {
            const std::vector<int>& next = downwards ? vertices_[v].up : vertices_[v].down;
            double sum = 0;
            for (const int w : next)
                sum += position_[w];
            key[v] = next.empty() ? position_[v] : sum / static_cast<double>(next.size());
        }
        std::stable_sort(layer.begin(), layer.end(), [&](int a, int b) { return key[a] < key[b]; });
        for (std::size_t i = 0; i < layer.size(); ++i)
            position_[layer[i]] = static_cast<int>(i);
    }
}

void Drawing::order() {
    // Start with neighbours next to each other: breadth first over all lines.
    std::vector<bool> seen(vertices_.size(), false);
    std::vector<int> queue;
    for (std::size_t root = 0; root < vertices_.size(); ++root) {
        if (seen[root])
            continue;
        seen[root] = true;
        queue.assign(1, static_cast<int>(root));
        for (std::size_t i = 0; i < queue.size(); ++i) {
            const Vertex& v = vertices_[queue[i]];
            position_[queue[i]] = static_cast<int>(layers_[v.layer].size());
            layers_[v.layer].push_back(queue[i]);
            for (const auto* next : {&v.down, &v.up})
                for (const int w : *next)
                    if (!seen[w]) {
                        seen[w] = true;
                        queue.push_back(w);
                    }
        }
    }

    const int sweeps = vertices_.size() > 20000 ? 4 : 16;
    long long best = crossings();
    auto bestLayers = layers_;
    for (int i = 0; i < sweeps && best > 0; ++i) {
        sweep(i % 2 == 0);
        if (const long long now = crossings(); now < best) {
            best = now;
            bestLayers = layers_;
        }
    }
    layers_ = std::move(bestLayers);
    for (const std::vector<int>& layer : layers_)
        for (std::size_t i = 0; i < layer.size(); ++i)
            position_[layer[i]] = static_cast<int>(i);
}

// The positions closest to `wish` (weighted least squares) that keep the order
// and the distances. Neighbours that push each other form a block, which sits
// at the average wish of its members (pool adjacent violators).
void Drawing::placeLayer(std::vector<int>& layer, const std::vector<double>& wish,
                         const std::vector<double>& weight) {
    struct Block {
        double sum, weight;
        std::size_t count;
        double mean() const { return sum / weight; }
    };
    std::vector<Block> blocks;
    std::vector<double> offset(layer.size(), 0.0); // smallest distance from the first vertex
    for (std::size_t i = 0; i < layer.size(); ++i) {
        if (i > 0)
            offset[i] = offset[i - 1] + separation(vertices_[layer[i - 1]], vertices_[layer[i]]);
        Block block{(wish[i] - offset[i]) * weight[i], weight[i], 1};
        while (!blocks.empty() && blocks.back().mean() >= block.mean()) {
            block.sum += blocks.back().sum;
            block.weight += blocks.back().weight;
            block.count += blocks.back().count;
            blocks.pop_back();
        }
        blocks.push_back(block);
    }
    std::size_t i = 0;
    for (const Block& block : blocks)
        for (std::size_t k = 0; k < block.count; ++k, ++i)
            vertices_[layer[i]].x = static_cast<float>(block.mean() + offset[i]);
}

void Drawing::place() {
    for (std::vector<int>& layer : layers_)
        placeLayer(layer, std::vector<double>(layer.size(), 0.0), std::vector<double>(layer.size(), 1.0));

    // Lines through several layers get the most weight, which keeps them straight.
    const auto pull = [&](int a, int b) {
        const int lines = (vertices_[a].node < 0) + (vertices_[b].node < 0);
        return lines == 2 ? 8.0 : lines == 1 ? 2.0 : 1.0;
    };
    const auto pass = [&](bool useUp, bool useDown, bool downwards) {
        std::vector<double> wish, weight;
        for (std::size_t step = 0; step < layers_.size(); ++step) {
            std::vector<int>& layer = layers_[downwards ? step : layers_.size() - 1 - step];
            wish.clear();
            weight.clear();
            for (const int v : layer) {
                double sum = 0, total = 0;
                const auto add = [&](const std::vector<int>& next) {
                    for (const int w : next) {
                        sum += pull(v, w) * vertices_[w].x;
                        total += pull(v, w);
                    }
                };
                if (useUp)
                    add(vertices_[v].up);
                if (useDown)
                    add(vertices_[v].down);
                wish.push_back(total > 0 ? sum / total : vertices_[v].x);
                weight.push_back(total > 0 ? total : 0.01);
            }
            placeLayer(layer, wish, weight);
        }
    };
    const int rounds = vertices_.size() > 20000 ? 3 : 8;
    for (int i = 0; i < rounds; ++i) {
        pass(true, false, true);
        pass(false, true, false);
    }
    for (int i = 0; i < rounds; ++i)
        pass(true, true, i % 2 == 0);

    // Whole units for the left edges, without giving up any distance.
    for (const std::vector<int>& layer : layers_) {
        float free = -kInfinity;
        for (std::size_t i = 0; i < layer.size(); ++i) {
            Vertex& v = vertices_[layer[i]];
            if (i > 0)
                free = vertices_[layer[i - 1]].x + separation(vertices_[layer[i - 1]], v) - v.left;
            v.x = std::max(std::round(v.x - v.left), std::ceil(free)) + v.left;
        }
    }
}

// Puts as many consecutive pieces of a line as possible into one column.
void Drawing::straighten() {
    const auto range = [&](int vertex) {
        const Vertex& v = vertices_[vertex];
        const std::vector<int>& layer = layers_[v.layer];
        const auto i = static_cast<std::size_t>(position_[vertex]);
        std::pair<float, float> free{-kInfinity, kInfinity};
        if (i > 0)
            free.first = vertices_[layer[i - 1]].x + separation(vertices_[layer[i - 1]], v);
        if (i + 1 < layer.size())
            free.second = vertices_[layer[i + 1]].x - separation(v, vertices_[layer[i + 1]]);
        return free;
    };
    for (const Path& path : paths_) {
        const float start = vertices_[path.stops.front()].x + topEnd(path).offset;
        const float end = vertices_[path.stops.back()].x + bottomEnd(path).offset;
        const std::size_t last = path.stops.size() - 1;
        for (std::size_t first = 1; first < last;) {
            auto [low, high] = range(path.stops[first]);
            std::size_t next = first + 1;
            for (; next < last; ++next) {
                const auto [l, h] = range(path.stops[next]);
                if (std::max(low, l) > std::min(high, h))
                    break;
                low = std::max(low, l);
                high = std::min(high, h);
            }
            float wish = vertices_[path.stops[first]].x;
            if (first == 1)
                wish = start;
            if (next == last && (first > 1 || start < low || start > high))
                wish = end;
            const float x = std::max(low, std::min(high, wish));
            for (; first < next; ++first)
                vertices_[path.stops[first]].x = x;
        }
    }
}

// Spreads the lines of a node over its bottom or top edge, in the order of the
// places they lead to.
void Drawing::assignPorts() {
    struct Use {
        float towards;
        std::size_t path;
    };
    using Port = std::tuple<int, int, bool>; // node, port, at the bottom of the node
    std::map<Port, std::vector<Use>> ports;
    for (std::size_t i = 0; i < paths_.size(); ++i) {
        const Path& p = paths_[i];
        const auto column = [&](std::size_t stop) {
            float x = vertices_[p.stops[stop]].x;
            if (stop == 0)
                x += topEnd(p).offset;
            else if (stop + 1 == p.stops.size())
                x += bottomEnd(p).offset;
            return x;
        };
        ports[{topEnd(p).node, topEnd(p).port, true}].push_back({column(1), i});
        ports[{bottomEnd(p).node, bottomEnd(p).port, false}].push_back({column(p.stops.size() - 2), i});
    }
    for (auto& [port, uses] : ports) {
        const bool bottom = std::get<2>(port);
        std::stable_sort(uses.begin(), uses.end(), [](const Use& a, const Use& b) { return a.towards < b.towards; });
        const GraphEnd& end = bottom ? topEnd(paths_[uses.front().path]) : bottomEnd(paths_[uses.front().path]);
        const float gap = std::min(kPortGap, end.width * kPortArea / static_cast<float>(uses.size()));
        for (std::size_t i = 0; i < uses.size(); ++i) {
            Path& p = paths_[uses[i].path];
            const float place = static_cast<float>(i) - static_cast<float>(uses.size() - 1) / 2;
            (bottom ? p.topX : p.bottomX) = vertices_[end.node].x + end.offset + place * gap;
        }
        if (uses.size() > 1)
            continue;
        // A single line may move along the edge if that makes it straight.
        const float centre = vertices_[end.node].x + end.offset;
        const float reach = end.width * kPortArea / 2;
        if (std::abs(uses.front().towards - centre) <= reach) {
            Path& p = paths_[uses.front().path];
            (bottom ? p.topX : p.bottomX) = uses.front().towards;
        }
    }
    // Moving one end of a short line may have missed the final place of the other.
    for (Path& p : paths_) {
        if (p.stops.size() != 2 || p.topX == p.bottomX)
            continue;
        const auto alone = [&](const GraphEnd& end, bool bottom) {
            return ports.at({end.node, end.port, bottom}).size() == 1;
        };
        const auto reaches = [&](const GraphEnd& end, float x) {
            return std::abs(x - vertices_[end.node].x - end.offset) <= end.width * kPortArea / 2;
        };
        if (alone(bottomEnd(p), false) && reaches(bottomEnd(p), p.topX))
            p.bottomX = p.topX;
        else if (alone(topEnd(p), true) && reaches(topEnd(p), p.bottomX))
            p.topX = p.bottomX;
    }
}

// A line arriving in the column where another one leaves could run on top of
// it. Moves the end at the node a little.
void Drawing::avoidSharedColumns() {
    struct Piece {
        std::size_t path;
        float top, bottom;
        bool last; // ends at a node
    };
    std::vector<std::vector<Piece>> gaps(layers_.size());
    for (std::size_t i = 0; i < paths_.size(); ++i) {
        const Path& p = paths_[i];
        const std::size_t last = p.stops.size() - 1;
        for (std::size_t s = 0; s < last; ++s)
            gaps[vertices_[p.stops[s]].layer].push_back({i, s == 0 ? p.topX : vertices_[p.stops[s]].x,
                                                         s + 1 == last ? p.bottomX : vertices_[p.stops[s + 1]].x,
                                                         s + 1 == last});
    }
    for (std::vector<Piece>& gap : gaps)
        for (Piece& piece : gap) {
            if (!piece.last || piece.top == piece.bottom)
                continue;
            const auto taken = [&](float x) {
                return std::any_of(gap.begin(), gap.end(), [&](const Piece& other) {
                    return &other != &piece && (std::abs(other.top - x) < 3 || std::abs(other.bottom - x) < 3);
                });
            };
            if (!taken(piece.bottom))
                continue;
            Path& path = paths_[piece.path];
            const GraphEnd& end = bottomEnd(path);
            const float centre = vertices_[end.node].x + end.offset;
            for (const float step : {5.0f, -5.0f, 10.0f, -10.0f})
                if (const float x = piece.bottom + step; std::abs(x - centre) <= end.width * 0.45f && !taken(x)) {
                    path.bottomX = piece.bottom = x;
                    break;
                }
        }
}

void Drawing::route(GraphLayout& result) {
    // The horizontal pieces of each gap share tracks where they do not touch.
    struct Piece {
        std::size_t path, stop;
        float low, high;
        std::size_t track = 0;
    };
    std::vector<std::vector<Piece>> gaps(layers_.size());
    const auto column = [&](const Path& p, std::size_t stop) {
        return stop == 0 ? p.topX : stop + 1 == p.stops.size() ? p.bottomX : vertices_[p.stops[stop]].x;
    };
    for (std::size_t i = 0; i < paths_.size(); ++i)
        for (std::size_t s = 0; s + 1 < paths_[i].stops.size(); ++s) {
            const auto [low, high] = std::minmax({column(paths_[i], s), column(paths_[i], s + 1)});
            if (low != high)
                gaps[vertices_[paths_[i].stops[s]].layer].push_back({i, s, low, high});
        }
    std::vector<std::size_t> trackCount(gaps.size(), 0);
    for (std::size_t g = 0; g < gaps.size(); ++g) {
        std::stable_sort(gaps[g].begin(), gaps[g].end(), [](const Piece& a, const Piece& b) { return a.low < b.low; });
        std::vector<float> ends;
        for (Piece& piece : gaps[g]) {
            while (piece.track < ends.size() && ends[piece.track] + kPortGap / 2 > piece.low)
                ++piece.track;
            if (piece.track == ends.size())
                ends.push_back(0);
            ends[piece.track] = piece.high;
        }
        trackCount[g] = ends.size();
    }

    std::vector<float> top(layers_.size()), height(layers_.size(), 0.0f), gapHeight(layers_.size(), kLayerGap);
    float y = 0;
    for (std::size_t i = 0; i < layers_.size(); ++i) {
        if (rows_)
            height[i] = rows_->height[i];
        else
            gapHeight[i] = std::max(kLayerGap, static_cast<float>(trackCount[i] + 1) * kTrackGap);
        for (const int v : layers_[i])
            if (vertices_[v].node >= 0)
                height[i] = std::max(height[i], std::ceil(graph_.nodes[vertices_[v].node].y));
        top[i] = y;
        y += height[i] + (i + 1 < layers_.size() ? gapHeight[i] : 0.0f);
    }
    result.size.y = y;

    for (std::size_t i = 0; i < graph_.nodes.size(); ++i) {
        const Vertex& v = vertices_[i];
        result.positions[i] = {v.x - v.left, top[v.layer] + std::floor((height[v.layer] - graph_.nodes[i].y) / 2)};
    }

    std::vector<std::vector<float>> trackY(paths_.size()); // per piece of a path
    for (std::size_t i = 0; i < paths_.size(); ++i)
        for (std::size_t s = 0; s + 1 < paths_[i].stops.size(); ++s) {
            const int layer = vertices_[paths_[i].stops[s]].layer;
            trackY[i].push_back(top[layer] + height[layer] + gapHeight[layer] / 2);
        }
    for (std::size_t g = 0; g < gaps.size(); ++g)
        for (const Piece& piece : gaps[g])
            trackY[piece.path][piece.stop] = top[g] + height[g] + gapHeight[g] * static_cast<float>(piece.track + 1) /
                                                                      static_cast<float>(trackCount[g] + 1);

    std::map<std::pair<int, int>, int> parallel; // lines between the same two nodes
    for (const Path& p : paths_)
        ++parallel[std::minmax(p.stops.front(), p.stops.back())];

    for (std::size_t i = 0; i < paths_.size(); ++i) {
        const Path& p = paths_[i];
        const std::size_t last = p.stops.size() - 1;
        std::vector<Vec2>& bends = result.bends[p.edge];
        const float topCentre = vertices_[p.stops.front()].x + topEnd(p).offset;
        const float bottomCentre = vertices_[p.stops.back()].x + bottomEnd(p).offset;
        if (graph_.edges[p.edge].orthogonal) {
            for (std::size_t s = 0; s < last; ++s)
                if (column(p, s) != column(p, s + 1)) {
                    bends.push_back({column(p, s), trackY[i][s]});
                    bends.push_back({column(p, s + 1), trackY[i][s]});
                }
            if (bends.empty() && (p.topX != topCentre || p.bottomX != bottomCentre))
                bends.push_back({p.topX, trackY[i][0]}); // straight, but not centred
        } else {
            // A direct line must not leave its end nodes sideways, into a neighbour.
            const auto direct = [&] {
                if (last != 1 || parallel.at(std::minmax(p.stops.front(), p.stops.back())) > 1)
                    return false;
                const int upper = vertices_[p.stops.front()].layer;
                const float y0 = top[upper] + height[upper] / 2;
                const float y1 = top[upper + 1] + height[upper + 1] / 2;
                const float slope = (bottomCentre - topCentre) / (y1 - y0);
                return std::abs(slope) * height[upper] / 2 <= topEnd(p).width / 2 &&
                       std::abs(slope) * height[upper + 1] / 2 <= bottomEnd(p).width / 2;
            };
            if (!direct())
                for (std::size_t s = 0; s < last; ++s) {
                    const int layer = vertices_[p.stops[s]].layer;
                    bends.push_back({column(p, s), top[layer] + height[layer] + 8});
                    bends.push_back({column(p, s + 1), top[layer + 1] - 8});
                }
        }
        // Drop corners in the middle of a straight vertical piece.
        std::vector<Vec2> corners;
        for (std::size_t b = 0; b < bends.size(); ++b)
            if (corners.empty() || b + 1 == bends.size() || corners.back().x != bends[b].x ||
                bends[b].x != bends[b + 1].x)
                corners.push_back(bends[b]);
        bends = std::move(corners);
        if (p.turned)
            std::reverse(bends.begin(), bends.end());
    }

    // Self connections: a small rectangle on the right side.
    std::vector<int> done(graph_.nodes.size(), 0);
    for (std::size_t i = 0; i < graph_.edges.size(); ++i) {
        const GraphEdge& edge = graph_.edges[i];
        if (!isLoop(edge))
            continue;
        const int node = edge.upper.node;
        const auto k = static_cast<float>(done[node]++);
        const Vec2 size = graph_.nodes[node];
        const float x = result.positions[node].x + size.x + kLoopSize + kTrackGap * k;
        const float centre = result.positions[node].y + size.y / 2;
        const float reach = std::min(size.y * 0.35f, 40.0f) * (k + 1) / static_cast<float>(loops_[node]);
        result.bends[i] = {{x, centre - reach}, {x, centre + reach}};
    }
}

GraphLayout Drawing::run() {
    GraphLayout result;
    result.positions.resize(graph_.nodes.size());
    result.bends.resize(graph_.edges.size());
    order();
    place();
    straighten();
    assignPorts();
    avoidSharedColumns();
    route(result);

    float low = kInfinity;
    float high = -kInfinity;
    for (const Vertex& v : vertices_) {
        low = std::min(low, v.x - v.left);
        high = std::max(high, v.x + v.right);
    }
    low = std::floor(low);
    for (Vec2& position : result.positions)
        position.x -= low;
    for (std::vector<Vec2>& bends : result.bends)
        for (Vec2& bend : bends)
            bend.x -= low;
    result.size.x = std::ceil(high - low);
    return result;
}

} // namespace

std::vector<int> assignLayers(const Graph& graph) {
    const std::size_t count = graph.nodes.size();
    std::vector<Link> links;
    for (const GraphEdge& edge : graph.edges)
        if (!isLoop(edge))
            links.push_back({edge.upper.node, edge.lower.node, edge.strong});
    weakenStrongCycles(count, links);
    const std::vector<int> order = linearOrder(count, links);
    std::vector<int> place(count);
    for (std::size_t i = 0; i < count; ++i)
        place[order[i]] = static_cast<int>(i);

    std::vector<std::vector<int>> up(count), down(count);
    for (const Link& link : links) {
        const auto [first, second] = place[link.from] < place[link.to] ? std::pair(link.from, link.to)
                                                                       : std::pair(link.to, link.from);
        down[first].push_back(second);
        up[second].push_back(first);
    }
    std::vector<int> layer(count, 0);
    for (const int v : order)
        for (const int w : down[v])
            layer[w] = std::max(layer[w], layer[v] + 1);
    // Shorten lines: move down whatever has more lines below than above.
    for (auto it = order.rbegin(); it != order.rend(); ++it)
        if (down[*it].size() > up[*it].size()) {
            int lowest = std::numeric_limits<int>::max();
            for (const int w : down[*it])
                lowest = std::min(lowest, layer[w] - 1);
            layer[*it] = lowest;
        }
    return layer;
}

GraphLayout layoutGraph(const Graph& graph, const GraphRows* rows) {
    if (graph.nodes.empty())
        return {};
    if (rows)
        return Drawing(graph, rows->row, rows).run();

    // Separate groups are drawn on their own and packed in lines like text.
    const std::size_t count = graph.nodes.size();
    std::vector<std::vector<int>> next(count);
    for (const GraphEdge& edge : graph.edges) {
        next[edge.upper.node].push_back(edge.lower.node);
        next[edge.lower.node].push_back(edge.upper.node);
    }
    std::vector<int> group(count, -1), local(count);
    std::vector<std::vector<int>> members;
    for (std::size_t i = 0; i < count; ++i) {
        if (group[i] >= 0)
            continue;
        const int id = static_cast<int>(members.size());
        std::vector<int> found{static_cast<int>(i)};
        group[i] = id;
        for (std::size_t k = 0; k < found.size(); ++k)
            for (const int w : next[found[k]])
                if (group[w] < 0) {
                    group[w] = id;
                    found.push_back(w);
                }
        std::sort(found.begin(), found.end());
        for (std::size_t k = 0; k < found.size(); ++k)
            local[found[k]] = static_cast<int>(k);
        members.push_back(std::move(found));
    }

    std::vector<Graph> parts(members.size());
    std::vector<std::vector<std::size_t>> edgeOf(members.size());
    for (std::size_t g = 0; g < members.size(); ++g)
        for (const int node : members[g])
            parts[g].nodes.push_back(graph.nodes[node]);
    for (std::size_t i = 0; i < graph.edges.size(); ++i) {
        GraphEdge edge = graph.edges[i];
        const int g = group[edge.upper.node];
        edge.upper.node = local[edge.upper.node];
        edge.lower.node = local[edge.lower.node];
        parts[g].edges.push_back(edge);
        edgeOf[g].push_back(i);
    }
    std::vector<GraphLayout> drawn;
    double area = 0;
    float widest = 0;
    for (const Graph& part : parts) {
        std::vector<int> layers = assignLayers(part);
        const int first = *std::min_element(layers.begin(), layers.end());
        for (int& layer : layers)
            layer -= first;
        drawn.push_back(Drawing(part, layers, nullptr).run());
        const Vec2 size = drawn.back().size;
        area += (static_cast<double>(size.x) + kNodeGap) * (static_cast<double>(size.y) + kLayerGap);
        widest = std::max(widest, size.x);
    }
    const float lineWidth = std::max(widest, static_cast<float>(std::sqrt(area) * 1.4));

    std::vector<std::size_t> order(members.size()); // single nodes last
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_partition(order.begin(), order.end(), [&](std::size_t g) { return members[g].size() > 1; });

    GraphLayout result;
    result.positions.resize(count);
    result.bends.resize(graph.edges.size());
    Vec2 cursor;
    float lineHeight = 0;
    for (const std::size_t g : order) {
        const GraphLayout& part = drawn[g];
        if (cursor.x > 0 && cursor.x + part.size.x > lineWidth) {
            cursor = {0, cursor.y + lineHeight + kLayerGap};
            lineHeight = 0;
        }
        for (std::size_t k = 0; k < members[g].size(); ++k)
            result.positions[members[g][k]] = part.positions[k] + cursor;
        for (std::size_t k = 0; k < edgeOf[g].size(); ++k)
            for (const Vec2 bend : part.bends[k])
                result.bends[edgeOf[g][k]].push_back(bend + cursor);
        result.size = {std::max(result.size.x, cursor.x + part.size.x),
                       std::max(result.size.y, cursor.y + part.size.y)};
        cursor.x += part.size.x + kNodeGap;
        lineHeight = std::max(lineHeight, part.size.y);
    }
    return result;
}

} // namespace kuml
