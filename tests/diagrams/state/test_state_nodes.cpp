#include "machine.h"

#include "diagrams/common/registry.h"
#include "i18n/translator.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <set>

using namespace kuml;
using namespace kuml::test;

TEST_CASE("the state machine diagram is registered and all its texts exist") {
    const DiagramTypeRegistry registry = createDiagramTypes();
    const DiagramType* type = registry.find(DiagramKind::StateMachine);
    REQUIRE(type);
    Translator t;
    t.load(std::filesystem::path(KUML_ASSETS_DIR) / "lang");
    std::set<std::string> ids;
    for (const Tool& tool : type->tools()) {
        CAPTURE(tool.id);
        CHECK(ids.insert(tool.id).second);
        CHECK(t.texts("en").contains(tool.labelKey));
    }
    for (const char* key : {"entry_name", "exit_name", "menu.add_region", "menu.remove_region",
                            "menu.remove_empty_regions", "menu.detach_submachine", "menu.show_internal", "menu.rotate",
                            "menu.external", "menu.local", "menu.internal"})
        CHECK(t.texts("en").contains(std::string("diagram_state.") + key));
}

TEST_CASE("every tool creates its element in the region") {
    Machine m;
    float x = 0;
    for (const Tool& tool : m.type.tools()) {
        if (tool.isEdge || tool.id == "state.region")
            continue;
        CAPTURE(tool.id);
        const ViewId id = m.place(tool.id, {x += 150, 100});
        REQUIRE(id);
        const Element& e = m.elementOf(id);
        CHECK(e.owner == (state::isConnectionPoint(&e) ? m.machine : m.region));
        CHECK(m.node(id).bounds.pos == Vec2{x, 100});
        CHECK(m.node(id).bounds.size.x > 0);
        const RecordingPainter painter = m.draw(id);
        CHECK(painter.rects.size() + painter.ellipses.size() + painter.polygons.size() + painter.lines.size() > 0);
    }
    CHECK_FALSE(m.place("state.unknown", {0, 0}));
}

TEST_CASE("new states get different names") {
    Machine m;
    const ViewId a = m.place("state.state", {0, 0});
    const ViewId b = m.place("state.state", {300, 0});
    CHECK_FALSE(m.elementOf(a).name.empty());
    CHECK(m.elementOf(a).name != m.elementOf(b).name);
}

TEST_CASE("a diagram without a state machine takes no elements") {
    Machine m;
    m.change([&](Transaction& tx) {
        tx.edit(m.diagram).context = m.root();
        return true;
    });
    CHECK_FALSE(m.place("state.state", {0, 0}));
    CHECK_FALSE(m.place("state.region", {0, 0}));
}

TEST_CASE("a node drawn into a simple state makes it composite") {
    Machine m;
    const ViewId outer = m.place("state.state", {100, 100});
    const ViewId inner = m.place("state.state", {120, 110});
    const auto regions = state::regionsOf(m.project, m.elementOf(outer).id);
    REQUIRE(regions.size() == 1);
    CHECK(m.elementOf(inner).owner == regions[0]);
    CHECK(m.node(inner).parent == outer);
    CHECK(m.view().nodes.size() == 2); // no view for a single region
    CHECK(contains(m.node(outer).bounds, m.node(inner).bounds));
}

