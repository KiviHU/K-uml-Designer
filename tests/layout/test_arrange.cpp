#include "core/command/transaction.h"
#include "core/sample.h"
#include "geometry_checks.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <random>

using namespace kuml;

namespace {

using K = ElementKind;

// Builds a project with one diagram.
struct Model {
    Project project = Project::create();
    CommandStack stack;
    DiagramId diagram;

    explicit Model(DiagramKind kind) {
        Transaction tx(project);
        ElementId context = project.root();
        if (kind == DiagramKind::Sequence)
            context = tx.create(K::Interaction, context).id;
        diagram = tx.createDiagram(kind, context, "test").id;
        tx.commit(stack, "test");
    }
    const Diagram& view() const { return project.get(diagram); }
    const Rect& at(ViewId id) const { return view().nodes.at(id).bounds; }

    ViewId node(K kind, Vec2 size = {120, 60}, ViewId parent = {}) {
        Transaction tx(project);
        const ElementId element = tx.create(kind, project.root()).id;
        const ViewId id = tx.addNode(diagram, element, {{0, 0}, size}, parent).id;
        tx.commit(stack, "test");
        return id;
    }
    ViewId edge(K kind, ViewId source, ViewId target, RouteStyle style = RouteStyle::Orthogonal) {
        Transaction tx(project);
        const ElementId element = tx.create(kind, project.root()).id;
        EdgeView& edge = tx.addEdge(diagram, element, source, target);
        edge.style = style;
        const ViewId id = edge.id;
        tx.commit(stack, "test");
        return id;
    }
    ArrangeResult run() const { return arrange(view(), {&project, {}, nullptr}); }
    void arrangeNow() {
        const ArrangeResult result = run();
        Transaction tx(project);
        applyTo(tx.edit(diagram), result);
        tx.commit(stack, "test");
    }
};

// The line as the canvas draws it: the ends meet the border at a right angle.
std::vector<Vec2> polyline(const Diagram& d, const EdgeView& edge) {
    const Rect& s = d.nodes.at(edge.source).bounds;
    const Rect& t = d.nodes.at(edge.target).bounds;
    if (edge.style == RouteStyle::Free && edge.bends.empty())
        return {s.center(), t.center()};
    const auto attach = [](const Rect& r, Vec2 to) {
        if (to.x >= r.pos.x && to.x <= r.max().x)
            return Vec2{to.x, to.y < r.center().y ? r.pos.y : r.max().y};
        if (to.y >= r.pos.y && to.y <= r.max().y)
            return Vec2{to.x < r.center().x ? r.pos.x : r.max().x, to.y};
        return r.center();
    };
    std::vector<Vec2> points = edge.bends;
    points.insert(points.begin(), attach(s, edge.bends.empty() ? t.center() : edge.bends.front()));
    points.push_back(attach(t, edge.bends.empty() ? s.center() : edge.bends.back()));
    return points;
}

bool crosses(Vec2 a, Vec2 b, const Rect& r) {
    // Clip the segment to the inside of the rectangle (Liang-Barsky).
    float from = 0, to = 1;
    const Vec2 d = b - a;
    const auto clip = [&](float p, float q) {
        if (p == 0)
            return q > 0.01f;
        const float t = q / p;
        (p < 0 ? from : to) = p < 0 ? std::max(from, t) : std::min(to, t);
        return from < to;
    };
    return clip(-d.x, a.x - r.pos.x) && clip(d.x, r.max().x - a.x) && clip(-d.y, a.y - r.pos.y) &&
           clip(d.y, r.max().y - a.y) && (to - from) * std::hypot(d.x, d.y) > 0.1f;
}

// For diagrams without nesting.
void checkLines(const Diagram& d) {
    std::size_t sloped = 0;
    std::size_t throughNodes = 0;
    for (const auto& [id, edge] : d.edges) {
        const std::vector<Vec2> points = polyline(d, edge);
        // A sloped line without bends runs from centre to centre.
        const bool direct = edge.style == RouteStyle::Free && edge.bends.empty();
        for (std::size_t i = 0; i + 1 < points.size(); ++i) {
            if (edge.style == RouteStyle::Orthogonal)
                sloped += std::abs(points[i].x - points[i + 1].x) > 0.01f && std::abs(points[i].y - points[i + 1].y) > 0.01f;
            for (const auto& [nodeId, node] : d.nodes)
                if (!direct || (nodeId != edge.source && nodeId != edge.target))
                    throughNodes += crosses(points[i], points[i + 1], node.bounds);
        }
    }
    CHECK(sloped == 0);
    CHECK(throughNodes == 0);
}

} // namespace

