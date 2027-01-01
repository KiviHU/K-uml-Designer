#include "layout/hierarchy.h"
#include "layout/layered.h"
#include "layout/layout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace kuml {

namespace {

constexpr Vec2 kOrigin{40.0f, 40.0f};
constexpr float kDefaultHeader = 32.0f; // one line of text with padding
constexpr float kLifelineGap = 60.0f;

const Element* elementOf(const Project* project, ElementId id) {
    return project ? project->find(id) : nullptr;
}

// --- Layered diagrams ------------------------------------------------------------

class LayeredArrangement {
public:
    LayeredArrangement(const Diagram& diagram, const ArrangeOptions& options)
        : diagram_(diagram), options_(options), tree_(diagram), size_(tree_.size()), offset_(tree_.size()),
          lane_(tree_.size(), false), edgesIn_(tree_.size() + 1), laneEdgesIn_(tree_.size() + 1),
          laneRows_(tree_.size() + 1) {
        for (std::size_t i = 0; i < tree_.size(); ++i) {
            size_[i] = saneRect(tree_.nodes[i]->bounds).size;
            const Element* element = elementOf(options.project, tree_.nodes[i]->element);
            lane_[i] = element && element->kind == ElementKind::ActivityPartition;
        }
        for (const auto& [id, view] : diagram.edges)
            addEdge(view);
    }

    ArrangeResult run() {
        for (auto it = tree_.topDown.rbegin(); it != tree_.topDown.rend(); ++it)
            if (!tree_.children[*it].empty())
                arrangeInside(*it);
        arrangeInside(top());

        ArrangeResult result;
        std::vector<Rect> bounds(tree_.size());
        for (const int i : tree_.topDown) {
            const int parent = tree_.parent[i];
            bounds[i] = {offset_[i] + (parent == NodeTree::kNone ? kOrigin : bounds[parent].pos), size_[i]};
            if (bounds[i] != tree_.nodes[i]->bounds)
                result.nodes.emplace(tree_.nodes[i]->id, bounds[i]);
        }
        for (Edge& edge : edges_) {
            const Vec2 origin = edge.level == top() ? kOrigin : bounds[edge.level].pos;
            for (Vec2& bend : edge.bends)
                bend = bend + origin;
            if (edge.betweenLanes)
                routeBetweenLanes(edge, bounds);
            if (edge.targetAbove)
                std::reverse(edge.bends.begin(), edge.bends.end());
            // Where the layered way runs into a node, the line is left without
            // bends: it is then routed around the nodes when it is drawn.
            if (runsThroughNode(edge, bounds))
                edge.bends.clear();
            if (edge.bends != edge.view->bends)
                result.bends.emplace(edge.view->id, std::move(edge.bends));
        }
        return result;
    }

private:
    struct Edge {
        const EdgeView* view;
        bool targetAbove;
        bool strong;
        int upper, lower;           // the connected nodes
        int level = 0;              // the innermost container of both
        int upperChild, lowerChild; // the children of `level` that contain them
        bool betweenLanes = false;
        std::vector<Vec2> bends; // from upper to lower
    };
    // Rows shared by neighbouring partitions.
    struct Rows {
        std::vector<float> top, height; // from the top edge of the partitions
        std::vector<int> rowOf;         // by node
    };

    // Whether the line through the bends crosses a node that has nothing to do
    // with it. `bends` run from the source to the target.
    bool runsThroughNode(const Edge& edge, const std::vector<Rect>& bounds) const {
        if (edge.bends.empty() || edge.view->style != RouteStyle::Orthogonal)
            return false;
        const Rect& source = bounds[edge.targetAbove ? edge.lower : edge.upper];
        const Rect& target = bounds[edge.targetAbove ? edge.upper : edge.lower];
        // The border point straight beside, above or below the next bend.
        const auto end = [](const Rect& node, Vec2 next) {
            const Vec2 c = node.center();
            if (next.x >= node.min().x && next.x <= node.max().x)
                return Vec2{next.x, c.y};
            if (next.y >= node.min().y && next.y <= node.max().y)
                return Vec2{c.x, next.y};
            return c;
        };
        std::vector<Vec2> line{end(source, edge.bends.front())};
        line.insert(line.end(), edge.bends.begin(), edge.bends.end());
        line.push_back(end(target, edge.bends.back()));
        for (std::size_t n = 0; n < bounds.size(); ++n) {
            if (lane_[n] || related(static_cast<int>(n), edge.upper) || related(static_cast<int>(n), edge.lower))
                continue;
            const Rect& r = bounds[n];
            for (std::size_t i = 1; i < line.size(); ++i) {
                const auto [left, right] = std::minmax(line[i - 1].x, line[i].x);
                const auto [upper, lower] = std::minmax(line[i - 1].y, line[i].y);
                if (left < r.max().x - 0.5f && right > r.min().x + 0.5f && upper < r.max().y - 0.5f &&
                    lower > r.min().y + 0.5f)
                    return true;
            }
        }
        return false;
    }
    // One is the other or lies inside it.
    bool related(int a, int b) const {
        for (int i = b; i != NodeTree::kNone; i = tree_.parent[i])
            if (i == a)
                return true;
        for (int i = a; i != NodeTree::kNone; i = tree_.parent[i])
            if (i == b)
                return true;
        return false;
    }

