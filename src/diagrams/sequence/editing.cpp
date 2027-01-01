#include "diagrams/sequence/editing.h"

#include "core/command/model_edits.h"
#include "core/query/query.h"
#include "diagrams/sequence/metrics.h"
#include "diagrams/sequence/model.h"
#include "diagrams/sequence/record.h"
#include "diagrams/sequence/sequence_type.h"
#include "diagrams/sequence/tidy.h"
#include "i18n/translator.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace kuml::sequence {

namespace {

using K = ElementKind;

const std::map<std::string, MessageSort> kMessageTools{
    {"sequence.sync", MessageSort::SynchCall},       {"sequence.async", MessageSort::AsynchCall},
    {"sequence.signal", MessageSort::AsynchSignal},  {"sequence.create", MessageSort::CreateMessage},
    {"sequence.delete", MessageSort::DeleteMessage}, {"sequence.reply", MessageSort::Reply},
    {"sequence.lost", MessageSort::AsynchCall},      {"sequence.found", MessageSort::AsynchCall},
};

const std::map<std::string, InteractionOperator> kFragmentTools{
    {"sequence.alt", InteractionOperator::Alt},   {"sequence.opt", InteractionOperator::Opt},
    {"sequence.loop", InteractionOperator::Loop}, {"sequence.par", InteractionOperator::Par},
    {"sequence.break", InteractionOperator::Break},
};

const NodeView* lifelineView(const Project& project, const Diagram& diagram, ElementId lifeline) {
    if (findKind(project, lifeline, K::Lifeline))
        for (const auto& [id, node] : diagram.nodes)
            if (node.element == lifeline)
                return &node;
    return nullptr;
}

// The lifeline a node belongs to, for those that lie on exactly one.
const NodeView* lifelineBehind(const Project& project, const Diagram& diagram, ViewId id) {
    const auto it = diagram.nodes.find(id);
    const Element* element = it == diagram.nodes.end() ? nullptr : project.find(it->second.element);
    if (!element)
        return nullptr;
    if (element->kind == K::Lifeline)
        return &it->second;
    if (const auto* data = element->tryAs<OccurrenceData>())
        return lifelineView(project, diagram, data->covered);
    if (const auto* data = element->tryAs<ExecutionData>())
        return lifelineView(project, diagram, data->covered);
    if (element->kind == K::InteractionOperand)
        element = project.find(element->owner);
    if (const auto* data = element ? element->tryAs<CombinedFragmentData>() : nullptr; data && data->covered.size() == 1)
        return lifelineView(project, diagram, data->covered.front());
    return nullptr;
}

// Fragments lie above the lifelines, so the position decides which one is meant.
const NodeView* lifelineAt(const Project& project, const Diagram& diagram, ViewId id, Vec2 at) {
    const auto it = diagram.nodes.find(id);
    if (it == diagram.nodes.end())
        return nullptr;
    const Element* element = project.find(it->second.element);
    if (element && (element->kind == K::Lifeline || element->tryAs<OccurrenceData>() || element->tryAs<ExecutionData>()))
        return lifelineBehind(project, diagram, id);
    const NodeView* best = nullptr;
    const auto distance = [&](const NodeView& node) { return std::abs(node.bounds.center().x - at.x); };
    for (const auto& [view, node] : diagram.nodes)
        if (node.bounds.contains(at) && findKind(project, node.element, K::Lifeline) &&
            (!best || distance(node) < distance(*best)))
            best = &node;
    return best;
}

// The innermost operand at a place, or the interaction.
ElementId containerAt(const Project& project, const Diagram& diagram, Vec2 at) {
    const NodeView* best = nullptr;
    for (const auto& [id, node] : diagram.nodes)
        if (node.bounds.contains(at) && findKind(project, node.element, K::InteractionOperand) &&
            (!best || node.bounds.size.y < best->bounds.size.y))
            best = &node;
    return best ? best->element : diagram.context;
}

struct Shown {
    ElementId event;
    float y;
};

std::vector<Shown> eventsOn(const Project& project, const Diagram& diagram, ElementId lifeline) {
    std::vector<Shown> events;
    const auto add = [&](ElementId event, float y) {
        if (lifelineOf(project, event) == lifeline)
            events.push_back({event, y});
    };
    for (const auto& [id, edge] : diagram.edges)
        if (const MessageData* m = message(project, edge.element); m && !edge.bends.empty()) {
            add(m->sendEvent, edge.bends.front().y);
            add(m->receiveEvent, edge.bends.size() > 1 ? edge.bends[1].y : edge.bends.front().y);
        }
    for (const auto& [id, node] : diagram.nodes)
        if (const auto* data = occurrence(project, node.element); data && !message(project, data->message))
            add(node.element, node.bounds.center().y);
    std::stable_sort(events.begin(), events.end(), [](const Shown& a, const Shown& b) { return a.y < b.y; });
    return events;
}

bool isInside(const Project& project, ElementId id, ElementId container) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (e->id == container)
            return true;
    return false;
}