TEST_CASE("empty diagrams and single nodes") {
    for (const DiagramKind kind : {DiagramKind::Class, DiagramKind::UseCase, DiagramKind::StateMachine,
                                   DiagramKind::Activity, DiagramKind::Sequence}) {
        Model m(kind);
        CHECK(m.run().nodes.empty());
        CHECK(arrange(m.view()).nodes.empty());
    }
    Model m(DiagramKind::Class);
    const ViewId a = m.node(K::Class);
    m.arrangeNow();
    CHECK(m.at(a).size == Vec2{120, 60});
}

TEST_CASE("generalizations point upwards, also when other lines form a cycle") {
    Model m(DiagramKind::Class);
    const ViewId base = m.node(K::Class);
    const ViewId middle = m.node(K::Class);
    const ViewId left = m.node(K::Class);
    const ViewId right = m.node(K::Class);
    const ViewId contract = m.node(K::Interface);
    m.edge(K::Generalization, middle, base);
    m.edge(K::Generalization, left, middle);
    m.edge(K::Generalization, right, middle);
    m.edge(K::InterfaceRealization, middle, contract);
    m.edge(K::Association, left, base);
    m.edge(K::Association, base, left);
    m.edge(K::Dependency, right, contract);
    m.arrangeNow();
    CHECK(m.at(base).max().y < m.at(middle).pos.y);
    CHECK(m.at(contract).max().y < m.at(middle).pos.y);
    CHECK(m.at(middle).max().y < m.at(left).pos.y);
    CHECK(m.at(left).pos.y == m.at(right).pos.y);
    checkNesting(m.view());
    checkLines(m.view());
}

TEST_CASE("without a project the lines of a class diagram count as generalizations") {
    Model m(DiagramKind::Class);
    const ViewId special = m.node(K::Class);
    const ViewId general = m.node(K::Class);
    m.edge(K::Generalization, special, general);
    const ArrangeResult result = arrange(m.view());
    CHECK(result.nodes.at(general).max().y < result.nodes.at(special).pos.y);
}

TEST_CASE("behavior flows from top to bottom") {
    for (const auto& [diagram, nodeKind, edgeKind] :
         {std::tuple(DiagramKind::StateMachine, K::State, K::Transition),
          std::tuple(DiagramKind::Activity, K::Action, K::ControlFlow)}) {
        Model m(diagram);
        const ViewId last = m.node(nodeKind);
        const ViewId second = m.node(nodeKind);
        const ViewId first = m.node(nodeKind, {20, 20});
        m.edge(edgeKind, first, second);
        m.edge(edgeKind, second, last);
        m.edge(edgeKind, last, second); // back
        m.edge(edgeKind, first, last);
        m.arrangeNow();
        CHECK(m.at(first).max().y < m.at(second).pos.y);
        CHECK(m.at(second).max().y < m.at(last).pos.y);
        checkNesting(m.view());
        checkLines(m.view());
    }
}

TEST_CASE("a pure cycle of generalizations") {
    Model m(DiagramKind::Class);
    std::vector<ViewId> nodes;
    for (int i = 0; i < 5; ++i)
        nodes.push_back(m.node(K::Class));
    for (std::size_t i = 0; i < nodes.size(); ++i)
        m.edge(K::Generalization, nodes[i], nodes[(i + 1) % nodes.size()]);
    m.arrangeNow();
    checkNesting(m.view());
    checkLines(m.view());
}