    int top() const { return static_cast<int>(tree_.size()); }
    int levelOf(int node) const { return tree_.parent[node] == NodeTree::kNone ? top() : tree_.parent[node]; }
    const std::vector<int>& childrenOf(int level) const { return level == top() ? tree_.roots : tree_.children[level]; }

    void addEdge(const EdgeView& view) {
        const auto source = tree_.index.find(view.source);
        const auto target = tree_.index.find(view.target);
        if (source == tree_.index.end() || target == tree_.index.end())
            return;
        Edge edge{};
        edge.view = &view;
        std::tie(edge.targetAbove, edge.strong) = direction(view);
        edge.upper = edge.targetAbove ? target->second : source->second;
        edge.lower = edge.targetAbove ? source->second : target->second;

        // Walk up from both ends to the innermost common container.
        const auto path = [&](int node) {
            std::vector<int> up;
            for (; node != NodeTree::kNone; node = tree_.parent[node])
                up.push_back(node);
            return up;
        };
        if (edge.upper == edge.lower) {
            edge.upperChild = edge.lowerChild = edge.upper;
            edge.level = levelOf(edge.upper);
        } else {
            std::vector<int> a = path(edge.upper);
            std::vector<int> b = path(edge.lower);
            edge.level = top();
            while (!a.empty() && !b.empty() && a.back() == b.back()) {
                edge.level = a.back();
                a.pop_back();
                b.pop_back();
            }
            if (a.empty() || b.empty()) { // between a container and its own content
                edges_.push_back(std::move(edge));
                return;
            }
            edge.upperChild = a.back();
            edge.lowerChild = b.back();
        }
        edge.betweenLanes = edge.upperChild != edge.lowerChild && lane_[edge.upperChild] && lane_[edge.lowerChild];
        (edge.betweenLanes ? laneEdgesIn_ : edgesIn_)[edge.level].push_back(edges_.size());
        edges_.push_back(std::move(edge));
    }

    // Whether the target belongs above the source, and whether that is a must.
    std::pair<bool, bool> direction(const EdgeView& view) const {
        const bool structure = diagram_.kind == DiagramKind::Class || diagram_.kind == DiagramKind::UseCase;
        if (!options_.project)
            return {structure, structure};
        const Element* element = options_.project->find(view.element);
        const bool general = element && (element->kind == ElementKind::Generalization ||
                                         element->kind == ElementKind::InterfaceRealization);
        // An extension comes below the use case it extends.
        const bool extend = element && element->kind == ElementKind::Extend;
        return {general || extend, general};
    }

    // The centre of a node, from the top left corner of `ancestor`.
    Vec2 centreIn(int ancestor, int node) const {
        Vec2 centre = size_[node] * 0.5f;
        for (; node != ancestor; node = tree_.parent[node])
            centre = centre + offset_[node];
        return centre;
    }

    std::pair<Vec2, float> containerNeeds(int i) const { // minimum size and header
        if (options_.describe && options_.measurer) {
            const NodeContent content = options_.describe(*tree_.nodes[i]);
            return {fitSize(content, *options_.measurer), headerHeight(content, *options_.measurer)};
        }
        return {size_[i], kDefaultHeader};
    }

    GraphEnd endAt(const std::vector<int>& vertexOf, const std::vector<Vec2>& vertexSize,
                   const std::vector<float>& shift, int child, int node) const {
        const int vertex = vertexOf[child];
        return {vertex, node, shift[child] + centreIn(child, node).x - vertexSize[vertex].x / 2, size_[node].x};
    }

