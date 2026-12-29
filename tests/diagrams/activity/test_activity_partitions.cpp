#include "activity.h"

#include <doctest/doctest.h>

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;

namespace {

using Elements = std::vector<ElementId>;

bool beside(const Rect& left, const Rect& right) {
    return left.max().x == right.pos.x && left.pos.y == right.pos.y && left.size.y == right.size.y;
}

} // namespace

TEST_CASE("nodes belong to the partition they are drawn or moved into") {
    ActivityEditor e;
    const ViewId left = e.place("partition", {0, 0}), right = e.place("partition", {500, 40});
    CHECK(beside(e.bounds(left), e.bounds(right)));
    const ViewId action = e.place("action", {30, 100});
    CHECK(e.node(action).parent == left);
    CHECK(e.elementOf(action).owner == e.activity); // 15.6
    CHECK(e.nodesOf(left) == Elements{e.idOf(action)});

    CHECK(e.dragTo(action, {240, 100}));
    CHECK(e.node(action).parent == right);
    CHECK(e.nodesOf(left).empty());
    CHECK(e.nodesOf(right) == Elements{e.idOf(action)});
    CHECK(encloses(e.bounds(right), e.bounds(action)));
    CHECK_FALSE(e.dragTo(action, {240, 150})); // the same partition

    CHECK(e.dragTo(action, {900, 100}));
    CHECK_FALSE(e.node(action).parent);
    CHECK(e.nodesOf(right).empty());
}

TEST_CASE("a new partition takes the free nodes below it") {
    ActivityEditor e;
    const ViewId inside = e.place("action", {50, 100}), outside = e.place("action", {600, 100});
    const ViewId lane = e.place("partition", {0, 0});
    CHECK(e.nodesOf(lane) == Elements{e.idOf(inside)});
    CHECK(e.node(inside).parent == lane);
    CHECK_FALSE(e.node(outside).parent);
}

TEST_CASE("neighbouring partitions keep the same height") {
    ActivityEditor e;
    const ViewId a = e.place("partition", {0, 0}), b = e.place("partition", {220, 0});
    const ViewId first = e.place("action", {30, 80}), second = e.place("action", {230, 80});
    const Vec2 distance = e.bounds(second).pos - e.bounds(b).pos;

    SUBCASE("when one grows") {
        e.dragTo(first, {30, 100});
        e.place("action", {30, 290});
        CHECK(e.bounds(a).size.y > 300);
        CHECK(beside(e.bounds(a), e.bounds(b)));
        CHECK(e.bounds(second).pos.y == 80);
    }
    SUBCASE("when one is made lower") {
        e.resizeTo(a, {{0, 0}, {200, 200}});
        CHECK(e.bounds(a).size.y == 200);
        CHECK(beside(e.bounds(a), e.bounds(b)));
        CHECK(e.node(a).autoSize);
        e.resizeTo(a, {{0, 0}, {200, 90}}); // not lower than the contents of the other
        CHECK(e.bounds(a).size.y == e.bounds(second).max().y + 16);
    }
    SUBCASE("when the top edge is moved") {
        e.resizeTo(b, {{200, -50}, {200, 350}});
        CHECK(e.bounds(a).pos.y == -50);
        CHECK(e.bounds(first).pos.y == 80);
        e.resizeTo(b, {{200, 10}, {200, 290}});
        CHECK(e.bounds(a).pos.y == 10);
        CHECK(e.bounds(second).pos.y == 80);
    }
    SUBCASE("when one gets wider") {
        e.resizeTo(a, {{0, 0}, {260, 300}});
        CHECK(beside(e.bounds(a), e.bounds(b)));
        CHECK(e.bounds(second).pos - e.bounds(b).pos == distance);
    }
    SUBCASE("when their order changes") {
        e.dragTo(b, {-150, 30});
        CHECK(beside(e.bounds(b), e.bounds(a)));
        CHECK(e.bounds(second).pos - e.bounds(b).pos == distance);
        CHECK_FALSE(e.node(b).parent);
    }
    CHECK(e.isTidy());
}

TEST_CASE("partitions can be added beside others") {
    ActivityEditor e;
    const ViewId a = e.place("partition", {0, 0}), b = e.place("partition", {220, 0});
    const ViewId inside = e.place("action", {230, 80});
    CHECK(e.choose(a, "add_partition"));
    REQUIRE(e.view().nodes.size() == 4);
    const ViewId added = e.view().nodes.rbegin()->first;
    CHECK(beside(e.bounds(a), e.bounds(added)));
    CHECK(beside(e.bounds(added), e.bounds(b)));
    CHECK(encloses(e.bounds(b), e.bounds(inside)));
    CHECK(e.elementOf(added).name != e.elementOf(a).name);
}

