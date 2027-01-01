#include "activity.h"

#include <doctest/doctest.h>

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;

namespace {

struct Nodes : ActivityEditor {
    float y = 0;
    ViewId make(const char* tool) { return place(tool, {0, y += 80}); }
    bool object(ViewId a, ViewId b) const { return allowed(a, b, "object_flow"); }
    K kindOf(ViewId edge) const { return elementOf(edge).kind; }
};

} // namespace

TEST_CASE("initial and final nodes") {
    Nodes e;
    const ViewId initial = e.make("initial"), action = e.make("action"), final = e.make("final"),
                 flowFinal = e.make("flow_final"), object = e.make("object");
    CHECK(e.allowed(initial, action));
    CHECK_FALSE(e.object(initial, action));
    CHECK_FALSE(e.allowed(initial, object)); // needs a control flow and an object flow at once
    CHECK_FALSE(e.allowed(action, initial));
    for (const ViewId end : {final, flowFinal}) {
        CHECK(e.allowed(action, end));
        CHECK_FALSE(e.allowed(end, action));
        CHECK(e.object(object, end));
    }
    CHECK_FALSE(e.allowed(action, action));
    CHECK_FALSE(e.type.canConnect(e.project, e.view(), {"activity.control_flow", action, {}, {}, {}}));
    CHECK_FALSE(e.type.canConnect(e.project, e.view(), {"activity.action", initial, action, {}, {}}));
}

TEST_CASE("flows at object nodes are object flows") {
    Nodes e;
    const ViewId a = e.make("action"), b = e.make("action"), object = e.make("object");
    CHECK_FALSE(e.object(a, b)); // there are no pins
    const ViewId flow = e.connect(a, object); // with the tool for control flows
    CHECK(e.kindOf(flow) == K::ObjectFlow);
    CHECK(e.elementOf(flow).owner == e.activity);
    CHECK(e.kindOf(e.connect(object, b, "object_flow")) == K::ObjectFlow);
    CHECK(e.kindOf(e.connect(a, b)) == K::ControlFlow);
    CHECK(e.object(object, object)); // allowed, tokens can rest there
    CHECK_FALSE(e.type.edgeAppearance(e.project, e.view().edges.at(flow)).dashed);
    CHECK(e.type.edgeAppearance(e.project, e.view().edges.at(flow)).target == EdgeEnd::OpenArrow);
}

TEST_CASE("parameter nodes are either inputs or outputs") {
    Nodes e;
    const ViewId action = e.make("action"), parameter = e.make("parameter");
    CHECK(e.allowed(parameter, action));
    CHECK_FALSE(e.allowed(action, parameter));
    CHECK(e.choose(parameter, "output"));
    CHECK_FALSE(e.allowed(parameter, action));
    CHECK(e.allowed(action, parameter));
    CHECK(e.choose(parameter, "in_out"));
    CHECK(e.allowed(parameter, action));
    e.connect(action, parameter);
    CHECK_FALSE(e.allowed(parameter, action));
    CHECK_FALSE(e.menu(parameter, "input").enabled);
    CHECK(e.menu(parameter, "return").enabled);
}

TEST_CASE("merge, join and fork have a single flow on one side") {
    Nodes e;
    const ViewId a = e.make("action"), b = e.make("action");
    for (const char* tool : {"merge", "join"}) {
        const ViewId node = e.make(tool);
        e.connect(a, node);
        CHECK(e.allowed(b, node));
        e.connect(node, a);
        CHECK_FALSE(e.allowed(node, b));
        CHECK_FALSE(e.allowed(node, node));
    }
    const ViewId fork = e.make("fork");
    e.connect(a, fork);
    CHECK_FALSE(e.allowed(b, fork));
    e.connect(fork, a);
    CHECK(e.allowed(fork, b));
    const ViewId decision = e.make("decision");
    e.connect(a, decision);
    CHECK(e.allowed(b, decision));
    e.connect(b, decision);
    CHECK_FALSE(e.allowed(a, decision)); // at most two
}

TEST_CASE("the kinds of the flows at a control node go together") {
    Nodes e;
    const ViewId action = e.make("action"), object = e.make("object");
    for (const char* tool : {"fork", "merge", "decision", "join"}) {
        CAPTURE(tool);
        const ViewId node = e.make(tool);
        CHECK(e.kindOf(e.connect(object, node)) == K::ObjectFlow);
        CHECK(e.kindOf(e.connect(node, action)) == K::ObjectFlow); // chosen by the tool
    }
    const ViewId fork = e.make("fork");
    e.connect(action, fork);
    CHECK_FALSE(e.allowed(fork, object));
    const ViewId merge = e.make("merge");
    e.connect(action, merge);
    CHECK_FALSE(e.allowed(object, merge));
    const ViewId join = e.make("join");
    e.connect(action, join);
    CHECK(e.object(object, join)); // may be mixed, then objects go on (15.7.20.6)
    e.connect(object, join);
    CHECK_FALSE(e.kindOf(e.connect(join, action)) == K::ControlFlow);
    const ViewId decision = e.make("decision");
    e.connect(action, decision);
    e.connect(object, decision); // the decisionInputFlow
    CHECK(e.kindOf(e.connect(decision, action)) == K::ControlFlow);
    CHECK_FALSE(e.object(decision, object));
}

