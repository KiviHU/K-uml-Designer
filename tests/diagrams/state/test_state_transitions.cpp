#include "machine.h"

#include <doctest/doctest.h>

using namespace kuml;
using namespace kuml::test;

namespace {

std::string labelOf(const Machine& m, ViewId edge, LabelRole role) {
    for (const EdgeLabel& label : m.type.edgeLabels(m.project, m.view().edges.at(edge)))
        if (label.role == role)
            return label.text;
    return {};
}

} // namespace

TEST_CASE("the guard is a label of its own") {
    Machine m;
    const ViewId a = m.place("state.state", {0, 0});
    const ViewId b = m.place("state.state", {300, 0});
    const ViewId edge = m.connect(a, b);
    const Trigger when{TriggerKind::Change, {}, "x[1] > 0"};
    const auto check = [&](std::vector<Trigger> triggers, const char* guard, const char* effect, const char* name,
                           const char* guardLabel) {
        m.change([&](Transaction& tx) {
            auto& t = tx.edit(m.elementOf(edge).id).as<TransitionData>();
            t.triggers = triggers;
            t.guard = guard;
            t.effect = effect;
            return true;
        });
        CHECK(labelOf(m, edge, LabelRole::Name) == name);
        CHECK(labelOf(m, edge, LabelRole::Guard) == guardLabel);
    };
    check({}, "", "", "", "");
    check({when}, "1", "go()", "when x[1] > 0 / go()", "[1]");
    check({when}, "ok", "", "when x[1] > 0", "[ok]");
    check({}, "ok", "a  / b", "/ a  / b", "[ok]");
    check({}, "ok", "", "", "[ok]");
    check({when}, "", "go()", "when x[1] > 0 / go()", "");
    CHECK(m.type.edgeAppearance(m.project, m.view().edges.at(edge)).target == EdgeEnd::OpenArrow);
}

TEST_CASE("impossible transitions are refused") {
    Machine m;
    const ViewId initial = m.place("state.initial", {0, 0});
    const ViewId a = m.place("state.state", {200, 0});
    const ViewId b = m.place("state.state", {400, 0});
    const ViewId final = m.place("state.final", {600, 0});
    const ViewId choice = m.place("state.choice", {200, 200});
    const ViewId terminate = m.place("state.terminate", {400, 200});

    CHECK(m.allowed(a, b));
    CHECK(m.allowed(a, a));
    CHECK(m.allowed(a, final));
    CHECK(m.allowed(a, choice));
    CHECK(m.allowed(a, terminate));
    CHECK_FALSE(m.allowed(final, a));
    CHECK_FALSE(m.allowed(final, final));
    CHECK_FALSE(m.allowed(terminate, a));
    CHECK_FALSE(m.allowed(a, initial));
    CHECK_FALSE(m.allowed(choice, choice));
    CHECK_FALSE(m.allowed(a, ViewId{}));
    CHECK_FALSE(m.type.canConnect(m.project, m.view(), {"state.state", a, b, {}, {}}));

    CHECK(m.allowed(initial, a));
    REQUIRE(m.connect(initial, a));
    CHECK_FALSE(m.allowed(initial, b));
    CHECK_FALSE(m.connect(initial, b)); // creates nothing
    CHECK(m.view().edges.size() == 1);

    // A state of another machine on the same diagram.
    const ElementId other = m.add(K::Region, m.add(K::StateMachine, m.root(), "Other"));
    const ElementId foreign = m.add(K::State, other, "X");
    const ViewId stranger =
        m.change([&](Transaction& tx) { return tx.addNode(m.diagram, foreign, {{0, 600}, {80, 40}}).id; });
    CHECK_FALSE(m.allowed(a, stranger));
    CHECK_FALSE(m.allowed(stranger, a));
}

TEST_CASE("fork, join and orthogonal regions") {
    Machine m;
    const ViewId outer = m.place("state.state", {300, 100});
    m.choose(outer, "add_region");
    const auto regions = state::regionsOf(m.project, m.elementOf(outer).id);
    const auto inRegion = [&](std::size_t i, float x) {
        return m.place("state.state", m.node(state::findView(m.view(), regions[i])).bounds.pos + Vec2{x, 20});
    };
    const ViewId a = inRegion(0, 20);
    const ViewId a2 = inRegion(0, 200);
    const ViewId b = inRegion(1, 20);
    const ViewId start = m.place("state.state", {0, 100});
    const ViewId end = m.place("state.state", {1200, 100});
    const ViewId fork = m.place("state.fork", {200, 0});
    const ViewId join = m.place("state.join", {1100, 0});
    const ViewId choice = m.place("state.choice", {0, 400});

    CHECK(m.allowed(a, a2));
    CHECK_FALSE(m.allowed(a, b)); // both are active at the same time
    CHECK(m.allowed(a, end));

    CHECK_FALSE(m.allowed(fork, choice)); // segments end at states
    CHECK_FALSE(m.allowed(choice, join));
    CHECK(m.allowed(choice, fork));
    REQUIRE(m.connect(start, fork));
    CHECK_FALSE(m.allowed(end, fork)); // one incoming transition
    REQUIRE(m.connect(fork, a));
    CHECK_FALSE(m.allowed(fork, a2)); // the same region
    CHECK(m.allowed(fork, b));

    REQUIRE(m.connect(a, join));
    CHECK_FALSE(m.allowed(a2, join));
    REQUIRE(m.connect(b, join));
    REQUIRE(m.connect(join, end));
    CHECK_FALSE(m.allowed(join, start)); // one outgoing transition
}

