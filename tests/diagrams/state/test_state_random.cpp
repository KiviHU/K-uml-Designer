// Random edits in the order of the canvas: undo restores the original, and
// views and model fit together after every step. Damaged models never crash.

#include "machine.h"

#include "core/command/model_edits.h"

#include <doctest/doctest.h>

#include <iterator>
#include <map>
#include <random>

using namespace kuml;
using namespace kuml::test;

namespace {

std::size_t below(std::mt19937& random, std::size_t n) { return random() % n; } // the same on every platform

template <class Map>
auto pick(std::mt19937& random, const Map& map) {
    auto it = map.begin();
    std::advance(it, static_cast<std::ptrdiff_t>(below(random, map.size())));
    return it->first;
}

void step(Machine& m, std::mt19937& random) {
    const Vec2 at{static_cast<float>(below(random, 90)) * 10, static_cast<float>(below(random, 90)) * 10};
    const auto tools = m.type.tools();
    const auto& nodes = m.view().nodes;
    const std::size_t what = below(random, 12);
    if (nodes.empty() || what < 4) {
        m.place(tools[below(random, tools.size())].id, at);
    } else if (what < 6) {
        const ViewId a = pick(random, nodes), b = pick(random, nodes);
        if (m.allowed(a, b))
            CHECK(m.connect(a, b));
    } else if (what < 8) {
        m.dragTo(pick(random, nodes), at);
    } else if (what == 8) {
        const ElementId id = pick(random, m.project.elements());
        m.drop(id, at);
    } else if (what == 9) {
        const bool edge = !m.view().edges.empty() && below(random, 2) == 0;
        const ViewId id = edge ? pick(random, m.view().edges) : pick(random, nodes);
        const auto actions = m.type.menuActions(m.project, m.view(), id);
        if (!actions.empty())
            m.choose(id, actions[below(random, actions.size())].labelKey.substr(19));
    } else if (what == 10 && !m.view().edges.empty()) {
        const ViewId edge = pick(random, m.view().edges), node = pick(random, nodes);
        const EdgeSide side = below(random, 2) == 0 ? EdgeSide::Source : EdgeSide::Target;
        const Project before = m.project;
        const bool possible = m.type.canReconnect(m.project, m.diagram, edge, side, node);
        CHECK(m.project == before);
        if (possible)
            m.change([&](Transaction& tx) { return m.type.reconnect(tx, m.diagram, edge, side, node); });
    } else {
        const ViewId id = pick(random, nodes);
        const Element* element = m.project.find(m.node(id).element);
        // Not what contains the diagram itself; only a damaged one shows that.
        const bool keep = !element || element->id == m.machine || state::isInside(m.project, m.machine, element->id);
        const bool viewOnly = below(random, 2) == 0 || keep;
        m.change([&](Transaction& tx) {
            if (viewOnly)
                eraseViews(tx, m.diagram, {id});
            else
                eraseElement(tx, m.node(id).element);
            m.type.normalize(tx, m.diagram);
            return true;
        });
    }
}

void checkConsistent(Machine& m) {
    std::map<ViewId, std::vector<Rect>> regions;
    for (const auto& [id, node] : m.view().nodes) {
        const Element& e = m.project.get(node.element);
        CHECK(m.node(id).bounds.size.x > 0);
        // The view around it belongs to the nearest owner that is shown.
        for (const Element* owner = m.project.find(e.owner); owner; owner = m.project.find(owner->owner))
            if (state::findView(m.view(), owner->id)) {
                REQUIRE(node.parent);
                CHECK(m.node(node.parent).element == owner->id);
                break;
            }
        if (e.kind == K::Region) {
            CHECK(state::regionsOf(m.project, e.owner).size() > 1);
            for (const Rect& other : regions[node.parent])
                CHECK_FALSE(other.intersects(node.bounds));
            regions[node.parent].push_back(node.bounds);
            if (node.parent)
                CHECK(contains(m.node(node.parent).bounds, node.bounds));
        }
    }
    for (const auto& [id, edge] : m.view().edges) {
        const auto& t = m.transition(id);
        CHECK(m.node(edge.source).element == t.source);
        CHECK(m.node(edge.target).element == t.target);
        CHECK(t.kind != TransitionKind::Internal);
    }
    // normalize() has nothing left to do.
    const Project before = m.project;
    Transaction tx(m.project);
    m.type.normalize(tx, m.diagram);
    CHECK(m.project == before);
}

} // namespace

TEST_CASE("random edits stay consistent and can be undone completely") {
    for (unsigned seed = 1; seed <= 25; ++seed) {
        CAPTURE(seed);
        Machine m;
        m.stack.clear();
        const Project original = m.project;
        std::mt19937 random(seed);
        for (int i = 0; i < 70; ++i) {
            CAPTURE(i);
            step(m, random);
            checkConsistent(m);
        }
        const Project edited = m.project;
        while (m.stack.canUndo())
            m.stack.undo(m.project);
        CHECK(m.project == original);
        while (m.stack.canRedo())
            m.stack.redo(m.project);
        CHECK(m.project == edited);
    }
}

TEST_CASE("damaged models can be shown and edited") {
    for (unsigned seed = 1; seed <= 25; ++seed) {
        CAPTURE(seed);
        Machine m;
        std::mt19937 random(seed);
        for (int i = 0; i < 40; ++i)
            step(m, random);
        for (int i = 0; i < 40; ++i) {
            // Something no diagram would do by itself.
            m.change([&](Transaction& tx) {
                const ElementId id = pick(random, m.project.elements());
                const ElementId other = pick(random, m.project.elements());
                auto& nodes = tx.edit(m.diagram).nodes;
                switch (below(random, 5)) {
                case 0:
                    if (auto* t = std::get_if<TransitionData>(&tx.edit(id).data))
                        *t = {other, below(random, 2) ? id : ElementId{999999}, {}, "g", "", TransitionKind::Internal};
                    break;
                case 1:
                    if (auto* s = std::get_if<StateData>(&tx.edit(id).data))
                        s->submachine = other;
                    break;
                case 2:
                    if (id != m.project.root() && id != m.machine && id != other && !state::isInside(m.project, other, id))
                        tx.move(id, other);
                    break;
                case 3:
                    if (!nodes.empty())
                        nodes.at(pick(random, nodes)).element = below(random, 2) ? other : ElementId{999999};
                    break;
                case 4:
                    if (!nodes.empty())
                        nodes.at(pick(random, nodes)).parent = pick(random, nodes); // even a cycle
                    break;
                }
                return true;
            });
            for (const auto& [id, node] : m.view().nodes) {
                m.draw(id);
                for (const auto& [target, unused] : m.view().nodes)
                    m.allowed(id, target);
            }
            for (const auto& [id, edge] : m.view().edges)
                m.type.edgeLabels(m.project, edge);
            step(m, random);
            m.fit();
        }
        CHECK(m.project.find(m.project.root()));
    }
}