const MessageData* creationOf(const Project& project, ElementId lifeline) {
    for (const auto& [id, element] : project.elements())
        if (const auto* m = element.tryAs<MessageData>();
            m && m->sort == MessageSort::CreateMessage && lifelineOf(project, m->receiveEvent) == lifeline)
            return m;
    return nullptr;
}

// Nothing happens on a lifeline before its creation and after its destruction
// (17.12.6.4). `except`: a message that does not count.
bool isAlive(const Project& project, const Diagram& diagram, ElementId lifeline, Vec2 at, ElementId except = {}) {
    const ElementId place = containerAt(project, diagram, at);
    for (const Shown& shown : eventsOn(project, diagram, lifeline)) {
        const OccurrenceData* data = occurrence(project, shown.event);
        if (data->message && data->message == except)
            continue;
        const MessageData* m = message(project, data->message);
        if (m && m->sort == MessageSort::CreateMessage && m->receiveEvent == shown.event && at.y <= shown.y)
            return false;
        if (findKind(project, shown.event, K::DestructionOccurrence) && at.y >= shown.y &&
            isInside(project, place, containerOf(project, shown.event)))
            return false;
    }
    return true;
}

bool canBeCreatedAt(const Project& project, const Diagram& diagram, ElementId lifeline, float y, ElementId except = {}) {
    const MessageData* creation = creationOf(project, lifeline);
    if (creation && creation != message(project, except))
        return false;
    const std::vector<Shown> events = eventsOn(project, diagram, lifeline);
    return std::none_of(events.begin(), events.end(), [&](const Shown& shown) {
        return shown.y <= y && occurrence(project, shown.event)->message != except;
    });
}

bool isDestroyed(const Project& project, ElementId lifeline, ElementId except = {}) {
    return std::any_of(project.elements().begin(), project.elements().end(), [&](const auto& entry) {
        return entry.second.kind == K::DestructionOccurrence && lifelineOf(project, entry.first) == lifeline &&
               (!except || entry.second.template as<OccurrenceData>().message != except);
    });
}

// The latest call from `caller` to `callee` above y, preferably one without a reply.
ElementId callToAnswer(const Project& project, const Diagram& diagram, ElementId callee, ElementId caller, float y) {
    ElementId best;
    bool bestAnswered = true;
    float bestY = 0.0f;
    for (const auto& [id, edge] : diagram.edges) {
        const MessageData* m = message(project, edge.element);
        if (!m || edge.bends.empty() || m->sort != MessageSort::SynchCall ||
            lifelineOf(project, m->sendEvent) != caller || lifelineOf(project, m->receiveEvent) != callee)
            continue;
        const float height = edge.bends.back().y;
        if (height > y)
            continue;
        const bool answered = static_cast<bool>(replyOf(project, edge.element));
        if (!best || (bestAnswered && !answered) || (bestAnswered == answered && height > bestY)) {
            best = edge.element;
            bestAnswered = answered;
            bestY = height;
        }
    }
    return best;
}

struct Ends {
    const NodeView* source;
    const NodeView* target;
};

Ends endsOf(const Project& project, const Diagram& diagram, const EdgeRequest& r) {
    return {lifelineAt(project, diagram, r.source, r.from), lifelineAt(project, diagram, r.target, r.to)};
}

