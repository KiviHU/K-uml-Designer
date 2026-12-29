#include "core/sample.h"
#include "diagrams/common/registry.h"
#include "ui/panels/edit_actions.h"
#include "ui/panels/panel.h"
#include "ui/panels/selecting.h"

#include "headless.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

using namespace kuml;

namespace {

struct Fixture {
    Fixture() {
        context.project = makeSampleProject();
        context.diagramTypes = createDiagramTypes();
        context.selection.diagram = diagramOf(DiagramKind::Class);
    }
    ElementId named(ElementKind kind, const std::string& name) const {
        for (const auto& [id, element] : context.project.elements())
            if (element.kind == kind && element.name == name)
                return id;
        return {};
    }
    DiagramId diagramOf(DiagramKind kind) const {
        for (const auto& [id, diagram] : context.project.diagrams())
            if (diagram.kind == kind)
                return id;
        return {};
    }
    void run(Command command) {
        ui.frame([&] { runEditCommand(context, command); });
    }
    void answer(bool erase) {
        ui.frame([&] { answerDeletion(context, erase); });
    }
    void remove(ElementId element) {
        ui.frame([&] { deleteElement(context, element); });
    }

    test::Headless ui;
    AppContext context;
};

template <class T>
bool contains(const std::vector<T>& list, const T& value) {
    return std::ranges::find(list, value) != list.end();
}

} // namespace

TEST_CASE("go to linked diagram follows the links between the diagrams") {
    Fixture f;
    const Project& project = f.context.project;
    const ElementId order = f.named(ElementKind::Class, "Order");
    const ElementId pay = f.named(ElementKind::Operation, "pay");
    const DiagramId states = f.diagramOf(DiagramKind::StateMachine);
    const DiagramId activities = f.diagramOf(DiagramKind::Activity);
    const DiagramId sequence = f.diagramOf(DiagramKind::Sequence);

    CHECK(linkedTargets(project, f.named(ElementKind::Lifeline, "cart")) == std::vector<Link>{{order, {}}});
    CHECK(linkedTargets(project, f.named(ElementKind::Message, "addItem")) ==
          std::vector<Link>{{f.named(ElementKind::Operation, "addItem"), {}}});
    CHECK(linkedTargets(project, f.named(ElementKind::CallOperationAction, "pay")) == std::vector<Link>{{pay, {}}});

    const std::vector<Link> ofClass = linkedTargets(project, order);
    REQUIRE(ofClass.size() == 3); // state machine, activity and interaction
    for (const DiagramId diagram : {states, activities, sequence})
        CHECK(std::ranges::any_of(ofClass, [&](const Link& link) { return link.diagram == diagram; }));

    const std::vector<Link> ofUseCase = linkedTargets(project, f.named(ElementKind::UseCase, "Place order"));
    REQUIRE(ofUseCase.size() == 3);
    CHECK(contains(ofUseCase, Link{order, {}})); // its subject

    ElementId payment;
    for (const auto& [id, element] : project.elements())
        if (const auto* transition = element.tryAs<TransitionData>(); transition && !transition->triggers.empty())
            payment = id;
    CHECK(linkedTargets(project, payment) == std::vector<Link>{{pay, {}}});

    // To a class from the sequence diagram: the class diagram shows it.
    f.context.selection.diagram = sequence;
    followLink(f.context, {order, {}});
    CHECK(f.context.selection.diagram == f.diagramOf(DiagramKind::Class));
    CHECK(f.context.selection.element == order);

    // Shown nowhere: selected, so that the explorer opens to it.
    const ElementId shopper = f.named(ElementKind::Actor, "Shopper");
    {
        Transaction tx(f.context.project);
        tx.erase(f.diagramOf(DiagramKind::UseCase));
        tx.commit(f.context.stack, "edit.delete");
    }
    followLink(f.context, {shopper, {}});
    CHECK(f.context.selection.element == shopper);
    CHECK(f.context.selection.views.empty());
}

