#include "core/query/hierarchy.h"
#include "core/query/query.h"
#include "validate/rule.h"
#include "validate/rules/sequence/arguments.h"
#include "validate/rules/sequence/interactions.h"

#include <algorithm>
#include <map>
#include <string>
#include <utility>

namespace kuml {

namespace {

using K = ElementKind;
using Args = std::vector<std::pair<std::string, std::string>>;

std::string label(const Project& project, ElementId id) {
    std::string text = toUmlText(project, id);
    return text.empty() ? "#" + std::to_string(id.value) : text;
}

std::string nameOf(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element && !element->name.empty() ? element->name : "#" + std::to_string(id.value);
}

const Element* findKind(const Project& project, ElementId id, K kind) {
    const Element* element = project.find(id);
    return element && element->kind == kind ? element : nullptr;
}

const OccurrenceData* occurrence(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element ? element->tryAs<OccurrenceData>() : nullptr;
}

ElementId lifelineOf(const Project& project, ElementId event) {
    const OccurrenceData* data = occurrence(project, event);
    return data && findKind(project, data->covered, K::Lifeline) ? data->covered : ElementId{};
}

bool isCall(const MessageData& m) { return m.sort == MessageSort::SynchCall || m.sort == MessageSort::AsynchCall; }

// The fixes run later, possibly after other changes. Each one looks again and
// does nothing if the problem is gone.
const MessageData* messageOf(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element ? element->tryAs<MessageData>() : nullptr;
}

// After a change of the time order: the diagrams place the message anew.
void forgetPosition(Transaction& tx, ElementId element) {
    std::vector<std::pair<DiagramId, ViewId>> edges, nodes;
    for (const auto& [id, diagram] : tx.project().diagrams()) {
        if (diagram.kind != DiagramKind::Sequence)
            continue;
        for (const auto& [view, edge] : diagram.edges)
            if (edge.element == element)
                edges.emplace_back(id, view);
        for (const auto& [view, node] : diagram.nodes)
            if (node.element == element)
                nodes.emplace_back(id, view);
    }
    for (const auto& [diagram, view] : edges)
        tx.edit(diagram).edges.at(view).bends.clear();
    for (const auto& [diagram, view] : nodes)
        tx.edit(diagram).nodes.at(view).bounds.size = {};
}

void receiveAfterSending(Transaction& tx, ElementId id) {
    const Project& project = tx.project();
    const MessageData* m = messageOf(project, id);
    if (!m || !occurrence(project, m->sendEvent) || !occurrence(project, m->receiveEvent) || m->sendEvent == m->receiveEvent)
        return;
    const ElementId send = m->sendEvent;
    const ElementId receive = m->receiveEvent;
    const ElementId owner = project.get(send).owner;
    if (project.get(receive).owner == owner && Timelines(project).isBefore(send, receive))
        return;
    std::vector<ElementId> siblings = project.get(owner).children;
    siblings.erase(std::remove(siblings.begin(), siblings.end(), receive), siblings.end());
    const auto place = std::find(siblings.begin(), siblings.end(), send) - siblings.begin() + 1;
    tx.move(receive, owner, static_cast<std::size_t>(place));
    forgetPosition(tx, id);
}

class SequenceRule : public Rule {
public:
    SequenceRule(int number, std::string reference)
        : id_("SEQ-0" + std::to_string(number)), reference_(std::move(reference)) {}
    std::string id() const override { return id_; }
    std::string titleKey() const override { return "rule_sequence." + id_ + ".title"; }
    std::string reference() const override { return reference_; }
    Severity defaultSeverity() const override { return Severity::Error; }

protected:
    Diagnostic report(const char* key, Args args, std::vector<ElementId> elements) const {
        Diagnostic d;
        d.ruleId = id_;
        d.messageKey = "rule_sequence." + id_ + "." + key;
        d.args = std::move(args);
        d.elements = std::move(elements);
        return d;
    }

private:
    std::string id_;
    std::string reference_;
};

template <class Visit> void forEachMessage(const Project& project, Visit&& visit) {
    for (const auto& [id, value] : project.elements()) {
        const Element& element = value; // GCC 12 does not know the type of `value` in a template
        if (const auto* data = element.tryAs<MessageData>())
            visit(element, *data);
    }
}

class LifelineHasClass : public SequenceRule {
public:
    LifelineHasClass() : SequenceRule(1, {}) {}

