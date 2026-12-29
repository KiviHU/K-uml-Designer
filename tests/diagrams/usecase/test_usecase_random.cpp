// Random edits in the order of the canvas: undo restores the original, and views
// and model fit together after every step. Damaged models never crash.

#include "editor.h"

#include <iterator>
#include <random>

using namespace kuml;
using kuml::test::UseCaseEditor;

namespace {

using K = ElementKind;

std::size_t below(std::mt19937& random, std::size_t n) { return random() % n; } // the same on every platform

template <class Map>
auto pick(std::mt19937& random, const Map& map) {
    auto it = map.begin();
    std::advance(it, static_cast<std::ptrdiff_t>(below(random, map.size())));
    return it->first;
}

void step(UseCaseEditor& e, std::mt19937& random) {
    const Vec2 at{static_cast<float>(below(random, 120)) * 10, static_cast<float>(below(random, 90)) * 10};
    const auto tools = e.type.tools();
    const auto& nodes = e.views().nodes;
    const auto& edges = e.views().edges;
    const std::size_t what = below(random, 14);
    if (nodes.empty() || what < 3) {
        e.create(tools[below(random, 3)].id, at);
    } else if (what < 7) {
        const std::string tool = tools[3 + below(random, tools.size() - 3)].id;
        const ViewId a = pick(random, nodes), b = pick(random, nodes);
        if (e.can(tool, a, b))
            e.connect(tool, a, b);
    } else if (what < 9) {
        e.dragTo(pick(random, nodes), at);
    } else if (what == 9) {
        e.drop(pick(random, e.project.elements()), at);
    } else if (what < 12) {
        const ViewId id = !edges.empty() && below(random, 2) == 0 ? pick(random, edges) : pick(random, nodes);
        const auto actions = e.type.menuActions(e.project, e.views(), id);
        if (!actions.empty())
            if (const MenuAction& action = actions[below(random, actions.size())]; action.enabled)
                e.edit([&](Transaction& tx) { return action.apply(tx); });
    } else if (what == 12 && !edges.empty()) {
        const ViewId line = pick(random, edges), node = pick(random, nodes);
        const EdgeSide side = below(random, 2) == 0 ? EdgeSide::Source : EdgeSide::Target;
        if (e.canMove(line, side, node))
            e.move(line, side, node);
    } else {
        const ViewId id = pick(random, nodes);
        const bool viewOnly = below(random, 2) == 0 || e.node(id).element == e.root();
        e.edit([&](Transaction& tx) {
            if (viewOnly)
                eraseViews(tx, e.diagram, {id});
            else
                eraseElement(tx, e.node(id).element);
            return true;
        });
    }
}

void checkTidy(UseCaseEditor& e) {
    const Project before = e.project;
    Transaction tx(e.project);
    e.type.normalize(tx, e.diagram);
    CHECK(e.project == before);
}

void checkConsistent(UseCaseEditor& e) {
    for (const auto& [id, node] : e.views().nodes) {
        REQUIRE(e.project.find(node.element));
        CHECK(node.bounds.size.x > 0);
        if (!node.parent)
            continue;
        REQUIRE(e.elementOf(id).kind == K::UseCase);
        const auto& subjects = e.subjects(id);
        CHECK(std::ranges::find(subjects, e.node(node.parent).element) != subjects.end());
    }
    for (const auto& [id, edge] : e.views().edges) {
        const Element& element = e.elementOf(id);
        const ElementId source = e.node(edge.source).element, target = e.node(edge.target).element;
        if (const auto* link = element.tryAs<RelationshipData>())
            CHECK(*link == RelationshipData{source, target});
        if (const auto* extend = element.tryAs<ExtendData>()) {
            CHECK(extend->source == source);
            CHECK(extend->target == target);
            for (const ElementId point : extend->extensionPoints)
                CHECK(e.project.get(point).owner == target);
        }
    }
    checkTidy(e);
}

} // namespace

TEST_CASE("random edits of a use case diagram stay consistent and can be undone completely") {
    for (unsigned seed = 1; seed <= 25; ++seed) {
        CAPTURE(seed);
        UseCaseEditor e;
        e.stack.clear();
        const Project original = e.project;
        std::mt19937 random(seed);
        for (int i = 0; i < 80; ++i) {
            CAPTURE(i);
            step(e, random);
            checkConsistent(e);
        }
        const Project edited = e.project;
        while (e.stack.canUndo())
            e.stack.undo(e.project);
        CHECK(e.project == original);
        while (e.stack.canRedo())
            e.stack.redo(e.project);
        CHECK(e.project == edited);
    }
}

TEST_CASE("damaged use case models can be shown and edited") {
    const ElementId missing{999999};
    for (unsigned seed = 1; seed <= 25; ++seed) {
        CAPTURE(seed);
        UseCaseEditor e;
        std::mt19937 random(seed);
        for (int i = 0; i < 30; ++i)
            step(e, random);
        for (int i = 0; i < 40; ++i) {
            e.change([&](Transaction& tx) {
                const ElementId id = pick(random, e.project.elements());
                const ElementId other = below(random, 4) ? pick(random, e.project.elements()) : missing;
                Element& element = tx.edit(id);
                if (auto* link = std::get_if<RelationshipData>(&element.data))
                    *link = {other, below(random, 2) ? id : other};
                else if (auto* extend = std::get_if<ExtendData>(&element.data))
                    *extend = {other, below(random, 2) ? extend->target : id, "c", {other, id}};
                else if (auto* useCase = std::get_if<UseCaseData>(&element.data))
                    useCase->subjects = {other, id, other};
                else if (auto* end = std::get_if<PropertyData>(&element.data))
                    end->type = other;
                auto& nodes = tx.edit(e.diagram).nodes;
                if (!nodes.empty()) {
                    nodes.at(pick(random, nodes)).parent = pick(random, nodes); // even a cycle
                    if (below(random, 4) == 0)
                        nodes.at(pick(random, nodes)).element = other;
                }
                return true;
            });
            for (const auto& [id, node] : e.views().nodes) {
                e.draw(id);
                e.type.menuActions(e.project, e.views(), id);
                for (const Tool& tool : e.type.tools())
                    e.can(tool.id, id, pick(random, e.views().nodes));
            }
            for (const auto& [id, edge] : e.views().edges) {
                e.type.edgeLabels(e.project, edge);
                e.type.edgeAppearance(e.project, edge);
                e.type.menuActions(e.project, e.views(), id);
            }
            step(e, random);
            e.edit([&](Transaction& tx) { return fitNodes(tx, e.diagram, e.type, e.measurer, {}); }, false);
            checkTidy(e);
        }
    }
}
