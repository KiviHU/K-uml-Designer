#include "editor.h"

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;

TEST_CASE_FIXTURE(SequenceEditor, "lifelines share a top edge and do not overlap") {
    const ViewId a = node("lifeline", {100, 90});
    const ViewId b = node("lifeline", {130, 200});
    CHECK(bounds(a).min().y == bounds(b).min().y);
    CHECK_FALSE((bounds(a).max().x > bounds(b).min().x && bounds(b).max().x > bounds(a).min().x));
    CHECK(project.get(elementOf(a)).name != project.get(elementOf(b)).name);
    drag(b, {-400, 7}); // not quite straight
    CHECK(axis(b) < axis(a));
    CHECK(bounds(a).min().y == bounds(b).min().y);
}

TEST_CASE_FIXTURE(SequenceEditor, "a lifeline can be moved up and down") {
    const ViewId a = lifeline(100), b = lifeline(300), c = lifeline(500);
    const ViewId first = connect("async", a, c, 130), second = connect("async", a, b, 180), third = connect("async", b, a, 220);
    const float top = bounds(a).min().y, distance = height(third) - height(second);
    const Project before = project;

    SUBCASE("its messages stay below its head, the earlier ones do not move") {
        const float early = height(first);
        drag(b, {0, 200});
        CHECK(bounds(b).min().y == top + 200);
        CHECK(bounds(a).min().y == top);
        CHECK(height(first) == early);
        CHECK(height(second) >= bounds(b).min().y + 32);
        CHECK(height(third) - height(second) == doctest::Approx(distance));
        drag(a, {-20, 0}); // the head keeps its place
        CHECK(bounds(b).min().y == top + 200);
        drag(b, {0, -195}); // nearly back
        CHECK(bounds(b).min().y == top);
        drag(b, {0, -100}); // not above the others
        CHECK(bounds(b).min().y == top);
    }
    SUBCASE("without messages there is always some line below the head") {
        const ViewId d = lifeline(700);
        drag(d, {0, 600});
        CHECK(bounds(d).min().y == top + 600);
        CHECK(bounds(d).size.y > 100);
    }
    SUBCASE("everything together") {
        for (const float by : {150.0f, -150.0f}) {
            const float heads = bounds(a).min().y, messages = height(first);
            edit([&](Transaction& tx) {
                for (const ViewId id : {a, b, c, first, second, third})
                    shift(tx, id, {0, by});
                return true;
            });
            CHECK(bounds(a).min().y == heads + by);
            CHECK(bounds(c).min().y == heads + by);
            CHECK(height(first) == doctest::Approx(messages + by));
            CHECK(height(third) - height(second) == doctest::Approx(distance));
        }
    }
    SUBCASE("a fragment goes below the heads it covers") {
        const ViewId alt = node("alt", {90, 320});
        drag(b, {0, 400});
        CHECK(bounds(alt).min().y >= bounds(b).min().y + 32);
    }
    while (stack.canUndo() && !(project == before))
        stack.undo(project);
    CHECK((project == before));
}

TEST_CASE_FIXTURE(SequenceEditor, "a synchronous call comes with an execution and a reply") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId call = connect("sync", a, b, 140);
    REQUIRE(call);
    const ViewId reply = replyTo(call);
    REQUIRE(reply);
    CHECK(message(reply).sort == MessageSort::Reply);
    CHECK(height(reply) > height(call));
    const auto bars = all(K::ExecutionSpecification);
    REQUIRE(bars.size() == 1);
    const auto& bar = project.get(bars[0]).as<ExecutionData>();
    CHECK(bar.covered == elementOf(b));
    CHECK(bar.start == message(call).receiveEvent);
    CHECK(bar.finish == message(reply).sendEvent);
    CHECK(bounds(viewOf(bars[0])).min().y == doctest::Approx(height(call)));
    CHECK(bounds(viewOf(bars[0])).max().y == doctest::Approx(height(reply)));
}

