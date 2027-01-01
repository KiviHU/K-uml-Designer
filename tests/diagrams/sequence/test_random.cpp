#include "editor.h"

#include <random>

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;

namespace {

struct Random {
    std::mt19937 engine;
    std::size_t below(std::size_t n) { return engine() % n; } // the same on every platform
    float between(int low, int high) {
        return static_cast<float>(low + static_cast<int>(below(static_cast<std::size_t>(high - low))));
    }
    template <class T> const T& of(const std::vector<T>& list) { return list[below(list.size())]; }
};

std::vector<ViewId> viewsOf(const SequenceEditor& e, bool nodes, bool edges) {
    std::vector<ViewId> result;
    if (nodes)
        for (const auto& [id, node] : e.view().nodes)
            result.push_back(id);
    if (edges)
        for (const auto& [id, line] : e.view().edges)
            if (!sequence::isRecord(line))
                result.push_back(id);
    return result;
}

void step(SequenceEditor& e, Random& random) {
    const std::vector<std::string> nodes{"lifeline", "alt", "opt", "loop", "par", "break", "use", "execution", "destruction"};
    const std::vector<std::string> edges{"sync", "async", "signal", "create", "delete", "reply", "lost", "found"};
    const Vec2 at{random.between(0, 900), random.between(40, 900)};
    std::vector<ViewId> any = viewsOf(e, true, true);
    switch (random.below(14)) {
    case 0: case 1:
        e.node(random.of(nodes), at);
        break;
    case 2: case 3: case 4: {
        const Vec2 to{random.between(0, 900), at.y};
        const std::string tool = random.of(edges);
        EdgeRequest r{"sequence." + tool, e.nodeAt(at), e.nodeAt(to), at, to};
        if (tool == "lost")
            r.target = {};
        if (tool == "found")
            r.source = {};
        e.connect(r);
        break;
    }
    case 5: case 6: case 7:
        if (!any.empty()) {
            const ViewId id = random.of(any); // arguments have no fixed order
            e.drag(id, {random.between(-200, 200), random.between(-300, 300)});
        }
        break;
    case 10: case 11: { // one edge of an execution
        std::vector<ViewId> bars;
        for (const auto& [id, node] : e.view().nodes)
            if (const Element* element = e.project.find(node.element); element && element->kind == ElementKind::ExecutionSpecification)
                bars.push_back(id);
        if (bars.empty())
            break;
        const ViewId id = random.of(bars);
        const bool top = random.below(3) == 0;
        const float by = random.between(-200, 300);
        e.edit([&](Transaction& tx) {
            NodeView& node = tx.edit(e.diagram).nodes.at(id);
            const float height = std::max(20.0f, node.bounds.size.y + by);
            if (top)
                node.bounds.pos.y -= height - node.bounds.size.y;
            node.bounds.size.y = height;
            node.autoSize = false;
            return true;
        });
        break;
    }
    case 12: case 13: { // one end of a message to the same lifeline
        std::vector<ViewId> loops;
        for (const auto& [id, line] : e.view().edges)
            if (line.source && line.source == line.target)
                loops.push_back(id);
        if (loops.empty())
            break;
        const ViewId id = random.of(loops);
        const EdgeSide side = random.below(2) == 0 ? EdgeSide::Source : EdgeSide::Target;
        const float by = random.between(-200, 200);
        e.edit([](Transaction&) { return true; }); // catches up with what was erased
        const auto order = e.timeline();
        e.edit([&](Transaction& tx) { return e.type.stretchEdge(tx.project(), tx.edit(e.diagram), id, side, {0, by}, {}); });
        CHECK(e.timeline() == order);
        break;
    }
    case 8:
        if (any.size() > 12)
            e.erase(random.of(any));
        break;
    default:
        if (!any.empty()) {
            const auto actions = e.type.menuActions(e.project, e.view(), random.of(any));
            if (!actions.empty()) {
                const MenuAction& action = random.of(actions);
                if (action.enabled)
                    e.edit([&](Transaction& tx) { return action.apply(tx); });
            }
        }
        break;
    }
}

} // namespace

