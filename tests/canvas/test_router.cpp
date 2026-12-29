#include "../../tools/canvas_demo/demo_diagram_type.h"
#include "canvas/scene.h"
#include "layout/layout.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <random>

using namespace kuml;

namespace {

struct FixedWidthMeasurer : ITextMeasurer {
    Vec2 measure(std::string_view text, FontStyle) const override {
        return {7.0f * static_cast<float>(text.size()), 15.0f};
    }
};

EdgeShape between(const Rect& a, const Rect& b, float lane = 0.0f, NodeShape shape = NodeShape::Rectangle) {
    EdgeShape e;
    e.source = {a, shape};
    e.target = {b, shape};
    e.lane = lane;
    return e;
}

bool isStraightAndSquare(const Points& points) {
    for (std::size_t i = 1; i < points.size(); ++i)
        if (std::abs(points[i].x - points[i - 1].x) > 0.02f && std::abs(points[i].y - points[i - 1].y) > 0.02f)
            return false;
    return points.size() >= 2;
}

// A class diagram built from rectangles and pairs of them.
struct Drawing {
    Project project = Project::create();
    CommandStack stack;
    DemoDiagramType type;
    DiagramId diagram;
    std::vector<ViewId> nodes;
    std::vector<ViewId> edges;

    Drawing(const std::vector<Rect>& rects, const std::vector<std::pair<std::size_t, std::size_t>>& lines,
            DiagramKind kind = DiagramKind::Class)
        : type(kind) {
        Transaction tx(project);
        const Element& package = tx.create(ElementKind::Package, project.root(), "p");
        diagram = tx.createDiagram(kind, package.id, "d").id;
        std::vector<ElementId> elements;
        for (const Rect& r : rects) {
            elements.push_back(tx.create(ElementKind::Class, package.id, "C").id);
            nodes.push_back(tx.addNode(diagram, elements.back(), r).id);
        }
        for (const auto& [a, b] : lines) {
            Element& d = tx.create(ElementKind::Dependency, elements[a]);
            d.as<RelationshipData>() = {elements[a], elements[b]};
            edges.push_back(tx.addEdge(diagram, d.id, nodes[a], nodes[b]).id);
        }
        tx.commit(stack, "test");
    }

    const Diagram& view() const { return project.get(diagram); }
    Scene scene(RouteCache* cache = nullptr) const {
        return buildScene(project, view(), type, FixedWidthMeasurer(), cache);
    }
    void change(const std::function<void(Diagram&)>& apply) {
        Transaction tx(project);
        apply(tx.edit(diagram));
        tx.commit(stack, "test");
    }
};

const Rect leftNode{{0, 0}, {100, 60}};
const Rect middleNode{{200, -20}, {100, 100}};
const Rect rightNode{{400, 0}, {100, 60}};

} // namespace

TEST_CASE("a route goes around a node in between") {
    const std::vector<Obstacle> nodes{{leftNode}, {middleNode}, {rightNode}};
    const EdgeShape line = between(leftNode, rightNode);
    REQUIRE(crosses(computeRoute(line), middleNode));
    const Points route = routeAround(line, nodes);
    CHECK(isStraightAndSquare(route));
    CHECK_FALSE(crosses(route, middleNode));
    CHECK_FALSE(crosses(route, leftNode));
    CHECK_FALSE(crosses(route, rightNode));
    CHECK(route.size() <= 4); // two corners: over or under
    CHECK(length(route) < 500.0f);
    CHECK(route == routeAround(line, {{rightNode}, {middleNode}, {leftNode}}));
}

TEST_CASE("a clear default route stays") {
    const EdgeShape line = between(leftNode, rightNode);
    CHECK(routeAround(line, {{leftNode}, {rightNode}, {{{200, 200}, {100, 100}}}}) == computeRoute(line));
}

TEST_CASE("containers that hold an end are no obstacles, others are") {
    const Rect boundary{{150, -100}, {600, 300}};
    const Rect inside{{600, 0}, {100, 60}};
    const std::vector<Obstacle> nodes{{leftNode}, {boundary, true}, {middleNode}, {inside}};
    const Points route = routeAround(between(leftNode, inside), nodes);
    CHECK_FALSE(crosses(route, middleNode));
    CHECK(crosses(route, boundary));
    // A foreign container is avoided.
    const std::vector<Obstacle> foreign{{leftNode}, {middleNode, true}, {rightNode}};
    CHECK_FALSE(crosses(routeAround(between(leftNode, rightNode), foreign), middleNode));
}

