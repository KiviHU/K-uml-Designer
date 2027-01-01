// Activity diagrams drawn from left to right.

#include "activity.h"
#include "layout/layout.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;

namespace {

bool below(const Rect& upper, const Rect& lower) {
    return upper.max().y == lower.pos.y && upper.pos.x == lower.pos.x && upper.size.x == lower.size.x;
}

} // namespace

TEST_CASE("turning a diagram puts the partitions below each other") {
    ActivityEditor e;
    const ViewId first = e.place("partition", {0, 0}), second = e.place("partition", {250, 0});
    const ViewId a = e.place("action", {30, 60}), b = e.place("action", {30, 140}), c = e.place("action", {230, 220});
    const ViewId fork = e.place("fork", {230, 120});
    const ViewId flow = e.connect(a, b);
    const Project before = e.project;
    const Rect bar = e.bounds(fork);
    const Vec2 size = e.bounds(a).size;
    const float across = e.bounds(a).center().x - e.bounds(b).center().x;
    CHECK(bar.size.x > bar.size.y);

    CHECK(e.choose(first, "left_to_right"));
    CHECK(e.view().leftToRight);
    CHECK(below(e.bounds(first), e.bounds(second)));
    for (const ViewId node : {a, b})
        CHECK(encloses(e.bounds(first), e.bounds(node)));
    for (const ViewId node : {c, fork})
        CHECK(encloses(e.bounds(second), e.bounds(node)));
    CHECK(std::abs(e.bounds(a).center().y - e.bounds(b).center().y) <= std::abs(across) + 1);
    CHECK(e.bounds(a).max().x + 30 < e.bounds(b).min().x); // the gap has not become smaller
    CHECK(e.bounds(b).center().x < e.bounds(c).center().x);
    CHECK(e.bounds(a).size == size);
    CHECK(e.bounds(fork).size == turned(bar.size));
    CHECK(e.view().edges.at(flow).bends.empty());
    CHECK(e.isTidy());

    SUBCASE("and undo brings everything back") {
        e.stack.undo(e.project);
        CHECK(e.project == before);
    }
    SUBCASE("and back again") {
        CHECK(e.choose({}, "top_to_bottom"));
        CHECK_FALSE(e.view().leftToRight);
        CHECK(e.bounds(first).max().x == e.bounds(second).pos.x);
        CHECK(e.bounds(fork).size == bar.size);
        CHECK(e.bounds(a).max().y < e.bounds(b).min().y);
    }
}

TEST_CASE("a partition is added beside or below the chosen one") {
    ActivityEditor e;
    const ViewId first = e.place("partition", {0, 0}), last = e.place("partition", {250, 0});
    CHECK_FALSE(e.menu(first, "add_partition_below").enabled);
    CHECK(e.menu(first, "add_partition").inProperties);
    CHECK(e.choose({}, "left_to_right"));
    CHECK_FALSE(e.menu(first, "add_partition").enabled);
    CHECK(e.menu(first, "add_partition_below").inProperties);
    CHECK(e.choose(first, "add_partition_below"));
    ViewId added;
    for (const auto& [id, node] : e.view().nodes)
        if (id != first && id != last)
            added = id;
    CHECK(below(e.bounds(first), e.bounds(added)));
    CHECK(below(e.bounds(added), e.bounds(last)));
}

TEST_CASE("nodes are drawn and moved into horizontal partitions") {
    ActivityEditor e;
    CHECK(e.choose({}, "left_to_right")); // an empty diagram can be turned as well
    const ViewId upper = e.place("partition", {0, 0}), lower = e.place("partition", {20, 500});
    CHECK(below(e.bounds(upper), e.bounds(lower)));
    const ViewId action = e.place("action", {100, 30});
    CHECK(e.node(action).parent == upper);
    CHECK(e.dragTo(action, {100, 230}));
    CHECK(e.node(action).parent == lower);
    CHECK(e.nodesOf(upper).empty());
    for (const char* tool : {"fork", "join"}) {
        const ViewId bar = e.place(tool, {200, 30});
        CHECK(e.bounds(bar).size.y > e.bounds(bar).size.x);
        CHECK(e.menu(bar, "rotate").inProperties);
        CHECK(e.choose(bar, "rotate")); // each one on its own
        CHECK(e.bounds(bar).size.y < e.bounds(bar).size.x);
    }
    // To the left, over the name: the partition grows in that direction.
    e.place("action", {2, 60});
    CHECK(below(e.bounds(upper), e.bounds(lower)));

    const ElementId buyer = e.add(K::Actor, e.root(), "Buyer");
    CHECK(e.drop(buyer, {e.bounds(lower).pos.x + 5, e.bounds(lower).pos.y + 100}) == lower);
    CHECK(e.elementOf(lower).as<PartitionData>().represents == buyer);
}