TEST_CASE("regions of an orthogonal state") {
    Machine m;
    const ViewId outer = m.place("state.state", {100, 100});
    const ViewId first = m.place("state.state", {120, 110});
    const ElementId composite = m.elementOf(outer).id;
    const Vec2 before = m.node(first).bounds.pos;
    REQUIRE(m.choose(outer, "add_region"));

    const auto regions = state::regionsOf(m.project, composite);
    REQUIRE(regions.size() == 2);
    const ViewId one = state::findView(m.view(), regions[0]);
    const ViewId two = state::findView(m.view(), regions[1]);
    REQUIRE(one);
    REQUIRE(two);
    CHECK(m.node(first).parent == one);
    CHECK(m.node(first).bounds.pos == before); // the contents have not moved
    CHECK(m.node(one).parent == outer);
    CHECK_FALSE(m.node(one).bounds.intersects(m.node(two).bounds));
    CHECK(contains(m.node(outer).bounds, m.node(one).bounds));
    CHECK(contains(m.node(outer).bounds, m.node(two).bounds));
    CHECK(m.draw(outer).lines.size() == 2); // below the name, and between the regions

    SUBCASE("a new node belongs to the region it is drawn in") {
        const ViewId second = m.place("state.state", m.node(two).bounds.pos + Vec2{20, 20});
        CHECK(m.elementOf(second).owner == regions[1]);
        CHECK(m.node(second).parent == two);
    }
    SUBCASE("a region that grows pushes the next one away") {
        const Rect area = m.node(one).bounds;
        m.place("state.state", {area.pos.x + 10, area.max().y - 5});
        CHECK_FALSE(m.node(one).bounds.intersects(m.node(two).bounds));
        CHECK(contains(m.node(outer).bounds, m.node(two).bounds));
    }
    SUBCASE("dragging a node moves it to the other region, with its transitions") {
        const ViewId other = m.place("state.state", m.node(first).bounds.max() + Vec2{20, 0});
        const ViewId edge = m.connect(first, other);
        CHECK(m.elementOf(edge).owner == regions[0]);
        CHECK(m.dragTo(first, m.node(two).bounds.pos + Vec2{10, 10}));
        CHECK(m.elementOf(first).owner == regions[1]);
        CHECK(m.node(first).parent == two);
        CHECK(m.elementOf(edge).owner == m.region); // the innermost one around both
    }
    SUBCASE("a region dragged above the other changes the order and nothing else") {
        m.place("state.state", m.node(two).bounds.pos + Vec2{20, 20});
        CHECK_FALSE(m.dragTo(two, m.node(one).bounds.pos - Vec2{0, 30}));
        CHECK(m.node(two).bounds.pos.y < m.node(one).bounds.pos.y);
        CHECK_FALSE(m.node(one).bounds.intersects(m.node(two).bounds));
        CHECK(m.elementOf(two).owner == composite);
        CHECK(contains(m.node(outer).bounds, m.node(one).bounds));
        CHECK(contains(m.node(outer).bounds, m.node(two).bounds));
        CHECK(contains(m.node(one).bounds, m.node(first).bounds)); // moved along
    }
    SUBCASE("a region dragged to the side ends up beside the other") {
        m.dragTo(two, {m.node(one).bounds.max().x + 20, m.node(one).bounds.pos.y});
        const auto lines = m.draw(outer).lines;
        REQUIRE(lines.size() == 2);
        CHECK(lines[1][0].x == lines[1][1].x);
        CHECK(contains(m.node(outer).bounds, m.node(two).bounds));
    }
    SUBCASE("only an empty region can be removed") {
        CHECK_FALSE(m.menu(one, "remove_region").enabled);
        CHECK(m.choose(two, "remove_region"));
        CHECK(state::regionsOf(m.project, composite).size() == 1);
        CHECK(m.view().nodes.size() == 2); // the view of the other one goes as well
        CHECK(m.node(first).parent == outer);
    }
}

TEST_CASE("empty regions of a state are removed until it is simple") {
    Machine m;
    const ViewId outer = m.place("state.state", {100, 100});
    REQUIRE(m.choose(outer, "add_region")); // a simple state gets two
    const ElementId id = m.elementOf(outer).id;
    CHECK(state::regionsOf(m.project, id).size() == 2);
    SUBCASE("completely") {
        CHECK(m.choose(outer, "remove_empty_regions"));
        CHECK(state::regionsOf(m.project, id).empty());
        CHECK(m.view().nodes.size() == 1);
        CHECK_FALSE(m.menu(outer, "remove_empty_regions").enabled);
    }
    SUBCASE("but entry points need a composite state") {
        m.place("state.entry_point", m.node(outer).bounds.pos + Vec2{3, 40});
        CHECK(m.choose(outer, "remove_empty_regions"));
        CHECK(state::regionsOf(m.project, id).size() == 1);
    }
}

TEST_CASE("the state machine itself can have several regions") {
    Machine m;
    const ViewId a = m.place("state.state", {100, 100});
    const ViewId added = m.place("state.region", {600, 600});
    REQUIRE(added);
    const auto regions = state::regionsOf(m.project, m.machine);
    REQUIRE(regions.size() == 2);
    CHECK(m.node(added).element == regions[1]);
    CHECK_FALSE(m.node(added).parent);
    CHECK(m.node(a).parent == state::findView(m.view(), regions[0]));
    CHECK(m.draw(added).rects.size() == 1);
    // Outside of both, the closer one takes the element and grows.
    const ViewId b = m.place("state.state", m.node(added).bounds.max() + Vec2{30, 5});
    CHECK(m.elementOf(b).owner == regions[1]);
    CHECK(contains(m.node(added).bounds, m.node(b).bounds));
}