TEST_CASE("lines across several layers get bends that avoid the nodes between") {
    Model m(DiagramKind::Activity);
    std::vector<ViewId> chain;
    for (int i = 0; i < 5; ++i)
        chain.push_back(m.node(K::Action));
    for (std::size_t i = 0; i + 1 < chain.size(); ++i)
        m.edge(K::ControlFlow, chain[i], chain[i + 1]);
    const ViewId longEdge = m.edge(K::ControlFlow, chain.front(), chain.back());
    const ViewId longFree = m.edge(K::ControlFlow, chain.front(), chain.back(), RouteStyle::Free);
    m.arrangeNow();
    CHECK_FALSE(m.view().edges.at(longEdge).bends.empty());
    CHECK_FALSE(m.view().edges.at(longFree).bends.empty());
    checkLines(m.view());
}

TEST_CASE("self connections and parallel lines stay visible") {
    Model m(DiagramKind::StateMachine);
    const ViewId a = m.node(K::State);
    const ViewId b = m.node(K::State);
    const ViewId loop1 = m.edge(K::Transition, a, a);
    const ViewId loop2 = m.edge(K::Transition, a, a);
    const ViewId ab = m.edge(K::Transition, a, b);
    const ViewId ab2 = m.edge(K::Transition, a, b);
    const ViewId ba = m.edge(K::Transition, b, a);
    m.arrangeNow();
    const auto& edges = m.view().edges;
    for (const ViewId loop : {loop1, loop2}) {
        REQUIRE(edges.at(loop).bends.size() == 2);
        CHECK(edges.at(loop).bends[0].x > m.at(a).max().x);
    }
    CHECK(edges.at(loop1).bends != edges.at(loop2).bends);
    CHECK(polyline(m.view(), edges.at(ab)) != polyline(m.view(), edges.at(ab2)));
    std::vector<Vec2> back = polyline(m.view(), edges.at(ba));
    std::reverse(back.begin(), back.end());
    CHECK(polyline(m.view(), edges.at(ab)) != back);
    checkLines(m.view());
}

TEST_CASE("separate groups are placed next to each other") {
    Model m(DiagramKind::Class);
    std::vector<ViewId> nodes;
    for (int i = 0; i < 30; ++i)
        nodes.push_back(m.node(K::Class));
    for (std::size_t i = 0; i < 12; i += 2)
        m.edge(K::Association, nodes[i], nodes[i + 1]);
    m.arrangeNow();
    checkNesting(m.view());
    checkLines(m.view());
    float right = 0, bottom = 0;
    for (const ViewId id : nodes) {
        right = std::max(right, m.at(id).max().x);
        bottom = std::max(bottom, m.at(id).max().y);
    }
    CHECK(right < 4 * bottom); // neither a single row nor a single column
    CHECK(bottom < 4 * right);
}

TEST_CASE("nested nodes stay in their containers") {
    Model m(DiagramKind::StateMachine);
    const ViewId outer = m.node(K::State, {50, 50});
    const ViewId inner = m.node(K::State, {50, 50}, outer);
    const ViewId a = m.node(K::State, {120, 60}, inner);
    const ViewId b = m.node(K::State, {120, 60}, inner);
    const ViewId c = m.node(K::State, {120, 60}, outer);
    const ViewId outside = m.node(K::State);
    m.edge(K::Transition, a, b);
    m.edge(K::Transition, b, c);
    m.edge(K::Transition, outside, b);
    m.edge(K::Transition, outer, a); // from a container into itself
    m.edge(K::Transition, outer, outer);
    m.arrangeNow();
    checkNesting(m.view());
    CHECK(m.at(a).max().y < m.at(b).pos.y);
    CHECK(m.at(inner).max().y < m.at(c).pos.y);
    CHECK(m.at(outside).max().y < m.at(outer).pos.y);
    CHECK(m.at(a).pos.y >= m.at(inner).pos.y + 32); // header

    SUBCASE("exact headers and sizes with a description") {
        const FixedTextMeasurer measurer;
        const DescribeNode describe = [&](const NodeView& node) {
            NodeContent content;
            content.isContainer = node.id == outer || node.id == inner;
            content.compartments = {{{"Name"}}, {{"entry / x"}, {"exit / y"}, {"do / z"}}};
            return content;
        };
        const ArrangeResult result = arrange(m.view(), {&m.project, describe, &measurer});
        Diagram d = m.view();
        applyTo(d, result);
        checkNesting(d);
        CHECK(d.nodes.at(a).bounds.pos.y >= d.nodes.at(inner).bounds.pos.y + 96 + kContainerPadding);
        CHECK(fitToContent(d, {outer, inner}, describe, measurer).empty()); // already fits
    }
}

