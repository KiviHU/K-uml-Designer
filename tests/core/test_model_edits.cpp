#include "builder.h"
#include "core/command/model_edits.h"
#include "core/model/fields.h"
#include "core/query/query.h"
#include "core/sample.h"

#include <doctest/doctest.h>

#include <stdexcept>

using namespace kuml;
using namespace kuml::test;
using K = ElementKind;

namespace {

// No reference, view or context may point to something that does not exist.
void checkNoDanglingReferences(const Project& p) {
    for (const auto& [id, element] : p.elements())
        visitReferences(element, [&](const char* field, ElementId target) {
            CAPTURE(kindName(element.kind));
            CAPTURE(field);
            CHECK(p.find(target));
        });
    for (const auto& [id, diagram] : p.diagrams()) {
        CHECK(p.find(diagram.context));
        for (const auto& [viewId, node] : diagram.nodes) {
            CHECK(p.find(node.element));
            CHECK((!node.parent || diagram.nodes.contains(node.parent)));
        }
        for (const auto& [viewId, edge] : diagram.edges) {
            CHECK(p.find(edge.element));
            CHECK((diagram.nodes.contains(edge.source) || diagram.edges.contains(edge.source)));
            CHECK((diagram.nodes.contains(edge.target) || diagram.edges.contains(edge.target)));
        }
    }
    CHECK(Project::assemble(p.root(), p.elements(), p.diagrams()) == p);
}

struct Sample {
    Project project = makeSampleProject();
    CommandStack stack;
    ElementId find(K kind, const char* name) const { return findByName(project, kind, name); }
    void erase(std::set<ElementId> ids) {
        const Project before = project;
        Transaction tx(project);
        eraseElements(tx, ids);
        tx.commit(stack, "edit.delete");
        checkNoDanglingReferences(project);
        const Project after = project;
        stack.undo(project);
        CHECK(project == before);
        stack.redo(project);
        CHECK(project == after);
    }
    std::size_t count(K kind) const {
        std::size_t n = 0;
        for (const auto& [id, element] : project.elements())
            n += element.kind == kind;
        return n;
    }
};

} // namespace

TEST_CASE("every single element of the sample can be erased without a trace") {
    const Project sample = makeSampleProject();
    for (const auto& [id, element] : sample.elements()) {
        if (id == sample.root())
            continue;
        CAPTURE(kindName(element.kind));
        CAPTURE(element.name);
        Sample s;
        s.erase({id});
        CHECK_FALSE(s.project.find(id));
    }
}

TEST_CASE("erasing a class") {
    Sample s;
    const ElementId order = s.find(K::Class, "Order");
    CHECK(s.project.diagrams().size() == 5);
    s.erase({order});
    CHECK(s.count(K::Association) == 0);
    CHECK(s.count(K::StateMachine) == 0);
    CHECK(s.project.diagrams().size() == 4);    // the state machine diagram is gone
    CHECK(s.find(K::Lifeline, "cart"));         // stays, without a class
    CHECK_FALSE(lifelineClass(s.project, s.find(K::Lifeline, "cart")));
    CHECK(s.project.get(s.find(K::UseCase, "Place order")).as<UseCaseData>().subjects.empty());
    CHECK_FALSE(s.project.get(s.find(K::CallOperationAction, "pay")).as<ActionData>().operation);
}

TEST_CASE("erasing an operation keeps its users and drops the trigger") {
    Sample s;
    s.erase({s.find(K::Operation, "pay"), s.find(K::Operation, "addItem")});
    CHECK(s.count(K::Transition) == 2);
    for (const auto& [id, element] : s.project.elements())
        if (const auto* t = element.tryAs<TransitionData>())
            CHECK(t->triggers.empty());
    CHECK_FALSE(s.project.get(s.find(K::Message, "addItem")).as<MessageData>().signature);
}

TEST_CASE("erasing a lifeline takes its messages, occurrences and hidden property") {
    Sample s;
    s.erase({s.find(K::Lifeline, "cart")});
    CHECK(s.count(K::Message) == 0);
    CHECK(s.count(K::MessageOccurrence) == 0);
    CHECK_FALSE(s.find(K::Property, "cart"));
    CHECK(s.find(K::Property, "buyer"));
    CHECK(s.count(K::Lifeline) == 1);
}

TEST_CASE("an association and its ends live and die together") {
    Sample s;
    const ElementId customer = s.find(K::Class, "Customer"), order = s.find(K::Class, "Order");
    ElementId association;
    {
        Transaction tx(s.project);
        association = createAssociation(tx, s.project.root(), customer, order, "owns");
        tx.commit(s.stack, "query.edit.create_association");
    }
    const auto ends = s.project.get(association).as<AssociationData>().memberEnds;
    CHECK(s.project.get(ends[0]).as<PropertyData>().type == customer);
    CHECK(s.project.get(ends[1]).as<PropertyData>().type == order);
    CHECK(s.project.get(ends[1]).as<PropertyData>().association == association);
    CHECK(s.project.get(association).children == std::vector<ElementId>{ends[0], ends[1]});
    {
        Transaction tx(s.project);
        tx.move(ends[1], customer); // owned by the class at the opposite end (11.5)
        tx.commit(s.stack, "edit.move");
    }
    SUBCASE("erase the association") { s.erase({association}); }
    SUBCASE("erase the end owned by a class") { s.erase({ends[1]}); }
    SUBCASE("erase a class") { s.erase({order}); }
    CHECK_FALSE(s.project.find(association));
    CHECK_FALSE(s.project.find(ends[0]));
    CHECK_FALSE(s.project.find(ends[1]));
    CHECK(s.project.find(customer));
}

