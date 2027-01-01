#include "core/command/model_edits.h"
#include "core/query/query.h"
#include "diagrams/sequence/editing.h"
#include "diagrams/sequence/model.h"
#include "diagrams/sequence/sequence_type.h"
#include "diagrams/sequence/tidy.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace kuml::sequence {

namespace {

using K = ElementKind;

std::string key(const char* name) { return std::string("diagram_sequence.menu.") + name; }

bool isCall(MessageSort sort) { return sort == MessageSort::SynchCall || sort == MessageSort::AsynchCall; }

std::size_t placeOf(const Project& project, ElementId id) {
    const auto& siblings = project.get(project.get(id).owner).children;
    return static_cast<std::size_t>(std::find(siblings.begin(), siblings.end(), id) - siblings.begin());
}

ViewId viewOf(const Diagram& diagram, ElementId element) {
    for (const auto& [id, node] : diagram.nodes)
        if (node.element == element)
            return id;
    return {};
}

bool setSort(Transaction& tx, DiagramId diagram, ElementId id, MessageSort sort) {
    const MessageData old = tx.project().get(id).as<MessageData>();
    if (old.sort == sort)
        return false;
    // A call names an operation, a signal message a signal.
    if (isCall(old.sort) != isCall(sort) && old.signature)
        setSignature(tx, id, {});
    tx.edit(id).as<MessageData>().sort = sort;
    if (sort != MessageSort::SynchCall) // only a synchronous call is answered
        while (const ElementId reply = replyOf(tx.project(), id))
            eraseElement(tx, reply);
    const Project& project = tx.project();
    const ElementId receive = old.receiveEvent;
    const bool runs = std::any_of(project.elements().begin(), project.elements().end(), [&](const auto& entry) {
        const auto* e = entry.second.template tryAs<ExecutionData>();
        return e && e->start == receive;
    });
    if (isCall(sort) && !runs && lifelineOf(project, old.sendEvent) && lifelineOf(project, receive))
        addExecution(tx, diagram, receive);
    return true;
}

bool addReply(Transaction& tx, DiagramId diagram, ElementId call) {
    const Project& project = tx.project();
    const MessageData m = project.get(call).as<MessageData>();
    const ElementId owner = containerOf(project, m.receiveEvent);
    if (!owner)
        return false;
    // At the end of the execution that the call started, else directly after it.
    ElementId before = m.receiveEvent;
    ElementId bar;
    for (const auto& [id, element] : project.elements())
        if (const auto* e = element.tryAs<ExecutionData>(); e && e->start == m.receiveEvent) {
            bar = id;
            if (containerOf(project, e->finish) == owner)
                before = e->finish;
        }
    const ElementId reply = tx.create(K::Message, project.get(diagram).context, project.get(call).name).id;
    const std::size_t place = placeOf(project, before) + 1;
    const auto event = [&](ElementId lifeline, std::size_t index) {
        Element& created = tx.create(K::MessageOccurrence, owner, {}, index);
        created.as<OccurrenceData>() = {lifeline, reply};
        return created.id;
    };
    const ElementId receiver = lifelineOf(project, m.receiveEvent);
    const ElementId sender = lifelineOf(project, m.sendEvent);
    const ElementId send = event(receiver, place);
    const ElementId receive = event(sender, place + 1);
    auto& data = tx.edit(reply).as<MessageData>();
    data.sort = MessageSort::Reply;
    data.sendEvent = send;
    data.receiveEvent = receive;
    data.signature = m.signature;
    data.replyTo = call;
    if (bar)
        tx.edit(bar).as<ExecutionData>().finish = send;
    tx.addEdge(diagram, reply, viewOf(project.get(diagram), receiver), viewOf(project.get(diagram), sender));
    return tidy(tx, diagram);
}

// A new fragment around a message, together with its reply and what happens in
// between.
bool enclose(Transaction& tx, DiagramId diagram, ElementId id, InteractionOperator op) {
    const Project& project = tx.project();
    const MessageData m = project.get(id).as<MessageData>();
    const ElementId first = occurrence(project, m.sendEvent) ? m.sendEvent : m.receiveEvent;
    const ElementId owner = containerOf(project, first);
    if (!owner)
        return false;
    std::size_t last = placeOf(project, first);
    std::vector<ElementId> ends{m.receiveEvent};
    if (const MessageData* reply = message(project, replyOf(project, id)))
        ends.insert(ends.end(), {reply->sendEvent, reply->receiveEvent});
    for (const ElementId end : ends)
        if (containerOf(project, end) == owner)
            last = std::max(last, placeOf(project, end));
    const std::size_t place = placeOf(project, first);
    std::vector<ElementId> content;
    for (std::size_t i = place; i <= last; ++i)
        if (const ElementId child = project.get(owner).children[i]; isTimed(project.get(child).kind))
            content.push_back(child);
    std::vector<ElementId> covered;
    for (const ElementId event : content)
        if (const ElementId line = lifelineOf(project, event);
            line && std::find(covered.begin(), covered.end(), line) == covered.end())
            covered.push_back(line);

    const ElementId fragment = tx.create(K::CombinedFragment, owner, {}, place).id;
    tx.edit(fragment).as<CombinedFragmentData>() = {op, covered};
    const ElementId operand = tx.create(K::InteractionOperand, fragment).id;
    if (hasSeveralOperands(op)) {
        Element& other = tx.create(K::InteractionOperand, fragment);
        if (op == InteractionOperator::Alt)
            other.as<OperandData>().guard = "else";
    }
    for (const ElementId element : content)
        tx.move(element, operand);
    tx.addNode(diagram, fragment, {}); // without a place: the model decides
    return tidy(tx, diagram);
}

bool setOperator(Transaction& tx, DiagramId diagram, ElementId fragment, InteractionOperator op) {
    auto& data = tx.edit(fragment).as<CombinedFragmentData>();
    if (data.interactionOperator == op)
        return false;
    data.interactionOperator = op;
    return tidy(tx, diagram);
}

bool addOperand(Transaction& tx, DiagramId diagram, ElementId fragment, ElementId after) {
    const auto place = after ? std::optional(placeOf(tx.project(), after) + 1) : std::nullopt;
    tx.create(K::InteractionOperand, fragment, {}, place);
    return tidy(tx, diagram);
}

bool moveOperand(Transaction& tx, DiagramId diagram, ElementId operand, ElementId neighbor) {
    const ElementId fragment = tx.project().get(operand).owner;
    tx.move(operand, fragment, placeOf(tx.project(), neighbor));
    if (const ViewId view = viewOf(tx.project().get(diagram), fragment))
        tx.edit(diagram).nodes.at(view).bounds.size = {}; // the model has the new order
    return tidy(tx, diagram);
}

bool dissolve(Transaction& tx, DiagramId diagram, ElementId fragment) {
    const Project& project = tx.project();
    const ElementId owner = containerOf(project, fragment);
    if (!owner)
        return false;
    std::size_t place = placeOf(project, fragment);
    for (const ElementId operand : operandsOf(project, fragment)) {
        const std::vector<ElementId> children = project.get(operand).children;
        for (const ElementId child : children)
            if (isTimed(project.get(child).kind))
                tx.move(child, owner, place++);
    }
    eraseElement(tx, fragment);
    return tidy(tx, diagram);
}

void addFragmentActions(std::vector<MenuAction>& actions, const Project& project, DiagramId diagram,
                        ElementId fragment, ElementId operand) {
    const Element* element = findKind(project, fragment, K::CombinedFragment);
    if (!element)
        return;
    const InteractionOperator current = element->as<CombinedFragmentData>().interactionOperator;
    const std::vector<ElementId> operands = operandsOf(project, fragment);
    for (const auto& [op, name] : {std::pair{InteractionOperator::Alt, "to_alt"}, std::pair{InteractionOperator::Opt, "to_opt"},
                                   std::pair{InteractionOperator::Loop, "to_loop"}, std::pair{InteractionOperator::Par, "to_par"},
                                   std::pair{InteractionOperator::Break, "to_break"}}) {
        const bool possible = hasSeveralOperands(op) || operands.size() <= 1;
        actions.push_back({key(name), [=, op = op](Transaction& tx) { return setOperator(tx, diagram, fragment, op); },
                           possible, op == current});
    }
    if (hasSeveralOperands(current))
        actions.push_back({key("add_operand"),
                           [=](Transaction& tx) { return addOperand(tx, diagram, fragment, operand); }});
    const auto it = std::find(operands.begin(), operands.end(), operand);
    if (operands.size() > 1 && it != operands.end()) {
        const ElementId above = it == operands.begin() ? ElementId{} : *(it - 1);
        const ElementId below = it + 1 == operands.end() ? ElementId{} : *(it + 1);
        actions.push_back({key("operand_up"), [=](Transaction& tx) { return moveOperand(tx, diagram, operand, above); },
                           static_cast<bool>(above)});
        actions.push_back({key("operand_down"), [=](Transaction& tx) { return moveOperand(tx, diagram, operand, below); },
                           static_cast<bool>(below)});
    }
    actions.push_back({key("dissolve"), [=](Transaction& tx) { return dissolve(tx, diagram, fragment); }});
}

void addMessageActions(std::vector<MenuAction>& actions, const Project& project, DiagramId diagram, ElementId id) {
    const MessageData& m = project.get(id).as<MessageData>();
    // The operations or signals it may name. Their text is no key, so it is
    // shown as it is in every language.
    std::vector<ElementId> choices = operationsFor(project, m);
    if (m.sort == MessageSort::AsynchSignal)
        for (const auto& [other, element] : project.elements())
            if (element.kind == K::Signal && !element.name.empty())
                choices.push_back(other);
    for (const ElementId choice : choices)
        actions.push_back({toUmlText(project, choice),
                           [=](Transaction& tx) {
                               if (tx.project().get(id).as<MessageData>().signature == choice)
                                   return false;
                               setSignature(tx, id, choice);
                               return tidy(tx, diagram);
                           },
                           true, m.signature == choice});
    if (isCall(m.sort) || m.sort == MessageSort::AsynchSignal) {
        for (const auto& [sort, name] : {std::pair{MessageSort::SynchCall, "to_sync"}, std::pair{MessageSort::AsynchCall, "to_async"},
                                         std::pair{MessageSort::AsynchSignal, "to_signal"}})
            actions.push_back({key(name),
                               [=, sort = sort](Transaction& tx) { return setSort(tx, diagram, id, sort) && tidy(tx, diagram); },
                               true, m.sort == sort});
        const bool complete = lifelineOf(project, m.sendEvent) && lifelineOf(project, m.receiveEvent);
        if (m.sort == MessageSort::SynchCall && complete)
            actions.push_back({key("add_reply"), [=](Transaction& tx) { return addReply(tx, diagram, id); },
                               !replyOf(project, id)});
    }
    if (m.sort != MessageSort::Reply)
        for (const auto& [op, name] : {std::pair{InteractionOperator::Alt, "in_alt"}, std::pair{InteractionOperator::Opt, "in_opt"},
                                       std::pair{InteractionOperator::Loop, "in_loop"}})
            actions.push_back({key(name), [=, op = op](Transaction& tx) { return enclose(tx, diagram, id, op); }});
}

} // namespace