TEST_CASE("flows do not leave the activity") {
    Nodes e;
    const ViewId action = e.make("action");
    const ElementId other = e.add(K::Activity, e.root(), "Other");
    const ElementId far = e.add(K::Action, other, "far");
    const ViewId foreign = e.change([&](Transaction& tx) { return tx.addNode(e.diagram, far, {{300, 0}, {100, 40}}).id; });
    CHECK_FALSE(e.allowed(action, foreign));
    CHECK_FALSE(e.allowed(foreign, action));
}

TEST_CASE("guard, weight and name are separate labels") {
    Nodes e;
    const ViewId flow = e.connect(e.make("action"), e.make("action"));
    CHECK(e.type.edgeLabels(e.project, e.view().edges.at(flow)).empty());
    e.change([&](Transaction& tx) {
        Element& element = tx.edit(e.idOf(flow));
        element.name = "next";
        element.as<ActivityEdgeData>().guard = "total > 0";
        element.as<ActivityEdgeData>().weight = "2";
        return true;
    });
    const auto labels = e.type.edgeLabels(e.project, e.view().edges.at(flow));
    REQUIRE(labels.size() == 3);
    CHECK((labels[0].role == LabelRole::Name && labels[0].text == "next"));
    CHECK((labels[1].role == LabelRole::Guard && labels[1].text == "[total > 0]"));
    CHECK((labels[2].role == LabelRole::Weight && labels[2].text == "{weight=2}"));
}

TEST_CASE("moving an end follows the same rules") {
    Nodes e;
    const ViewId a = e.make("action"), b = e.make("action"), c = e.make("action"), object = e.make("object"),
                 initial = e.make("initial"), merge = e.make("merge");
    const ViewId flow = e.connect(a, b);
    e.connect(merge, b);
    const auto can = [&](EdgeSide side, ViewId node) {
        const Project before = e.project;
        const bool result = e.type.canReconnect(e.project, e.diagram, flow, side, node);
        CHECK(e.project == before);
        return result;
    };
    CHECK(can(EdgeSide::Target, c));
    CHECK_FALSE(can(EdgeSide::Target, a));
    CHECK_FALSE(can(EdgeSide::Target, object)); // would have to become an object flow
    CHECK_FALSE(can(EdgeSide::Target, initial));
    CHECK(can(EdgeSide::Source, initial));
    CHECK_FALSE(can(EdgeSide::Source, merge)); // has its flow already
    CHECK(e.change([&](Transaction& tx) { return e.type.reconnect(tx, e.diagram, flow, EdgeSide::Target, c); }));
    CHECK(e.elementOf(flow).as<ActivityEdgeData>().target == e.idOf(c));
}

TEST_CASE("control nodes turn into their counterpart") {
    Nodes e;
    const ViewId lane = e.place("partition", {300, 0});
    const ViewId action = e.make("action"), decision = e.place("decision", {350, 100}), fork = e.make("fork");
    const ViewId flow = e.connect(action, decision);
    const ElementId old = e.idOf(decision);
    e.stack.clear();
    const Project before = e.project;
    CHECK(e.choose(decision, "to_merge"));
    CHECK(e.elementOf(decision).kind == K::MergeNode);
    CHECK_FALSE(e.project.find(old));
    CHECK(e.elementOf(flow).as<ActivityEdgeData>().target == e.idOf(decision));
    CHECK(e.nodesOf(lane) == std::vector{e.idOf(decision)});
    CHECK(e.choose(decision, "to_decision"));
    CHECK(e.elementOf(decision).kind == K::DecisionNode);
    CHECK(e.choose(fork, "to_join"));
    CHECK(e.elementOf(fork).kind == K::JoinNode);
    CHECK(e.choose(fork, "to_fork"));
    while (e.stack.canUndo())
        e.stack.undo(e.project);
    CHECK(e.project == before);
}

TEST_CASE("missing flows can be shown") {
    Nodes e;
    const ViewId a = e.make("action"), b = e.make("action");
    CHECK_FALSE(e.menu(a, "show_flows").enabled);
    const ViewId flow = e.connect(a, b);
    e.change([&](Transaction& tx) { return tx.edit(e.diagram).edges.erase(flow); });
    CHECK(e.choose(b, "show_flows"));
    CHECK(e.view().edges.size() == 1);
    CHECK_FALSE(e.menu(a, "show_flows").enabled);
}

TEST_CASE("an object flow starts with a square, a control flow does not") {
    ActivityEditor e;
    const ViewId a = e.place("action", {0, 0}), object = e.place("object", {0, 100}), b = e.place("action", {0, 200});
    const auto look = [&](ViewId flow) { return e.type.edgeAppearance(e.project, e.view().edges.at(flow)); };
    for (const ViewId flow : {e.connect(a, object, "object_flow"), e.connect(object, b, "object_flow")}) {
        CHECK(look(flow).source == EdgeEnd::Square);
        CHECK(look(flow).target == EdgeEnd::OpenArrow);
    }
    CHECK(look(e.connect(a, b)).source == EdgeEnd::None);
}