TEST_CASE("partitions between the ends are crossed, not rounded") {
    const Rect lanes[] = {{{0, 0}, {200, 500}}, {{200, 0}, {200, 500}}, {{400, 0}, {200, 500}}};
    const Rect from{{50, 100}, {100, 60}};
    const Rect to{{450, 100}, {100, 60}};
    const std::vector<Obstacle> nodes{{lanes[0], true}, {lanes[1], true}, {lanes[2], true}, {from}, {to}};
    const EdgeShape line = between(from, to);
    CHECK(routeAround(line, nodes) == computeRoute(line));
}

TEST_CASE("a line between a container and its own child avoids the other children") {
    const Rect outer{{0, 0}, {400, 400}};
    const Rect child{{150, 300}, {100, 60}};
    const Rect between_{{100, 150}, {200, 60}};
    const Points route = routeAround(between(outer, child), {{outer, true}, {child}, {between_}});
    CHECK(isStraightAndSquare(route));
    CHECK_FALSE(crosses(route, between_));
}

TEST_CASE("a small movement changes the length of a route only a little") {
    float previous = -1.0f;
    for (float x = 300.0f; x <= 500.0f; x += 1.0f) {
        const Rect to{{x, 0}, {100, 60}};
        const Points route = routeAround(between(leftNode, to), {{leftNode}, {{{150, -20}, {80, 100}}}, {to}});
        CAPTURE(x);
        if (previous >= 0.0f)
            CHECK(std::abs(length(route) - previous) < 10.0f);
        previous = length(route);
    }
}

TEST_CASE("random diagrams: no line crosses a foreign node") {
    std::mt19937 random(7);
    const auto pick = [&](float low, float high) {
        return std::floor(std::uniform_real_distribution<float>(low, high)(random));
    };
    const NodeShape shapes[] = {NodeShape::Rectangle, NodeShape::Ellipse, NodeShape::Diamond};
    for (int round = 0; round < 150; ++round) {
        std::vector<Obstacle> nodes;
        for (int row = 0; row < 5; ++row)
            for (int column = 0; column < 5; ++column) {
                if (pick(0, 4) == 0)
                    continue;
                // At least 10 between neighbours, so there is always a way.
                const Vec2 size{pick(40, 150), pick(30, 110)};
                const Vec2 cell{static_cast<float>(column) * 160, static_cast<float>(row) * 120};
                nodes.push_back({{cell + Vec2{pick(0, 150 - size.x), pick(0, 110 - size.y)}, size}});
            }
        for (int line = 0; line < 10; ++line) {
            const auto a = static_cast<std::size_t>(pick(0, static_cast<float>(nodes.size())));
            const auto b = static_cast<std::size_t>(pick(0, static_cast<float>(nodes.size())));
            if (a == b)
                continue;
            const NodeShape shape = shapes[static_cast<std::size_t>(pick(0, 3))];
            const EdgeShape edge = between(nodes[a].bounds, nodes[b].bounds, pick(-14, 14), shape);
            const Points route = routeAround(edge, nodes);
            CAPTURE(round);
            CAPTURE(a);
            CAPTURE(b);
            REQUIRE(isStraightAndSquare(route));
            for (std::size_t i = 0; i < nodes.size(); ++i)
                if (i != a && i != b) {
                    CAPTURE(i);
                    REQUIRE_FALSE(crosses(route, nodes[i].bounds));
                }
        }
    }
}

TEST_CASE("the cache gives the same routes as routing from scratch") {
    std::mt19937 random(11);
    std::uniform_int_distribution<int> step(-60, 60);
    std::vector<Rect> rects;
    std::vector<std::pair<std::size_t, std::size_t>> lines;
    for (int i = 0; i < 30; ++i)
        rects.push_back({{static_cast<float>(i % 6) * 180, static_cast<float>(i / 6) * 140}, {100, 60}});
    std::uniform_int_distribution<std::size_t> node(0, rects.size() - 1);
    for (int i = 0; i < 40; ++i)
        lines.emplace_back(node(random), node(random));
    Drawing drawing(rects, lines);
    RouteCache cache;
    drawing.scene(&cache);
    for (int i = 0; i < 60; ++i) {
        const ViewId moved = drawing.nodes[node(random)];
        drawing.change([&](Diagram& d) {
            Rect& r = d.nodes.at(moved).bounds;
            r.pos = r.pos + Vec2{static_cast<float>(step(random)), static_cast<float>(step(random))};
        });
        const Scene cached = drawing.scene(&cache);
        RouteCache empty;
        const Scene fresh = drawing.scene(&empty);
        CAPTURE(i);
        for (std::size_t e = 0; e < fresh.edges.size(); ++e)
            REQUIRE(cached.edges[e].route == fresh.edges[e].route);
    }
}