TEST_CASE("partitions stand side by side and share their rows") {
    Model m(DiagramKind::Activity);
    const ViewId left = m.node(K::ActivityPartition, {200, 100});
    const ViewId right = m.node(K::ActivityPartition, {200, 100});
    const ViewId empty = m.node(K::ActivityPartition, {90, 100});
    const ViewId a = m.node(K::Action, {120, 60}, left);
    const ViewId b = m.node(K::Action, {120, 90}, right);
    const ViewId c = m.node(K::Action, {120, 60}, left);
    const ViewId d = m.node(K::Action, {120, 60}, right);
    const ViewId start = m.node(K::InitialNode, {20, 20});
    m.edge(K::ControlFlow, start, a);
    const ViewId across = m.edge(K::ControlFlow, a, b);
    m.edge(K::ControlFlow, b, c);
    m.edge(K::ControlFlow, c, d);
    m.edge(K::ControlFlow, d, a);
    m.arrangeNow();
    checkNesting(m.view());
    CHECK(m.at(left).pos.y == m.at(right).pos.y);
    CHECK(m.at(left).size.y == m.at(right).size.y);
    CHECK(m.at(left).size.y == m.at(empty).size.y);
    CHECK(m.at(left).max().x == m.at(right).pos.x);
    CHECK(m.at(a).max().y < m.at(b).pos.y);
    CHECK(m.at(b).max().y < m.at(c).pos.y);
    CHECK(m.at(c).max().y < m.at(d).pos.y);
    REQUIRE(m.view().edges.at(across).bends.size() == 2);
    CHECK(m.view().edges.at(across).bends[0].x == m.at(a).center().x);
    CHECK(m.view().edges.at(across).bends[1].x == m.at(b).center().x);
    CHECK(m.run().nodes.empty());
}

TEST_CASE("random diagrams: no overlaps, children inside, lines clear, always the same result") {
    std::mt19937 random(42);
    for (int round = 0; round < 120; ++round) {
        CAPTURE(round);
        const auto kind = static_cast<DiagramKind>(round % 4);
        const bool nested = round % 2 == 0;
        Model m(kind);
        const auto count = static_cast<unsigned>(1 + random() % 25);
        std::vector<ViewId> nodes;
        for (unsigned i = 0; i < count; ++i) {
            const Vec2 size{20.0f + static_cast<float>(random() % 1800) / 10.0f, 20.0f + static_cast<float>(random() % 100)};
            const ViewId parent = nested && i > 0 && random() % 2 ? nodes[random() % i] : ViewId{};
            const K node = kind == DiagramKind::Activity && random() % 4 == 0 ? K::ActivityPartition : K::Class;
            nodes.push_back(m.node(node, size, parent));
        }
        for (auto i = random() % (2 * count); i > 0; --i) {
            const K edge = std::array{K::Generalization, K::Association, K::Transition}[random() % 3];
            m.edge(edge, nodes[random() % count], nodes[random() % count],
                   random() % 4 ? RouteStyle::Orthogonal : RouteStyle::Free);
        }
        const ArrangeResult first = m.run();
        const ArrangeResult again = m.run();
        CHECK(first.nodes == again.nodes);
        CHECK(first.bends == again.bends);
        m.arrangeNow();
        checkNesting(m.view());
        const bool lanes = kind == DiagramKind::Activity;
        if (!nested && !lanes)
            checkLines(m.view());
        const ArrangeResult second = m.run(); // does not depend on the positions
        CHECK(second.nodes.empty());
        CHECK(second.bends.empty());
    }
}

