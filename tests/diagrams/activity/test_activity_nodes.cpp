#include "activity.h"

#include "core/sample.h"
#include "diagrams/common/registry.h"

#include <doctest/doctest.h>

#include <fstream>
#include <iterator>

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;
using Texts = std::vector<std::string>;

TEST_CASE("the activity diagram is registered and has texts") {
    DiagramTypeRegistry registry;
    registerActivityDiagram(registry);
    REQUIRE(registry.find(DiagramKind::Activity));
    CHECK(registry.find(DiagramKind::Activity)->tools().size() == 14);
    for (const char* language : {"en", "de", "hu"}) {
        std::ifstream in(std::string(KUML_ASSETS_DIR) + "/lang/" + language + "/diagram_activity.json", std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        for (const char* key : {"add_partition", "add_subpartition", "represents_nothing", "to_merge", "to_decision",
                                "to_join", "to_fork", "rotate", "input", "output", "in_out", "return", "show_flows"}) {
            CAPTURE(key);
            CHECK(text.find("\"menu." + std::string(key) + "\":") != std::string::npos);
        }
    }
}

TEST_CASE("every node tool creates its element in the activity") {
    ActivityEditor e;
    const std::vector<std::pair<const char*, K>> tools{
        {"action", K::Action}, {"call", K::CallOperationAction}, {"object", K::ObjectNode},
        {"parameter", K::ActivityParameterNode}, {"initial", K::InitialNode}, {"final", K::ActivityFinalNode},
        {"flow_final", K::FlowFinalNode}, {"decision", K::DecisionNode}, {"merge", K::MergeNode},
        {"fork", K::ForkNode}, {"join", K::JoinNode}, {"partition", K::ActivityPartition}};
    float y = 0;
    for (const auto& [tool, kind] : tools) {
        CAPTURE(tool);
        const ViewId id = e.place(tool, {0, y += 100});
        REQUIRE(id);
        CHECK(e.elementOf(id).kind == kind);
        CHECK(e.elementOf(id).owner == e.activity);
        CHECK(e.bounds(id).size.x > 0);
        CHECK(e.elementOf(id).name.empty() == activity::isControlNode(&e.elementOf(id)));
    }
    const ViewId first = e.place("action", {900, 0});
    const ViewId second = e.place("action", {900, 200});
    CHECK(e.elementOf(first).name != e.elementOf(second).name);
    CHECK_FALSE(e.place("unknown", {}));
}

TEST_CASE("symbols follow the specification") {
    ActivityEditor e;
    CHECK(e.draw(e.place("initial", {0, 0})).ellipses.size() == 1);
    CHECK(e.draw(e.place("final", {0, 100})).ellipses.size() == 2);
    const auto flowFinal = e.draw(e.place("flow_final", {0, 200}));
    CHECK(flowFinal.ellipses.size() == 1);
    CHECK(flowFinal.lines.size() == 2); // the X
    CHECK(e.draw(e.place("decision", {0, 300})).polygons.size() == 1);
    CHECK(e.draw(e.place("merge", {0, 400})).polygons.size() == 1);
    const ViewId fork = e.place("fork", {0, 500});
    CHECK(e.draw(fork).rects.size() == 1);
    CHECK(e.bounds(fork).size.x > e.bounds(fork).size.y);
    CHECK(e.choose(fork, "rotate"));
    CHECK(e.bounds(fork).size.x < e.bounds(fork).size.y);
    e.fit();
    CHECK(e.bounds(fork).size.x < e.bounds(fork).size.y); // stays upright

    const ElementId signal = e.add(K::Signal, e.root(), "Paid");
    const ViewId object = e.drop(signal, {300, 0});
    const auto drawn = e.draw(object);
    CHECK(drawn.rects.empty()); // figure 15.49, on the right
    CHECK(drawn.lines.size() == 1);
    CHECK(e.textOf(object) == Texts{"Paid"});
}

TEST_CASE("texts of actions and object nodes") {
    ActivityEditor e;
    const ElementId order = e.cls("Order");
    const ElementId pay = e.op(order, "pay");
    const auto rename = [&](ViewId id, const std::string& name) {
        e.step([&](Transaction& tx) { return tx.edit(e.idOf(id)).name = name; });
    };
    const ViewId call = e.drop(pay, {0, 0});
    CHECK(e.elementOf(call).kind == K::CallOperationAction);
    CHECK(e.textOf(call) == Texts{"pay", "(Order::)"}); // figure 16.17
    rename(call, "Pay now");
    CHECK(e.textOf(call) == Texts{"Pay now", "(Order::pay)"});

    const ViewId object = e.drop(order, {0, 200});
    CHECK(e.elementOf(object).kind == K::ObjectNode);
    CHECK(e.textOf(object) == Texts{"Order"});
    rename(object, "cart");
    CHECK(e.textOf(object) == Texts{"cart : Order"});

    const ViewId action = e.place("action", {0, 300});
    e.step([&](Transaction& tx) {
        Element& element = tx.edit(e.idOf(action));
        element.name.clear();
        element.as<ActionData>().body = "a = 1;\r\nb = 2;";
        return true;
    });
    CHECK(e.textOf(action) == Texts{"a = 1;", "b = 2;"});
}

TEST_CASE("names of control nodes stand beside the symbol") {
    ActivityEditor e;
    const ViewId decision = e.place("decision", {100, 100});
    e.step([&](Transaction& tx) { return tx.edit(e.idOf(decision)).name = "ok?"; });
    auto texts = e.draw(decision).texts;
    REQUIRE(texts.size() == 1);
    CHECK_FALSE(texts[0].bounds.intersects(e.bounds(decision)));
    CHECK(texts[0].bounds.pos.x > e.bounds(decision).max().x);
    CHECK(texts[0].bounds.max().y < e.bounds(decision).center().y); // free of a flow to the right

    // At the right border of a partition there is only room on the left.
    const ViewId lane = e.place("partition", {400, 0});
    const ViewId inner = e.place("merge", {550, 100});
    e.step([&](Transaction& tx) { return tx.edit(e.idOf(inner)).name = "again"; });
    texts = e.draw(inner).texts;
    CHECK(encloses(e.bounds(lane), texts[0].bounds));
    CHECK_FALSE(texts[0].bounds.intersects(e.bounds(inner)));
}

TEST_CASE("no text sticks out after fit to content") {
    ActivityEditor e;
    const ElementId type = e.cls("Megrendelés_nagyon_hosszú_névvel");
    const ElementId operation = e.op(type, "kiszállítás_előkészítése");
    const ViewId lane = e.place("partition", {0, 0});
    const ViewId inner = e.place("action", {30, 100});
    const ViewId sub = [&] { e.choose(lane, "add_subpartition"); return e.node(inner).parent; }();
    const std::vector<ViewId> all{lane, sub, inner, e.place("parameter", {500, 0}), e.drop(operation, {500, 200}),
                                  e.drop(type, {500, 400})};
    e.change([&](Transaction& tx) {
        for (const ViewId id : all) {
            tx.edit(e.idOf(id)).name = "Árvíztűrő tükörfúrógép hosszú néven";
            tx.edit(e.diagram).nodes.at(id).bounds.size = {50, 20};
        }
        tx.edit(e.idOf(lane)).as<PartitionData>().represents = type;
        return true;
    });
    e.fit();
    for (const ViewId id : all) {
        const auto drawn = e.draw(id);
        CHECK_FALSE(drawn.texts.empty());
        for (const auto& text : drawn.texts)
            CHECK(encloses(e.bounds(id), text.bounds));
    }
    CHECK(encloses(e.bounds(lane), e.bounds(sub)));
    CHECK(encloses(e.bounds(sub), e.bounds(inner)));
    CHECK(e.isTidy());
}

TEST_CASE("a parameter node and its parameter belong together") {
    ActivityEditor e;
    const ElementId type = e.cls("Order");
    const ViewId id = e.place("parameter", {0, 0});
    const ElementId parameter = e.elementOf(id).as<ObjectNodeData>().parameter;
    REQUIRE(e.project.find(parameter));
    CHECK(e.project.get(parameter).owner == e.activity);
    CHECK(e.project.get(parameter).name == e.elementOf(id).name);

    e.step([&](Transaction& tx) { return tx.edit(e.idOf(id)).name = "order"; });
    CHECK(e.project.get(parameter).name == "order");
    e.step([&](Transaction& tx) { return tx.edit(e.idOf(id)).as<ObjectNodeData>().type = type; });
    CHECK(e.project.get(parameter).as<ParameterData>().type == type);
    e.step([&](Transaction& tx) {
        tx.edit(parameter).name = "input";
        tx.edit(parameter).as<ParameterData>().type = {};
        return true;
    });
    CHECK(e.elementOf(id).name == "input");
    CHECK_FALSE(e.elementOf(id).as<ObjectNodeData>().type);

    // Choosing another parameter changes the node, not that parameter.
    const ElementId other = e.add(K::Parameter, e.activity, "other", ParameterData{type, {}, {}, {}});
    e.step([&](Transaction& tx) { return tx.edit(e.idOf(id)).as<ObjectNodeData>().parameter = other; });
    CHECK(e.project.get(other).name == "other");
    CHECK(e.elementOf(id).name == "other");
    CHECK(e.elementOf(id).as<ObjectNodeData>().type == type);

    const ViewId dropped = e.drop(parameter, {300, 0});
    CHECK(e.elementOf(dropped).as<ObjectNodeData>().parameter == parameter);
    CHECK(e.drop(parameter, {300, 300}) == dropped);
    CHECK(e.menu(id, "input").checked);
    CHECK(e.choose(id, "output"));
    CHECK(e.project.get(other).as<ParameterData>().direction == ParameterDirection::Out);
}

TEST_CASE("elements from the model explorer") {
    ActivityEditor e;
    const ViewId a = e.place("action", {0, 0}), b = e.place("action", {0, 200});
    const ViewId flow = e.connect(a, b);
    const ElementId element = e.idOf(a), line = e.idOf(flow);
    e.step([&](Transaction& tx) {
        eraseViews(tx, e.diagram, {a});
        return true;
    });
    CHECK(e.view().edges.empty());
    CHECK_FALSE(e.drop(line, {})); // one end is not shown
    const ViewId again = e.drop(element, {100, 0});
    REQUIRE(again);
    REQUIRE(e.view().edges.size() == 1); // with its flow
    CHECK(e.view().edges.begin()->second.element == line);
    CHECK(e.drop(element, {500, 500}) == again);
    CHECK(e.drop(line, {}) == e.view().edges.begin()->first);

    CHECK_FALSE(e.drop(e.root(), {}));
    CHECK_FALSE(e.drop(e.activity, {}));
    const ElementId foreign = e.add(K::Activity, e.root(), "Other");
    CHECK_FALSE(e.drop(e.add(K::Action, foreign, "far"), {}));
    CHECK(e.elementOf(e.drop(e.primitive("Integer"), {300, 300})).kind == K::ObjectNode);
}

TEST_CASE("the operations of the responsible class are offered") {
    ActivityEditor e;
    const ElementId order = e.cls("Order"), shop = e.cls("Shop");
    const ElementId pay = e.op(order, "pay");
    e.op(shop, "open");
    e.op(order, "secret", Visibility::Private);
    const ViewId lane = e.place("partition", {0, 0});
    CHECK(e.choose(lane, "Order"));
    const ViewId call = e.place("call", {40, 100});
    CHECK(e.menu(call, "Order::+ pay()").enabled);
    CHECK_FALSE(e.menu(call, "Shop::+ open()").enabled);
    CHECK_FALSE(e.menu(call, "Order::- secret()").enabled);
    CHECK(e.choose(call, "Order::+ pay()"));
    CHECK(e.elementOf(call).as<ActionData>().operation == pay);
    CHECK(e.textOf(call) == Texts{"pay", "(Order::)"});
    CHECK(e.menu(call, "Order::+ pay()").checked);
    // Without a responsible class all of them are possible.
    const ViewId outside = e.place("call", {600, 100});
    CHECK(e.menu(outside, "Shop::+ open()").enabled);
}

TEST_CASE("the sample project is shown unchanged") {
    Project project = makeSampleProject();
    const ActivityDiagramType type;
    int found = 0;
    for (const auto& [id, diagram] : std::map(project.diagrams())) {
        if (diagram.kind != DiagramKind::Activity)
            continue;
        ++found;
        const Project before = project;
        Transaction tx(project);
        type.normalize(tx, id);
        CHECK(project == before);
    }
    CHECK(found == 1);
}
