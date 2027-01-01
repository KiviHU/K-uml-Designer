// Random edits in the order of the canvas: undo restores the original, and
// views and model fit together after every step. Damaged models never crash.

#include "activity.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <random>

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;

namespace {

std::size_t below(std::mt19937& random, std::size_t n) { return random() % n; } // the same on every platform

template <class Map> auto pick(std::mt19937& random, const Map& map) {
    auto it = map.begin();
    std::advance(it, static_cast<std::ptrdiff_t>(below(random, map.size())));
    return it->first;
}

struct RandomEditor : ActivityEditor {
    RandomEditor() {
        const ElementId order = cls("Order");
        op(order, "pay");
        op(order, "cancel");
        add(K::Actor, root(), "Buyer");
        add(K::Signal, root(), "Paid");
        stack.clear();
    }
};

void randomStep(RandomEditor& e, std::mt19937& random) {
    const Vec2 at{static_cast<float>(below(random, 90)) * 10, static_cast<float>(below(random, 60)) * 10};
    const auto tools = e.type.tools();
    const auto& nodes = e.view().nodes;
    const std::size_t what = below(random, 15);
    if (nodes.empty() || what < 4) {
        e.place(tools[below(random, tools.size())].id.substr(9), at);
    } else if (what < 6) {
        const ViewId a = pick(random, nodes), b = pick(random, nodes);
        const char* tool = below(random, 2) ? "object_flow" : "control_flow";
        if (e.allowed(a, b, tool))
            CHECK(e.connect(a, b, tool));
    } else if (what < 8) {
        e.dragTo(pick(random, nodes), at);
    } else if (what == 8) {
        e.drop(pick(random, e.project.elements()), at);
    } else if (what == 9) {
        const ViewId id = pick(random, nodes);
        const auto actions = e.type.menuActions(e.project, e.view(), id);
        if (!actions.empty())
            e.choose(id, actions[below(random, actions.size())].labelKey);
    } else if (what == 10 && !e.view().edges.empty()) {
        const ViewId edge = pick(random, e.view().edges), node = pick(random, nodes);
        const EdgeSide side = below(random, 2) == 0 ? EdgeSide::Source : EdgeSide::Target;
        const Project before = e.project;
        const bool possible = e.type.canReconnect(e.project, e.diagram, edge, side, node);
        CHECK(e.project == before);
        if (possible)
            e.change([&](Transaction& tx) { return e.type.reconnect(tx, e.diagram, edge, side, node); });
    } else if (what == 11) {
        const ViewId id = pick(random, nodes);
        const Vec2 size{static_cast<float>(60 + below(random, 40) * 10), static_cast<float>(60 + below(random, 60) * 10)};
        e.resizeTo(id, {e.bounds(id).pos, size});
    } else if (what == 12) {
        e.fit();
    } else if (what == 13) {
        CHECK(e.choose({}, e.view().leftToRight ? "top_to_bottom" : "left_to_right"));
    } else {
        const ViewId id = pick(random, nodes);
        const Element* element = e.project.find(e.node(id).element);
        // Not what contains the diagram itself; only a damaged one shows that.
        const bool viewOnly =
            below(random, 2) == 0 || !element || activity::isWithin(e.project, e.activity, element->id);
        e.step([&](Transaction& tx) {
            if (viewOnly)
                eraseViews(tx, e.diagram, {id});
            else
                eraseElement(tx, e.idOf(id));
            return true;
        });
    }
}

void checkConsistent(RandomEditor& e) {
    std::map<ViewId, std::vector<Rect>> lanes;
    for (const auto& [id, node] : e.view().nodes) {
        const Element& element = e.project.get(node.element);
        const auto partitions = activity::partitionsOf(e.project, node.element);
        CHECK(partitions.size() <= 1);
        if (node.parent) {
            // The parent is the partition itself or one around it.
            const ElementId start = element.kind == K::ActivityPartition ? element.owner
                                    : partitions.empty()                 ? ElementId{}
                                                                         : partitions.front();
            CHECK(activity::isWithin(e.project, start, e.idOf(node.parent)));
        } else {
            for (const ElementId partition : partitions)
                CHECK_FALSE(activity::findView(e.view(), partition));
        }
        if (element.kind == K::ActivityPartition)
            lanes[node.parent].push_back(e.view().leftToRight ? turned(node.bounds) : node.bounds);
    }
    for (auto& [outer, level] : lanes) {
        std::sort(level.begin(), level.end(), [](const Rect& a, const Rect& b) { return a.pos.x < b.pos.x; });
        for (std::size_t i = 0; i < level.size(); ++i) {
            CHECK(level[i].size.x > 0);
            CHECK(std::abs(level[i].pos.y - level[0].pos.y) < 0.1f);
            CHECK(std::abs(level[i].size.y - level[0].size.y) < 0.1f);
            if (i > 0)
                CHECK(std::abs(level[i].pos.x - level[i - 1].max().x) < 0.1f);
            if (outer)
                CHECK(encloses(e.view().leftToRight ? turned(e.bounds(outer)) : e.bounds(outer), level[i]));
        }
    }
    for (const auto& [id, edge] : e.view().edges) {
        const auto& flow = e.elementOf(id).as<ActivityEdgeData>();
        CHECK(e.idOf(edge.source) == flow.source);
        CHECK(e.idOf(edge.target) == flow.target);
    }
    CHECK(e.isTidy());
}

} // namespace