ElementId addMessage(Transaction& tx, ElementId interaction, MessageSort sort, ElementId from, ElementId to) {
    const ElementId id = tx.create(K::Message, interaction).id;
    const auto event = [&](K kind, ElementId lifeline) {
        if (!lifeline)
            return ElementId{};
        Element& created = tx.create(kind, interaction);
        created.as<OccurrenceData>() = {lifeline, id};
        return created.id;
    };
    const ElementId send = event(K::MessageOccurrence, from);
    const ElementId receive =
        event(sort == MessageSort::DeleteMessage ? K::DestructionOccurrence : K::MessageOccurrence, to);
    auto& data = tx.edit(id).as<MessageData>();
    data.sort = sort;
    data.sendEvent = send;
    data.receiveEvent = receive;
    return id;
}

// Bars that start with an event and have no end of their own.
void finishExecution(Transaction& tx, ElementId start, ElementId finish) {
    std::vector<ElementId> open;
    for (const auto& [id, element] : tx.project().elements())
        if (const auto* data = element.tryAs<ExecutionData>();
            data && data->start == start && (data->finish == start || !tx.project().find(data->finish)))
            open.push_back(id);
    for (const ElementId id : open)
        tx.edit(id).as<ExecutionData>().finish = finish;
}

ViewId viewOf(const Diagram& diagram, ElementId element) {
    for (const auto& [id, node] : diagram.nodes)
        if (node.element == element)
            return id;
    for (const auto& [id, edge] : diagram.edges)
        if (element && edge.element == element)
            return id;
    return {};
}

bool isInteraction(const Project& project, const Diagram& diagram) {
    return findKind(project, diagram.context, K::Interaction) != nullptr;
}

// New things are placed relative to a tidy diagram.
bool prepare(Transaction& tx, DiagramId diagram) {
    if (!isInteraction(tx.project(), tx.project().get(diagram)))
        return false;
    return readRecord(tx.project().get(diagram)) || tidy(tx, diagram);
}

std::string unusedName(const Project& project, ElementId interaction) {
    const std::string base = tr("diagram_sequence.new_lifeline");
    for (int i = 1;; ++i) {
        std::string name = base + std::to_string(i);
        const auto& children = project.get(interaction).children;
        if (std::none_of(children.begin(), children.end(), [&](ElementId id) { return project.get(id).name == name; }))
            return name;
    }
}

// Messages, executions and destructions between lifelines that are visible, or
// only one of them.
void showContents(Transaction& tx, DiagramId diagram, ElementId only = {}) {
    const Project& project = tx.project();
    const auto line = [&](ElementId lifeline) { return lifelineView(project, project.get(diagram), lifeline); };
    std::vector<ElementId> timed;
    for (const auto& [id, element] : project.elements())
        if ((isTimed(element.kind) || element.kind == K::Message) && isInside(project, id, project.get(diagram).context) &&
            (!only || id == only) && !viewOf(project.get(diagram), id))
            timed.push_back(id);
    for (const ElementId id : timed) {
        if (const MessageData* m = message(project, id)) {
            const bool sends = occurrence(project, m->sendEvent) != nullptr;
            const bool receives = occurrence(project, m->receiveEvent) != nullptr;
            const NodeView* from = line(lifelineOf(project, m->sendEvent));
            const NodeView* to = line(lifelineOf(project, m->receiveEvent));
            if ((sends || receives) && sends == (from != nullptr) && receives == (to != nullptr))
                tx.addEdge(diagram, id, from ? from->id : ViewId{}, to ? to->id : ViewId{});
        } else if (const auto* e = project.get(id).tryAs<ExecutionData>(); e && line(e->covered)) {
            tx.addNode(diagram, id, {});
        } else if (findKind(project, id, K::DestructionOccurrence) && line(lifelineOf(project, id))) {
            tx.addNode(diagram, id, {});
        }
    }
}

} // namespace

void addExecution(Transaction& tx, DiagramId diagram, ElementId start) {
    const ElementId bar = tx.create(K::ExecutionSpecification, tx.project().get(diagram).context).id;
    tx.edit(bar).as<ExecutionData>() = {lifelineOf(tx.project(), start), start, start};
    tx.addNode(diagram, bar, {{}, {kBarWidth, kFreeBarHeight}});
}