TEST_CASE("nested partitions") {
    ActivityEditor e;
    const ViewId outer = e.place("partition", {0, 0});
    const ViewId action = e.place("action", {40, 100});
    CHECK(e.choose(outer, "add_subpartition"));
    const ViewId first = e.node(action).parent; // takes over the nodes
    REQUIRE(first != outer);
    CHECK(e.elementOf(first).owner == e.idOf(outer));
    CHECK(e.nodesOf(outer).empty());
    CHECK(e.nodesOf(first) == Elements{e.idOf(action)});
    CHECK(e.choose(outer, "add_subpartition"));
    const ViewId second = e.view().nodes.rbegin()->first;
    CHECK(e.node(second).parent == outer);
    CHECK(beside(e.bounds(first), e.bounds(second)));
    CHECK(encloses(e.bounds(outer), e.bounds(second)));
    CHECK(e.isTidy());

    // On the header of the outer one the closest subpartition is meant.
    const ViewId other = e.place("action", {e.bounds(second).pos.x + 20, 10});
    CHECK(e.node(other).parent == second);

    // They follow the height of a neighbour, down and up again.
    const ViewId neighbour = e.place("partition", {900, 0});
    e.resizeTo(neighbour, {e.bounds(neighbour).pos, {200, 600}});
    CHECK(e.bounds(outer).size.y == 600);
    CHECK(e.bounds(first).max().y == e.bounds(outer).max().y - 16);
    e.resizeTo(first, {e.bounds(first).pos, {e.bounds(first).size.x, 300}});
    CHECK(e.bounds(first).size.y == 300);
    CHECK(e.bounds(neighbour).max().y == e.bounds(first).max().y + 16);
    CHECK(e.isTidy());

    // Out of the partition with all contents, and into another one.
    CHECK(e.dragTo(first, {2000, 0}));
    CHECK(e.elementOf(first).owner == e.activity);
    CHECK(e.node(action).parent == first);
    CHECK(encloses(e.bounds(first), e.bounds(action)));
    CHECK(e.change([&](Transaction& tx) { return e.type.reparent(tx, e.diagram, second, neighbour); }));
    CHECK(e.elementOf(second).owner == e.idOf(neighbour));
    CHECK_FALSE(e.change([&](Transaction& tx) { return e.type.reparent(tx, e.diagram, neighbour, second); }));
}

TEST_CASE("nodes move up when their partition is deleted") {
    ActivityEditor e;
    const ViewId outer = e.place("partition", {0, 0});
    const ViewId action = e.place("action", {40, 100});
    e.choose(outer, "add_subpartition");
    e.step([&](Transaction& tx) {
        eraseElement(tx, e.idOf(e.node(action).parent));
        return true;
    });
    CHECK(e.node(action).parent == outer);
    CHECK(e.nodesOf(outer) == Elements{e.idOf(action)});
    e.step([&](Transaction& tx) {
        eraseViews(tx, e.diagram, {outer}); // still belongs to it
        return true;
    });
    CHECK_FALSE(e.node(action).parent);
    CHECK(activity::partitionsOf(e.project, e.idOf(action)).size() == 1);
}

TEST_CASE("the header names the partition or what it represents") {
    ActivityEditor e;
    const ElementId order = e.cls("Order"), buyer = e.add(K::Actor, e.root(), "Buyer");
    const ViewId lane = e.place("partition", {0, 0});
    CHECK(e.choose(lane, "Order"));
    CHECK(e.textOf(lane) == std::vector<std::string>{"Order"});
    CHECK(e.menu(lane, "Order").checked);
    e.step([&](Transaction& tx) { return tx.edit(e.idOf(lane)).name = "Sales"; });
    CHECK(e.textOf(lane) == std::vector<std::string>{"Sales : Order"});

    CHECK(e.drop(buyer, {50, 10}) == lane); // on the header
    CHECK(e.elementOf(lane).as<PartitionData>().represents == buyer);
    CHECK(e.elementOf(e.drop(order, {50, 100})).kind == K::ObjectNode); // below it
    CHECK(e.choose(lane, "represents_nothing"));
    CHECK(e.textOf(lane) == std::vector<std::string>{"Sales"});

    const ViewId other = e.drop(buyer, {600, 100});
    CHECK(e.elementOf(other).kind == K::ActivityPartition);
    CHECK(e.textOf(other) == std::vector<std::string>{"Buyer"});
}

TEST_CASE("a second diagram of the activity follows") {
    ActivityEditor e;
    const ViewId a = e.place("partition", {0, 0}), b = e.place("partition", {220, 0});
    const ViewId action = e.place("action", {30, 100});
    const ElementId left = e.idOf(a), right = e.idOf(b), node = e.idOf(action);
    const DiagramId first = e.diagram;
    e.diagram = e.addDiagram();
    e.drop(left, {0, 0});
    e.drop(right, {400, 0});
    const ViewId copy = e.drop(node, {700, 100}); // goes to its partition
    CHECK(e.idOf(e.node(copy).parent) == left);
    CHECK(encloses(e.bounds(e.node(copy).parent), e.bounds(copy)));
    const DiagramId second = e.diagram;
    e.diagram = first;
    CHECK(e.dragTo(action, {250, 100}));
    e.diagram = second;
    CHECK(e.idOf(e.node(copy).parent) == right);
    CHECK(encloses(e.bounds(e.node(copy).parent), e.bounds(copy)));
    e.diagram = first;
    CHECK(e.dragTo(action, {900, 100}));
    e.diagram = second;
    CHECK_FALSE(e.node(copy).parent);
    CHECK(e.isTidy());
    CHECK(activity::partitionsOf(e.project, node).empty());
}

TEST_CASE("the arrangement keeps the partitions tidy") {
    ActivityEditor e;
    e.place("partition", {0, 0});
    e.place("partition", {300, 0});
    const ViewId a = e.place("action", {30, 80}), b = e.place("action", {230, 200}), c = e.place("action", {30, 300});
    e.connect(a, b);
    e.connect(b, c);
    const auto arrange = [&] {
        return e.change([&](Transaction& tx) {
            const bool changed = arrangeNodes(tx, e.diagram, e.type, e.measurer);
            e.type.normalize(tx, e.diagram);
            return changed;
        });
    };
    CHECK(arrange());
    CHECK(e.isTidy());
    const Project once = e.project;
    arrange();
    CHECK(e.project == once);
}