TEST_CASE("random edits of activities stay consistent and can be undone completely") {
    for (unsigned seed = 1; seed <= 25; ++seed) {
        CAPTURE(seed);
        RandomEditor e;
        const Project original = e.project;
        std::mt19937 random(seed);
        for (int i = 0; i < 70; ++i) {
            CAPTURE(i);
            randomStep(e, random);
            checkConsistent(e);
        }
        const Project edited = e.project;
        while (e.stack.canUndo())
            e.stack.undo(e.project);
        CHECK(e.project == original);
        while (e.stack.canRedo())
            e.stack.redo(e.project);
        CHECK(e.project == edited);
    }
}

TEST_CASE("damaged activities can be shown and edited") {
    for (unsigned seed = 1; seed <= 25; ++seed) {
        CAPTURE(seed);
        RandomEditor e;
        std::mt19937 random(seed);
        for (int i = 0; i < 40; ++i)
            randomStep(e, random);
        for (int i = 0; i < 40; ++i) {
            // Something no diagram would do by itself.
            e.change([&](Transaction& tx) {
                const ElementId id = pick(random, e.project.elements());
                const ElementId other = below(random, 4) ? pick(random, e.project.elements()) : ElementId{999999};
                auto& nodes = tx.edit(e.diagram).nodes;
                switch (below(random, 6)) {
                case 0:
                    if (auto* flow = std::get_if<ActivityEdgeData>(&tx.edit(id).data))
                        *flow = {other, id, "g", "*"};
                    break;
                case 1:
                    if (auto* partition = std::get_if<PartitionData>(&tx.edit(id).data)) {
                        partition->represents = other;
                        partition->nodes.push_back(other);
                        partition->nodes.push_back(id);
                    }
                    break;
                case 2:
                    if (auto* object = std::get_if<ObjectNodeData>(&tx.edit(id).data))
                        *object = {other, id};
                    if (auto* action = std::get_if<ActionData>(&tx.edit(id).data))
                        action->operation = other;
                    break;
                case 3:
                    if (id != e.root() && e.project.find(other) && !activity::isWithin(e.project, other, id))
                        tx.move(id, other);
                    break;
                case 4:
                    if (!nodes.empty())
                        nodes.at(pick(random, nodes)).element = other;
                    break;
                case 5:
                    if (!nodes.empty())
                        nodes.at(pick(random, nodes)).parent = pick(random, nodes); // even a cycle
                    break;
                }
                return true;
            });
            for (const auto& [id, node] : e.view().nodes) {
                e.draw(id);
                e.type.menuActions(e.project, e.view(), id);
                for (const auto& [target, unused] : e.view().nodes)
                    e.allowed(id, target);
            }
            for (const auto& [id, edge] : e.view().edges)
                e.type.edgeLabels(e.project, edge);
            randomStep(e, random);
            e.fit();
        }
        CHECK(e.project.find(e.root()));
    }
}