TEST_CASE("a malformed association does not take unrelated elements with it") {
    Builder b;
    const ElementId cls = b.cls("C"), own = b.add(K::Property, cls, "own", PropertyData{});
    AssociationData data;
    data.memberEnds = {b.root(), own};
    const ElementId association = b.add(K::Association, b.root(), {}, data);
    b.change([&](Transaction& tx) { return tx.edit(own).as<PropertyData>().association = cls, true; });
    b.change([&](Transaction& tx) { return eraseElement(tx, association), true; });
    CHECK_FALSE(b.project.find(association));
    CHECK(b.project.find(own));
}

TEST_CASE("invalid arguments are refused before anything changes") {
    Sample s;
    const Project before = s.project;
    const ElementId order = s.find(K::Class, "Order"), cart = s.find(K::Lifeline, "cart");
    const ElementId pay = s.find(K::Operation, "pay");
    Transaction tx(s.project);
    CHECK_THROWS_AS(eraseElements(tx, {order, s.project.root()}), std::invalid_argument);
    CHECK_THROWS_AS(createAssociation(tx, s.project.root(), order, {}), std::invalid_argument);
    CHECK_THROWS_AS(createAssociation(tx, s.project.root(), pay, order), std::invalid_argument);
    CHECK_THROWS_AS(setLifelineClass(tx, order, order), std::invalid_argument);
    CHECK_THROWS_AS(setLifelineClass(tx, cart, pay), std::invalid_argument);
    CHECK_THROWS_AS(clearLifelineClass(tx, order), std::invalid_argument);
    eraseElement(tx, ElementId{999999}); // nothing to do
    eraseViews(tx, DiagramId{999999}, {ViewId{1}});
    CHECK_FALSE(tx.commit(s.stack, "edit.delete"));
    CHECK(s.project == before);
}

TEST_CASE("the class of a lifeline") {
    Sample s;
    const ElementId order = s.find(K::Class, "Order"), customer = s.find(K::Class, "Customer");
    const ElementId cart = s.find(K::Lifeline, "cart"), part = s.find(K::Property, "cart");
    const ElementId interaction = s.find(K::Interaction, "Add item");
    const auto represents = [&](ElementId line) { return s.project.get(line).as<LifelineData>().represents; };
    Transaction tx(s.project);

    SUBCASE("reuses the hidden property") {
        setLifelineClass(tx, cart, customer);
        CHECK(represents(cart) == part);
        CHECK(lifelineClass(s.project, cart) == customer);
        clearLifelineClass(tx, cart);
        CHECK_FALSE(lifelineClass(s.project, cart));
        setLifelineClass(tx, cart, order);
        CHECK(represents(cart) == part);
    }
    SUBCASE("creates one for a new lifeline") {
        const ElementId line = tx.create(K::Lifeline, interaction, "extra").id;
        setLifelineClass(tx, line, order);
        CHECK(lifelineClass(s.project, line) == order);
        CHECK(s.project.get(represents(line)).owner == interaction);
        CHECK(s.project.get(represents(line)).name == "extra");
    }
    SUBCASE("never changes an attribute of a class") {
        const ElementId attribute = s.find(K::Property, "number");
        const Element before = s.project.get(attribute);
        tx.edit(cart).as<LifelineData>().represents = attribute;
        setLifelineClass(tx, cart, customer);
        CHECK(s.project.get(attribute) == before);
        CHECK(lifelineClass(s.project, cart) == customer);
        tx.edit(cart).as<LifelineData>().represents = attribute;
        clearLifelineClass(tx, cart);
        CHECK(s.project.get(attribute) == before);
        CHECK_FALSE(represents(cart));
    }
    SUBCASE("does not touch a property shared with another lifeline") {
        const ElementId twin = tx.create(K::Lifeline, interaction, "twin").id;
        tx.edit(twin).as<LifelineData>().represents = part;
        setLifelineClass(tx, twin, customer);
        CHECK(lifelineClass(s.project, cart) == order);
        CHECK(lifelineClass(s.project, twin) == customer);
        tx.edit(twin).as<LifelineData>().represents = part;
        eraseElement(tx, twin);
        CHECK(lifelineClass(s.project, cart) == order);
        const ElementId third = tx.create(K::Lifeline, interaction, "third").id;
        tx.edit(third).as<LifelineData>().represents = part;
        eraseElements(tx, {cart, third}); // the last users
        CHECK_FALSE(s.project.find(part));
    }
    tx.commit(s.stack, "query.edit.set_lifeline_class");
    checkNoDanglingReferences(s.project);
}