TEST_CASE("an unrelated change computes nothing") {
    Drawing drawing({leftNode, middleNode, rightNode, {{0, 2000}, {100, 60}}}, {{0, 2}});
    RouteCache cache;
    drawing.scene(&cache);
    const std::size_t computed = cache.computed();
    drawing.change([&](Diagram& d) { d.nodes.at(drawing.nodes[3]).bounds.pos.x += 10; });
    drawing.scene(&cache);
    CHECK(cache.computed() == computed);
}

TEST_CASE("parallel lines do not lie on each other") {
    for (const Vec2 offset : {Vec2{400, 0}, Vec2{0, 300}, Vec2{400, 300}, Vec2{-400, 200}}) {
        for (const bool blocked : {false, true}) {
            std::vector<Rect> rects{leftNode, {offset, {100, 60}}};
            if (blocked)
                rects.push_back({offset * 0.5f + Vec2{10, 0}, {80, 60}});
            const Drawing drawing(rects, {{0, 1}, {0, 1}, {1, 0}});
            const Scene scene = drawing.scene();
            CAPTURE(offset.x);
            CAPTURE(offset.y);
            CAPTURE(blocked);
            for (std::size_t i = 0; i < 3; ++i)
                for (std::size_t k = i + 1; k < 3; ++k) {
                    const Points& a = scene.edges[i].route;
                    const Points& b = scene.edges[k].route;
                    CHECK(closestPoint(b, positionAt(a, 0.0f).point).distance > 4.0f);
                    CHECK(closestPoint(b, positionAt(a, 1.0f).point).distance > 4.0f);
                }
        }
    }
}

TEST_CASE("two loops of a node do not lie on each other") {
    const Drawing drawing({leftNode}, {{0, 0}, {0, 0}});
    const Scene scene = drawing.scene();
    CHECK(scene.edges[0].route != scene.edges[1].route);
}

TEST_CASE("bent lines stay as they are, routed ones can be edited") {
    Drawing drawing({leftNode, middleNode, rightNode}, {{0, 2}});
    const Scene scene = drawing.scene();
    const SceneEdge& routed = scene.edges.front();
    const EdgeShape shape = editShape(routed);
    REQUIRE_FALSE(shape.bends.empty());
    CHECK(computeRoute(shape) == routed.route);

    // Through the node in between: what the user wants.
    drawing.change([&](Diagram& d) { d.edges.at(drawing.edges[0]).bends = {{150, 30}, {350, 30}}; });
    const Scene bent = drawing.scene();
    CHECK(crosses(bent.edges.front().route, middleNode));
    CHECK(bent.edges.front().route == computeRoute(bent.edges.front().shape));
}

TEST_CASE("after arranging, lines run through no node") {
    // Actor left of a boundary with three use cases below each other.
    std::mt19937 random(3);
    std::uniform_int_distribution<std::size_t> pick(0, 9);
    for (int round = 0; round < 20; ++round) {
        std::vector<Rect> rects(10, {{0, 0}, {120, 60}});
        std::vector<std::pair<std::size_t, std::size_t>> lines;
        for (int i = 0; i < 12; ++i)
            lines.emplace_back(pick(random), pick(random));
        Drawing drawing(rects, lines, DiagramKind::UseCase);
        const ArrangeResult result = arrange(drawing.view(), {&drawing.project, {}, nullptr});
        drawing.change([&](Diagram& d) {
            for (const auto& [id, bounds] : result.nodes)
                d.nodes.at(id).bounds = bounds;
            for (const auto& [id, bends] : result.bends)
                d.edges.at(id).bends = bends;
        });
        for (const SceneEdge& edge : drawing.scene().edges)
            for (const auto& [id, node] : drawing.view().nodes)
                if (id != drawing.view().edges.at(edge.id).source && id != drawing.view().edges.at(edge.id).target) {
                    CAPTURE(round);
                    CHECK_FALSE(crosses(edge.route, node.bounds));
                }
    }
}