TEST_CASE("usages name what the user can see") {
    Fixture f;
    const ElementId order = f.named(ElementKind::Class, "Order");
    const std::vector<ElementId> users = usingElements(f.context.project, order);
    CHECK(contains(users, f.named(ElementKind::Lifeline, "cart")));
    for (const ElementId user : users)
        CHECK(f.context.project.get(user).kind != ElementKind::MessageOccurrence);

    const std::vector<ElementId> ofPay =
        usingElements(f.context.project, f.named(ElementKind::Operation, "pay"));
    CHECK(contains(ofPay, f.named(ElementKind::CallOperationAction, "pay")));
    CHECK(ofPay.size() == 2); // and the trigger of the transition
}

TEST_CASE("back and forward go through the visited diagrams") {
    Fixture f;
    const DiagramId classes = f.context.selection.diagram;
    const DiagramId states = f.diagramOf(DiagramKind::StateMachine);
    const DiagramId activities = f.diagramOf(DiagramKind::Activity);
    CHECK_FALSE(isAvailable(f.context, Command::Back));
    selectDiagram(f.context, states);
    selectDiagram(f.context, states); // no visit of its own
    selectDiagram(f.context, activities);

    f.run(Command::Back);
    CHECK(f.context.selection.diagram == states);
    f.run(Command::Back);
    CHECK(f.context.selection.diagram == classes);
    CHECK_FALSE(isAvailable(f.context, Command::Back));
    f.run(Command::Forward);
    CHECK(f.context.selection.diagram == states);
    selectDiagram(f.context, classes); // a new way: nothing lies ahead
    CHECK_FALSE(isAvailable(f.context, Command::Forward));

    // A diagram that is gone is skipped.
    {
        Transaction tx(f.context.project);
        tx.erase(states);
        tx.commit(f.context.stack, "edit.delete");
    }
    f.run(Command::Back);
    CHECK(f.context.selection.diagram != states);
    CHECK(f.context.project.find(f.context.selection.diagram));

    // Another project has another history.
    f.context.project = makeSampleProject();
    CHECK_FALSE(isAvailable(f.context, Command::Back));
}

TEST_CASE("Alt and an arrow key are the shortcuts of back and forward") {
    Fixture f;
    selectDiagram(f.context, f.diagramOf(DiagramKind::Activity));
    std::optional<Command> pressed;
    const auto frame = [&] {
        f.ui.frame([&] {
            if (const auto command = pressedShortcut(f.context))
                pressed = command;
        });
    };
    frame();
    frame();
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Alt, true);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_LeftArrow, true);
    for (int i = 0; i < 3; ++i)
        frame();
    CHECK(pressed == Command::Back);
    CHECK(shortcutText(Command::Back).starts_with("Alt+"));
}

TEST_CASE("a new diagram for a use case elaborates it") {
    Fixture f;
    const Project before = f.context.project;
    const ElementId buy = f.named(ElementKind::UseCase, "Place order");
    const ElementId order = f.named(ElementKind::Class, "Order");
    for (const DiagramKind kind : {DiagramKind::StateMachine, DiagramKind::Activity, DiagramKind::Sequence}) {
        CAPTURE(static_cast<int>(kind));
        f.ui.frame([&] { createDiagram(f.context, kind, buy); });
        const Diagram& diagram = f.context.project.get(f.context.selection.diagram);
        CHECK(diagram.kind == kind);
        const BehaviorData& behavior = f.context.project.get(diagram.context).as<BehaviorData>();
        CHECK(behavior.specifies == buy);
        CHECK(behavior.context == order);
        CHECK(contains(linkedTargets(f.context.project, buy), Link{diagram.context, diagram.id}));
        f.run(Command::Undo);
        CHECK(f.context.project == before);
    }
}

TEST_CASE("a deletion with effects elsewhere asks first") {
    Fixture f;
    const Project before = f.context.project;
    const ElementId order = f.named(ElementKind::Class, "Order");

    const DeletionEffects effects =
        deletionEffects(f.context.project, {order}, f.context.selection.diagram);
    CHECK(contains(effects.erased, f.named(ElementKind::Operation, "pay")));
    CHECK(contains(effects.users, f.named(ElementKind::Lifeline, "cart")));
    CHECK(contains(effects.lost, f.diagramOf(DiagramKind::StateMachine)));

    f.remove(order);
    CHECK(isDeletionPending(f.context));
    CHECK(f.context.project == before);
    f.answer(false);
    CHECK_FALSE(isDeletionPending(f.context));
    CHECK(f.context.project == before);

    f.remove(order);
    f.answer(true);
    CHECK_FALSE(f.context.project.find(order));
    f.run(Command::Undo); // one step
    CHECK(f.context.project == before);
    CHECK_FALSE(f.context.stack.canUndo());
}