    // Places the children of a container (or of the diagram) and sets its size.
    void arrangeInside(int level) {
        const std::vector<int>& children = childrenOf(level);
        std::vector<int> lanes;
        for (const int child : children)
            if (lane_[child])
                lanes.push_back(child);
        if (!lanes.empty())
            arrangeLanes(level, lanes);
        if (level != top() && lane_[level])
            return; // done together with the partitions next to it

        // All partitions form one block, next to each other.
        Graph graph;
        std::vector<int> vertexOf(tree_.size(), 0);
        std::vector<float> shift(tree_.size(), 0.0f);
        int block = -1;
        for (const int child : children) {
            if (lane_[child] && block >= 0) {
                Vec2& size = graph.nodes[block];
                shift[child] = size.x;
                size.x += size_[child].x;
                vertexOf[child] = block;
                continue;
            }
            vertexOf[child] = static_cast<int>(graph.nodes.size());
            if (lane_[child])
                block = vertexOf[child];
            graph.nodes.push_back(size_[child]);
        }
        addEdges(graph, edgesIn_[level], vertexOf, shift);
        const GraphLayout layout = layoutGraph(graph);
        const Vec2 inset = level == top() ? Vec2{} : grow(level, layout.size);
        for (const int child : children)
            offset_[child] = layout.positions[vertexOf[child]] + Vec2{shift[child], 0} + inset;
        storeBends(edgesIn_[level], layout, inset);
    }

    void addEdges(Graph& graph, const std::vector<std::size_t>& edges, const std::vector<int>& vertexOf,
                  const std::vector<float>& shift) const {
        for (const std::size_t i : edges) {
            const Edge& edge = edges_[i];
            graph.edges.push_back({endAt(vertexOf, graph.nodes, shift, edge.upperChild, edge.upper),
                                   endAt(vertexOf, graph.nodes, shift, edge.lowerChild, edge.lower), edge.strong,
                                   edge.view->style == RouteStyle::Orthogonal});
        }
    }

    void storeBends(const std::vector<std::size_t>& edges, const GraphLayout& layout, Vec2 inset) {
        for (std::size_t k = 0; k < edges.size(); ++k)
            for (const Vec2 bend : layout.bends[k])
                edges_[edges[k]].bends.push_back(bend + inset);
    }

    // Sizes a container for its content and returns where the content starts.
    Vec2 grow(int container, Vec2 content) {
        const auto [least, header] = containerNeeds(container);
        const Vec2 inset{kContainerPadding, std::ceil(header) + kContainerPadding};
        size_[container] = {std::max(std::ceil(least.x), content.x + 2 * inset.x),
                            std::max(std::ceil(least.y), content.y + inset.y + kContainerPadding)};
        return inset + Vec2{std::floor((size_[container].x - content.x) / 2) - inset.x, 0};
    }

    // Partitions share their rows, so that a flow which changes between them
    // still runs from top to bottom.
    void arrangeLanes(int level, const std::vector<int>& lanes) {
        Graph all;
        std::vector<int> vertexOf(tree_.size(), 0);
        const std::vector<float> shift(tree_.size(), 0.0f);
        std::vector<int> members;
        for (const int lane : lanes)
            for (const int child : tree_.children[lane]) {
                vertexOf[child] = static_cast<int>(members.size());
                members.push_back(child);
                all.nodes.push_back(size_[child]);
            }
        for (const int lane : lanes)
            addEdges(all, edgesIn_[lane], vertexOf, shift);
        for (const std::size_t i : laneEdgesIn_[level]) {
            const Edge& edge = edges_[i];
            const int upper = childOfLane(edge.upper, edge.upperChild);
            const int lower = childOfLane(edge.lower, edge.lowerChild);
            if (upper != NodeTree::kNone && lower != NodeTree::kNone)
                all.edges.push_back({{vertexOf[upper]}, {vertexOf[lower]}, edge.strong});
        }

        GraphRows rows{assignLayers(all), {}};
        const int first = rows.row.empty() ? 0 : *std::min_element(rows.row.begin(), rows.row.end());
        Rows& shared = laneRows_[level];
        shared.rowOf.assign(tree_.size(), 0);
        for (std::size_t i = 0; i < members.size(); ++i) {
            const auto row = static_cast<std::size_t>(rows.row[i] -= first);
            shared.rowOf[members[i]] = rows.row[i];
            rows.height.resize(std::max(rows.height.size(), row + 1), 0.0f);
            rows.height[row] = std::max(rows.height[row], std::ceil(size_[members[i]].y));
        }

        float header = 0;
        for (const int lane : lanes)
            header = std::max(header, std::ceil(containerNeeds(lane).second));
        float height = 0;
        for (const int lane : lanes) {
            Graph graph;
            GraphRows own{{}, rows.height};
            for (const int child : tree_.children[lane]) {
                own.row.push_back(rows.row[vertexOf[child]]);
                vertexOf[child] = static_cast<int>(graph.nodes.size());
                graph.nodes.push_back(size_[child]);
            }
            addEdges(graph, edgesIn_[lane], vertexOf, shift);
            const GraphLayout layout = layoutGraph(graph, &own);
            Vec2 inset{};
            if (graph.nodes.empty())
                size_[lane] = {std::ceil(size_[lane].x), std::ceil(size_[lane].y)};
            else
                inset = grow(lane, layout.size);
            inset.y = header + kContainerPadding;
            for (std::size_t i = 0; i < graph.nodes.size(); ++i)
                offset_[tree_.children[lane][i]] = layout.positions[i] + inset;
            storeBends(edgesIn_[lane], layout, inset);
            height = std::max({height, size_[lane].y, inset.y + layout.size.y + kContainerPadding});
        }
        for (const int lane : lanes)
            size_[lane].y = height;

        shared.height = rows.height;
        float y = header + kContainerPadding;
        for (const float row : rows.height) {
            shared.top.push_back(y);
            y += row + kLayerGap;
        }
    }