TEST_CASE_FIXTURE(SequenceEditor, "an asynchronous call starts an execution without a reply") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId call = connect("async", a, b, 140);
    CHECK_FALSE(sequence::replyOf(project, elementOf(call)));
    REQUIRE(all(K::ExecutionSpecification).size() == 1);
    const ElementId bar = all(K::ExecutionSpecification)[0];
    const auto& data = project.get(bar).as<ExecutionData>();
    CHECK(data.covered == elementOf(b));
    CHECK(data.start == message(call).receiveEvent);
    CHECK(data.finish == data.start);
    const ViewId box = viewOf(bar);
    CHECK(bounds(box).min().y == doctest::Approx(height(call)));
    CHECK(bounds(box).size.y == doctest::Approx(40));
    const auto resize = [&](float length) {
        edit([&](Transaction& tx) {
            NodeView& node = tx.edit(diagram).nodes.at(box);
            node.bounds.size.y = length;
            node.autoSize = false;
            return true;
        });
    };

    SUBCASE("its length is the running time and can be chosen freely") {
        resize(300);
        CHECK(bounds(box).size.y == doctest::Approx(300));
        CHECK(bounds(b).max().y > bounds(box).max().y);
        drag(call, {0, 30}); // moves along
        CHECK(bounds(box).min().y == doctest::Approx(height(call)));
        CHECK(bounds(box).size.y == doctest::Approx(300));
        resize(60);
        CHECK(bounds(box).size.y == doctest::Approx(60));
    }
    SUBCASE("it reaches what the receiver does in the meantime") {
        const ViewId next = connect("async", b, a, 220);
        CHECK(bounds(box).max().y < height(next));
        resize(height(next) + 10 - height(call));
        CHECK(project.get(bar).as<ExecutionData>().finish == message(next).sendEvent);
        CHECK(bounds(box).max().y == doctest::Approx(height(next)));
    }
    SUBCASE("lost and found messages have none") {
        connect("lost", a, {}, 300);
        connect("found", {}, a, 340);
        CHECK(all(K::ExecutionSpecification).size() == 1);
    }
    SUBCASE("a signal gets one when it becomes a call") {
        const ViewId signal = connect("signal", a, b, 300);
        CHECK(all(K::ExecutionSpecification).size() == 1);
        menu(signal, "to_async");
        CHECK(all(K::ExecutionSpecification).size() == 2);
        menu(signal, "to_sync");
        CHECK(all(K::ExecutionSpecification).size() == 2);
    }
}

TEST_CASE_FIXTURE(SequenceEditor, "a call to the same lifeline returns as well") {
    const ViewId a = lifeline(100);
    const ViewId call = connect("sync", a, a, 140);
    const ViewId reply = replyTo(call);
    REQUIRE(reply);
    REQUIRE(all(K::ExecutionSpecification).size() == 1);
    const ElementId bar = all(K::ExecutionSpecification)[0];
    CHECK(project.get(bar).as<ExecutionData>().start == message(call).receiveEvent);
    CHECK(project.get(bar).as<ExecutionData>().finish == message(reply).sendEvent);
    const Rect box = bounds(viewOf(bar));
    CHECK(box.min().y == doctest::Approx(edge(call).bends.back().y));
    CHECK(box.max().y == doctest::Approx(height(reply)));
    CHECK(type.edgeAppearance(project, edge(reply)).dashed);
    CHECK(edge(reply).bends.back().y > height(reply));
}

