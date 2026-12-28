#include "core/sample.h"

#include "core/command/transaction.h"

#include <map>
#include <utility>

namespace kuml {

namespace {

ElementId primitive(const Project& project, const char* name) {
    for (const ElementId id : project.get(project.root()).children)
        if (project.get(id).kind == ElementKind::PrimitiveType && project.get(id).name == name)
            return id;
    return {};
}

} // namespace

Project makeSampleProject() {
    using K = ElementKind;
    Project project = Project::create();
    CommandStack stack;
    Transaction tx(project);
    const ElementId root = project.root();
    const ElementId string = primitive(project, "String");
    const ElementId integer = primitive(project, "Integer");
    const ElementId boolean = primitive(project, "Boolean");

    const auto attribute = [&](ElementId owner, const char* name, ElementId type, Visibility visibility) {
        Element& p = tx.create(K::Property, owner, name);
        p.visibility = visibility;
        p.as<PropertyData>().type = type;
    };
    const auto operation = [&](ElementId owner, const char* name, Visibility visibility, ElementId result) {
        Element& op = tx.create(K::Operation, owner, name);
        op.visibility = visibility;
        if (result) {
            ParameterData& r = tx.create(K::Parameter, op.id).as<ParameterData>();
            r.type = result;
            r.direction = ParameterDirection::Return;
        }
        return op.id;
    };

    // --- Class diagram ---
    const ElementId customer = tx.create(K::Class, root, "Customer").id;
    attribute(customer, "name", string, Visibility::Private);
    const ElementId order = tx.create(K::Class, root, "Order").id;
    attribute(order, "number", integer, Visibility::Private);
    const ElementId addItem = operation(order, "addItem", Visibility::Public, boolean);
    ParameterData& quantity = tx.create(K::Parameter, addItem, "quantity", 0).as<ParameterData>();
    quantity.type = integer;
    operation(order, "recalculate", Visibility::Private, {});
    const ElementId pay = operation(order, "pay", Visibility::Public, {});

    const ElementId places = tx.create(K::Association, root, "places").id;
    const ElementId customerEnd = tx.create(K::Property, places, "customer").id;
    const ElementId orderEnd = tx.create(K::Property, places, "orders").id;
    tx.edit(customerEnd).as<PropertyData>().type = customer;
    tx.edit(customerEnd).as<PropertyData>().association = places;
    PropertyData& many = tx.edit(orderEnd).as<PropertyData>();
    many.type = order;
    many.association = places;
    many.multiplicity = Multiplicity{0, std::nullopt};
    many.navigability = Navigability::Navigable;
    tx.edit(places).as<AssociationData>().memberEnds = {customerEnd, orderEnd};

    const DiagramId classes = tx.createDiagram(DiagramKind::Class, root, "Classes").id;
    const ViewId customerView = tx.addNode(classes, customer, {{60, 60}, {160, 80}}).id;
    const ViewId orderView = tx.addNode(classes, order, {{380, 160}, {240, 120}}).id;
    EdgeView& placesView = tx.addEdge(classes, places, customerView, orderView);
    placesView.bends = {{300, 100}, {300, 220}};
    placesView.labels = {{LabelRole::TargetMultiplicity, 0.95f, {-10, -18}}};

    // --- Use case diagram ---
    const ElementId actor = tx.create(K::Actor, root, "Shopper").id;
    const ElementId buy = tx.create(K::UseCase, root, "Place order").id;
    tx.edit(buy).as<UseCaseData>().subjects = {order};
    const DiagramId useCases = tx.createDiagram(DiagramKind::UseCase, root, "Use cases").id;
    tx.addNode(useCases, actor, {{60, 80}, {60, 100}});
    tx.addNode(useCases, buy, {{220, 90}, {180, 70}});

    // --- State machine of Order; the trigger is one of its operations ---
    const ElementId machine = tx.create(K::StateMachine, order, "Order lifecycle").id;
    tx.edit(machine).as<BehaviorData>().context = order;
    const ElementId region = tx.create(K::Region, machine).id;
    const ElementId initial = tx.create(K::Pseudostate, region).id;
    const ElementId open = tx.create(K::State, region, "Open").id;
    const ElementId paid = tx.create(K::State, region, "Paid").id;
    const auto transition = [&](ElementId from, ElementId to) -> TransitionData& {
        TransitionData& t = tx.create(K::Transition, region).as<TransitionData>();
        t.source = from;
        t.target = to;
        return t;
    };
    transition(initial, open);
    TransitionData& payment = transition(open, paid);
    payment.triggers = {{TriggerKind::Call, pay, {}}};
    payment.guard = "total > 0";
    const DiagramId states = tx.createDiagram(DiagramKind::StateMachine, machine, "Order lifecycle").id;
    tx.addNode(states, initial, {{40, 60}, {20, 20}});
    tx.addNode(states, open, {{120, 45}, {120, 50}});
    tx.addNode(states, paid, {{360, 45}, {120, 50}});

    // Lines for all relationships between the nodes of a diagram.
    const auto connect = [&](DiagramId diagram, auto ends) {
        std::map<ElementId, ViewId> views;
        for (const auto& [view, node] : project.get(diagram).nodes)
            views[node.element] = view;
        for (const auto& [id, element] : project.elements())
            if (const auto* line = ends(element))
                tx.addEdge(diagram, id, views.at(line->source), views.at(line->target));
    };
    connect(states, [](const Element& e) { return e.tryAs<TransitionData>(); });

    // --- Activity that elaborates the use case ---
    const ElementId activity = tx.create(K::Activity, root, "Checkout").id;
    tx.edit(activity).as<BehaviorData>() = {order, buy};
    const ElementId start = tx.create(K::InitialNode, activity).id;
    const ElementId call = tx.create(K::CallOperationAction, activity, "pay").id;
    tx.edit(call).as<ActionData>().operation = pay;
    const ElementId end = tx.create(K::ActivityFinalNode, activity).id;
    for (const auto& [from, to] : {std::pair{start, call}, std::pair{call, end}}) {
        ActivityEdgeData& flow = tx.create(K::ControlFlow, activity).as<ActivityEdgeData>();
        flow.source = from;
        flow.target = to;
    }
    const DiagramId activities = tx.createDiagram(DiagramKind::Activity, activity, "Checkout").id;
    tx.addNode(activities, start, {{100, 40}, {20, 20}});
    tx.addNode(activities, call, {{50, 100}, {120, 50}});
    tx.addNode(activities, end, {{100, 190}, {24, 24}});
    connect(activities, [](const Element& e) { return e.tryAs<ActivityEdgeData>(); });

    // --- Interaction: a customer calls Order::addItem ---
    const ElementId interaction = tx.create(K::Interaction, root, "Add item").id;
    tx.edit(interaction).as<BehaviorData>() = {order, buy};
    const auto lifeline = [&](const char* name, ElementId type) {
        const ElementId part = tx.create(K::Property, interaction, name).id;
        tx.edit(part).as<PropertyData>().type = type;
        Element& line = tx.create(K::Lifeline, interaction, name);
        line.as<LifelineData>().represents = part;
        return line.id;
    };
    const ElementId caller = lifeline("buyer", customer);
    const ElementId callee = lifeline("cart", order);
    const ElementId message = tx.create(K::Message, interaction, "addItem").id;
    const ElementId send = tx.create(K::MessageOccurrence, interaction).id;
    const ElementId receive = tx.create(K::MessageOccurrence, interaction).id;
    tx.edit(send).as<OccurrenceData>() = {caller, message};
    tx.edit(receive).as<OccurrenceData>() = {callee, message};
    MessageData& data = tx.edit(message).as<MessageData>();
    data.sendEvent = send;
    data.receiveEvent = receive;
    data.signature = addItem;
    data.arguments = {"1"};
    const DiagramId sequence = tx.createDiagram(DiagramKind::Sequence, interaction, "Add item").id;
    const ViewId callerView = tx.addNode(sequence, caller, {{60, 40}, {140, 300}}).id;
    const ViewId calleeView = tx.addNode(sequence, callee, {{300, 40}, {140, 300}}).id;
    tx.addEdge(sequence, message, callerView, calleeView);

    tx.commit(stack, "edit.create_sample");
    return project;
}

} // namespace kuml