    int childOfLane(int node, int lane) const {
        if (node == lane)
            return NodeTree::kNone;
        while (tree_.parent[node] != lane)
            node = tree_.parent[node];
        return node;
    }

    void routeBetweenLanes(Edge& edge, const std::vector<Rect>& bounds) const {
        const int upper = childOfLane(edge.upper, edge.upperChild);
        const int lower = childOfLane(edge.lower, edge.lowerChild);
        if (upper == NodeTree::kNone || lower == NodeTree::kNone || edge.view->style != RouteStyle::Orthogonal)
            return;
        const Rows& rows = laneRows_[edge.level];
        const int from = rows.rowOf[upper];
        const int to = rows.rowOf[lower];
        if (from == to)
            return;
        // In the gap next to the row of the upper end, on the side of the lower one.
        const float y = bounds[edge.upperChild].pos.y + rows.top[from] +
                        (from < to ? rows.height[from] + kLayerGap / 2 : -kLayerGap / 2);
        edge.bends = {{bounds[edge.upper].center().x, y}, {bounds[edge.lower].center().x, y}};
    }

    const Diagram& diagram_;
    const ArrangeOptions& options_;
    NodeTree tree_;
    std::vector<Vec2> size_;
    std::vector<Vec2> offset_; // from the corner of the parent
    std::vector<bool> lane_;
    std::vector<Edge> edges_;
    // By container; the last entry is the diagram itself.
    std::vector<std::vector<std::size_t>> edgesIn_, laneEdgesIn_;
    std::vector<Rows> laneRows_;
};

// --- Sequence diagrams -------------------------------------------------------------

// Only the horizontal positions change. The vertical ones follow from the time
// order and belong to the sequence diagram itself.
ArrangeResult arrangeSequence(const Diagram& diagram, const Project* project) {
    const NodeTree tree(diagram);
    const auto kindOf = [&](int i) {
        const Element* element = elementOf(project, tree.nodes[i]->element);
        return element ? std::optional(element->kind) : std::nullopt;
    };

    std::map<ElementId, std::size_t> modelOrder;
    if (const Element* interaction = elementOf(project, diagram.context))
        for (const ElementId child : interaction->children)
            modelOrder.emplace(child, modelOrder.size());
    // Lifelines that start with a create message keep their height.
    std::set<ElementId> created;
    if (project)
        for (const auto& [id, element] : project->elements())
            if (const auto* message = element.tryAs<MessageData>(); message && message->sort == MessageSort::CreateMessage)
                if (const Element* event = project->find(message->receiveEvent))
                    if (const auto* occurrence = event->tryAs<OccurrenceData>())
                        created.insert(occurrence->covered);

    std::vector<int> lifelines;
    for (const int i : tree.roots)
        if (!project || kindOf(i) == ElementKind::Lifeline)
            lifelines.push_back(i);
    const auto rank = [&](int i) {
        const ElementId id = tree.nodes[i]->element;
        const auto it = modelOrder.find(id);
        return std::tuple(it == modelOrder.end() ? modelOrder.size() : it->second, id, tree.nodes[i]->id);
    };
    std::sort(lifelines.begin(), lifelines.end(), [&](int a, int b) { return rank(a) < rank(b); });

    std::vector<Rect> bounds;
    for (const NodeView* node : tree.nodes)
        bounds.push_back(saneRect(node->bounds));
    std::optional<float> top;
    for (const int i : lifelines)
        if (!created.contains(tree.nodes[i]->element))
            top = std::min(top.value_or(bounds[i].pos.y), bounds[i].pos.y);

    const auto shiftTree = [&](int root, Vec2 by) {
        std::vector<int> open{root};
        while (!open.empty()) {
            const int i = open.back();
            open.pop_back();
            bounds[i].pos = bounds[i].pos + by;
            open.insert(open.end(), tree.children[i].begin(), tree.children[i].end());
        }
    };
    std::map<ElementId, int> viewOf; // lifeline element -> node
    std::map<ElementId, Vec2> moved;
    float x = kOrigin.x;
    for (const int i : lifelines) {
        const ElementId element = tree.nodes[i]->element;
        const Vec2 pos{x, created.contains(element) ? bounds[i].pos.y : top.value_or(bounds[i].pos.y)};
        const Vec2 by = pos - bounds[i].pos;
        shiftTree(i, by);
        bounds[i].pos = pos;
        x += std::ceil(bounds[i].size.x) + kLifelineGap;
        viewOf.emplace(element, i);
        moved.emplace(element, by);
    }

    // What sits on a lifeline follows it; fragments span the ones they cover.
    for (const int i : project ? tree.topDown : std::vector<int>{}) {
        const Element* element = project->find(tree.nodes[i]->element);
        if (!element || element->kind == ElementKind::Lifeline)
            continue;
        ElementId on;
        const std::vector<ElementId>* covered = nullptr;
        if (const auto* occurrence = element->tryAs<OccurrenceData>())
            on = occurrence->covered;
        else if (const auto* execution = element->tryAs<ExecutionData>())
            on = execution->covered;
        else if (const auto* fragment = element->tryAs<CombinedFragmentData>())
            covered = &fragment->covered;
        else if (const auto* use = element->tryAs<InteractionUseData>())
            covered = &use->covered;

        const int parent = tree.parent[i];
        if (const auto it = moved.find(on); it != moved.end()) {
            bool nested = false; // already moved together with the lifeline
            for (int up = parent; up != NodeTree::kNone; up = tree.parent[up])
                nested = nested || up == viewOf.at(on);
            if (!nested)
                bounds[i].pos = bounds[i].pos + it->second;
        } else if (covered) {
            float left = std::numeric_limits<float>::infinity();
            float right = -left;
            for (const ElementId lifeline : *covered)
                if (const auto view = viewOf.find(lifeline); view != viewOf.end()) {
                    left = std::min(left, bounds[view->second].pos.x);
                    right = std::max(right, bounds[view->second].max().x);
                }
            if (left < right) {
                bounds[i].pos.x = left - kContainerPadding;
                bounds[i].size.x = right - left + 2 * kContainerPadding;
            }
        } else if (element->kind == ElementKind::InteractionOperand && parent != NodeTree::kNone) {
            bounds[i].pos.x = bounds[parent].pos.x;
            bounds[i].size.x = bounds[parent].size.x;
        }
    }

    ArrangeResult result;
    for (std::size_t i = 0; i < tree.size(); ++i)
        if (bounds[i] != tree.nodes[i]->bounds)
            result.nodes.emplace(tree.nodes[i]->id, bounds[i]);
    return result;
}

// The same arrangement with x and y swapped.
ArrangeResult arrangeLeftToRight(const Diagram& diagram, const ArrangeOptions& options) {
    Diagram upright = diagram;
    upright.leftToRight = false;
    for (auto& [id, node] : upright.nodes)
        node.bounds = turned(node.bounds);
    for (auto& [id, edge] : upright.edges)
        for (Vec2& bend : edge.bends)
            bend = turned(bend);
    ArrangeOptions inner = options;
    if (options.describe)
        inner.describe = [&](const NodeView& node) {
            NodeContent content = options.describe(diagram.nodes.at(node.id));
            content.minSize = turned(content.minSize);
            return content;
        };
    ArrangeResult result = LayeredArrangement(upright, inner).run();
    for (auto& [id, bounds] : result.nodes)
        bounds = turned(bounds);
    for (auto& [id, bends] : result.bends)
        for (Vec2& bend : bends)
            bend = turned(bend);
    return result;
}

} // namespace

ArrangeResult arrange(const Diagram& diagram, const ArrangeOptions& options) {
    if (diagram.kind == DiagramKind::Sequence)
        return arrangeSequence(diagram, options.project);
    if (diagram.leftToRight)
        return arrangeLeftToRight(diagram, options);
    return LayeredArrangement(diagram, options).run();
}

ArrangeResult arrange(const Diagram& diagram) { return arrange(diagram, ArrangeOptions{}); }

} // namespace kuml