TEST_CASE("states move between containers") {
    Machine m;
    const ViewId outer = m.place("state.state", {100, 100});
    const ViewId other = m.place("state.state", {500, 100});
    SUBCASE("into a simple state and out again") {
        CHECK(m.dragTo(other, {110, 105}));
        CHECK(m.node(other).parent == outer);
        CHECK(state::isInside(m.project, m.elementOf(other).id, m.elementOf(outer).id));
        CHECK(contains(m.node(outer).bounds, m.node(other).bounds));
        CHECK(m.dragTo(other, {900, 100}));
        CHECK_FALSE(m.node(other).parent);
        CHECK(m.elementOf(other).owner == m.region);
    }
    SUBCASE("never into itself") {
        const ViewId inner = m.place("state.state", {110, 105});
        Transaction tx(m.project);
        CHECK_FALSE(m.type.reparent(tx, m.diagram, outer, inner));
        CHECK_FALSE(m.type.reparent(tx, m.diagram, outer, outer));
    }
    SUBCASE("the kind of a transition follows") {
        const ViewId inner = m.place("state.state", {110, 105});
        const ViewId edge = m.connect(outer, inner);
        CHECK(m.transition(edge).kind == TransitionKind::Local);
        CHECK(m.dragTo(inner, {900, 400}));
        CHECK(m.transition(edge).kind == TransitionKind::External);
        CHECK(m.elementOf(edge).owner == m.region);
    }
}

TEST_CASE("entry and exit points belong to the state and lie at its border") {
    Machine m;
    const ViewId outer = m.place("state.state", {100, 100});
    m.place("state.state", {120, 120});
    const ViewId entry = m.place("state.entry_point", m.node(outer).bounds.pos + Vec2{2, 60});
    CHECK(m.elementOf(entry).owner == m.elementOf(outer).id);
    CHECK(m.node(entry).parent == outer);
    CHECK(m.node(entry).bounds.pos.x - m.node(outer).bounds.pos.x <= 16.0f);
    const Rect size = m.node(outer).bounds;
    m.fit();
    m.fit();
    CHECK(m.node(outer).bounds.size.x <= size.size.x); // does not grow each time

    // Across the border it still belongs to the state, further away it does not.
    CHECK_FALSE(m.dragTo(entry, m.node(outer).bounds.pos + Vec2{-25, 60}));
    CHECK(m.dragTo(entry, m.node(outer).bounds.pos + Vec2{-300, 60}));
    CHECK(m.elementOf(entry).owner == m.machine);
}

TEST_CASE("text and compartments of a state") {
    Machine m;
    const ElementId other = m.add(K::StateMachine, m.root(), "Fizetés");
    const ViewId id = m.place("state.state", {100, 100});
    m.change([&](Transaction& tx) {
        Element& e = tx.edit(m.elementOf(id).id);
        e.name = "Nyitott";
        e.as<StateData>() = {"start()", "wait()", "stop()", {}};
        auto& t = tx.create(K::Transition, m.region).as<TransitionData>();
        t = {e.id, e.id, {{TriggerKind::Change, {}, "x > 1"}}, "ok", "y()", TransitionKind::Internal};
        return true;
    });
    NodeContent content = m.type.describe(m.project, m.node(id));
    CHECK(content.isContainer);
    REQUIRE(content.compartments.size() == 2);
    CHECK(content.compartments[0][0].text == "Nyitott");
    REQUIRE(content.compartments[1].size() == 4);
    CHECK(content.compartments[1][0].text == "entry / start()");
    CHECK(content.compartments[1][1].text == "do / wait()");
    CHECK(content.compartments[1][2].text == "exit / stop()");
    CHECK(content.compartments[1][3].text == "when x > 1 [ok] / y()");

    m.change([&](Transaction& tx) {
        tx.edit(m.elementOf(id).id).as<StateData>().submachine = other;
        return true;
    });
    content = m.type.describe(m.project, m.node(id));
    CHECK(content.compartments[0][0].text == "Nyitott : Fizetés");
    CHECK_FALSE(content.isContainer);
    CHECK(m.choose(id, "detach_submachine"));
    CHECK(m.type.describe(m.project, m.node(id)).isContainer);
}

TEST_CASE("fork and join bars can be rotated and keep their direction") {
    Machine m;
    const ViewId bar = m.place("state.fork", {100, 100});
    const Rect before = m.node(bar).bounds;
    CHECK(before.size.x > before.size.y);
    CHECK(m.choose(bar, "rotate"));
    m.fit();
    CHECK(m.node(bar).bounds.size.y > m.node(bar).bounds.size.x);
    CHECK(m.node(bar).bounds.center() == before.center());
}