void setSignature(Transaction& tx, ElementId id, ElementId signature) {
    const Project& project = tx.project();
    std::vector<ElementId> messages{id};
    for (const auto& [other, element] : project.elements())
        if (const auto* m = element.tryAs<MessageData>(); m && m->sort == MessageSort::Reply && m->replyTo == id)
            messages.push_back(other);
    const Element* target = project.find(signature);
    for (const ElementId m : messages) {
        Element& element = tx.edit(m);
        auto& data = element.as<MessageData>();
        if (data.signature != signature)
            data.arguments.clear(); // they belong to the parameters
        data.signature = signature;
        element.name = target ? target->name : std::string{};
    }
}

std::vector<Tool> SequenceDiagramType::tools() const {
    std::vector<Tool> tools;
    for (const char* id : {"lifeline", "execution", "destruction", "alt", "opt", "loop", "par", "break", "use"})
        tools.push_back({std::string("sequence.") + id, std::string("diagram_sequence.tool.") + id});
    for (const char* id : {"sync", "async", "signal", "reply", "create", "delete"})
        tools.push_back({std::string("sequence.") + id, std::string("diagram_sequence.tool.") + id, true});
    for (const char* id : {"lost", "found"})
        tools.push_back({std::string("sequence.") + id, std::string("diagram_sequence.tool.") + id, true, true});
    return tools;
}

void SequenceDiagramType::viewsRenamed(Transaction& tx, DiagramId diagram,
                                       const std::map<ViewId, ViewId>& oldToNew) const {
    const std::optional<Record> old = readRecord(tx.project().get(diagram));
    if (!old)
        return;
    const auto mapped = [&](ViewId id) {
        const auto it = oldToNew.find(id);
        return it == oldToNew.end() ? ViewId{} : it->second;
    };
    Record record;
    for (const auto& [id, placement] : *old)
        if (const ViewId view = mapped(id)) {
            Placement copy = placement;
            copy.container = mapped(copy.container);
            copy.previous = mapped(copy.previous);
            record.emplace(view, copy);
        }
    writeRecord(tx, diagram, record);
}

void SequenceDiagramType::normalize(Transaction& tx, DiagramId diagram) const { tidy(tx, diagram); }

ViewId SequenceDiagramType::createNode(Transaction& tx, DiagramId diagram, const std::string& toolId, Vec2 position,
                                       ViewId) const {
    if (!prepare(tx, diagram))
        return {};
    const Project& project = tx.project();
    const Diagram& view = project.get(diagram);
    const ElementId interaction = view.context;
    ViewId created;

    if (toolId == "sequence.lifeline") {
        const ElementId line = tx.create(K::Lifeline, interaction, unusedName(project, interaction)).id;
        created = tx.addNode(diagram, line, {position, {kHeadWidth, kMinLine}}).id;
    } else if (const auto fragment = kFragmentTools.find(toolId);
               fragment != kFragmentTools.end() || toolId == "sequence.use") {
        const bool isUse = fragment == kFragmentTools.end();
        // From the lifeline that was clicked to the next one.
        const Rect reach{position, {240.0f, 1.0f}};
        std::vector<const NodeView*> right;
        for (const auto& [id, node] : view.nodes)
            if (findKind(project, node.element, K::Lifeline) && node.bounds.max().x >= reach.min().x)
                right.push_back(&node);
        std::sort(right.begin(), right.end(), [](const NodeView* a, const NodeView* b) {
            return a->bounds.center().x < b->bounds.center().x;
        });
        std::vector<const NodeView*> lines;
        for (const NodeView* node : right)
            if (lines.size() < 2 || node->bounds.center().x <= reach.max().x)
                lines.push_back(node);
        Rect bounds{position, {reach.size.x, kUseHeight}};
        std::vector<ElementId> covered;
        for (const NodeView* node : lines) {
            covered.push_back(node->element);
            const float left = std::min(bounds.min().x, node->bounds.min().x);
            bounds = {{left, position.y}, {std::max(bounds.max().x, node->bounds.max().x) - left, bounds.size.y}};
        }
        if (isUse) {
            Element& use = tx.create(K::InteractionUse, interaction);
            use.as<InteractionUseData>().covered = covered;
            created = tx.addNode(diagram, use.id, bounds).id;
        } else {
            const InteractionOperator op = fragment->second;
            const ElementId id = tx.create(K::CombinedFragment, interaction).id;
            tx.edit(id).as<CombinedFragmentData>() = {op, covered};
            const int count = hasSeveralOperands(op) ? 2 : 1;
            bounds.size.y = kFragmentHeader + kOperandHeight * static_cast<float>(count);
            created = tx.addNode(diagram, id, bounds).id;
            for (int i = 0; i < count; ++i) {
                Element& operand = tx.create(K::InteractionOperand, id);
                if (op == InteractionOperator::Alt && i == 1)
                    operand.as<OperandData>().guard = "else";
                tx.addNode(diagram, operand.id,
                           {{bounds.pos.x, position.y + kFragmentHeader + kOperandHeight * static_cast<float>(i)},
                            {bounds.size.x, kOperandHeight}},
                           created);
            }
        }
    } else if (toolId == "sequence.execution" || toolId == "sequence.destruction") {
        const NodeView* line = nullptr;
        for (const auto& [id, node] : view.nodes)
            if (node.bounds.min().x <= position.x && node.bounds.max().x >= position.x &&
                findKind(project, node.element, K::Lifeline))
                line = &node; // also below its end, which then moves down
        if (!line)
            return {};
        const ElementId lifeline = line->element;
        const float axis = line->bounds.center().x;
        if (toolId == "sequence.destruction") {
            if (isDestroyed(project, lifeline) || !isAlive(project, view, lifeline, position))
                return {};
            const ElementId id = tx.create(K::DestructionOccurrence, interaction).id;
            tx.edit(id).as<OccurrenceData>().covered = lifeline;
            const Vec2 size{kCrossSize, kCrossSize};
            created = tx.addNode(diagram, id, {Vec2{axis, position.y} - size * 0.5f, size}).id;
        } else {
            // It starts with the event that was clicked, or stands alone.
            ElementId start;
            for (const Shown& shown : eventsOn(project, view, lifeline))
                if (std::abs(shown.y - position.y) <= kRowGap * 0.5f)
                    start = shown.event;
            const ElementId id = tx.create(K::ExecutionSpecification, interaction).id;
            tx.edit(id).as<ExecutionData>() = {lifeline, start, start};
            created = tx.addNode(diagram, id, {{axis - kBarWidth * 0.5f, position.y}, {kBarWidth, kFreeBarHeight}}).id;
        }
    }
    if (created)
        tidy(tx, diagram);
    return created;
}

