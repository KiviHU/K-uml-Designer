#include "canvas/route.h"

#include <doctest/doctest.h>

#include <cmath>
#include <ostream>
#include <random>

namespace kuml {
std::ostream& operator<<(std::ostream& out, Vec2 v) { return out << "(" << v.x << ", " << v.y << ")"; }
} // namespace kuml

using namespace kuml;

namespace {

const NodeOutline left{{{0, 0}, {100, 60}}, NodeShape::Rectangle};
const NodeOutline right{{{300, 200}, {100, 60}}, NodeShape::Rectangle};

EdgeShape edge(Points bends = {}, RouteStyle style = RouteStyle::Orthogonal) {
    return {left, right, false, style, std::move(bends)};
}

EdgeShape with(EdgeShape e, Points bends) {
    e.bends = std::move(bends);
    return e;
}

bool isOrthogonal(const Points& points) {
    for (std::size_t i = 1; i < points.size(); ++i)
        if (std::abs(points[i].x - points[i - 1].x) > 0.02f && std::abs(points[i].y - points[i - 1].y) > 0.02f)
            return false;
    return true;
}

bool onBorder(const NodeOutline& node, Vec2 p) {
    const Vec2 c = node.bounds.center();
    const float x = std::abs(p.x - c.x) / (node.bounds.size.x * 0.5f);
    const float y = std::abs(p.y - c.y) / (node.bounds.size.y * 0.5f);
    const float v = node.shape == NodeShape::Ellipse   ? std::hypot(x, y)
                    : node.shape == NodeShape::Diamond ? x + y
                                                       : std::max(x, y);
    return std::abs(v - 1.0f) < 0.01f;
}

} // namespace

TEST_CASE("the border point lies on the shape") {
    for (const NodeShape shape : {NodeShape::Rectangle, NodeShape::Ellipse, NodeShape::Diamond}) {
        const NodeOutline node{{{10, 20}, {120, 50}}, shape};
        for (int i = 0; i < 36; ++i) {
            const float a = static_cast<float>(i) * 0.1745f;
            const Vec2 toward = node.bounds.center() + Vec2{std::cos(a), std::sin(a)} * 500.0f;
            const Vec2 p = borderPoint(node, toward);
            CHECK(onBorder(node, p));
            const Vec2 d = p - node.bounds.center();
            CHECK(d.x * std::cos(a) + d.y * std::sin(a) > 0.0f); // on the side of the target
        }
    }
    CHECK(borderPoint(left, left.bounds.center()) == Vec2{100, 30}); // no direction: right
}

TEST_CASE("default routes") {
    SUBCASE("facing nodes are joined by a straight line") {
        EdgeShape e = edge();
        e.target.bounds.pos = {300, 20};
        CHECK(computeRoute(e) == Points{{100, 40}, {300, 40}});
        e.target.bounds.pos = {20, 200};
        CHECK(computeRoute(e) == Points{{60, 60}, {60, 200}});
    }
    SUBCASE("others by a step in the middle") {
        CHECK(computeRoute(edge()) == Points{{100, 30}, {200, 30}, {200, 230}, {300, 230}});
    }
    SUBCASE("free lines point from centre to centre") {
        EdgeShape e = edge({}, RouteStyle::Free);
        e.target.bounds.pos = {300, 0};
        CHECK(computeRoute(e) == Points{{100, 30}, {300, 30}});
    }
    SUBCASE("a self loop leaves on the right and returns on top") {
        EdgeShape e = edge();
        e.target = left;
        e.selfLoop = true;
        const Points route = computeRoute(e);
        CHECK(route.size() == 5);
        CHECK(route.front().x == 100);
        CHECK(route.back().y == 0);
        CHECK(isOrthogonal(route));
    }
    SUBCASE("a node inside the other") {
        const NodeOutline outer{{{0, 0}, {400, 300}}, NodeShape::Rectangle};
        const NodeOutline inner{{{280, 100}, {80, 40}}, NodeShape::Rectangle};
        CHECK(computeRoute({outer, inner, false, RouteStyle::Orthogonal, {}}) == Points{{400, 120}, {360, 120}});
        CHECK(computeRoute({inner, outer, false, RouteStyle::Orthogonal, {}}) == Points{{360, 120}, {400, 120}});
        const Points free = computeRoute({inner, outer, false, RouteStyle::Free, {}});
        CHECK(onBorder(inner, free.front()));
        CHECK(onBorder(outer, free.back()));
    }
}