    // No fix: the class is up to the user.
    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        for (const auto& [id, element] : project.elements())
            if (element.kind == K::Lifeline && !lifelineClass(project, id))
                out.push_back(report("message", {{"lifeline", label(project, id)}}, {id}));
    }
};

class OperationIsAccessible : public SequenceRule {
public:
    OperationIsAccessible() : SequenceRule(2, "7.8.24") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        std::map<std::pair<ElementId, ElementId>, std::vector<ElementId>> known; // many messages, few classes
        forEachMessage(project, [&](const Element& element, const MessageData& m) {
            const Element* operation = findKind(project, m.signature, K::Operation);
            const ElementId receiver = lifelineClass(project, lifelineOf(project, m.receiveEvent));
            const ElementId sendingLine = lifelineOf(project, m.sendEvent);
            const ElementId sender = lifelineClass(project, sendingLine);
            // Without a class there is nothing to compare; that is SEQ-01.
            if (!isCall(m) || !operation || !receiver || (sendingLine && !sender))
                return;
            const auto [it, isNew] = known.try_emplace({sender, receiver});
            if (isNew)
                it->second = accessibleOperations(project, sender, receiver);
            if (std::find(it->second.begin(), it->second.end(), operation->id) != it->second.end())
                return;
            Args args{{"operation", nameOf(project, operation->id)}, {"class", nameOf(project, receiver)}};
            if (sender)
                args.emplace_back("caller", nameOf(project, sender));
            Diagnostic d = report(sender ? "message" : "unknown_caller", std::move(args), {element.id, operation->id});
            d.fix = [id = element.id, wrong = operation->id](Transaction& tx) { removeOperation(tx, id, wrong); };
            out.push_back(std::move(d));
        });
    }

private:
    // The name stays as text. The replies lose the operation, too.
    static void removeOperation(Transaction& tx, ElementId id, ElementId operation) {
        std::vector<ElementId> messages;
        forEachMessage(tx.project(), [&](const Element& element, const MessageData& m) {
            if (m.signature == operation && (element.id == id || (m.sort == MessageSort::Reply && m.replyTo == id)))
                messages.push_back(element.id);
        });
        for (const ElementId message : messages)
            tx.edit(message).as<MessageData>().signature = {};
    }
};

class SignatureFitsMessage : public SequenceRule {
public:
    SignatureFitsMessage() : SequenceRule(3, "17.12.18.7") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        forEachMessage(project, [&](const Element& element, const MessageData& m) {
            const ElementId id = element.id;
            const Element* call = m.sort == MessageSort::Reply ? project.find(m.replyTo) : nullptr;
            const MessageData* answered = call ? call->tryAs<MessageData>() : nullptr;
            const Element* signature = project.find(m.signature);
            if (answered && answered->signature != m.signature && (signature || project.find(answered->signature))) {
                Diagnostic d = report("reply", {{"message", label(project, id)}}, {id, call->id});
                d.fix = [id](Transaction& tx) { copySignature(tx, id); };
                out.push_back(std::move(d));
                return;
            }
            if (!signature)
                return;
            if (!fits(m.sort, signature->kind)) {
                Diagnostic d = report("kind", {{"message", label(project, id)}, {"signature", nameOf(project, signature->id)}},
                                      {id, signature->id});
                // A create or delete message loses its operation, all others
                // become what their signature asks for.
                d.fix = [id](Transaction& tx) { adaptSort(tx, id); };
                out.push_back(std::move(d));
                return;
            }
            if (element.name != signature->name) {
                Diagnostic d = report("name", {{"message", element.name}, {"signature", signature->name}}, {id, signature->id});
                d.fix = [id](Transaction& tx) {
                    if (const MessageData* now = messageOf(tx.project(), id))
                        if (const Element* target = tx.project().find(now->signature))
                            tx.edit(id).name = target->name;
                };
                out.push_back(std::move(d));
            }
        });
    }

private:
    static bool fits(MessageSort sort, K kind) {
        switch (sort) {
        case MessageSort::SynchCall: case MessageSort::AsynchCall: case MessageSort::Reply: return kind == K::Operation;
        case MessageSort::AsynchSignal: return kind == K::Signal;
        case MessageSort::CreateMessage: case MessageSort::DeleteMessage: break;
        }
        return false;
    }

    static void copySignature(Transaction& tx, ElementId id) {
        const MessageData* reply = messageOf(tx.project(), id);
        const MessageData* call = reply ? messageOf(tx.project(), reply->replyTo) : nullptr;
        if (!call)
            return;
        const ElementId signature = call->signature;
        const Element* target = tx.project().find(signature);
        Element& element = tx.edit(id);
        element.as<MessageData>().signature = target ? signature : ElementId{};
        if (target)
            element.name = target->name;
    }

    static void adaptSort(Transaction& tx, ElementId id) {
        const MessageData* m = messageOf(tx.project(), id);
        const Element* signature = m ? tx.project().find(m->signature) : nullptr;
        if (!signature || fits(m->sort, signature->kind))
            return;
        const std::string name = signature->name;
        const K kind = signature->kind;
        const MessageSort sort = m->sort;
        Element& element = tx.edit(id);
        auto& data = element.as<MessageData>();
        if (isCall(data) && kind == K::Signal)
            data.sort = MessageSort::AsynchSignal;
        else if (sort == MessageSort::AsynchSignal && kind == K::Operation)
            data.sort = MessageSort::AsynchCall;
        else
            data.signature = {};
        if (data.signature)
            element.name = name;
    }
};