std::vector<MenuAction> SequenceDiagramType::menuActions(const Project& project, const Diagram& diagram,
                                                         ViewId view) const {
    std::vector<MenuAction> actions;
    if (!findKind(project, diagram.context, K::Interaction))
        return actions;
    const DiagramId id = diagram.id;
    ElementId target;
    if (const auto node = diagram.nodes.find(view); node != diagram.nodes.end())
        target = node->second.element;
    else if (const auto edge = diagram.edges.find(view); edge != diagram.edges.end())
        target = edge->second.element;
    const Element* element = project.find(target);
    if (!element)
        return actions;
    switch (element->kind) {
    case K::Message:
        addMessageActions(actions, project, id, target);
        break;
    case K::CombinedFragment:
        addFragmentActions(actions, project, id, target, {});
        break;
    case K::InteractionOperand:
        addFragmentActions(actions, project, id, element->owner, target);
        break;
    case K::InteractionUse:
        for (const auto& [other, candidate] : project.elements())
            if (candidate.kind == K::Interaction && other != diagram.context && !candidate.name.empty())
                actions.push_back({candidate.name,
                                   [=, other = other](Transaction& tx) {
                                       auto& data = tx.edit(target).as<InteractionUseData>();
                                       data.refersTo = other;
                                       return tidy(tx, id);
                                   },
                                   true, element->as<InteractionUseData>().refersTo == other});
        break;
    default:
        break;
    }
    actions.push_back({key("compact"), [=](Transaction& tx) { return tidy(tx, id, TidyMode::Model); }});
    return actions;
}

} // namespace kuml::sequence