TEST_CASE("ends attach beside the nearest bend") {
    // The line of the sample project.
    CHECK(computeRoute(edge({{200, 20}, {200, 220}})) == Points{{100, 20}, {200, 20}, {200, 220}, {300, 220}});
    // From above and below.
    CHECK(computeRoute(edge({{50, 230}})) == Points{{50, 60}, {50, 230}, {300, 230}});

    EdgeShape round = edge({{200, 45}, {200, 220}});
    round.source.shape = NodeShape::Ellipse;
    const Points route = computeRoute(round);
    CHECK(route.front().y == 45);
    CHECK(onBorder(round.source, route.front()));
}

TEST_CASE("bends covered by a node are skipped but not lost") {
    EdgeShape e = edge({{200, 30}, {200, 230}});
    e.source.bounds.pos = {150, 0}; // now covers the first bend
    CHECK(computeRoute(e) == Points{{200, 60}, {200, 230}, {300, 230}});
    e.source = left;
    CHECK(computeRoute(e).size() == 4);
}

TEST_CASE("moving a corner") {
    const EdgeShape e = edge({{200, 30}, {200, 230}});
    SUBCASE("neighbours follow and the ends slide along the sides") {
        const Points bends = moveCorner(e, 1, {220, 50});
        CHECK(bends == Points{{220, 50}, {220, 230}});
        CHECK(computeRoute(with(e, bends)) == Points{{100, 50}, {220, 50}, {220, 230}, {300, 230}});
    }
    SUBCASE("beyond the side, the line comes from the neighbouring one") {
        const Points bends = moveCorner(e, 1, {200, -40});
        CHECK(computeRoute(with(e, bends)) == Points{{50, 0}, {50, -40}, {200, -40}, {200, 230}, {300, 230}});
    }
    SUBCASE("the same at the target") {
        const Points bends = moveCorner(e, 2, {200, 300});
        CHECK(computeRoute(with(e, bends)) == Points{{100, 30}, {200, 30}, {200, 300}, {350, 300}, {350, 260}});
    }
    SUBCASE("free corners move alone") {
        EdgeShape f = edge({{200, 0}, {250, 100}}, RouteStyle::Free);
        CHECK(moveCorner(f, 1, {150, -50}) == Points{{150, -50}, {250, 100}});
    }
    SUBCASE("ends are not corners") {
        CHECK(moveCorner(e, 0, {0, 0}) == e.bends);
        CHECK(moveCorner(e, 3, {0, 0}) == e.bends);
    }
}

TEST_CASE("moving a segment") {
    const EdgeShape e = edge({{200, 30}, {200, 230}});
    SUBCASE("orthogonal segments move only sideways") {
        CHECK(moveSegment(e, 1, {150, 999}) == Points{{150, 30}, {150, 230}});
        CHECK(moveSegment(e, 0, {999, 10}) == Points{{200, 10}, {200, 230}});
    }
    SUBCASE("an end segment that leaves the side gets a corner") {
        const Points bends = moveSegment(e, 0, {0, 90});
        CHECK(computeRoute(with(e, bends)) == Points{{50, 60}, {50, 90}, {200, 90}, {200, 230}, {300, 230}});
    }
    SUBCASE("a straight line keeps its position") {
        EdgeShape s = edge();
        s.target.bounds.pos = {300, 0};
        const Points bends = moveSegment(s, 0, {0, 50});
        CHECK(bends.size() == 1);
        CHECK(computeRoute(with(s, bends)) == Points{{100, 50}, {300, 50}});
        CHECK(moveSegment(with(s, bends), 0, {0, 30}).empty()); // back at the default
    }
    SUBCASE("a straight line pulled away gets two corners") {
        EdgeShape s = edge();
        s.target.bounds.pos = {300, 0};
        const Points route = computeRoute(with(s, moveSegment(s, 0, {200, 120})));
        CHECK(route == Points{{50, 60}, {50, 120}, {350, 120}, {350, 60}});
    }
    SUBCASE("free segments get a new corner") {
        const EdgeShape f = edge({{200, 0}}, RouteStyle::Free);
        CHECK(moveSegment(f, 0, {150, -160}) == Points{{150, -160}, {200, 0}});
        CHECK(moveSegment(f, 1, {250, 200}) == Points{{200, 0}, {250, 200}});
    }
}