class ArgumentsMatch : public SequenceRule {
public:
    ArgumentsMatch() : SequenceRule(4, "17.12.18.7") {}

    // No fix: nobody but the user knows the missing values.
    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Hierarchy hierarchy(project);
        forEachMessage(project, [&](const Element& element, const MessageData& m) {
            const Element* signature = project.find(m.signature);
            // Without a list all arguments are wildcards (17.4.4.1).
            if (!signature || m.arguments.empty())
                return;
            const bool isReply = m.sort == MessageSort::Reply;
            std::vector<ElementId> slots;
            if (signature->kind == K::Operation && (isCall(m) || isReply))
                slots = parameters(project, *signature, isReply);
            else if (signature->kind == K::Signal && m.sort == MessageSort::AsynchSignal)
                slots = attributes(project, hierarchy, *signature);
            else
                return; // SEQ-03
            const std::string name = label(project, element.id);

            std::vector<Argument> arguments;
            for (const std::string& text : m.arguments)
                arguments.push_back(parseArgument(text));
            const auto named = std::count_if(arguments.begin(), arguments.end(),
                                             [](const Argument& a) { return a.name.has_value(); });
            if (!isReply && named > 0) {
                if (static_cast<std::size_t>(named) < arguments.size()) {
                    out.push_back(report("mixed", {{"message", name}}, {element.id}));
                    return;
                }
                for (const Argument& argument : arguments) {
                    const auto slot = std::find_if(slots.begin(), slots.end(), [&](ElementId id) {
                        return project.get(id).name == *argument.name;
                    });
                    if (slot == slots.end())
                        out.push_back(report("name", {{"message", name}, {"argument", *argument.name}}, {element.id, signature->id}));
                    else
                        checkType(project, element.id, name, argument.value, *slot, out);
                }
                return;
            }
            if (arguments.size() != slots.size()) {
                out.push_back(report("count",
                                     {{"message", name},
                                      {"actual", std::to_string(arguments.size())},
                                      {"expected", std::to_string(slots.size())}},
                                     {element.id, signature->id}));
                return;
            }
            // In a reply the text may also say where the value goes.
            for (std::size_t i = 0; i < slots.size() && !isReply; ++i)
                checkType(project, element.id, name, arguments[i].value, slots[i], out);
        });
    }

private:
    static std::vector<ElementId> parameters(const Project& project, const Element& operation, bool isReply) {
        std::vector<ElementId> result;
        for (const ElementId id : operation.children) {
            const Element* child = project.find(id);
            const auto* p = child ? child->tryAs<ParameterData>() : nullptr;
            if (!p)
                continue;
            const bool goesIn = p->direction == ParameterDirection::In || p->direction == ParameterDirection::InOut;
            const bool comesOut = p->direction != ParameterDirection::In;
            if (isReply ? comesOut : goesIn)
                result.push_back(id);
        }
        return result;
    }

    static std::vector<ElementId> attributes(const Project& project, const Hierarchy& hierarchy, const Element& signal) {
        std::vector<ElementId> owners{signal.id};
        for (const ElementId general : hierarchy.allGenerals(signal.id))
            if (general != signal.id) // on a cycle
                owners.push_back(general);
        std::vector<ElementId> result;
        for (const ElementId owner : owners)
            if (const Element* element = project.find(owner))
                for (const ElementId id : element->children)
                    if (findKind(project, id, K::Property))
                        result.push_back(id);
        return result;
    }

    void checkType(const Project& project, ElementId message, const std::string& name, const std::string& value,
                   ElementId slot, std::vector<Diagnostic>& out) const {
        const Element& target = project.get(slot);
        const auto* parameter = target.tryAs<ParameterData>();
        const auto* property = target.tryAs<PropertyData>();
        const auto& multiplicity = parameter ? parameter->multiplicity : property->multiplicity;
        if (multiplicity && multiplicity->upper != 1U)
            return; // the notation of a collection is free
        const ElementId type = parameter ? parameter->type : property->type;
        if (!canHaveType(project, value, type))
            out.push_back(report("type", {{"message", name}, {"argument", value}, {"type", nameOf(project, type)}},
                                 {message, slot}));
    }
};