TEST_CASE("entry and exit points") {
    Machine m;
    const ViewId outer = m.place("state.state", {300, 100});
    const ViewId inner = m.place("state.state", {320, 120});
    const ViewId other = m.place("state.state", {900, 100});
    const ViewId entry = m.place("state.entry_point", m.node(outer).bounds.pos + Vec2{2, 60});
    const ViewId exit = m.place("state.exit_point", m.node(outer).bounds.max() - Vec2{2, 30});
    const ViewId ofMachine = m.place("state.entry_point", {0, 500});
    const ViewId leaving = m.place("state.exit_point", {100, 500});
    CHECK(m.allowed(other, entry));
    CHECK(m.allowed(entry, inner));
    CHECK_FALSE(m.allowed(entry, other));
    CHECK(m.allowed(inner, exit));
    CHECK(m.allowed(exit, other));
    CHECK(m.allowed(ofMachine, other));
    CHECK_FALSE(m.allowed(other, ofMachine));
    CHECK(m.allowed(other, leaving));
    CHECK_FALSE(m.allowed(leaving, other));
    // External transitions cannot start at an entry point.
    const ViewId edge = m.connect(entry, inner);
    CHECK(m.transition(edge).kind == TransitionKind::Local);
    CHECK_FALSE(m.menu(edge, "external").enabled);
}

TEST_CASE("kinds of transitions") {
    Machine m;
    const ViewId outer = m.place("state.state", {100, 100});
    const ViewId inner = m.place("state.state", {120, 120});
    const ViewId other = m.place("state.state", {700, 100});

    SUBCASE("external to another state") {
        const ViewId edge = m.connect(outer, other);
        CHECK(m.elementOf(edge).owner == m.region);
        CHECK(m.menu(edge, "external").checked);
        CHECK_FALSE(m.menu(edge, "local").enabled);
        CHECK_FALSE(m.menu(edge, "internal").enabled);
    }
    SUBCASE("local into the state, external around its border") {
        const ViewId edge = m.connect(outer, inner);
        CHECK(m.menu(edge, "local").checked);
        CHECK(m.choose(edge, "external"));
        CHECK(m.transition(edge).kind == TransitionKind::External);
        const Scene scene = buildScene(m.project, m.view(), m.type, m.measurer);
        const Points& route = scene.edge(edge)->route;
        REQUIRE(route.size() > 2);
        CHECK_FALSE(m.node(outer).bounds.contains(route[1])); // leaves the state first
        CHECK(m.choose(edge, "local"));
        CHECK(m.view().edges.at(edge).bends.empty());
        CHECK_FALSE(m.choose(edge, "local")); // nothing to change
    }
    SUBCASE("a self transition becomes internal and back") {
        const ViewId edge = m.connect(other, other);
        const ElementId id = m.elementOf(edge).id;
        CHECK(m.transition(edge).kind == TransitionKind::External);
        m.change([&](Transaction& tx) {
            tx.edit(id).as<TransitionData>().effect = "go()";
            return true;
        });
        CHECK(m.choose(edge, "internal"));
        CHECK(m.view().edges.empty());
        CHECK(m.type.describe(m.project, m.node(other)).compartments.back()[0].text == "/ go()");
        CHECK(m.choose(other, "show_internal"));
        REQUIRE(m.view().edges.size() == 1);
        CHECK(m.project.get(id).as<TransitionData>().kind == TransitionKind::External);
        CHECK(m.type.describe(m.project, m.node(other)).compartments.size() == 1);
    }
}

TEST_CASE("the end of a transition moves to another state") {
    Machine m;
    const ViewId a = m.place("state.state", {0, 0});
    const ViewId outer = m.place("state.state", {300, 0});
    const ViewId inner = m.place("state.state", {320, 20});
    const ViewId inner2 = m.place("state.state", {320, 70});
    const ViewId final = m.place("state.final", {0, 300});
    const ViewId edge = m.connect(a, inner);
    CHECK(m.elementOf(edge).owner == m.region);
    const Project before = m.project;
    CHECK(m.type.canReconnect(m.project, m.diagram, edge, EdgeSide::Source, inner2));
    CHECK_FALSE(m.type.canReconnect(m.project, m.diagram, edge, EdgeSide::Source, final));
    CHECK(m.project == before);
    REQUIRE(m.node(inner2).parent == outer);
    m.change([&](Transaction& tx) { return m.type.reconnect(tx, m.diagram, edge, EdgeSide::Source, inner2); });
    CHECK(m.transition(edge).source == m.elementOf(inner2).id);
    CHECK(m.elementOf(edge).owner == state::regionsOf(m.project, m.elementOf(outer).id)[0]);
}