TEST_CASE_FIXTURE(SequenceEditor, "an execution is resized at its own edges") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const auto resize = [&](ViewId box, float top, float bottom) {
        edit([&](Transaction& tx) {
            NodeView& node = tx.edit(diagram).nodes.at(box);
            node.bounds.pos.y += top;
            node.bounds.size.y += bottom - top;
            node.autoSize = false;
            return true;
        });
    };
    const auto bar = [&] { return viewOf(all(K::ExecutionSpecification).at(0)); };

    SUBCASE("the messages of a call follow") {
        ViewId to = b;
        SUBCASE("from another lifeline") {}
        SUBCASE("from the same lifeline") { to = a; }
        const ViewId call = connect("sync", a, to, 140), reply = replyTo(call);
        const Rect old = bounds(bar());
        resize(bar(), 0, 100);
        CHECK(bounds(bar()).max().y == doctest::Approx(old.max().y + 100));
        CHECK(bounds(bar()).min().y == doctest::Approx(old.min().y));
        CHECK(height(reply) == doctest::Approx(old.max().y + 100));
        resize(bar(), 40, 0);
        CHECK(bounds(bar()).min().y == doctest::Approx(old.min().y + 40));
        CHECK(bounds(bar()).max().y == doctest::Approx(old.max().y + 100));
        CHECK(edge(call).bends.back().y == doctest::Approx(old.min().y + 40));
        resize(bar(), 0, -50);
        CHECK(height(reply) == doctest::Approx(old.max().y + 50));
        CHECK(project.get(elementOf(bar())).as<ExecutionData>().finish == message(reply).sendEvent);
    }
    SUBCASE("beyond the last event") {
        connect("async", a, b, 140);
        const ViewId next = connect("async", b, a, 200);
        resize(bar(), 0, 160);
        CHECK(project.get(elementOf(bar())).as<ExecutionData>().finish == message(next).sendEvent);
        const float end = bounds(bar()).max().y;
        CHECK(end > height(next) + 50);
        drag(next, {0, 20});
        CHECK(bounds(bar()).max().y == doctest::Approx(end + 20)); // as long after it as before
    }
    SUBCASE("beside a whole fragment, or only up to it") {
        connect("async", a, b, 140);
        const ViewId alt = node("alt", {90, 260});
        const float start = bounds(bar()).min().y;
        CHECK(bounds(bar()).max().y < bounds(alt).min().y);
        resize(bar(), 0, bounds(alt).max().y + 30 - bounds(bar()).max().y);
        CHECK(bounds(bar()).max().y == doctest::Approx(bounds(alt).max().y + 30));
        resize(bar(), 0, start + 50 - bounds(bar()).max().y);
        CHECK(bounds(bar()).size.y == doctest::Approx(50));
    }
    SUBCASE("inside a fragment, which makes room") {
        const ViewId opt = node("opt", {90, 140});
        connect("async", a, b, bounds(opt).center().y + 10);
        resize(bar(), 0, 150);
        CHECK(bounds(bar()).size.y > 150);
        CHECK(bounds(opt).max().y > bounds(bar()).max().y);
    }
    SUBCASE("without any message") {
        const ViewId box = node("execution", {axis(b), 150});
        for (const float by : {120.0f, -60.0f}) {
            const float before = bounds(box).size.y;
            resize(box, 0, by);
            CHECK(bounds(box).size.y == doctest::Approx(before + by));
        }
    }
}

TEST_CASE_FIXTURE(SequenceEditor, "messages to the same lifeline can be made lower and higher") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId call = connect("sync", a, a, 160), reply = replyTo(call);
    const ViewId next = connect("async", a, b, 400), last = connect("async", a, b, 440);
    const auto bottom = [&](ViewId id) { return edge(id).bends.back().y; };
    const auto stretch = [&](ViewId id, EdgeSide side, float by, ViewId over) {
        return edit([&](Transaction& tx) {
            return type.stretchEdge(tx.project(), tx.edit(diagram), id, side, {0, by}, over);
        });
    };
    const std::vector<ElementId> order = timeline();
    const float top = height(call), middle = bottom(call), back = height(reply), end = bottom(reply), after = height(next);

    SUBCASE("its lower end, and nothing else moves") {
        CHECK(stretch(call, EdgeSide::Target, -20, a));
        CHECK(height(call) == top);
        CHECK(bottom(call) == middle - 20);
        CHECK(height(reply) == back);
        CHECK(bottom(reply) == end);
        CHECK(bounds(viewOf(all(K::ExecutionSpecification).at(0))).min().y == middle - 20);
        CHECK(stretch(call, EdgeSide::Target, -500, a));
        CHECK(bottom(call) == top + 15);
        CHECK(stretch(reply, EdgeSide::Target, -500, {}));
        CHECK(bottom(reply) == back + 15);
        CHECK(height(next) == after);
        drag(reply, {0, -500}); // as near as possible, but not before the call
        CHECK(height(reply) >= bottom(call) + 20);
        CHECK(timeline() == order);
    }
    SUBCASE("its upper end") {
        CHECK(stretch(call, EdgeSide::Source, 20, a));
        CHECK(height(call) == top + 20);
        CHECK(bottom(call) == middle);
        CHECK(stretch(reply, EdgeSide::Source, -500, a)); // stops at the call
        CHECK(height(reply) == bottom(call) + 20);
        CHECK(bottom(reply) == end);
        CHECK(height(next) == after);
    }
    SUBCASE("the next ones make room, in the same order") {
        CHECK(stretch(call, EdgeSide::Target, 600, a));
        CHECK(bottom(call) == middle + 600);
        CHECK(height(reply) == bottom(call) + 20);
        CHECK(height(next) > bottom(reply));
        CHECK(height(last) > height(next));
    }
    SUBCASE("in a file without the height") {
        change([&](Transaction& tx) {
            sequence::Record record = *sequence::readRecord(view());
            for (auto& [id, placement] : record)
                if (view().edges.contains(id))
                    placement.size.y = 0;
            writeRecord(tx, diagram, record);
            return true;
        });
        CHECK(stretch(call, EdgeSide::Target, 300, a));
        CHECK(bottom(call) == middle + 300);
    }
    SUBCASE("other lines and other lifelines") {
        Diagram copy = view();
        CHECK_FALSE(type.stretchEdge(project, copy, call, EdgeSide::Target, {200, 0}, b));
        CHECK_FALSE(type.stretchEdge(project, copy, next, EdgeSide::Target, {0, 20}, b));
        CHECK(copy == view());
    }
    CHECK(timeline() == order);
}