bool SequenceDiagramType::canConnect(const Project& project, const Diagram& diagram, const EdgeRequest& request) const {
    const auto tool = kMessageTools.find(request.toolId);
    if (tool == kMessageTools.end() || !isInteraction(project, diagram))
        return false;
    const auto [source, target] = endsOf(project, diagram, request);
    const Vec2 at = request.from;
    if (request.toolId == "sequence.lost")
        return source && !target && isAlive(project, diagram, source->element, at);
    if (request.toolId == "sequence.found")
        return !source && target && isAlive(project, diagram, target->element, at);
    if (!source || !target || !isAlive(project, diagram, source->element, at))
        return false;
    if (tool->second == MessageSort::CreateMessage)
        return source->element != target->element && canBeCreatedAt(project, diagram, target->element, at.y);
    if (!isAlive(project, diagram, target->element, at))
        return false;
    if (tool->second == MessageSort::DeleteMessage)
        return !isDestroyed(project, target->element);
    if (tool->second == MessageSort::Reply)
        return static_cast<bool>(callToAnswer(project, diagram, source->element, target->element, at.y));
    return true;
}

ViewId SequenceDiagramType::createEdge(Transaction& tx, DiagramId diagram, const EdgeRequest& request) const {
    const Project& project = tx.project();
    if (!canConnect(project, project.get(diagram), request) || !prepare(tx, diagram))
        return {};
    const Diagram& view = project.get(diagram);
    const auto [source, target] = endsOf(project, view, request);
    if ((request.source && !source && request.toolId != "sequence.found") || (!source && !target))
        return {};
    const MessageSort sort = kMessageTools.at(request.toolId);
    const ElementId from = source ? source->element : ElementId{};
    const ElementId to = target ? target->element : ElementId{};
    const ViewId fromView = source ? source->id : ViewId{};
    const ViewId toView = target ? target->id : ViewId{};
    const ElementId call = sort == MessageSort::Reply ? callToAnswer(project, view, from, to, request.from.y) : ElementId{};

    const ElementId id = addMessage(tx, view.context, sort, from, to);
    const ElementId receive = project.get(id).as<MessageData>().receiveEvent;
    const ViewId edge = tx.addEdge(diagram, id, fromView, toView).id;
    const float x = request.toolId == "sequence.lost" ? request.to.x : request.from.x;
    tx.edit(diagram).edges.at(edge).bends = {{x, request.from.y}};

    if (sort == MessageSort::Reply) {
        const MessageData answered = project.get(call).as<MessageData>();
        tx.edit(id).name = project.get(call).name;
        auto& data = tx.edit(id).as<MessageData>();
        data.replyTo = call;
        data.signature = answered.signature;
        finishExecution(tx, answered.receiveEvent, data.sendEvent);
    } else if (sort == MessageSort::SynchCall) {
        const ElementId bar = tx.create(K::ExecutionSpecification, view.context).id;
        const ElementId reply = addMessage(tx, view.context, MessageSort::Reply, to, from);
        tx.edit(reply).as<MessageData>().replyTo = id;
        const ElementId finish = project.get(reply).as<MessageData>().sendEvent;
        tx.addEdge(diagram, reply, toView, fromView); // no place yet: directly behind the call
        tx.edit(bar).as<ExecutionData>() = {to, receive, finish};
        tx.addNode(diagram, bar, {});
    } else if (sort == MessageSort::AsynchCall && from && to) {
        addExecution(tx, diagram, receive);
    }
    tidy(tx, diagram);
    return edge;
}