class MessageStaysInFragment : public SequenceRule {
public:
    MessageStaysInFragment() : SequenceRule(5, "17.12.18.7") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        forEachMessage(project, [&](const Element& element, const MessageData& m) {
            if (!occurrence(project, m.sendEvent) || !occurrence(project, m.receiveEvent))
                return;
            const ElementId sends = enclosingFragment(project, m.sendEvent);
            const ElementId receives = enclosingFragment(project, m.receiveEvent);
            if (sends == receives)
                return;
            Diagnostic d = report("message", {{"message", label(project, element.id)}}, {element.id});
            for (const ElementId id : {sends, receives})
                if (id)
                    d.elements.push_back(id);
            if (sends)
                d.fix = [id = element.id](Transaction& tx) { receiveAfterSending(tx, id); };
            out.push_back(std::move(d));
        });
    }
};

class SendsBeforeReceiving : public SequenceRule {
public:
    SendsBeforeReceiving() : SequenceRule(6, "17.12.18.7") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Timelines timelines(project);
        forEachMessage(project, [&](const Element& element, const MessageData& m) {
            const ElementId lifeline = lifelineOf(project, m.sendEvent);
            if (!lifeline || lifeline != lifelineOf(project, m.receiveEvent) ||
                !timelines.isBefore(m.receiveEvent, m.sendEvent))
                return;
            Diagnostic d = report("message", {{"message", label(project, element.id)}, {"lifeline", label(project, lifeline)}},
                                  {element.id, lifeline});
            d.fix = [id = element.id](Transaction& tx) { receiveAfterSending(tx, id); };
            out.push_back(std::move(d));
        });
    }
};

class NothingAfterDestruction : public SequenceRule {
public:
    NothingAfterDestruction() : SequenceRule(7, "17.12.6.4") {}

    void check(const Project& project, std::vector<Diagnostic>& out) const override {
        const Timelines timelines(project);
        for (const auto& [id, element] : project.elements()) {
            const ElementId lifeline = lifelineOf(project, id);
            if (element.kind != K::DestructionOccurrence || !lifeline || !timelines.hasOrder(id))
                continue;
            std::vector<ElementId> late = eventsAfter(project, timelines, id);
            if (late.empty())
                continue;
            Diagnostic d = report("message", {{"lifeline", label(project, lifeline)}}, {id, lifeline});
            for (const ElementId event : late) {
                const ElementId message = occurrence(project, event)->message;
                d.elements.push_back(messageOf(project, message) ? message : event);
            }
            // With a delete message the user has to decide what was meant.
            if (!messageOf(project, element.as<OccurrenceData>().message))
                d.fix = [event = id](Transaction& tx) { moveToEnd(tx, event); };
            out.push_back(std::move(d));
        }
    }

private:
    // Other operands, and what follows an enclosing fragment, do not count: the
    // object may still exist there.
    static std::vector<ElementId> eventsAfter(const Project& project, const Timelines& timelines, ElementId destruction) {
        std::vector<ElementId> late;
        const ElementId fragment = enclosingFragment(project, destruction);
        for (const ElementId event : timelines.eventsOn(lifelineOf(project, destruction)))
            if (timelines.isBefore(destruction, event) && isInside(project, event, fragment))
                late.push_back(event);
        return late;
    }

    static void moveToEnd(Transaction& tx, ElementId id) {
        const Project& project = tx.project();
        if (!lifelineOf(project, id) || eventsAfter(project, Timelines(project), id).empty())
            return;
        tx.move(id, project.get(id).owner);
        forgetPosition(tx, id);
    }
};

} // namespace

void registerSequenceRules(RuleRegistry& registry) {
    registry.add(std::make_unique<LifelineHasClass>());
    registry.add(std::make_unique<OperationIsAccessible>());
    registry.add(std::make_unique<SignatureFitsMessage>());
    registry.add(std::make_unique<ArgumentsMatch>());
    registry.add(std::make_unique<MessageStaysInFragment>());
    registry.add(std::make_unique<SendsBeforeReceiving>());
    registry.add(std::make_unique<NothingAfterDestruction>());
}

} // namespace kuml