TEST_CASE_FIXTURE(SequenceEditor, "fragments keep their width without any lifeline") {
    const ViewId a = lifeline(100), alt = node("alt", {90, 140});
    node("opt", {90, bounds(alt).min().y + 50});
    erase(a);
    drag(alt, {0, 10}); // the first tidying without it
    const float width = bounds(alt).size.x;
    for (int i = 0; i < 3; ++i)
        drag(alt, {0, 10});
    CHECK(bounds(alt).size.x == width);
}

TEST_CASE_FIXTURE(SequenceEditor, "dragging a message changes the time order") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId first = connect("async", a, b, 130);
    const ViewId second = connect("async", b, a, 180);
    const ViewId third = connect("signal", a, b, 230);
    CHECK(time(first) < time(second));
    const Project before = project;
    drag(first, {0, 80});
    CHECK(time(second) < time(first));
    CHECK(time(first) < time(third));
    stack.undo(project);
    CHECK(project == before);
}

TEST_CASE_FIXTURE(SequenceEditor, "cancelling a drag returns to the exact state") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId call = connect("sync", a, b, 140);
    const ViewId box = node("alt", {90, 260});
    connect("async", a, b, 320);
    for (const ViewId id : {call, box, b}) {
        const Project original = project;
        Transaction tx(project);
        const Diagram start = view();
        for (const float by : {30.0f, 200.0f, -150.0f, 60.0f}) { // like the frames of a drag
            Diagram& d = tx.edit(diagram);
            d.nodes = start.nodes;
            d.edges = start.edges;
            shift(tx, id, {by, by});
            type.normalize(tx, diagram);
        }
        Diagram& d = tx.edit(diagram);
        d.nodes = start.nodes;
        d.edges = start.edges;
        type.normalize(tx, diagram);
        CHECK((tx.project() == original));
    }
}

TEST_CASE_FIXTURE(SequenceEditor, "fragments take up messages and let them go") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId alt = node("alt", {90, 140});
    const auto operands = sequence::operandsOf(project, elementOf(alt));
    REQUIRE(operands.size() == 2);
    CHECK(project.get(operands[1]).as<OperandData>().guard == "else");
    CHECK(project.get(elementOf(alt)).as<CombinedFragmentData>().covered.size() == 2);

    const Rect second = bounds(viewOf(operands[1]));
    const ViewId inside = connect("async", a, b, second.center().y);
    REQUIRE(inside);
    CHECK(project.get(message(inside).sendEvent).owner == operands[1]);

    const ViewId nested = node("loop", {90, bounds(viewOf(operands[0])).center().y});
    CHECK(project.get(elementOf(nested)).owner == operands[0]);
    CHECK(bounds(nested).max().y <= bounds(viewOf(operands[0])).max().y);

    drag(inside, {0, 600});
    CHECK(project.get(message(inside).sendEvent).owner == interaction);
    CHECK(height(inside) > bounds(alt).max().y);
    drag(alt, {0, 600}); // over the message, or below it
    checkConsistent();
}

TEST_CASE_FIXTURE(SequenceEditor, "a created lifeline starts at its message") {
    const ViewId a = lifeline(100), b = lifeline(300);
    connect("async", a, a, 130);
    const ViewId create = connect("create", a, b, 230);
    REQUIRE(create);
    CHECK(bounds(b).min().y > bounds(a).min().y);
    CHECK(height(create) > bounds(b).min().y);
    CHECK(height(create) < bounds(b).min().y + 33);
    CHECK_FALSE(canConnect(request("create", a, b, 400)));      // only once
    CHECK_FALSE(canConnect(request("async", a, b, 100)));       // not before it exists
    CHECK_FALSE(canConnect(request("create", a, a, 400)));      // not itself
    CHECK(canConnect(request("async", a, b, 400)));
}