TEST_CASE("labels of a line keep apart and off its end nodes") {
    const LabelRole roles[] = {LabelRole::SourceMultiplicity, LabelRole::SourceRole, LabelRole::TargetMultiplicity,
                               LabelRole::TargetRole,         LabelRole::Name,       LabelRole::Stereotype};
    std::vector<LabelRequest> labels;
    for (const LabelRole role : roles)
        labels.push_back({role, "text", {60, 15}});
    for (const Vec2 offset : {Vec2{300, 0}, Vec2{0, 200}, Vec2{0, 90}, Vec2{160, 0}, Vec2{250, 180}}) {
        const Rect to{offset, {100, 60}};
        const Points route = computeRoute(between(leftNode, to));
        const Rect ends[] = {leftNode, to};
        const std::vector<PlacedLabel> placed = placeLabels(route, labels, {}, ends);
        CAPTURE(offset.x);
        CAPTURE(offset.y);
        REQUIRE(placed.size() == labels.size());
        for (std::size_t i = 0; i < placed.size(); ++i) {
            CHECK_FALSE(placed[i].bounds.intersects(leftNode));
            CHECK_FALSE(placed[i].bounds.intersects(to));
            for (std::size_t k = i + 1; k < placed.size(); ++k)
                CHECK_FALSE(placed[i].bounds.intersects(placed[k].bounds));
        }
    }
    // A label the user has moved stays, whatever it covers.
    const Points route = computeRoute(between(leftNode, rightNode));
    const Rect ends[] = {leftNode, rightNode};
    const auto placed = placeLabels(route, labels, {{LabelRole::Name, 0.0f, {0, 0}}}, ends);
    const auto name = std::find_if(placed.begin(), placed.end(),
                                   [](const PlacedLabel& p) { return p.role == LabelRole::Name; });
    CHECK(name->bounds.center() == route.front());
}

TEST_CASE("a line keeps its distance from nodes it does not reach") {
    // The default route would run 4 below the node in the middle.
    const Rect close{{200, -74}, {100, 100}};
    const EdgeShape line = between(leftNode, rightNode);
    REQUIRE_FALSE(crosses(computeRoute(line), close));
    for (const float lane : {-7.0f, 0.0f, 7.0f}) {
        CAPTURE(lane);
        const Points route = routeAround(between(leftNode, rightNode, lane), {{leftNode}, {close}, {rightNode}});
        CHECK_FALSE(crosses(route, grow(close, 9.5f)));
    }
}

TEST_CASE("the first and last segment hold the marks of their end") {
    const Rect to{{124, 200}, {100, 60}}; // the default corner would be 12 from each node
    const Rect beside{{124, 130}, {100, 60}};
    for (const Rect& target : {to, beside, Rect{{300, 83}, {100, 60}}}) {
        CAPTURE(target.pos.x);
        CAPTURE(target.pos.y);
        EdgeShape line = between(leftNode, target);
        line.sourceStub = 33.0f; // a diamond with an arrow behind it
        line.targetStub = 18.0f;
        const Points route = routeAround(line, {{leftNode}, {target}});
        REQUIRE(isStraightAndSquare(route));
        if (route.size() > 2) {
            CHECK(length({route[0], route[1]}) >= 32.5f);
            CHECK(length({route[route.size() - 2], route.back()}) >= 17.5f);
        }
    }
}

TEST_CASE("labels keep off nodes beside the line") {
    Drawing drawing({leftNode, rightNode, {{200, -20}, {100, 45}}}, {{0, 1}});
    {
        Transaction tx(drawing.project);
        tx.edit(drawing.view().edges.at(drawing.edges[0]).element).name = "a rather long name";
        tx.commit(drawing.stack, "test");
    }
    const Scene scene = drawing.scene();
    for (const SceneEdge& edge : scene.edges)
        for (const PlacedLabel& label : edge.labels)
            for (const SceneNode& node : scene.nodes)
                CHECK_FALSE(node.outline.bounds.intersects(label.bounds));
    REQUIRE_FALSE(scene.edges.front().labels.empty());
}