TEST_CASE("after fitting, all text lies inside its node") {
    Machine m;
    const ElementId other = m.add(K::StateMachine, m.root(), "Egy másik, igen hosszú nevű állapotgép");
    const ViewId outer = m.place("state.state", {100, 100});
    m.place("state.state", {120, 120});
    m.choose(outer, "add_region");
    m.place("state.state", m.node(state::findView(m.view(), state::regionsOf(m.project, m.elementOf(outer).id)[1]))
                                   .bounds.pos +
                               Vec2{5, 5});
    float x = 1500;
    for (const Tool& tool : m.type.tools())
        if (!tool.isEdge && tool.id != "state.region")
            m.place(tool.id, {x += 300, 100});
    m.drop(other, {900, 900});
    m.change([&](Transaction& tx) {
        std::vector<ElementId> states;
        for (const auto& [id, e] : m.project.elements())
            if (e.kind == K::State || e.kind == K::Region)
                states.push_back(id);
        for (const ElementId id : states) {
            Element& e = tx.edit(id);
            e.name += " árvíztűrő tükörfúrógép üzemállapota";
            if (auto* data = std::get_if<StateData>(&e.data)) {
                data->entry = "elindítEgyNagyonHosszúNevűFolyamatot(paraméter)";
                data->exit = "vége()";
            }
        }
        return true;
    });
    m.fit();
    int texts = 0;
    for (const auto& [id, node] : m.view().nodes) {
        if (state::isConnectionPoint(&m.elementOf(id)))
            continue; // their name stands beside the symbol
        for (const auto& text : m.draw(id).texts) {
            CAPTURE(text.text);
            CHECK(contains(node.bounds, text.bounds));
            ++texts;
        }
        if (node.parent)
            CHECK(contains(m.node(node.parent).bounds, node.bounds));
    }
    CHECK(texts > 12);
}

TEST_CASE("the name of an entry point stays inside the state around it") {
    Machine m;
    const ViewId outer = m.place("state.state", {100, 100});
    m.place("state.state", {120, 120});
    for (const bool bottom : {false, true}) {
        const Rect area = m.node(outer).bounds;
        const Vec2 at = bottom ? Vec2{area.center().x, area.max().y - 2} : area.pos + Vec2{2, 60};
        const ViewId point = m.place("state.entry_point", at);
        REQUIRE(m.node(point).parent == outer);
        m.change([&](Transaction& tx) {
            tx.edit(m.elementOf(point).id).name = "Belépés 1";
            return true;
        });
        const RecordingPainter painter = m.draw(point);
        REQUIRE(painter.texts.size() == 1);
        CHECK(contains(m.node(outer).bounds, painter.texts[0].bounds));
    }
}

TEST_CASE("elements from the explorer") {
    Machine m;
    const ElementId a = m.add(K::State, m.region, "A");
    const ElementId b = m.add(K::State, m.region, "B");
    const ElementId inner = m.add(K::Region, b);
    const ElementId c = m.add(K::State, inner, "C");
    const ElementId t = m.add(K::Transition, m.region, "", TransitionData{a, c});

    SUBCASE("transitions appear with their second end, states with those around them") {
        const ViewId first = m.drop(a, {100, 100});
        REQUIRE(first);
        CHECK(m.view().edges.empty());
        const ViewId nested = m.drop(c, {400, 300});
        REQUIRE(nested);
        const ViewId around = state::findView(m.view(), b);
        REQUIRE(around);
        CHECK(m.node(nested).parent == around);
        CHECK(contains(m.node(around).bounds, m.node(nested).bounds));
        REQUIRE(m.view().edges.size() == 1);
        CHECK(m.view().edges.begin()->second.element == t);
        CHECK(m.drop(a, {0, 0}) == first); // shown only once
        CHECK(m.drop(t, {0, 0}) == m.view().edges.begin()->first);
    }
    SUBCASE("a state dropped far away from the state around it is moved there") {
        const ViewId around = m.drop(b, {100, 100});
        CHECK(m.draw(around).ellipses.size() == 2); // the contents are hidden
        const ViewId nested = m.drop(c, {5000, 5000});
        CHECK(contains(m.node(around).bounds, m.node(nested).bounds));
        CHECK(m.node(around).bounds.size.x < 1000);
        CHECK(m.draw(around).ellipses.empty());
    }
    SUBCASE("an orthogonal state brings its regions") {
        m.add(K::Region, b);
        const ViewId around = m.drop(b, {100, 100});
        CHECK(m.view().nodes.size() == 3);
        CHECK(m.draw(around).lines.size() == 2);
    }
    SUBCASE("another state machine becomes a submachine state") {
        const ElementId other = m.add(K::StateMachine, m.root(), "Other");
        const ViewId view = m.drop(other, {100, 100});
        REQUIRE(view);
        CHECK(m.elementOf(view).as<StateData>().submachine == other);
        CHECK_FALSE(m.drop(m.machine, {100, 300}));
        // Not one that contains this machine.
        const ElementId outerRegion = m.add(K::Region, other);
        m.add(K::State, outerRegion, "S", StateData{"", "", "", m.machine});
        CHECK_FALSE(m.drop(other, {100, 300}));
    }
    SUBCASE("nothing else") {
        const ElementId other = m.add(K::StateMachine, m.root(), "Other");
        const ElementId foreign = m.add(K::State, m.add(K::Region, other), "X");
        for (const ElementId id : {foreign, m.region, m.cls("C"), ElementId{99999}, t})
            CHECK_FALSE(m.drop(id, {100, 100}));
    }
}