TEST_CASE("broken views do not matter") {
    Model m(DiagramKind::Class);
    const ViewId a = m.node(K::Class, {-10, 50});
    const ViewId b = m.node(K::Class);
    m.edge(K::Association, a, ViewId{9999});
    Diagram d = m.view();
    d.nodes.at(a).parent = b;
    d.nodes.at(b).parent = a;
    applyTo(d, arrange(d, {&m.project, {}, nullptr}));
    // One link of the cycle is ignored, the other one still counts.
    CHECK(d.nodes.at(b).bounds.contains(d.nodes.at(a).bounds.min()));
    CHECK(d.nodes.at(b).bounds.contains(d.nodes.at(a).bounds.max()));
}

TEST_CASE("500 nodes and 800 lines take a short time") {
    for (const bool chain : {false, true}) { // the chain has the longest lines possible
        CAPTURE(chain);
        std::mt19937 random(1);
        Diagram d;
        for (std::uint64_t i = 1; i <= 500; ++i)
            d.nodes[ViewId{i}] = {ViewId{i}, {}, {}, {{0, 0}, {120, 60}}, true};
        for (std::uint64_t i = 1; i <= 800; ++i) {
            EdgeView edge;
            edge.id = ViewId{1000 + i};
            const bool link = chain && i < 500;
            edge.source = link ? ViewId{i} : ViewId{1 + random() % 500};
            edge.target = link ? ViewId{i + 1} : ViewId{1 + random() % 500};
            d.edges[edge.id] = edge;
        }
        const auto start = std::chrono::steady_clock::now();
        applyTo(d, arrange(d));
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        MESSAGE("seconds: " << seconds);
        CHECK(seconds < 10.0); // generous: debug builds with sanitizers on a busy machine
        checkNesting(d);
        checkLines(d);
    }
}

TEST_CASE("lifelines stand side by side in model order") {
    Model m(DiagramKind::Sequence);
    const ElementId interaction = m.view().context;
    Transaction tx(m.project);
    const ElementId first = tx.create(K::Lifeline, interaction, "first").id;
    const ElementId third = tx.create(K::Lifeline, interaction, "third").id;
    const ElementId second = tx.create(K::Lifeline, interaction, "second", 1).id;
    const ElementId execution = tx.create(K::ExecutionSpecification, interaction).id;
    tx.edit(execution).as<ExecutionData>().covered = third;
    const ElementId fragment = tx.create(K::CombinedFragment, interaction).id;
    tx.edit(fragment).as<CombinedFragmentData>().covered = {second, third};
    const ViewId v3 = tx.addNode(m.diagram, third, {{0, 40}, {100, 300}}).id;
    const ViewId v1 = tx.addNode(m.diagram, first, {{10, 60}, {140, 300}}).id;
    const ViewId v2 = tx.addNode(m.diagram, second, {{500, 40}, {100, 300}}).id;
    const ViewId bar = tx.addNode(m.diagram, execution, {{45, 100}, {10, 50}}).id;
    const ViewId box = tx.addNode(m.diagram, fragment, {{0, 90}, {10, 80}}).id;
    tx.commit(m.stack, "test");
    m.arrangeNow();
    CHECK(m.at(v1).max().x < m.at(v2).pos.x);
    CHECK(m.at(v2).max().x < m.at(v3).pos.x);
    CHECK(m.at(v1).pos.y == 40);
    CHECK(m.at(bar).center().x == m.at(v3).center().x);
    CHECK(m.at(bar).pos.y == 100);
    CHECK(m.at(box).pos.x < m.at(v2).pos.x);
    CHECK(m.at(box).pos.x > m.at(v1).max().x);
    CHECK(m.at(box).max().x > m.at(v3).max().x);
    CHECK(m.run().nodes.empty());
}

TEST_CASE("every diagram of the sample can be arranged") {
    const Project sample = makeSampleProject();
    for (const auto& [id, diagram] : sample.diagrams()) {
        Diagram d = diagram;
        applyTo(d, arrange(d, {&sample, {}, nullptr}));
        checkNesting(d);
        if (d.kind != DiagramKind::Sequence)
            checkLines(d);
    }
}