TEST_CASE("corners on a straight line merge") {
    CHECK(simplify({{0, 0}, {50, 0}, {100, 0}, {100, 0}, {100, 50}}) == Points{{0, 0}, {100, 0}, {100, 50}});
    CHECK(simplify({{0, 0}, {120, 0}, {100, 0}}) == Points{{0, 0}, {100, 0}}); // back and forth
    CHECK(simplify({{5, 5}, {5, 5}}).size() == 2);
    CHECK(simplify({}).size() == 2);

    // Dragging one step onto the level of the other removes both corners.
    EdgeShape e = edge({{200, 30}, {200, 50}});
    e.target.bounds.pos = {300, 20};
    CHECK(computeRoute(with(e, moveSegment(e, 0, {0, 50}))) == Points{{100, 50}, {300, 50}});
    // A free corner dragged almost onto the line disappears.
    EdgeShape f = edge({{200, 0}}, RouteStyle::Free);
    f.target.bounds.pos = {300, 0};
    CHECK(moveCorner(f, 1, {200, 31}).empty());
}

TEST_CASE("removing a corner") {
    const EdgeShape e = edge({{200, 30}, {200, 230}});
    SUBCASE("leaves one corner less") {
        for (const std::size_t corner : {1U, 2U}) {
            const Points route = computeRoute(with(e, removeCorner(e, corner)));
            CHECK(route.size() == 3);
            CHECK(isOrthogonal(route));
        }
    }
    SUBCASE("in the middle of a long line") {
        const EdgeShape longer = edge({{150, 30}, {150, 100}, {200, 100}, {200, 150}, {250, 150}, {250, 230}});
        for (std::size_t corner = 1; corner <= 6; ++corner) {
            CAPTURE(corner);
            const Points route = computeRoute(with(longer, removeCorner(longer, corner)));
            CHECK(route.size() < computeRoute(longer).size());
            CHECK(isOrthogonal(route));
        }
    }
    SUBCASE("free") {
        const EdgeShape f = edge({{200, 0}, {250, 150}}, RouteStyle::Free);
        CHECK(removeCorner(f, 1) == Points{{250, 150}});
        CHECK(removeCorner(f, 0) == f.bends);
    }
}

TEST_CASE("lines follow their nodes") {
    const EdgeShape e = edge({{200, 30}, {200, 230}});
    const auto at = [](NodeOutline node, Vec2 pos) {
        node.bounds.pos = pos;
        return node;
    };
    SUBCASE("a small move only slides the end") {
        CHECK(followNodes(e, at(left, {0, 10}), right) == e.bends);
    }
    SUBCASE("a larger one takes the corner along") {
        const NodeOutline moved = at(left, {0, -100});
        const Points bends = followNodes(e, moved, right);
        CHECK(bends == Points{{200, -44}, {200, 230}});
        CHECK(computeRoute({moved, right, false, RouteStyle::Orthogonal, bends}).size() == 4);
    }
    SUBCASE("moving both moves the corners") {
        CHECK(followNodes(e, at(left, {10, 20}), at(right, {310, 220})) == Points{{210, 50}, {210, 250}});
    }
    SUBCASE("lines without bends stay automatic") {
        CHECK(followNodes(edge(), at(left, {0, 500}), right).empty());
    }
    SUBCASE("a straight line breaks into a step") {
        EdgeShape s = edge({{200, 50}});
        s.target.bounds.pos = {300, 0};
        const NodeOutline moved = at(right, {300, 200});
        const Points bends = followNodes(s, left, moved);
        CHECK(computeRoute({left, moved, false, RouteStyle::Orthogonal, bends}) ==
              Points{{100, 50}, {200, 50}, {200, 204}, {300, 204}});
    }
}

TEST_CASE("changing the style keeps the corners") {
    const EdgeShape e = edge({{200, 30}, {200, 230}});
    const Points free = convertStyle(e, RouteStyle::Free);
    CHECK(free == e.bends);
    EdgeShape diagonal = edge({{180, 100}}, RouteStyle::Free);
    const Points bends = convertStyle(diagonal, RouteStyle::Orthogonal);
    diagonal.style = RouteStyle::Orthogonal;
    CHECK(isOrthogonal(computeRoute(with(diagonal, bends))));
}

