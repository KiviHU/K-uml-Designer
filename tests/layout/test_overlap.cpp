#include "geometry_checks.h"

#include <chrono>
#include <cmath>
#include <limits>
#include <random>

using namespace kuml;

namespace {

ViewId add(Diagram& d, Rect bounds, ViewId parent = {}) {
    const ViewId id{d.nodes.size() + 1};
    d.nodes[id] = {id, {}, parent, bounds, true};
    return id;
}

} // namespace

TEST_CASE("nodes that do not overlap stay") {
    Diagram d;
    CHECK(resolveOverlaps(d).empty());
    add(d, {{0, 0}, {100, 50}});
    add(d, {{100, 0}, {100, 50}}); // touches
    add(d, {{0, 55}, {100, 50}});  // closer than the gap
    const ViewId parent = add(d, {{300, 0}, {200, 200}});
    add(d, {{310, 40}, {50, 50}}, parent); // overlaps only its parent
    CHECK(resolveOverlaps(d).empty());
}

TEST_CASE("one of two overlapping nodes takes the shortest way out") {
    Diagram d;
    add(d, {{0, 0}, {200, 100}});
    const ViewId small = add(d, {{190, 20}, {100, 50}});
    NodeBounds result = resolveOverlaps(d, 20);
    REQUIRE(result.size() == 1);
    CHECK(result.at(small) == Rect{{220, 20}, {100, 50}});

    d.nodes[small].bounds.pos = {50, 95};
    CHECK(resolveOverlaps(d, 20).at(small).pos == Vec2{50, 120});
    d.nodes[small].bounds.pos = {50, -45};
    CHECK(resolveOverlaps(d, 20).at(small).pos == Vec2{50, -70});
}

TEST_CASE("children follow their parent and containers grow around them") {
    Diagram d;
    add(d, {{0, 0}, {400, 400}});
    const ViewId box = add(d, {{390, 0}, {200, 100}});
    const ViewId a = add(d, {{400, 40}, {100, 50}}, box);
    const ViewId b = add(d, {{450, 45}, {100, 50}}, box);
    const ViewId deep = add(d, {{455, 50}, {10, 10}}, b);
    const NodeBounds result = resolveOverlaps(d, 20);
    const Vec2 offsetBefore = d.nodes[deep].bounds.pos - d.nodes[b].bounds.pos;
    applyTo(d, result);
    checkNesting(d);
    CHECK(d.nodes[deep].bounds.pos - d.nodes[b].bounds.pos == offsetBefore);
    CHECK(d.nodes[a].bounds.pos.y - d.nodes[box].bounds.pos.y >= 40); // the header stays free
    CHECK(d.nodes[b].bounds.pos.y - d.nodes[box].bounds.pos.y >= 40);
}

TEST_CASE("random nested diagrams end without overlaps") {
    std::mt19937 random(7);
    const auto number = [&](int low, int high) {
        return static_cast<float>(low + static_cast<int>(random() % static_cast<unsigned>(high - low + 1)));
    };
    for (int round = 0; round < 150; ++round) {
        CAPTURE(round);
        Diagram d;
        const int count = 1 + static_cast<int>(random() % 40);
        for (int i = 0; i < count; ++i) {
            const Vec2 size{number(10, 200), number(10, 150)};
            ViewId parent;
            if (i > 0 && random() % 2 == 0)
                parent = ViewId{1 + random() % static_cast<unsigned>(i)};
            add(d, {{number(-300, 300), number(-300, 300)}, size}, parent);
        }
        const float gap = round % 3 == 0 ? 0.0f : 20.0f;
        applyTo(d, resolveOverlaps(d, gap));
        checkNesting(d);
        CHECK(resolveOverlaps(d, gap).empty()); // the result is stable
    }
}

TEST_CASE("a pile of equal nodes and strange numbers terminate") {
    Diagram d;
    for (int i = 0; i < 500; ++i)
        add(d, {{0, 0}, {120, 60}});
    const auto start = std::chrono::steady_clock::now();
    applyTo(d, resolveOverlaps(d));
    const auto elapsed = std::chrono::steady_clock::now() - start;
    checkNesting(d);
    CHECK(std::chrono::duration<double>(elapsed).count() < 10.0); // also with sanitizers

    const float nan = std::numeric_limits<float>::quiet_NaN();
    Diagram strange;
    add(strange, {{nan, 0}, {100, nan}});
    add(strange, {{0, 0}, {-5, 10}});
    add(strange, {{0, 0}, {std::numeric_limits<float>::infinity(), 10}});
    add(strange, {{0, 0}, {50, 50}});
    applyTo(strange, resolveOverlaps(strange, nan));
    checkNesting(strange);
}

TEST_CASE("sequence diagrams are left alone") {
    Diagram d;
    d.kind = DiagramKind::Sequence;
    add(d, {{0, 0}, {100, 300}});
    add(d, {{0, 50}, {400, 100}}); // a fragment across lifelines
    CHECK(resolveOverlaps(d).empty());
}