TEST_CASE("a deletion without effects elsewhere happens at once") {
    Fixture f;
    const ElementId attribute = f.named(ElementKind::Property, "name");
    REQUIRE(attribute);
    f.remove(attribute);
    CHECK_FALSE(isDeletionPending(f.context));
    CHECK_FALSE(f.context.project.find(attribute));
}

TEST_CASE("the dialog deletes on its button") {
    Fixture f;
    const ElementId order = f.named(ElementKind::Class, "Order");
    const auto minimap = createMinimapPanel(); // any panel draws the dialog
    const std::function<void()> content = [&] { minimap->draw(f.context); };
    f.remove(order);
    for (int i = 0; i < 3; ++i)
        f.ui.frame(content);
    REQUIRE(isDeletionPending(f.context));
    REQUIRE(f.ui.clickUntil(90, content, [&] { return !isDeletionPending(f.context); }));
    CHECK_FALSE(f.context.project.find(order));
}

TEST_CASE("deleting the line of a comment removes the annotation") {
    Fixture f;
    const DiagramId classes = f.context.selection.diagram;
    const ElementId order = f.named(ElementKind::Class, "Order");
    ElementId comment;
    ViewId line;
    DiagramId other;
    {
        Transaction tx(f.context.project);
        Element& note = tx.create(ElementKind::Comment, f.context.project.root());
        comment = note.id;
        note.as<CommentData>().annotatedElements = {order};
        other = tx.createDiagram(DiagramKind::Class, f.context.project.root(), "Other").id;
        for (const DiagramId diagram : {classes, other}) {
            ViewId target;
            for (const auto& [view, node] : f.context.project.get(diagram).nodes)
                if (node.element == order)
                    target = view;
            if (!target)
                target = tx.addNode(diagram, order, {{0, 0}, {100, 60}}).id;
            const ViewId source = tx.addNode(diagram, comment, {{600, 0}, {100, 60}}).id;
            const ViewId anchor = tx.addEdge(diagram, {}, source, target).id;
            if (diagram == classes)
                line = anchor;
        }
        tx.commit(f.context.stack, "edit.create");
    }
    const Project before = f.context.project;
    f.context.selection.views = {line};
    f.context.selection.element = {};
    f.run(Command::Delete);
    CHECK_FALSE(isDeletionPending(f.context));
    CHECK(f.context.project.get(comment).as<CommentData>().annotatedElements.empty());
    for (const DiagramId diagram : {classes, other})
        CHECK(std::ranges::none_of(f.context.project.get(diagram).edges,
                                   [](const auto& edge) { return !edge.second.element; }));
    f.run(Command::Undo);
    CHECK(f.context.project == before);
}

TEST_CASE("the context menu of the canvas goes to the class of a lifeline") {
    Fixture f;
    const DiagramId classes = f.context.selection.diagram;
    const DiagramId sequence = f.diagramOf(DiagramKind::Sequence);
    selectDiagram(f.context, sequence);
    const auto panel = createDiagramPanel();
    const std::function<void()> content = [&] { panel->draw(f.context); };
    for (int i = 0; i < 4; ++i)
        f.ui.frame(content);

    Rect head;
    for (const auto& [view, node] : f.context.project.get(sequence).nodes)
        if (node.element == f.named(ElementKind::Lifeline, "cart"))
            head = node.bounds;
    const Vec2 at = f.context.canvases.at(sequence).viewport().toScreen({head.center().x, head.min().y + 10});

    ImGuiIO& io = ImGui::GetIO();
    for (float down = 8; down < 200 && f.context.selection.diagram == sequence; down += 8) {
        io.AddMousePosEvent(at.x, at.y);
        f.ui.frame(content);
        io.AddMouseButtonEvent(1, true);
        f.ui.frame(content);
        io.AddMouseButtonEvent(1, false);
        f.ui.frame(content);
        f.ui.frame(content);
        f.ui.click({at.x + 30, at.y + down}, content);
    }
    CHECK(f.context.selection.diagram == classes);
    CHECK(f.context.selection.element == f.named(ElementKind::Class, "Order"));
}
