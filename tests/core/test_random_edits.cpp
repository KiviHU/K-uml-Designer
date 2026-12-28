// Applies long random sequences of transactions and checks that the model stays
// consistent and that undo leads back to the exact original.

#include "core/command/model_edits.h"
#include "core/model/fields.h"
#include "core/query/hierarchy.h"
#include "core/query/query.h"
#include "core/sample.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <random>

using namespace kuml;
using K = ElementKind;

namespace {

class RandomEditor {
public:
    RandomEditor(Project& project, unsigned seed) : project_(project), random_(seed) {}

    std::size_t below(std::size_t n) { return random_() % n; } // the same on every platform

    void change(Transaction& tx) {
        switch (below(12)) {
        case 0: case 1: case 2: { // more creation than deletion, so the model grows
            const auto kind = static_cast<K>(below(static_cast<std::size_t>(K::InteractionUse) + 1));
            fillReferences(tx.create(kind, element(), "e" + std::to_string(below(9)), below(4)));
            break;
        }
        case 3: fillReferences(tx.edit(element())); break;
        case 4: {
            Element& e = tx.edit(element());
            e.name += 'x';
            e.visibility = static_cast<Visibility>(below(4));
            break;
        }
        case 5: {
            const ElementId id = element(), owner = element();
            bool inside = id == project_.root();
            for (const Element* e = project_.find(owner); e; e = project_.find(e->owner))
                inside |= e->id == id;
            if (!inside)
                tx.move(id, owner, below(3));
            break;
        }
        case 6: {
            const ElementId id = element();
            // Keep the model from collapsing: large deletions only now and then.
            if (id != project_.root() && (elementsErasedWith(project_, {id}).size() < 8 || below(25) == 0))
                eraseElement(tx, id);
            break;
        }
        case 7: tx.createDiagram(static_cast<DiagramKind>(below(5)), element(), "d"); break;
        case 8: case 9: {
            const DiagramId id = diagram();
            if (!id)
                break;
            const ViewId parent = below(2) ? node(id) : ViewId{};
            const ViewId added = tx.addNode(id, element(), {{1.0f, 2.0f}, {3.0f, 4.0f}}, parent).id;
            tx.addEdge(id, element(), added, node(id)).bends = {{5.0f, 6.0f}};
            break;
        }
        case 10: {
            const DiagramId id = diagram();
            if (!id)
                break;
            if (below(8) == 0)
                tx.erase(id);
            else if (const ViewId view = node(id))
                eraseViews(tx, id, {view});
            break;
        }
        case 11: {
            const ElementId a = element(), b = element();
            if (isClassifier(project_.get(a).kind) && isClassifier(project_.get(b).kind))
                createAssociation(tx, project_.root(), a, b);
            const Element& line = project_.get(b);
            if (line.kind == K::Lifeline && project_.get(line.owner).kind == K::Interaction &&
                isClassifier(project_.get(a).kind))
                below(3) ? setLifelineClass(tx, b, a) : clearLifelineClass(tx, b);
            break;
        }
        }
    }

private:
    ElementId element() {
        auto it = project_.elements().begin();
        std::advance(it, static_cast<std::ptrdiff_t>(below(project_.elements().size())));
        return it->first;
    }
    DiagramId diagram() {
        if (project_.diagrams().empty())
            return {};
        auto it = project_.diagrams().begin();
        std::advance(it, static_cast<std::ptrdiff_t>(below(project_.diagrams().size())));
        return it->first;
    }
    ViewId node(DiagramId id) {
        const auto& nodes = project_.get(id).nodes;
        if (nodes.empty())
            return {};
        auto it = nodes.begin();
        std::advance(it, static_cast<std::ptrdiff_t>(below(nodes.size())));
        return it->first;
    }
    // Any element may be referenced, whether that makes sense or not.
    void fillReferences(Element& e) {
        std::visit(
            [&](auto& data) {
                visitFields(data, [&](const char*, auto& field) {
                    using F = std::remove_cvref_t<decltype(field)>;
                    if constexpr (std::same_as<F, ElementId>)
                        field = element();
                    else if constexpr (std::same_as<F, std::vector<ElementId>>)
                        field = {element(), element()};
                    else if constexpr (std::same_as<F, std::vector<Trigger>>)
                        field = {{TriggerKind::Call, element(), {}}};
                });
            },
            e.data);
    }

    Project& project_;
    std::mt19937 random_;
};

bool consistent(const Project& p) {
    bool ok = Project::assemble(p.root(), p.elements(), p.diagrams()) == p;
    for (const auto& [id, element] : p.elements())
        visitReferences(element, [&](const char*, ElementId target) { ok = ok && p.find(target); });
    for (const auto& [id, diagram] : p.diagrams()) {
        ok = ok && p.find(diagram.context);
        for (const auto& [viewId, node] : diagram.nodes)
            ok = ok && p.find(node.element) && (!node.parent || diagram.nodes.contains(node.parent));
        for (const auto& [viewId, edge] : diagram.edges)
            ok = ok && p.find(edge.element) && diagram.nodes.contains(edge.source) &&
                 diagram.nodes.contains(edge.target);
    }
    return ok;
}

// Only that every query ends without an error on nonsensical models.
std::size_t askEverything(const Project& p) {
    std::size_t sum = 0;
    const Hierarchy hierarchy(p);
    for (const auto& [id, element] : p.elements()) {
        sum += toUmlText(p, id).size() + qualifiedName(p, id).size() + hierarchy.allSupertypes(id).size();
        if (element.kind == K::Class || element.kind == K::Interface)
            sum += accessibleOperations(p, p.root(), id).size() + accessibleOperations(p, id, id).size();
    }
    return sum;
}

} // namespace

TEST_CASE("random transactions can all be undone and redone") {
    std::size_t largest = 0;
    for (unsigned seed = 1; seed <= 12; ++seed) {
        CAPTURE(seed);
        Project project = makeSampleProject();
        const Project original = project;
        CommandStack stack;
        RandomEditor editor(project, seed);

        for (int step = 0; step < 250; ++step) {
            CAPTURE(step);
            const Project before = project;
            bool committed = false;
            {
                Transaction tx(project);
                for (std::size_t n = 1 + editor.below(4); n > 0; --n)
                    editor.change(tx);
                if (editor.below(6) != 0)
                    committed = tx.commit(stack, "edit.test", editor.below(3) == 0 ? "merge" : "");
            }
            if (!committed)
                REQUIRE(project == before);
            REQUIRE(consistent(project));
            largest = std::max(largest, project.elements().size());
            if (editor.below(8) == 0 && stack.canUndo()) {
                const Project current = project;
                stack.undo(project);
                REQUIRE(consistent(project));
                stack.redo(project);
                REQUIRE(project == current);
                if (editor.below(2))
                    stack.undo(project); // the next commit cuts off the redo part
            }
        }
        CHECK(askEverything(project) > 0);

        const Project final = project;
        CHECK_FALSE(final == original);
        int undone = 0; // the last step may have left something to redo already
        for (; stack.canUndo(); ++undone)
            stack.undo(project);
        CHECK(project == original);
        for (; undone > 0; --undone)
            stack.redo(project);
        CHECK(project == final);
    }
    CHECK(largest > 100); // otherwise the test would say little
}

TEST_CASE("a rolled back transaction leaves no trace") {
    Project project = makeSampleProject();
    RandomEditor editor(project, 99);
    for (int round = 0; round < 200; ++round) {
        const Project before = project;
        {
            Transaction tx(project);
            for (int i = 0; i < 5; ++i)
                editor.change(tx);
        }
        REQUIRE(project == before);
    }
}