bool SequenceDiagramType::canReconnect(Project& project, DiagramId diagram, ViewId edge, EdgeSide side,
                                       ViewId node) const {
    const Diagram& view = project.get(diagram);
    const auto it = view.edges.find(edge);
    const NodeView* line = lifelineBehind(project, view, node);
    const MessageData* m = it == view.edges.end() ? nullptr : message(project, it->second.element);
    if (!m || !line || it->second.bends.empty())
        return false;
    const bool atSource = side == EdgeSide::Source;
    const ElementId other = lifelineOf(project, atSource ? m->receiveEvent : m->sendEvent);
    const Vec2 at{line->bounds.center().x, it->second.bends.front().y};
    if (m->sort == MessageSort::Reply && message(project, m->replyTo))
        return false; // goes with its call
    if (m->sort == MessageSort::CreateMessage) {
        if (line->element == other)
            return false;
        if (!atSource)
            return canBeCreatedAt(project, view, line->element, at.y, it->second.element);
    }
    if (m->sort == MessageSort::DeleteMessage && !atSource && isDestroyed(project, line->element, it->second.element))
        return false;
    return isAlive(project, view, line->element, at, it->second.element);
}

// A message to the same lifeline gets higher or lower.
bool SequenceDiagramType::stretchEdge(const Project& project, Diagram& diagram, ViewId edge, EdgeSide side, Vec2 by,
                                      ViewId over) const {
    const auto it = diagram.edges.find(edge);
    if (it == diagram.edges.end() || !it->second.source || it->second.source != it->second.target ||
        it->second.bends.size() < 2)
        return false;
    if (const NodeView* line = lifelineBehind(project, diagram, over); line && line->id != it->second.source)
        return false;
    Vec2& top = it->second.bends[0];
    Vec2& bottom = it->second.bends[1];
    if (side == EdgeSide::Source)
        top.y = std::min(top.y + by.y, bottom.y - kLeastLoopHeight);
    else
        bottom.y = std::max(bottom.y + by.y, top.y + kLeastLoopHeight);
    return true;
}

