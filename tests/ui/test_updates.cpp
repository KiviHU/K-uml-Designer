// Changes made outside the canvas leave every diagram as tidy as canvas edits do.

#include "canvas/canvas_fonts.h"
#include "canvas/node_bounds.h"
#include "core/sample.h"
#include "diagrams/common/registry.h"
#include "ui/panels/edit_actions.h"

#include "headless.h"

#include <doctest/doctest.h>

#include <vector>

using namespace kuml;

namespace {

struct Fixture {
    test::Headless ui;
    AppContext context;

    Fixture() {
        context.project = makeSampleProject();
        context.diagramTypes = createDiagramTypes();
        tidy();
        context.stack.clear();
    }
    // True if there was something left to do.
    bool tidy() {
        Transaction tx(context.project);
        for (const DiagramId id : diagrams())
            if (const DiagramType* type = context.diagramTypes.find(context.project.get(id).kind))
                type->normalize(tx, id);
        return tx.commit(context.stack, "canvas.edit.move");
    }
    std::vector<DiagramId> diagrams() const {
        std::vector<DiagramId> ids;
        for (const auto& [id, diagram] : context.project.diagrams())
            ids.push_back(id);
        return ids;
    }
};

} // namespace

TEST_CASE("deleting any element leaves tidy diagrams and can be undone") {
    Fixture f;
    const Project before = f.context.project;
    std::vector<ElementId> elements;
    for (const auto& [id, element] : before.elements())
        if (id != before.root())
            elements.push_back(id);
    for (const ElementId id : elements) {
        CAPTURE(before.get(id).name);
        CAPTURE(static_cast<int>(before.get(id).kind));
        f.ui.frame([&] {
            deleteElement(f.context, id);
            answerDeletion(f.context, true); // if it asked
        });
        const Project after = f.context.project;
        CHECK_FALSE(after.find(id));
        CHECK_FALSE(f.tidy());
        f.context.project = after;
        f.context.stack.undo(f.context.project);
        REQUIRE(f.context.project == before);
        f.context.stack.clear();
    }
}

TEST_CASE("removing any view leaves tidy diagrams and can be undone") {
    Fixture f;
    const Project before = f.context.project;
    for (const DiagramId id : f.diagrams()) {
        std::vector<ViewId> views;
        for (const auto& [view, node] : before.get(id).nodes)
            views.push_back(view);
        for (const auto& [view, edge] : before.get(id).edges)
            views.push_back(view);
        for (const ViewId view : views) {
            CAPTURE(before.get(id).name);
            f.context.selection.diagram = id;
            f.context.selection.views = {view};
            f.ui.frame([&] { runEditCommand(f.context, Command::RemoveView); });
            CHECK_FALSE(f.tidy());
            f.context.stack.undo(f.context.project);
            REQUIRE(f.context.project == before);
            f.context.stack.clear();
        }
    }
}

TEST_CASE("a new name reaches the diagrams that show the element and no others") {
    Fixture f;
    const Project before = f.context.project;
    for (const auto& [id, element] : before.elements()) {
        if (element.kind != ElementKind::Class)
            continue;
        f.ui.frame([&] {
            Transaction tx(f.context.project);
            tx.edit(id).name += " with a very long addition to its name";
            updateDiagrams(tx, f.context.diagramTypes, ImGuiTextMeasurer());
            tx.commit(f.context.stack, "edit.rename");
        });
        CHECK_FALSE(f.tidy());
        for (const auto& [diagramId, diagram] : before.diagrams()) {
            bool related = diagram.context == id;
            for (const auto& [view, node] : diagram.nodes)
                for (const Element* e = before.find(node.element); e; e = before.find(e->owner))
                    related |= e->id == id;
            // Lifelines and called operations show the name of their class.
            if (!related && diagram.kind != DiagramKind::Sequence && diagram.kind != DiagramKind::Activity)
                CHECK(f.context.project.get(diagramId) == diagram);
        }
        while (f.context.stack.canUndo())
            f.context.stack.undo(f.context.project);
        REQUIRE(f.context.project == before);
    }
}