TEST_CASE_FIXTURE(SequenceEditor, "nothing can follow a destruction") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId del = connect("delete", a, b, 180);
    REQUIRE(del);
    CHECK(sequence::findKind(project, message(del).receiveEvent, K::DestructionOccurrence));
    CHECK_FALSE(canConnect(request("async", a, b, 300)));
    CHECK_FALSE(canConnect(request("delete", a, b, 120)));
    CHECK(canConnect(request("async", a, b, 120)));
    const ViewId cross = node("destruction", {axis(a), 320});
    CHECK(cross);
    CHECK_FALSE(node("destruction", {axis(a), 420}));
}

TEST_CASE_FIXTURE(SequenceEditor, "lost, found and self messages") {
    const ViewId a = lifeline(200);
    const ViewId lost = connect("lost", a, {}, 130);
    const ViewId found = connect("found", {}, a, 180);
    const ViewId self = connect("sync", a, a, 230);
    REQUIRE(lost);
    REQUIRE(found);
    REQUIRE(self);
    CHECK_FALSE(message(lost).receiveEvent);
    CHECK_FALSE(message(found).sendEvent);
    CHECK(type.edgeAppearance(project, edge(lost)).target == EdgeEnd::Circle);
    CHECK(type.edgeAppearance(project, edge(lost)).targetExtra == EdgeEnd::OpenArrow);
    CHECK(type.edgeAppearance(project, edge(found)).source == EdgeEnd::Circle);
    const auto route = type.fixedRoute(project, view(), edge(self));
    REQUIRE(route);
    CHECK(route->size() == 4);
    CHECK_FALSE(canConnect(request("lost", {}, a, 300)));
    CHECK_FALSE(canConnect(request("found", a, {}, 300)));

    const ViewId b = lifeline(500);
    CHECK(type.canReconnect(project, diagram, lost, EdgeSide::Target, b));
    edit([&](Transaction& tx) { return type.reconnect(tx, diagram, lost, EdgeSide::Target, b); });
    CHECK(sequence::lifelineOf(project, message(lost).receiveEvent) == elementOf(b));
}

TEST_CASE_FIXTURE(SequenceEditor, "a new self message encloses nothing") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId call = connect("sync", a, b, 140);
    const ViewId self = connect("sync", a, a, height(call) + 20); // before the reply
    REQUIRE(self);
    CHECK(time(message(self).receiveEvent) < time(replyTo(call)));
    CHECK(height(replyTo(call)) > edge(self).bends.back().y);
    CHECK(edge(self).bends.back().y - height(self) >= 40);
}

TEST_CASE_FIXTURE(SequenceEditor, "a reply needs a call") {
    const ViewId a = lifeline(100), b = lifeline(300);
    CHECK_FALSE(canConnect(request("reply", b, a, 300)));
    const ViewId call = connect("sync", a, b, 140);
    CHECK_FALSE(canConnect(request("reply", a, b, 400)));
    erase(replyTo(call));
    const ViewId reply = connect("reply", b, a, 300);
    REQUIRE(reply);
    CHECK(message(reply).replyTo == elementOf(call));
    REQUIRE(all(K::ExecutionSpecification).size() == 1);
    CHECK(project.get(all(K::ExecutionSpecification)[0]).as<ExecutionData>().finish == message(reply).sendEvent);
}

TEST_CASE_FIXTURE(SequenceEditor, "only accessible operations are offered") {
    const ElementId client = cls("Client"), server = cls("Server");
    const ElementId open = op(server, "open");
    op(server, "secret", Visibility::Private);
    const ViewId a = lifeline(100, client), b = lifeline(300, server);
    const ViewId call = connect("sync", a, b, 140);
    CHECK(hasMenu(call, toUmlText(project, open)));
    for (const MenuAction& action : type.menuActions(project, view(), call))
        CHECK(action.labelKey.find("secret") == std::string::npos);
    CHECK(menu(call, toUmlText(project, open), false));
    CHECK(message(call).signature == open);
    CHECK(message(replyTo(call)).signature == open);
    CHECK(project.get(elementOf(call)).name == "open");

    // The new receiver has no such operation.
    const ViewId c = lifeline(600, client);
    REQUIRE(type.canReconnect(project, diagram, call, EdgeSide::Target, c));
    edit([&](Transaction& tx) { return type.reconnect(tx, diagram, call, EdgeSide::Target, c); });
    CHECK_FALSE(message(call).signature);
    CHECK_FALSE(message(replyTo(call)).signature);
    CHECK(sequence::lifelineOf(project, message(replyTo(call)).sendEvent) == elementOf(c));
    CHECK(project.get(all(K::ExecutionSpecification)[0]).as<ExecutionData>().covered == elementOf(c));
}

