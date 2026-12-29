// Use cases (clause 18), state machines (14), activities (15, 16) and
// interactions (17).

#include "io/xmi/xmi_codec.h"
#include "io/xmi/xmi_support.h"

#include <algorithm>
#include <charconv>

namespace kuml::xmi {

namespace {

using K = ElementKind;

bool anyKind(ElementKind) { return true; }
bool isProperty(ElementKind kind) { return kind == K::Property; }
bool isOperation(ElementKind kind) { return kind == K::Operation; }
bool isSignature(ElementKind kind) { return kind == K::Operation || kind == K::Signal; }
bool isSignal(ElementKind kind) { return kind == K::Signal; }
bool isParameter(ElementKind kind) { return kind == K::Parameter; }
bool isUseCase(ElementKind kind) { return kind == K::UseCase; }
bool isExtensionPoint(ElementKind kind) { return kind == K::ExtensionPoint; }
bool isStateMachine(ElementKind kind) { return kind == K::StateMachine; }
bool isInteraction(ElementKind kind) { return kind == K::Interaction; }
bool isLifeline(ElementKind kind) { return kind == K::Lifeline; }
bool isMessage(ElementKind kind) { return kind == K::Message; }
bool isPartition(ElementKind kind) { return kind == K::ActivityPartition; }
bool isOccurrence(ElementKind kind) { return kind == K::MessageOccurrence || kind == K::DestructionOccurrence; }
bool isVertex(ElementKind kind) { return kind == K::State || kind == K::FinalState || kind == K::Pseudostate; }
bool isActivityNode(ElementKind kind) { return kind >= K::Action && kind <= K::JoinNode; }

void writeNothing(Output&, const Element&, pugi::xml_node) {}
void readNothing(Input&, Element&) {}

constexpr const char* kPseudostates[] = {"initial", "deepHistory", "shallowHistory", "join",      "fork",
                                         "junction", "choice",     "entryPoint",     "exitPoint", "terminate"};
constexpr const char* kTriggers[] = {"CallEvent", "SignalEvent", "ChangeEvent", "TimeEvent", "AnyReceiveEvent"};
constexpr const char* kTransitions[] = {"external", "internal", "local"};
constexpr const char* kSorts[] = {"synchCall",     "asynchCall",    "asynchSignal",
                                  "createMessage", "deleteMessage", "reply"};
constexpr const char* kOperators[] = {"alt", "opt", "loop", "par", "break"};

template <class Enum, std::size_t N>
void readChoice(Input& in, const char* name, const char* const (&names)[N], Enum& target) {
    const std::optional<std::string> text = in.text(name);
    if (!text)
        return;
    const auto it = std::ranges::find(names, *text);
    if (it != std::end(names))
        target = static_cast<Enum>(it - std::begin(names));
    else
        in.invalid(name, *text);
}

// --- Parts that are XML elements of their own ------------------------------------

pugi::xml_node part(Output& out, pugi::xml_node node, const char* role, const char* umlType) {
    pugi::xml_node child = node.append_child(role);
    child.append_attribute("xmi:type") = (std::string("uml:") + umlType).c_str();
    child.append_attribute("xmi:id") = out.partId(role).c_str();
    return child;
}

void writeBody(Output& out, pugi::xml_node node, const std::string& body) { out.text(node, "body", body); }

// An opaque behaviour as text: entry, effect and the like.
void writeBehavior(Output& out, pugi::xml_node node, const char* role, const std::string& body) {
    if (!body.empty())
        writeBody(out, part(out, node, role, "OpaqueBehavior"), body);
}

// The attribute "body", or the body elements as lines.
std::optional<std::string> bodyOf(Input& in, pugi::xml_node node) {
    if (const pugi::xml_attribute body = node.attribute("body"))
        return in.clean(body.value());
    std::optional<std::string> result;
    for (const pugi::xml_node line : node.children("body"))
        result = (result ? *result + '\n' : "") + in.clean(line.child_value());
    return result;
}

std::string readBehavior(Input& in, const char* role) {
    const pugi::xml_node child = in.node().child(role);
    if (!child || in.typeOf(child) != "OpaqueBehavior")
        return {};
    const std::optional<std::string> body = bodyOf(in, child);
    if (!body)
        return {}; // left over, therefore reported
    if (const char* name = child.attribute("name").value(); *name)
        in.warn(message("import.property_lost",
                        {{"name", in.clean(name)}, {"property", std::string(role) + ".name"}, {"value", in.clean(name)}}));
    in.consume(child);
    return *body;
}

// The specification of a constraint.
std::string constraintText(Input& in, pugi::xml_node constraint) {
    return in.valueOf(constraint.child("specification")).value_or("");
}

void writeConstraint(Output& out, pugi::xml_node constraint, const std::string& text) {
    out.value(constraint, "specification", "LiteralString", text);
}

// --- Use cases -----------------------------------------------------------------

void writeClassifier(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<ClassifierData>();
    out.flag(node, "isAbstract", data.isAbstract);
    out.flag(node, out.dialect().finalClassifierAttribute(), data.isLeaf);
}

void readClassifier(Input& in, Element& element) {
    auto& data = element.as<ClassifierData>();
    data.isAbstract = in.flag("isAbstract");
    data.isLeaf = in.flag("isLeaf");
}

void writeUseCase(Output& out, const Element& element, pugi::xml_node node) {
    out.references(node, "subject", element.as<UseCaseData>().subjects);
}

void readUseCase(Input& in, Element& element) {
    element.as<UseCaseData>().subjects = in.references("subject", isClassifier);
}

void writeInclude(Output& out, const Element& element, pugi::xml_node node) {
    out.reference(node, "addition", element.as<RelationshipData>().target);
}

void readInclude(Input& in, Element& element) {
    auto& data = element.as<RelationshipData>();
    data.source = element.owner;
    data.target = in.reference("addition", isUseCase);
}

void writeExtend(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<ExtendData>();
    out.reference(node, "extendedCase", data.target);
    out.references(node, "extensionLocation", data.extensionPoints);
    if (!data.condition.empty())
        writeConstraint(out, part(out, node, "condition", "Constraint"), data.condition);
}

void readExtend(Input& in, Element& element) {
    auto& data = element.as<ExtendData>();
    data.source = element.owner;
    data.target = in.reference("extendedCase", isUseCase);
    data.extensionPoints = in.references("extensionLocation", isExtensionPoint);
    if (const pugi::xml_node condition = in.node().child("condition")) {
        data.condition = constraintText(in, condition);
        in.consume(condition);
    }
}

// --- Behaviors -----------------------------------------------------------------

// UML derives the context from the owner.
ElementId impliedContext(const Project& project, const Element& behavior) {
    const Element* owner = project.find(behavior.owner);
    const bool classifier = owner && (owner->kind == K::Class || owner->kind == K::Interface ||
                                      owner->kind == K::Actor || owner->kind == K::UseCase);
    return classifier ? owner->id : ElementId{};
}

void writeBehaviorData(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<BehaviorData>();
    if (data.context != impliedContext(out.project(), element))
        out.annotate(key::context, data.context ? out.idOf(data.context, "context") : std::string());
    if (!data.specifies)
        return;
    const Element* specified = out.project().find(data.specifies);
    if (specified && specified->kind == K::Operation)
        out.reference(node, "specification", data.specifies);
    else if (std::string id = out.idOf(data.specifies, "specifies"); !id.empty())
        out.annotate(key::specifies, std::move(id));
}

void readBehaviorData(Input& in, Element& element) {
    auto& data = element.as<BehaviorData>();
    if (const auto context = in.annotation(key::context)) {
        if (!context->empty())
            data.context = in.referenceById(*context, key::context, isClassifier);
    } else {
        const K owner = in.element(element.owner).kind;
        if (owner == K::Class || owner == K::Interface || owner == K::Actor || owner == K::UseCase)
            data.context = element.owner;
    }
    data.specifies = in.reference("specification", isOperation);
    if (const auto specifies = in.annotation(key::specifies))
        data.specifies = in.referenceById(*specifies, key::specifies, anyKind);
}

// --- State machines --------------------------------------------------------------

void writeStateMachine(Output& out, const Element& element, pugi::xml_node node) {
    writeBehaviorData(out, element, node);
    const auto regions = std::ranges::count_if(element.children, [&](ElementId id) {
        const Element* child = out.project().find(id);
        return child && child->kind == K::Region;
    });
    if (regions > 1)
        out.warn(message("export.modelio_regions", {{"name", element.name}}));
}

void writeState(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<StateData>();
    out.reference(node, "submachine", data.submachine);
    writeBehavior(out, node, "entry", data.entry);
    writeBehavior(out, node, "doActivity", data.doActivity);
    writeBehavior(out, node, "exit", data.exit);
}

void readState(Input& in, Element& element) {
    auto& data = element.as<StateData>();
    data.submachine = in.reference("submachine", isStateMachine);
    data.entry = readBehavior(in, "entry");
    data.doActivity = readBehavior(in, "doActivity");
    data.exit = readBehavior(in, "exit");
}

void writePseudostate(Output& out, const Element& element, pugi::xml_node node) {
    const PseudostateKind kind = element.as<PseudostateData>().kind;
    if (kind != PseudostateKind::Initial)
        out.text(node, "kind", kPseudostates[static_cast<std::size_t>(kind)]);
}

void readPseudostate(Input& in, Element& element) {
    readChoice(in, "kind", kPseudostates, element.as<PseudostateData>().kind);
}

// The event of one trigger. UML keeps events next to the model (13.3).
void writeTrigger(Output& out, pugi::xml_node node, const Trigger& trigger) {
    const std::string id = out.partId("event");
    pugi::xml_node event = out.packaged(kTriggers[static_cast<std::size_t>(trigger.kind)], id);
    pugi::xml_node link = part(out, node, "trigger", "Trigger");
    link.append_attribute("event") = id.c_str();

    bool eventStored = !trigger.event;
    bool expressionStored = trigger.expression.empty();
    const auto value = [&](pugi::xml_node owner, const char* role) {
        out.value(owner, role, "LiteralString", trigger.expression);
        expressionStored = true;
    };
    const auto target = out.project().find(trigger.event);
    if (trigger.kind == TriggerKind::Call && target && target->kind == K::Operation) {
        out.reference(event, "operation", trigger.event);
        eventStored = true;
    } else if (trigger.kind == TriggerKind::Signal && target && target->kind == K::Signal) {
        out.reference(event, "signal", trigger.event);
        eventStored = true;
    } else if (trigger.kind == TriggerKind::Change) {
        value(event, "changeExpression");
    } else if (trigger.kind == TriggerKind::Time) {
        event.append_attribute("isRelative") = "true"; // "after (...)"
        value(part(out, event, "when", "TimeExpression"), "expr");
    }

    Annotation own;
    if (!eventStored)
        if (std::string eventId = out.idOf(trigger.event, "event"); !eventId.empty())
            own.emplace_back(key::event, std::move(eventId));
    if (!expressionStored)
        own.emplace_back(key::expression, cleanText(trigger.expression));
    if (!own.empty())
        out.dialect().writeAnnotation(link, out.partId("kuml"), own);
}

std::optional<Trigger> readTrigger(Input& in, pugi::xml_node node) {
    const pugi::xml_node event = in.nodeWithId(in.linkOf(node, "event"));
    const auto kind = std::ranges::find(kTriggers, event ? in.typeOf(event) : std::string());
    if (kind == std::end(kTriggers))
        return std::nullopt;
    Trigger trigger;
    trigger.kind = static_cast<TriggerKind>(kind - std::begin(kTriggers));
    in.consume(event);
    const auto target = [&](const char* feature, KindFilter allowed) {
        const std::string id = in.linkOf(event, feature);
        if (!id.empty())
            trigger.event = in.referenceById(id, feature, allowed);
    };
    if (trigger.kind == TriggerKind::Call)
        target("operation", isOperation);
    else if (trigger.kind == TriggerKind::Signal)
        target("signal", isSignal);
    else if (trigger.kind == TriggerKind::Change)
        trigger.expression = in.valueOf(event.child("changeExpression")).value_or("");
    else if (trigger.kind == TriggerKind::Time)
        trigger.expression = in.valueOf(event.child("when").child("expr")).value_or("");

    const auto own = XmiDialect::readAnnotations(node).own;
    if (const auto it = own.find(key::event); it != own.end())
        trigger.event = in.referenceById(it->second, key::event, anyKind);
    if (const auto it = own.find(key::expression); it != own.end())
        trigger.expression = in.clean(it->second);
    return trigger;
}

void writeTransition(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<TransitionData>();
    out.reference(node, "source", data.source);
    out.reference(node, "target", data.target);
    if (data.kind != TransitionKind::External)
        out.text(node, "kind", kTransitions[static_cast<std::size_t>(data.kind)]);
    for (const Trigger& trigger : data.triggers)
        writeTrigger(out, node, trigger);
    if (data.triggers.size() > 1)
        out.warn(message("export.modelio_triggers", {{"name", element.name}}));
    if (!data.guard.empty()) {
        pugi::xml_node rule = part(out, node, "ownedRule", "Constraint");
        out.text(node, "guard", rule.attribute("xmi:id").value());
        writeConstraint(out, rule, data.guard);
    }
    writeBehavior(out, node, "effect", data.effect);
}

void readTransition(Input& in, Element& element) {
    auto& data = element.as<TransitionData>();
    data.source = in.reference("source", isVertex);
    data.target = in.reference("target", isVertex);
    readChoice(in, "kind", kTransitions, data.kind);
    for (const pugi::xml_node node : in.node().children("trigger")) {
        if (const std::optional<Trigger> trigger = readTrigger(in, node)) {
            data.triggers.push_back(*trigger);
            in.consume(node);
        } else {
            in.report(node);
        }
    }
    // A rule of the transition that guard points to, or a guard element.
    pugi::xml_node guard = in.node().child("guard");
    if (const std::optional<std::string> id = in.text("guard"); id && !guard) {
        guard = in.nodeWithId(*id);
        if (!guard)
            in.invalid("guard", *id);
    }
    if (guard) {
        data.guard = constraintText(in, guard);
        in.consume(guard);
    }
    data.effect = readBehavior(in, "effect");
}

// --- Activities ----------------------------------------------------------------

void writeActivity(Output& out, const Element& element, pugi::xml_node node) {
    writeBehaviorData(out, element, node);
    std::vector<ElementId> partitions;
    for (const ElementId id : element.children)
        if (const Element* child = out.project().find(id); child && child->kind == K::ActivityPartition)
            partitions.push_back(id);
    out.references(node, "partition", partitions);
}

// What all activity nodes have in common.
void writeNode(Output& out, const Element& element, pugi::xml_node node) {
    out.references(node, "inPartition", out.partitionsOf(element.id));
}

// Some files say on the node only which partition it is in.
void completeNode(Input& in, Element& element) {
    for (const ElementId id : in.references("inPartition", isPartition)) {
        std::vector<ElementId>& nodes = in.element(id).as<PartitionData>().nodes;
        if (std::ranges::find(nodes, element.id) == nodes.end())
            nodes.push_back(element.id);
    }
}

void writeAction(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<ActionData>();
    writeNode(out, element, node);
    const bool call = element.kind == K::CallOperationAction;
    if (call)
        out.reference(node, "operation", data.operation);
    else if (data.operation)
        if (std::string id = out.idOf(data.operation, "operation"); !id.empty())
            out.annotate(key::operation, std::move(id));
    if (data.body.empty())
        return;
    if (call)
        out.annotate(key::body, data.body);
    else
        writeBody(out, node, data.body);
}

void readAction(Input& in, Element& element) {
    auto& data = element.as<ActionData>();
    if (element.kind == K::CallOperationAction) {
        data.operation = in.reference("operation", isOperation);
        data.body = in.annotation(key::body).value_or("");
        return;
    }
    in.use("body");
    data.body = bodyOf(in, in.node()).value_or("");
    if (const auto operation = in.annotation(key::operation))
        data.operation = in.referenceById(*operation, key::operation, anyKind);
}

void writeObjectNode(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<ObjectNodeData>();
    writeNode(out, element, node);
    out.reference(node, "type", data.type);
    if (element.kind == K::ActivityParameterNode)
        out.reference(node, "parameter", data.parameter);
    else if (data.parameter)
        if (std::string id = out.idOf(data.parameter, "parameter"); !id.empty())
            out.annotate(key::parameter, std::move(id));
}

void readObjectNode(Input& in, Element& element) {
    auto& data = element.as<ObjectNodeData>();
    data.type = in.reference("type", isClassifier);
    if (element.kind == K::ActivityParameterNode)
        data.parameter = in.reference("parameter", isParameter);
    else if (const auto parameter = in.annotation(key::parameter))
        data.parameter = in.referenceById(*parameter, key::parameter, anyKind);
}

void writePartition(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<PartitionData>();
    out.reference(node, "represents", data.represents);
    out.references(node, "node", data.nodes);
}

void readPartition(Input& in, Element& element) {
    auto& data = element.as<PartitionData>();
    data.represents = in.reference("represents", anyKind);
    data.nodes = in.references("node", isActivityNode);
}

void writeFlow(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<ActivityEdgeData>();
    out.reference(node, "source", data.source);
    out.reference(node, "target", data.target);
    if (!data.guard.empty())
        out.value(node, "guard", "LiteralString", data.guard);
    if (!data.weight.empty())
        out.value(node, "weight", "LiteralString", data.weight);
}

void readFlow(Input& in, Element& element) {
    auto& data = element.as<ActivityEdgeData>();
    data.source = in.reference("source", isActivityNode);
    data.target = in.reference("target", isActivityNode);
    data.guard = in.value("guard").value_or("");
    data.weight = in.value("weight").value_or("");
}

// --- Interactions --------------------------------------------------------------

void writeLifeline(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<LifelineData>();
    out.reference(node, "represents", data.represents);
    if (!data.selector.empty())
        out.value(node, "selector", "LiteralString", data.selector);
}

void readLifeline(Input& in, Element& element) {
    auto& data = element.as<LifelineData>();
    data.represents = in.reference("represents", isProperty);
    data.selector = in.value("selector").value_or("");
}

// Some files say on the lifeline only what covers it.
void completeLifeline(Input& in, Element& element) {
    const auto fragment = [](ElementKind kind) { return kind >= K::MessageOccurrence && kind <= K::InteractionUse; };
    for (const ElementId id : in.references("coveredBy", fragment)) {
        Element& other = in.element(id);
        const auto add = [&](std::vector<ElementId>& covered) {
            if (std::ranges::find(covered, element.id) == covered.end())
                covered.push_back(element.id);
        };
        if (auto* combined = std::get_if<CombinedFragmentData>(&other.data))
            add(combined->covered);
        else if (auto* use = std::get_if<InteractionUseData>(&other.data))
            add(use->covered);
        else if (auto* occurrence = std::get_if<OccurrenceData>(&other.data); occurrence && !occurrence->covered)
            occurrence->covered = element.id;
        else if (auto* execution = std::get_if<ExecutionData>(&other.data); execution && !execution->covered)
            execution->covered = element.id;
    }
}

void writeMessage(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<MessageData>();
    if (data.sort != MessageSort::SynchCall)
        out.text(node, "messageSort", kSorts[static_cast<std::size_t>(data.sort)]);
    out.reference(node, "sendEvent", data.sendEvent);
    out.reference(node, "receiveEvent", data.receiveEvent);
    out.reference(node, "signature", data.signature);
    if (data.replyTo)
        if (std::string id = out.idOf(data.replyTo, "replyTo"); !id.empty())
            out.annotate(key::replyTo, std::move(id));
    for (const std::string& argument : data.arguments)
        out.value(node, "argument", "LiteralString", argument);

    if (!data.sendEvent || !data.receiveEvent)
        out.warn(message("export.modelio_lost_message", {{"name", element.name}}));
    const Element* signature = out.project().find(data.signature);
    if (signature && signature->kind == K::Operation && data.sort != MessageSort::SynchCall &&
        data.sort != MessageSort::Reply)
        out.warn(message("export.modelio_operation", {{"name", element.name}}));
}

void readMessage(Input& in, Element& element) {
    auto& data = element.as<MessageData>();
    readChoice(in, "messageSort", kSorts, data.sort);
    data.sendEvent = in.reference("sendEvent", isOccurrence);
    data.receiveEvent = in.reference("receiveEvent", isOccurrence);
    data.signature = in.reference("signature", isSignature);
    if (const auto replyTo = in.annotation(key::replyTo))
        data.replyTo = in.referenceById(*replyTo, key::replyTo, isMessage);
    for (const pugi::xml_node argument : in.node().children("argument")) {
        if (const std::optional<std::string> value = in.valueOf(argument))
            data.arguments.push_back(*value);
        else
            in.report(argument);
    }
}

void writeOccurrence(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<OccurrenceData>();
    out.reference(node, "covered", data.covered);
    out.reference(node, "message", data.message);
}

void readOccurrence(Input& in, Element& element) {
    auto& data = element.as<OccurrenceData>();
    data.covered = in.reference("covered", isLifeline);
    data.message = in.reference("message", isMessage);
}

void writeExecution(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<ExecutionData>();
    out.reference(node, "covered", data.covered);
    out.reference(node, "start", data.start);
    out.reference(node, "finish", data.finish);
}

void readExecution(Input& in, Element& element) {
    auto& data = element.as<ExecutionData>();
    data.covered = in.reference("covered", isLifeline);
    data.start = in.reference("start", isOccurrence);
    data.finish = in.reference("finish", isOccurrence);
}

void writeFragment(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<CombinedFragmentData>();
    out.text(node, "interactionOperator", kOperators[static_cast<std::size_t>(data.interactionOperator)]);
    out.references(node, "covered", data.covered);
}

void readFragment(Input& in, Element& element) {
    auto& data = element.as<CombinedFragmentData>();
    // Without the attribute UML means "seq", which we do not have.
    if (!in.node().attribute("interactionOperator") && !in.node().child("interactionOperator"))
        in.invalid("interactionOperator", "seq");
    readChoice(in, "interactionOperator", kOperators, data.interactionOperator);
    data.covered = in.references("covered", isLifeline);
}

void writeOperand(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<OperandData>();
    if (data.guard.empty() && data.minInt.empty() && data.maxInt.empty())
        return;
    pugi::xml_node guard = part(out, node, "guard", "InteractionConstraint");
    if (!data.guard.empty())
        writeConstraint(out, guard, data.guard);
    if (!data.minInt.empty())
        out.value(guard, "minint", "LiteralString", data.minInt);
    if (!data.maxInt.empty())
        out.value(guard, "maxint", "LiteralString", data.maxInt);
}

void readOperand(Input& in, Element& element) {
    auto& data = element.as<OperandData>();
    const pugi::xml_node guard = in.node().child("guard");
    if (!guard)
        return;
    data.guard = constraintText(in, guard);
    data.minInt = in.valueOf(guard.child("minint")).value_or("");
    data.maxInt = in.valueOf(guard.child("maxint")).value_or("");
    in.consume(guard);
}

void writeUse(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<InteractionUseData>();
    out.reference(node, "refersTo", data.refersTo);
    out.references(node, "covered", data.covered);
}

void readUse(Input& in, Element& element) {
    auto& data = element.as<InteractionUseData>();
    data.refersTo = in.reference("refersTo", isInteraction);
    data.covered = in.references("covered", isLifeline);
}

constexpr Codec kCodecs[] = {
    {K::Actor, "Actor", writeClassifier, readClassifier},
    {K::UseCase, "UseCase", writeUseCase, readUseCase},
    {K::ExtensionPoint, "ExtensionPoint", writeNothing, readNothing},
    {K::Include, "Include", writeInclude, readInclude},
    {K::Extend, "Extend", writeExtend, readExtend},
    {K::StateMachine, "StateMachine", writeStateMachine, readBehaviorData},
    {K::Region, "Region", writeNothing, readNothing},
    {K::State, "State", writeState, readState},
    {K::FinalState, "FinalState", writeNothing, readNothing},
    {K::Pseudostate, "Pseudostate", writePseudostate, readPseudostate},
    {K::Transition, "Transition", writeTransition, readTransition},
    {K::Activity, "Activity", writeActivity, readBehaviorData},
    {K::Action, "OpaqueAction", writeAction, readAction, completeNode},
    {K::CallOperationAction, "CallOperationAction", writeAction, readAction, completeNode},
    {K::ObjectNode, "CentralBufferNode", writeObjectNode, readObjectNode, completeNode},
    {K::ActivityParameterNode, "ActivityParameterNode", writeObjectNode, readObjectNode, completeNode},
    {K::InitialNode, "InitialNode", writeNode, readNothing, completeNode},
    {K::ActivityFinalNode, "ActivityFinalNode", writeNode, readNothing, completeNode},
    {K::FlowFinalNode, "FlowFinalNode", writeNode, readNothing, completeNode},
    {K::DecisionNode, "DecisionNode", writeNode, readNothing, completeNode},
    {K::MergeNode, "MergeNode", writeNode, readNothing, completeNode},
    {K::ForkNode, "ForkNode", writeNode, readNothing, completeNode},
    {K::JoinNode, "JoinNode", writeNode, readNothing, completeNode},
    {K::ActivityPartition, "ActivityPartition", writePartition, readPartition},
    {K::ControlFlow, "ControlFlow", writeFlow, readFlow},
    {K::ObjectFlow, "ObjectFlow", writeFlow, readFlow},
    {K::Interaction, "Interaction", writeBehaviorData, readBehaviorData},
    {K::Lifeline, "Lifeline", writeLifeline, readLifeline, completeLifeline},
    {K::Message, "Message", writeMessage, readMessage},
    {K::MessageOccurrence, "MessageOccurrenceSpecification", writeOccurrence, readOccurrence},
    {K::ExecutionSpecification, "BehaviorExecutionSpecification", writeExecution, readExecution},
    {K::DestructionOccurrence, "DestructionOccurrenceSpecification", writeOccurrence, readOccurrence},
    {K::CombinedFragment, "CombinedFragment", writeFragment, readFragment},
    {K::InteractionOperand, "InteractionOperand", writeOperand, readOperand},
    {K::InteractionUse, "InteractionUse", writeUse, readUse},
};

} // namespace

std::span<const Codec> behaviorCodecs() { return kCodecs; }

} // namespace kuml::xmi