TEST_CASE("any sequence of edits gives a clean line") {
    std::mt19937 random(7);
    const auto number = [&](int low, int high) {
        return static_cast<float>(std::uniform_int_distribution<int>(low, high)(random));
    };
    const NodeShape shapes[] = {NodeShape::Rectangle, NodeShape::Ellipse, NodeShape::Diamond};
    for (int run = 0; run < 300; ++run) {
        CAPTURE(run);
        const auto style = run % 2 == 0 ? RouteStyle::Orthogonal : RouteStyle::Free;
        const auto node = [&] {
            return NodeOutline{{{number(-300, 300), number(-300, 300)}, {number(20, 200), number(20, 200)}},
                               shapes[random() % 3]};
        };
        EdgeShape e{node(), node(), false, style, {}};
        for (int step = 0; step < 12; ++step) {
            const Points route = computeRoute(e);
            REQUIRE(route.size() >= 2);
            for (const Vec2 p : route)
                REQUIRE((std::isfinite(p.x) && std::isfinite(p.y)));
            if (style == RouteStyle::Orthogonal)
                REQUIRE(isOrthogonal(route));
            if (!e.source.bounds.intersects(e.target.bounds)) {
                CAPTURE(step);
                REQUIRE(onBorder(e.source, route.front()));
                REQUIRE(onBorder(e.target, route.back()));
            }
            const Vec2 to{number(-400, 400), number(-400, 400)};
            const std::size_t index = random() % route.size();
            switch (random() % 4) {
            case 0: e.bends = moveCorner(e, index, to); break;
            case 1: e.bends = moveSegment(e, index, to); break;
            case 2: e.bends = removeCorner(e, index); break;
            default: {
                NodeOutline moved = random() % 2 ? e.source : e.target;
                const bool source = moved == e.source;
                moved.bounds.pos = to;
                e.bends = followNodes(e, source ? moved : e.source, source ? e.target : moved);
                (source ? e.source : e.target) = moved;
                break;
            }
            }
        }
    }
}

TEST_CASE("positions along a line") {
    const Points line{{0, 0}, {100, 0}, {100, 100}};
    CHECK(length(line) == 200);
    CHECK(positionAt(line, 0.25f).point == Vec2{50, 0});
    CHECK(positionAt(line, 0.75f).point == Vec2{100, 50});
    CHECK(positionAt(line, 0.75f).direction == Vec2{0, 1});
    CHECK(positionAt(line, 2.0f).point == Vec2{100, 100});
    const LineHit hit = closestPoint(line, {110, 40});
    CHECK(hit.segment == 1);
    CHECK(hit.point == Vec2{100, 40});
    CHECK(hit.distance == 10);
    CHECK(hit.t == doctest::Approx(0.7));
}

TEST_CASE("handles") {
    const Points line{{0, 0}, {100, 0}, {100, 10}, {200, 10}};
    const auto handles = edgeHandles(line, 20);
    CHECK(handles.size() == 6); // two ends, two corners, two segments; one is too short
    const auto middle = hitHandle(handles, {52, 3}, 6);
    REQUIRE(middle);
    CHECK(middle->kind == EdgeHandleKind::Middle);
    CHECK(middle->index == 0);
    const auto corner = hitHandle(handles, {101, 8}, 6);
    REQUIRE(corner);
    CHECK(corner->kind == EdgeHandleKind::Corner);
    CHECK(corner->index == 2);
    CHECK_FALSE(hitHandle(handles, {50, 20}, 6));
}

TEST_CASE("dragged corners and segments align with their neighbours before the grid") {
    const Points line{{0, 13}, {50, 13}, {50, 77}, {200, 77}};
    CHECK(snapSegment(line, 0, {20, 74}, 10, 6).y == 77);
    CHECK(snapSegment(line, 0, {20, 52}, 10, 6).y == 50);
    CHECK(snapCorner(line, 2, {63, 16}, 10, 6) == Vec2{60, 13});
    CHECK(snapCorner(line, 2, {63.4f, 40.2f}, 0, 0) == Vec2{63.4f, 40.2f});
}