TEST_CASE("random edits stay consistent and can be undone") {
    for (unsigned seed = 1; seed <= 40; ++seed) {
        CAPTURE(seed);
        SequenceEditor e;
        e.lifeline(100);
        e.lifeline(300);
        e.lifeline(500);
        e.stack.clear();
        const Project original = e.project;
        Random random{std::mt19937(seed)};
        for (int i = 0; i < 60; ++i) {
            CAPTURE(i);
            step(e, random);
        }
        const Project final = e.project;
        while (e.stack.canUndo())
            e.stack.undo(e.project);
        CHECK((e.project == original));
        while (e.stack.canRedo())
            e.stack.redo(e.project);
        CHECK((e.project == final));
    }
}

TEST_CASE("random drags can be cancelled") {
    for (unsigned seed = 100; seed < 120; ++seed) {
        CAPTURE(seed);
        SequenceEditor e;
        e.lifeline(100);
        e.lifeline(300);
        Random random{std::mt19937(seed)};
        for (int i = 0; i < 40; ++i)
            step(e, random);
        e.edit([](Transaction&) { return true; });
        for (const ViewId id : viewsOf(e, true, true)) {
            const Project before = e.project;
            const Diagram start = e.view();
            Transaction tx(e.project);
            for (int i = 0; i < 3; ++i) {
                Diagram& d = tx.edit(e.diagram);
                d.nodes = start.nodes;
                d.edges = start.edges;
                if (i < 2)
                    e.shift(tx, id, {random.between(-200, 200), random.between(-300, 300)});
                e.type.normalize(tx, e.diagram);
            }
            CHECK((tx.project() == before));
        }
    }
}

// References that point nowhere, to the wrong kind of element or in circles.
TEST_CASE("damaged models are survived") {
    for (unsigned seed = 1; seed <= 40; ++seed) {
        CAPTURE(seed);
        SequenceEditor e;
        e.lifeline(100);
        e.lifeline(300);
        Random random{std::mt19937(seed)};
        for (int i = 0; i < 25; ++i)
            step(e, random);
        std::vector<ElementId> ids{ElementId{}, ElementId{999999}};
        for (const auto& [id, element] : e.project.elements())
            ids.push_back(id);
        e.change([&](Transaction& tx) {
            for (int i = 0; i < 15; ++i) {
                const ElementId id = random.of(ids);
                if (!tx.project().find(id))
                    continue;
                Element& element = tx.edit(id);
                if (auto* m = std::get_if<MessageData>(&element.data))
                    (random.below(3) == 0 ? m->replyTo : random.below(2) == 0 ? m->sendEvent : m->receiveEvent) = random.of(ids);
                else if (auto* o = std::get_if<OccurrenceData>(&element.data))
                    (random.below(2) == 0 ? o->covered : o->message) = random.of(ids);
                else if (auto* x = std::get_if<ExecutionData>(&element.data))
                    (random.below(2) == 0 ? x->start : x->finish) = random.of(ids);
                else if (auto* f = std::get_if<CombinedFragmentData>(&element.data))
                    f->covered.push_back(random.of(ids));
            }
            return true;
        });
        const Project damaged = e.project;
        {
            Transaction tx(e.project);
            e.type.normalize(tx, e.diagram);
            e.type.normalize(tx, e.diagram);
            const Project once = tx.project();
            e.type.normalize(tx, e.diagram);
            CHECK((tx.project() == once));
        }
        CHECK((e.project == damaged));
        for (const auto& [id, node] : e.view().nodes) {
            e.type.describe(e.project, node);
            e.type.menuActions(e.project, e.view(), id);
        }
        for (const auto& [id, line] : e.view().edges) {
            e.type.fixedRoute(e.project, e.view(), line);
            e.type.edgeLabels(e.project, line);
            e.type.menuActions(e.project, e.view(), id);
        }
    }
}
