#include "core/command/transaction.h"
#include "core/sample.h"

#include <doctest/doctest.h>

#include <stdexcept>

using namespace kuml;

TEST_CASE("undo and redo restore the exact project") {
    Project project = makeSampleProject();
    const Project before = project;
    CommandStack stack;

    Transaction tx(project);
    const ElementId cls = tx.create(ElementKind::Class, project.root(), "Invoice").id;
    tx.edit(cls).as<ClassifierData>().isAbstract = true;
    const DiagramId diagram = tx.createDiagram(DiagramKind::Class, project.root(), "New").id;
    tx.addNode(diagram, cls, {{0, 0}, {100, 50}});
    REQUIRE(tx.commit(stack, "edit.create"));
    const Project after = project;
    CHECK_FALSE(after == before);
    CHECK(stack.isModified());

    stack.undo(project);
    CHECK(project == before);
    CHECK_FALSE(stack.isModified());
    stack.redo(project);
    CHECK(project == after);
}

TEST_CASE("a transaction without commit changes nothing") {
    Project project = makeSampleProject();
    const Project before = project;
    {
        Transaction tx(project);
        tx.create(ElementKind::Class, project.root(), "Lost");
        for (const ElementId id : before.get(before.root()).children)
            if (before.get(id).name == "Order")
                tx.eraseSubtree(id);
    }
    CHECK(project == before);
}

TEST_CASE("a commit without changes creates no undo step") {
    Project project = Project::create();
    CommandStack stack;
    Transaction tx(project);
    tx.edit(project.root()).name = "Model"; // the same name
    CHECK_FALSE(tx.commit(stack, "edit.rename"));
    CHECK_FALSE(stack.canUndo());
}

TEST_CASE("a drag becomes one undo step") {
    Project project = makeSampleProject();
    const Project before = project;
    CommandStack stack;
    const DiagramId diagram = project.diagrams().begin()->first;
    const ViewId node = project.get(diagram).nodes.begin()->first;
    const auto dragTo = [&](float x) {
        Transaction tx(project);
        tx.edit(diagram).nodes.at(node).bounds.pos.x = x;
        tx.commit(stack, "edit.move", "drag");
    };

    SUBCASE("same drag") {
        dragTo(100);
        dragTo(200);
        stack.undo(project);
        CHECK(project == before);
    }
    SUBCASE("two drags") {
        dragTo(100);
        stack.breakMerge();
        dragTo(200);
        stack.undo(project);
        CHECK(project.get(diagram).nodes.at(node).bounds.pos.x == 100);
    }
    SUBCASE("back to the start") {
        const float start = before.get(diagram).nodes.at(node).bounds.pos.x;
        dragTo(100);
        dragTo(start);
        CHECK_FALSE(stack.canUndo());
        CHECK_FALSE(stack.isModified());
    }
}

TEST_CASE("the saved state is tracked") {
    Project project = Project::create();
    CommandStack stack;
    const auto rename = [&](const char* name) {
        Transaction tx(project);
        tx.edit(project.root()).name = name;
        tx.commit(stack, "edit.rename");
    };
    rename("A");
    stack.markSaved();
    CHECK_FALSE(stack.isModified());
    stack.undo(project);
    CHECK(stack.isModified());
    rename("B"); // the saved state can no longer be reached
    CHECK(stack.isModified());
    stack.undo(project);
    CHECK(stack.isModified());
}

TEST_CASE("elements can be reordered but not moved into themselves") {
    Project project = Project::create();
    CommandStack stack;
    Transaction tx(project);
    const ElementId outer = tx.create(ElementKind::Package, project.root(), "outer").id;
    const ElementId inner = tx.create(ElementKind::Package, outer, "inner").id;
    CHECK_THROWS_AS(tx.move(outer, inner), std::invalid_argument);
    CHECK_THROWS_AS(tx.move(outer, outer), std::invalid_argument);
    tx.move(outer, project.root(), 0);
    CHECK(project.get(project.root()).children.front() == outer);
    CHECK(project.get(outer).children.size() == 1);
    tx.commit(stack, "edit.move");
}