bool SequenceDiagramType::reconnect(Transaction& tx, DiagramId diagram, ViewId edge, EdgeSide side, ViewId node) const {
    const Project& project = tx.project();
    const Diagram& view = project.get(diagram);
    const auto it = view.edges.find(edge);
    const NodeView* line = lifelineBehind(project, view, node);
    const MessageData* found = it == view.edges.end() ? nullptr : message(project, it->second.element);
    if (!found || !line)
        return false;
    const ElementId id = it->second.element;
    const ElementId lifeline = line->element;
    const MessageData m = *found;
    const bool atSource = side == EdgeSide::Source;
    ElementId event = atSource ? m.sendEvent : m.receiveEvent;
    if (lifelineOf(project, event) == lifeline)
        return false;
    if (!occurrence(project, event)) { // a lost or found message arrives after all
        const ElementId known = atSource ? m.receiveEvent : m.sendEvent;
        const ElementId owner = containerOf(project, known);
        if (!owner)
            return false;
        const auto& siblings = project.get(owner).children;
        const auto place = static_cast<std::size_t>(std::find(siblings.begin(), siblings.end(), known) - siblings.begin());
        event = tx.create(K::MessageOccurrence, owner, {}, atSource ? place : place + 1).id;
        tx.edit(event).as<OccurrenceData>().message = id;
        auto& data = tx.edit(id).as<MessageData>();
        (atSource ? data.sendEvent : data.receiveEvent) = event;
    }
    tx.edit(event).as<OccurrenceData>().covered = lifeline;

    // The replies return to where the call comes from, and the execution goes
    // to where it arrives.
    std::vector<std::pair<ElementId, ElementId>> replies; // message, its end that moves along
    for (const auto& [other, element] : project.elements())
        if (const auto* r = element.tryAs<MessageData>(); r && r->sort == MessageSort::Reply && r->replyTo == id)
            replies.emplace_back(other, atSource ? r->receiveEvent : r->sendEvent);
    std::set<ElementId> messages{id};
    std::set<ElementId> moved{event};
    for (const auto& [reply, end] : replies) {
        messages.insert(reply);
        if (occurrence(project, end)) {
            tx.edit(end).as<OccurrenceData>().covered = lifeline;
            moved.insert(end);
        }
    }
    std::vector<ElementId> bars;
    for (const auto& [other, element] : project.elements())
        if (const auto* e = element.tryAs<ExecutionData>(); e && moved.contains(e->start) && !atSource)
            bars.push_back(other);
    for (const ElementId bar : bars) {
        auto& data = tx.edit(bar).as<ExecutionData>();
        data.covered = lifeline;
        if (!moved.contains(data.finish))
            data.finish = data.start;
    }
    std::vector<ViewId> lines;
    for (const auto& [other, e] : view.edges)
        if (messages.contains(e.element) && e.bends.size() > 1)
            lines.push_back(other);
    for (const ViewId other : lines)
        tx.edit(diagram).edges.at(other).bends.resize(1);

    // Only what the new receiver offers may be called.
    const MessageData now = project.get(id).as<MessageData>();
    if (findKind(project, now.signature, K::Operation) && now.sort != MessageSort::Reply) {
        const std::vector<ElementId> allowed = operationsFor(project, now);
        if (std::find(allowed.begin(), allowed.end(), now.signature) == allowed.end())
            setSignature(tx, id, {});
    }
    tidy(tx, diagram);
    return true;
}

ViewId SequenceDiagramType::dropElement(Transaction& tx, DiagramId diagram, ElementId id, Vec2 position) const {
    const Project& project = tx.project();
    const Element* element = project.find(id);
    if (!element || !isInteraction(project, project.get(diagram)))
        return {};
    if (const ViewId shown = viewOf(project.get(diagram), id))
        return shown;
    const K kind = element->kind;
    const ElementId interaction = project.get(diagram).context;
    const Rect head{position, {kHeadWidth, kMinLine}};
    ViewId created;
    if (kind == K::Class || kind == K::Interface || kind == K::Actor) {
        if (!prepare(tx, diagram))
            return {};
        const ElementId line = tx.create(K::Lifeline, interaction).id;
        setLifelineClass(tx, line, id);
        created = tx.addNode(diagram, line, head).id;
    } else if (kind == K::Interaction && id != interaction) {
        created = createNode(tx, diagram, "sequence.use", position, {});
        if (created)
            tx.edit(project.get(diagram).nodes.at(created).element).as<InteractionUseData>().refersTo = id;
    } else if (isInside(project, id, interaction)) {
        if (!prepare(tx, diagram))
            return {};
        if (kind == K::Lifeline) {
            created = tx.addNode(diagram, id, head).id;
            showContents(tx, diagram);
        } else if (kind == K::CombinedFragment || kind == K::InteractionUse) {
            created = tx.addNode(diagram, id, {}).id;
        } else if (kind == K::Message) {
            showContents(tx, diagram, id);
            created = viewOf(project.get(diagram), id);
        }
    }
    if (created)
        tidy(tx, diagram);
    return created;
}

} // namespace kuml::sequence