TEST_CASE("executions and destructions") {
    Sample s;
    const ElementId interaction = s.find(K::Interaction, "Add item"), cart = s.find(K::Lifeline, "cart");
    const ElementId message = s.find(K::Message, "addItem");
    Transaction tx(s.project);
    const ElementId receive = s.project.get(message).as<MessageData>().receiveEvent;
    const auto execution = [&](ElementId start, ElementId finish) {
        Element& e = tx.create(K::ExecutionSpecification, interaction);
        e.as<ExecutionData>() = {cart, start, finish};
        return e.id;
    };
    const ElementId otherEvent = tx.create(K::MessageOccurrence, interaction).id;
    const ElementId half = execution(receive, otherEvent), whole = execution(receive, {});
    const ElementId untouched = execution({}, {});
    const ElementId destruction = tx.create(K::DestructionOccurrence, interaction).id;
    tx.edit(destruction).as<OccurrenceData>() = {cart, message};
    eraseElement(tx, message);
    CHECK(s.project.find(half)); // still has its finish
    CHECK_FALSE(s.project.find(whole));
    CHECK(s.project.find(untouched));
    CHECK(s.project.find(destruction));
    CHECK_FALSE(s.project.get(destruction).as<OccurrenceData>().message);
    eraseElement(tx, cart);
    CHECK_FALSE(s.project.find(half));
    CHECK_FALSE(s.project.find(destruction));
}

TEST_CASE("erasing views") {
    Builder b;
    const ElementId machine = b.add(K::StateMachine, b.root(), "M"), region = b.add(K::Region, machine);
    const ElementId outer = b.add(K::State, region, "Outer"), inner = b.add(K::State, b.add(K::Region, outer), "Inner");
    const ElementId guest = b.add(K::State, region, "Guest"); // drawn inside, but not owned by Outer
    const ElementId flow = b.add(K::Transition, region, {}, TransitionData{outer, guest, {}, {}, {}, {}});
    Transaction tx(b.project);
    const DiagramId d = tx.createDiagram(DiagramKind::StateMachine, machine, "D").id;
    const ViewId frame = tx.addNode(d, machine, {{0, 0}, {900, 900}}).id;
    const ViewId outerView = tx.addNode(d, outer, {{10, 10}, {500, 500}}, frame).id;
    const ViewId innerView = tx.addNode(d, inner, {{20, 20}, {50, 50}}, outerView).id;
    const ViewId guestView = tx.addNode(d, guest, {{90, 90}, {50, 50}}, outerView).id;
    const ViewId flowView = tx.addEdge(d, flow, outerView, guestView).id;
    const Diagram& diagram = b.project.get(d);

    SUBCASE("only the views go") {
        const auto elements = b.project.elements();
        eraseViews(tx, d, {outerView, ViewId{999999}});
        CHECK(b.project.elements() == elements);
        CHECK_FALSE(diagram.nodes.contains(outerView));
        CHECK_FALSE(diagram.nodes.contains(innerView));
        CHECK_FALSE(diagram.edges.contains(flowView));
        REQUIRE(diagram.nodes.contains(guestView));
        CHECK(diagram.nodes.at(guestView).parent == frame);
        CHECK(diagram.nodes.at(guestView).bounds.pos == Vec2{90, 90});
    }
    SUBCASE("an edge alone") {
        eraseViews(tx, d, {flowView});
        CHECK(diagram.nodes.size() == 4);
        CHECK(diagram.edges.empty());
    }
    SUBCASE("with the element, on every diagram") {
        const DiagramId second = tx.createDiagram(DiagramKind::StateMachine, machine, "E").id;
        tx.addNode(second, outer, {});
        eraseElement(tx, outer);
        CHECK(b.project.get(second).nodes.empty());
        CHECK(diagram.nodes.size() == 2);
        CHECK(b.project.find(guest));
        CHECK_FALSE(b.project.find(flow));
    }
    SUBCASE("enclosing nodes in a cycle") {
        tx.edit(d).nodes.at(frame).parent = outerView;
        eraseViews(tx, d, {frame, outerView});
        CHECK_FALSE(diagram.nodes.at(guestView).parent);
    }
    checkNoDanglingReferences(b.project);
}

TEST_CASE("the preview matches what is erased") {
    Sample s;
    const ElementId cart = s.find(K::Lifeline, "cart");
    const std::set<ElementId> preview = elementsErasedWith(s.project, {cart});
    CHECK(preview.size() == 5); // lifeline, property, message, two occurrences
    const auto before = s.project.elements().size();
    s.erase({cart});
    CHECK(s.project.elements().size() == before - preview.size());
    CHECK(elementsErasedWith(s.project, {ElementId{999999}}).empty());
}