TEST_CASE_FIXTURE(SequenceEditor, "the menu of messages") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId call = connect("sync", a, b, 140);
    CHECK_FALSE(hasMenu(call, "diagram_sequence.menu.add_reply"));
    CHECK(menu(call, "to_async"));
    CHECK_FALSE(sequence::replyOf(project, elementOf(call)));
    CHECK(menu(call, "to_sync"));
    CHECK(menu(call, "add_reply"));
    CHECK(replyTo(call));
    CHECK(menu(call, "in_loop"));
    REQUIRE(all(K::CombinedFragment).size() == 1);
    const auto operands = sequence::operandsOf(project, all(K::CombinedFragment)[0]);
    REQUIRE(operands.size() == 1);
    CHECK(project.get(message(call).sendEvent).owner == operands[0]);
    CHECK(project.get(message(replyTo(call)).sendEvent).owner == operands[0]);
}

TEST_CASE_FIXTURE(SequenceEditor, "the menu of fragments") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId alt = node("alt", {90, 140});
    const auto operands = sequence::operandsOf(project, elementOf(alt));
    const ViewId line = connect("async", a, b, bounds(viewOf(operands[0])).center().y);
    CHECK_FALSE(hasMenu(alt, "diagram_sequence.menu.to_opt")); // it has two operands
    CHECK(menu(viewOf(operands[0]), "operand_down"));
    CHECK(sequence::operandsOf(project, elementOf(alt)).front() == operands[1]);
    CHECK(project.get(message(line).sendEvent).owner == operands[0]);
    CHECK(menu(alt, "add_operand"));
    CHECK(sequence::operandsOf(project, elementOf(alt)).size() == 3);
    CHECK(menu(alt, "to_par"));
    CHECK(menu(alt, "dissolve"));
    CHECK(all(K::CombinedFragment).empty());
    CHECK(project.get(message(line).sendEvent).owner == interaction);
    menu(a, "compact");
}

TEST_CASE_FIXTURE(SequenceEditor, "dropping elements") {
    const ElementId order = cls("Order");
    const ElementId actor = add(K::Actor, root(), "Customer");
    const auto drop = [&](ElementId id, Vec2 at) {
        return edit([&](Transaction& tx) { return type.dropElement(tx, diagram, id, at); });
    };
    const ViewId a = drop(order, {100, 40}), b = drop(actor, {400, 40});
    REQUIRE(a);
    REQUIRE(b);
    CHECK(lifelineClass(project, elementOf(a)) == order);
    CHECK(lifelineClass(project, elementOf(b)) == actor);
    CHECK(drop(elementOf(a), {700, 40}) == a);

    const ViewId call = connect("sync", b, a, 140);
    const ElementId callElement = elementOf(call), lineElement = elementOf(a);
    change([&](Transaction& tx) {
        eraseViews(tx, diagram, {a});
        return true;
    });
    CHECK_FALSE(viewOf(callElement));
    CHECK(drop(lineElement, {100, 40}));
    CHECK(viewOf(callElement)); // comes back with its lifeline

    const ElementId other = add(K::Interaction, root(), "Pay");
    const ViewId use = drop(other, {90, 400});
    REQUIRE(use);
    CHECK(project.get(elementOf(use)).as<InteractionUseData>().refersTo == other);
    CHECK_FALSE(drop(interaction, {90, 400}));
    CHECK_FALSE(drop(add(K::Package, root(), "P"), {90, 400}));
}

TEST_CASE_FIXTURE(SequenceEditor, "two diagrams of one interaction agree") {
    const ViewId a = lifeline(100), b = lifeline(300);
    const ViewId first = connect("async", a, b, 130);
    const ViewId second = connect("async", b, a, 180);
    const ElementId one = elementOf(first), two = elementOf(second);
    const DiagramId other = change([&](Transaction& tx) {
        const DiagramId id = tx.createDiagram(DiagramKind::Sequence, interaction, "Copy").id;
        type.dropElement(tx, id, elementOf(a), {100, 40});
        type.dropElement(tx, id, elementOf(b), {300, 40});
        return id;
    });
    const auto heightIn = [&](ElementId m) {
        for (const auto& [id, line] : project.get(other).edges)
            if (line.element == m)
                return line.bends.at(0).y;
        FAIL("not shown");
        return 0.0f;
    };
    CHECK(heightIn(one) < heightIn(two));
    drag(first, {0, 200});
    CHECK(heightIn(two) < heightIn(one));
}