TEST_CASE("the name of a horizontal partition runs upwards at its left edge") {
    ActivityEditor e;
    const ViewId lane = e.place("partition", {0, 0});
    e.change([&](Transaction& tx) {
        tx.edit(e.idOf(lane)).name = "A partition with a very long name indeed";
        return true;
    });
    CHECK(e.choose(lane, "left_to_right"));
    e.fit();
    const RecordingPainter painter = e.draw(lane);
    REQUIRE(painter.texts.size() == 1);
    REQUIRE(painter.rects.size() == 2);
    const Rect text = painter.texts[0].bounds, header = painter.rects[1];
    CHECK(text.size.y > text.size.x);
    CHECK(encloses(header, text));
    CHECK(header.pos == e.bounds(lane).pos);
    CHECK(header.size.y == e.bounds(lane).size.y);
    CHECK(header.size.x < 40);
}

TEST_CASE("the automatic arrangement follows the direction") {
    ActivityEditor e;
    const ViewId first = e.place("partition", {0, 0}), second = e.place("partition", {250, 0});
    const ViewId a = e.place("action", {30, 60}), b = e.place("action", {30, 160}), c = e.place("action", {230, 260});
    e.connect(a, b);
    e.connect(b, c);
    CHECK(e.choose({}, "left_to_right"));
    const auto arranged = [&] {
        return e.change([&](Transaction& tx) {
            const bool changed = arrangeNodes(tx, e.diagram, e.type, e.measurer);
            e.type.normalize(tx, e.diagram);
            return changed;
        });
    };
    arranged();
    CHECK(below(e.bounds(first), e.bounds(second)));
    CHECK(e.bounds(a).max().x < e.bounds(b).min().x);
    CHECK(e.bounds(b).max().x < e.bounds(c).min().x);
    CHECK(encloses(e.bounds(first), e.bounds(a)));
    CHECK(encloses(e.bounds(second), e.bounds(c)));
    CHECK_FALSE(arranged()); // nothing left to do
}

TEST_CASE("partitions are dragged as a block, and change places across it") {
    ActivityEditor e;
    const ViewId first = e.place("partition", {0, 0}), second = e.place("partition", {250, 0});
    const ViewId a = e.place("action", {30, 60}), b = e.place("action", {230, 60});
    bool sideways = false;
    SUBCASE("vertical partitions") {}
    SUBCASE("horizontal partitions") {
        sideways = true;
        CHECK(e.choose({}, "left_to_right"));
    }
    const auto upright = [&](Vec2 v) { return sideways ? turned(v) : v; };
    const auto at = [&](ViewId id) { return upright(e.bounds(id).pos); };
    const Vec2 lanes[] = {at(first), at(second)}, nodes[] = {at(a), at(b)};

    for (const float by : {90.0f, -150.0f}) { // along the flow
        const Vec2 from = at(second);
        e.dragTo(second, upright(from + Vec2{0, by}));
        CHECK(at(second).y == from.y + by);
        CHECK(at(first).y == from.y + by);
    }
    CHECK(at(first) == lanes[0] + Vec2{0, -60});
    CHECK(at(a) == nodes[0] + Vec2{0, -60});
    CHECK(at(b) == nodes[1] + Vec2{0, -60});

    const float top = at(first).y; // across it, not quite straight
    e.dragTo(second, upright(at(second) + Vec2{-250, 8}));
    CHECK(at(second).x < at(first).x);
    CHECK(at(first).y == top);
    CHECK(at(second).y == top);
    CHECK(e.node(b).parent == second);
    CHECK(e.isTidy());
}
