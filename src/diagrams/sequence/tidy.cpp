#include "diagrams/sequence/tidy.h"

#include "core/query/query.h"
#include "diagrams/sequence/metrics.h"
#include "diagrams/sequence/model.h"
#include "diagrams/sequence/record.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace kuml::sequence {

float textWidth(const std::string& text) {
    const auto characters =
        std::count_if(text.begin(), text.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; });
    return std::ceil(static_cast<float>(characters) * 8.5f);
}

namespace {

using K = ElementKind;
constexpr int kNone = -1;
constexpr float kTolerance = 0.01f;

bool same(float a, float b) { return std::abs(a - b) <= kTolerance; }
bool same(Vec2 a, Vec2 b) { return same(a.x, b.x) && same(a.y, b.y); }
bool holds(const std::vector<int>& list, int value) { return std::find(list.begin(), list.end(), value) != list.end(); }

struct Line {
    ElementId element;
    ViewId view;
    float axis = 0.0f;
    float width = 0.0f;
    float head = kTop;  // top edge of the head, unless a message creates it
    int create = kNone; // the item of the message that creates it
    float top(const Diagram& diagram) const { return diagram.nodes.at(view).bounds.pos.y; }
};

// Something that takes a place in time.
struct Item {
    enum class Kind { Row, Fragment, Block, Hidden } kind = Kind::Row;
    ElementId element; // the message, the fragment, ...
    ViewId view;
    int part = 0;        // Row: 1 for the receiving end of a split message
    bool split = false;  // Row: sending and receiving have different heights
    std::vector<ElementId> events; // Row and Hidden: in their order
    std::vector<int> lines;        // Row and Block: the lifelines it touches

    // As the user left it.
    bool placed = false; // has a position
    bool dragged = false;
    bool fresh = false;         // Row: drawn just now, its end has no height yet
    float height = 0.0f;        // Row, part 1: how far it was below part 0
    std::optional<float> place; // where it was, if only one end of it has moved
    float y = 0.0f, bottom = 0.0f;
    float left = 0.0f, right = 0.0f; // Fragment and Block
    float loose = 0.0f;              // Row: from the lifeline to the loose end
    float oldGap = -1.0f;
    ViewId oldPrevious;

    int container = kNone;
    std::vector<int> operands; // Fragment: containers

    // The result.
    float top = 0.0f, end = 0.0f, gap = 0.0f;
    ViewId previous;
    int order = 0;
    std::vector<int> covered;
};

// The interaction or an operand.
struct Container {
    ElementId element;
    ViewId view;
    int fragment = kNone; // item
    bool placed = false;
    float y = 0.0f, bottom = 0.0f;
    std::vector<int> items;
    float top = 0.0f, end = 0.0f;
};

struct Execution {
    ElementId element;
    ViewId view;
    ElementId start, finish;
    float tail = kBarHeight; // how long it goes on after `finish`
    std::set<int> passes;    // fragments that begin while it goes on
};

class Tidy {
public:
    Tidy(Transaction& tx, DiagramId diagram, TidyMode mode) : tx_(tx), id_(diagram), mode_(mode) {}

    // Reads everything and computes the new order and positions.
    bool prepare(bool completeViews) {
        interaction_ = view().context;
        if (!findKind(project(), interaction_, K::Interaction))
            return false;
        if (completeViews)
            addMissingViews();
        record_ = readRecord(view()).value_or(Record{});
        hasRecord_ = readRecord(view()).has_value();
        readLines();
        readShift();
        readContainers();
        readMessages();
        if (!hasRecord_ && !lines_.empty()) // made elsewhere, perhaps with another top edge
            containers_[0].y = std::min_element(lines_.begin(), lines_.end(), [&](const Line& a, const Line& b) {
                                   return a.top(view()) < b.top(view());
                               })->top(view()) + kHeadHeight;
        readNodes();
        readExecutions();
        findContainers();
        applyResizing();
        sortByPosition();
        insertByModel();
        keepCreationFirst();
        keepRepliesAfterCalls();
        return true;
    }

    // Whether the model already has the order of the diagram.
    bool matchesModel() const {
        for (const auto& [owner, wanted] : order()) {
            std::vector<ElementId> current;
            for (const ElementId id : project().get(owner).children)
                if (isTimed(project().get(id).kind) || project().get(id).kind == K::InteractionOperand)
                    current.push_back(id);
            if (current != wanted)
                return false;
        }
        return true;
    }

    void writeModel() {
        for (const auto& [owner, wanted] : order()) {
            std::vector<ElementId> children;
            for (const ElementId id : project().get(owner).children)
                if (!isTimed(project().get(id).kind) && project().get(id).kind != K::InteractionOperand)
                    children.push_back(id);
            if (owner == interaction_)
                sortLifelines(children);
            children.insert(children.end(), wanted.begin(), wanted.end());
            for (std::size_t i = 0; i < children.size(); ++i) {
                const auto& now = project().get(owner).children;
                if (i >= now.size() || now[i] != children[i])
                    tx_.move(children[i], owner, i);
            }
        }
    }

    void writeViews(bool model) {
        numberItems();
        fixExecutions();
        coverAll();
        layoutTime();
        layoutLines();
        if (model) {
            writeCovered();
            for (const Execution& e : executions_) {
                const auto& data = project().get(e.element).as<ExecutionData>();
                if (data.start != e.start || data.finish != e.finish) {
                    auto& edited = tx_.edit(e.element).as<ExecutionData>();
                    edited.start = e.start;
                    edited.finish = e.finish;
                }
            }
        }
        Diagram result = view();
        writeNodes(result);
        writeEdges(result);
        if (result != view())
            tx_.edit(id_) = std::move(result);
        writeRecord(tx_, id_, newRecord_);
    }

private:
    const Project& project() const { return tx_.project(); }
    const Diagram& view() const { return project().get(id_); }
    const Placement* recorded(ViewId id) const {
        const auto it = record_.find(id);
        return it == record_.end() ? nullptr : &it->second;
    }

    // --- Reading -------------------------------------------------------------

    // A shown message inside a fragment that is not shown would tell something
    // else than the model. Fragments always have at least one operand.
    void addMissingViews() {
        std::set<ElementId> shown;
        std::vector<ElementId> open; // events and fragments with a view
        for (const auto& [id, node] : view().nodes)
            if (shown.insert(node.element).second)
                if (const Element* e = project().find(node.element); e && isTimed(e->kind))
                    open.push_back(e->id);
        for (const auto& [id, edge] : view().edges)
            if (const MessageData* m = message(project(), edge.element))
                for (const ElementId event : {m->sendEvent, m->receiveEvent}) {
                    if (!occurrence(project(), event))
                        continue;
                    open.push_back(event);
                    if (findKind(project(), event, K::DestructionOccurrence) && shown.insert(event).second)
                        tx_.addNode(id_, event, {});
                }
        std::set<ElementId> fragments;
        for (const ElementId start : open)
            for (const Element* e = project().find(start); e; e = project().find(e->owner))
                if (e->kind == K::CombinedFragment && !fragments.insert(e->id).second)
                    break;
        for (const ElementId id : fragments) {
            const Element* place = &project().get(id);
            while (place && place->kind != K::Interaction)
                place = project().find(place->owner);
            if (!place || place->id != interaction_)
                continue;
            if (shown.insert(id).second)
                tx_.addNode(id_, id, {});
            if (operandsOf(project(), id).empty())
                tx_.create(K::InteractionOperand, id);
            for (const ElementId operand : operandsOf(project(), id))
                if (shown.insert(operand).second)
                    tx_.addNode(id_, operand, {});
        }
    }

    void readLines() {
        for (const auto& [id, node] : view().nodes)
            if (findKind(project(), node.element, K::Lifeline)) {
                Line line{node.element, id, node.bounds.center().x, node.bounds.size.x};
                if (const Placement* old = recorded(id); old && mode_ == TidyMode::Positions)
                    line.head = std::max(old->gap.x, kTop); // -1 in older files
                lines_.push_back(line);
            }
        std::sort(lines_.begin(), lines_.end(),
                  [](const Line& a, const Line& b) { return std::tie(a.axis, a.view) < std::tie(b.axis, b.view); });
    }

    int lineOf(ElementId lifeline) const {
        for (std::size_t i = 0; i < lines_.size(); ++i)
            if (lifeline && lines_[i].element == lifeline)
                return static_cast<int>(i);
        return kNone;
    }

    int lineOfEvent(ElementId event) const { return lineOf(lifelineOf(project(), event)); }

    // Each head may have a height of its own. What lies on the lifeline is dragged
    // along with it, but keeps its place in time: that movement does not count.
    // With all messages selected, however, everything moves.
    void readShift() {
        std::vector<Line*> moved;
        for (Line& line : lines_)
            if (const Placement* old = recorded(line.view)) {
                const Rect& now = view().nodes.at(line.view).bounds;
                if (!same(now.pos.y, old->pos.y) && same(now.size.y, old->size.y)) {
                    ignored_.push_back(now.pos.y - old->pos.y);
                    if (old->gap.x >= 0.0f || same(old->pos.y, kTop)) // not one that a message creates
                        moved.push_back(&line);
                }
            }
        if (moved.empty())
            return;
        float shift = ignored_.front();
        if (std::any_of(ignored_.begin(), ignored_.end(), [&](float by) { return !same(by, shift); })) {
            for (Line* line : moved) // put in line by something else than the mouse
                line->head = std::max(view().nodes.at(line->view).bounds.pos.y, kTop);
            return;
        }
        float highest = moved.front()->head;
        for (const Line* line : moved)
            highest = std::min(highest, line->head);
        shift = std::max(shift, kTop - highest);
        // Easily back in line with the others.
        std::vector<float> levels{kTop};
        for (Line& line : lines_)
            if (std::find(moved.begin(), moved.end(), &line) == moved.end())
                levels.push_back(line.head);
        for (const float level : levels)
            if (std::abs(highest + shift - level) < kSnap) {
                shift = level - highest;
                break;
            }
        for (Line* line : moved)
            line->head += shift;

        bool any = false, all = true;
        for (const auto& [id, edge] : view().edges)
            if (const Placement* old = recorded(id); old && !edge.bends.empty()) {
                any = true;
                all = all && same(edge.bends.front().y - old->pos.y, ignored_.front());
            }
        if (any && all)
            together_ = shift;
    }

    bool isIgnored(float shift) const {
        return std::any_of(ignored_.begin(), ignored_.end(), [&](float by) { return same(by, shift); });
    }

    // The bounds of a node without the part of a movement that does not count.
    Rect boundsOf(ViewId id) const {
        Rect bounds = view().nodes.at(id).bounds;
        if (const Placement* old = recorded(id); old && isIgnored(bounds.pos.y - old->pos.y))
            bounds.pos.y = old->pos.y;
        if (const auto it = pulled_.find(id); it != pulled_.end())
            bounds.pos = bounds.pos + it->second;
        return bounds;
    }

    bool hasPosition(ViewId id) const {
        const Vec2 size = view().nodes.at(id).bounds.size;
        return mode_ == TidyMode::Positions && (size.x > 0.0f || size.y > 0.0f);
    }

    // Changed by hand, not by "Fit to content", which sets autoSize.
    bool isResized(ViewId id) const {
        const NodeView& node = view().nodes.at(id);
        const Placement* old = recorded(id);
        return old && !node.autoSize && !same(node.bounds.size, old->size);
    }

    Vec2 shiftOf(ViewId id) const {
        const Placement* old = recorded(id);
        const auto node = view().nodes.find(id);
        if (!old || node == view().nodes.end() || isResized(id))
            return {};
        return boundsOf(id).pos - old->pos;
    }

    ViewId nodeOf(ElementId element) const {
        const auto it = nodeByElement_.find(element);
        return it == nodeByElement_.end() ? ViewId{} : it->second;
    }

    void readContainers() {
        for (const auto& [id, node] : view().nodes)
            nodeByElement_.emplace(node.element, id);
        containers_.push_back({interaction_, {}, kNone, true, kTop + kHeadHeight - together_, 0.0f, {}});
        containerByElement_.emplace(interaction_, 0);
        for (std::size_t c = 0; c < containers_.size(); ++c) { // grows
            const ElementId owner = containers_[c].element;
            for (const ElementId id : project().get(owner).children) {
                const ViewId node = nodeOf(id);
                if (!node || !findKind(project(), id, K::CombinedFragment))
                    continue;
                std::vector<std::pair<ElementId, ViewId>> operands;
                for (const ElementId operand : operandsOf(project(), id))
                    if (const ViewId v = nodeOf(operand))
                        operands.emplace_back(operand, v);
                // The body of a fragment belongs to its operands; with only one,
                // dragging it means the fragment.
                if (operands.size() == 1 && recorded(node) && same(shiftOf(node), {}) && !isResized(node))
                    if (const Vec2 shift = shiftOf(operands.front().second); !same(shift, {}))
                        pulled_[node] = shift;

                Item fragment;
                fragment.kind = Item::Kind::Fragment;
                fragment.element = id;
                fragment.view = node;
                fragment.placed = hasPosition(node) && (c == 0 || containers_[c].placed);
                readBounds(fragment);
                const int index = add(std::move(fragment));
                for (const auto& [operand, v] : operands) {
                    Container container;
                    container.element = operand;
                    container.view = v;
                    container.fragment = index;
                    container.placed = items_[index].placed && hasPosition(v);
                    const Rect bounds = boundsOf(v);
                    container.y = bounds.min().y;
                    container.bottom = bounds.max().y;
                    const int number = static_cast<int>(containers_.size());
                    containerByElement_.emplace(operand, number);
                    containerByView_.emplace(v, number);
                    items_[index].operands.push_back(number);
                    modelParent_[number] = static_cast<int>(c);
                    containers_.push_back(std::move(container));
                }
            }
        }
        // Operands were stored next to each other in model order; places decide.
        for (Item& item : items_)
            sortOperands(item);
    }

    void sortOperands(Item& fragment) {
        std::vector<int> sorted;
        for (const int c : fragment.operands)
            if (containers_[c].placed)
                sorted.push_back(c);
        std::stable_sort(sorted.begin(), sorted.end(), [&](int a, int b) {
            return containers_[a].y + containers_[a].bottom < containers_[b].y + containers_[b].bottom;
        });
        int previous = kNone;
        for (const int c : fragment.operands) {
            if (!containers_[c].placed)
                sorted.insert(previous == kNone ? sorted.begin() : std::find(sorted.begin(), sorted.end(), previous) + 1, c);
            previous = c;
        }
        fragment.operands = std::move(sorted);
    }

    void readBounds(Item& item) {
        const Rect bounds = boundsOf(item.view);
        item.y = bounds.min().y;
        item.bottom = bounds.max().y;
        item.left = bounds.min().x;
        item.right = bounds.max().x;
        readGap(item);
    }

    void readGap(Item& item) {
        if (const Placement* old = recorded(item.view)) {
            item.oldGap = item.part == 0 ? old->gap.x : old->gap.y;
            item.oldPrevious = old->previous;
        }
    }

    int add(Item item) {
        items_.push_back(std::move(item));
        return static_cast<int>(items_.size()) - 1;
    }

    // An operand without a place means that its content follows the model, too.
    bool placeUnknown(ElementId element) const {
        const auto it = containerByElement_.find(containerOf(project(), element));
        for (int c = it == containerByElement_.end() ? 0 : it->second; c != 0; c = modelParent_.at(c))
            if (!containers_[c].placed)
                return true;
        return false;
    }

    // Two events of one message need two heights if something else happens in
    // between, for example when messages overtake each other.
    bool isSplitInModel(const MessageData& m) const {
        const ElementId owner = containerOf(project(), m.sendEvent);
        if (!owner || owner != containerOf(project(), m.receiveEvent))
            return false;
        bool between = false;
        for (const ElementId id : project().get(owner).children) {
            if (id == m.sendEvent || id == m.receiveEvent) {
                if (between)
                    return false;
                between = id == m.sendEvent;
                if (!between)
                    return false;
                continue;
            }
            if (between && (shownEvents_.contains(id) || nodeOf(id)) &&
                !findKind(project(), id, K::ExecutionSpecification))
                return true;
        }
        return false;
    }

    void readMessages() {
        for (const auto& [id, edge] : view().edges)
            if (const MessageData* m = message(project(), edge.element))
                shownEvents_.insert({m->sendEvent, m->receiveEvent});
        std::set<ElementId> seen;
        for (const auto& [id, edge] : view().edges) {
            const MessageData* m = message(project(), edge.element);
            if (!m || seen.contains(edge.element))
                continue;
            const auto usable = [&](ElementId event) {
                return occurrence(project(), event) && !itemOfEvent_.contains(event);
            };
            const bool sends = usable(m->sendEvent);
            const bool receives = usable(m->receiveEvent) && m->receiveEvent != m->sendEvent;
            const int from = sends ? lineOfEvent(m->sendEvent) : kNone;
            const int to = receives ? lineOfEvent(m->receiveEvent) : kNone;
            if ((!sends && !receives) || (sends && from == kNone) || (receives && to == kNone))
                continue; // an end is not on this diagram
            seen.insert(edge.element);

            Item item;
            item.element = edge.element;
            item.view = id;
            item.placed = mode_ == TidyMode::Positions && !edge.bends.empty() &&
                          !placeUnknown(sends ? m->sendEvent : m->receiveEvent);
            for (const int line : {from, to})
                if (line != kNone && !holds(item.lines, line))
                    item.lines.push_back(line);
            const float first = edge.bends.empty() ? 0.0f : edge.bends.front().y;
            const float second = edge.bends.size() < 2 ? first : std::max(first, edge.bends[1].y);
            item.split = sends && receives &&
                         (from == to || (item.placed ? second > first + 0.5f : isSplitInModel(*m)));
            item.y = item.bottom = first;
            const Placement* old = recorded(id);
            if (item.placed && old) {
                float moved = first - old->pos.y;
                if (isIgnored(moved))
                    moved = 0.0f;
                item.dragged = !same(moved, 0.0f);
                item.y = item.bottom = old->pos.y + moved;
            }
            item.fresh = edge.bends.size() < 2;
            float height = second - first;
            if (item.split && from == to && item.placed && old && !item.fresh) {
                if (old->size.y > 0.0f)
                    height = old->size.y;
                else if (old->gap.y > 0.0f && !isSplitInModel(*m))
                    height = old->gap.y; // nothing in between
                if (!same(height, second - first)) { // keeps its place in time
                    stretching_ = true;
                    item.dragged = false;
                    item.place = old->pos.y;
                }
            }
            if (!sends || !receives) {
                const float axis = lines_[item.lines.front()].axis;
                const bool follows = old && !item.dragged && !edge.bends.empty() && same(edge.bends[0].x, old->pos.x);
                item.loose = edge.bends.empty() ? 0.0f : edge.bends[0].x - (follows ? old->size.x : axis);
            }
            readGap(item);
            if (sends)
                item.events.push_back(m->sendEvent);
            if (receives && !item.split)
                item.events.push_back(m->receiveEvent);
            Item receiving = item;
            const int index = add(std::move(item));
            for (const ElementId event : items_[index].events)
                itemOfEvent_[event] = index;
            if (receiving.split) {
                receiving.part = 1;
                receiving.events = {m->receiveEvent};
                receiving.height = height;
                if (receiving.place)
                    *receiving.place += height;
                receiving.y = receiving.bottom = receiving.y + (second - first);
                readGap(receiving);
                itemOfEvent_[m->receiveEvent] = add(std::move(receiving));
            }
            if (m->sort == MessageSort::CreateMessage && to != kNone && from != to && lines_[to].create == kNone)
                lines_[to].create = index;
        }
    }

    void readNodes() {
        for (const auto& [id, node] : view().nodes) {
            const Element* element = project().find(node.element);
            if (!element || nodeOf(node.element) != id)
                continue;
            Item item;
            item.element = element->id;
            item.view = id;
            if (element->kind == K::DestructionOccurrence) {
                const int line = lineOfEvent(element->id);
                if (itemOfEvent_.contains(element->id) || line == kNone)
                    continue;
                item.lines = {line};
                item.events = {element->id};
                readBounds(item);
                item.y = item.bottom = boundsOf(id).center().y;
            } else if (element->kind == K::InteractionUse) {
                item.kind = Item::Kind::Block;
                readBounds(item);
            } else if (const auto* e = element->tryAs<ExecutionData>()) {
                const int line = lineOf(e->covered);
                if (line == kNone || occurrence(project(), e->start) || occurrence(project(), e->finish))
                    continue; // follows its events
                item.kind = Item::Kind::Block;
                item.lines = {line};
                readBounds(item);
            } else {
                continue;
            }
            item.placed = hasPosition(id) && !placeUnknown(element->id);
            itemOfEvent_[item.element] = add(std::move(item));
        }
        for (std::size_t i = 0; i < items_.size(); ++i)
            if (items_[i].kind == Item::Kind::Fragment)
                itemOfEvent_[items_[i].element] = static_cast<int>(i);
    }

    // The height an event had after the last tidying.
    std::optional<float> homeOf(ElementId event) const {
        const auto it = itemOfEvent_.find(event);
        if (it == itemOfEvent_.end() || items_[it->second].kind != Item::Kind::Row)
            return std::nullopt;
        const Item& item = items_[it->second];
        const Placement* old = recorded(item.view);
        if (!old)
            return std::nullopt;
        if (!view().edges.contains(item.view))
            return old->pos.y + old->size.y * 0.5f; // a cross
        return old->pos.y + item.height;
    }

    // The length of a bar says which events it connects. This is worked out
    // anew every time, as an earlier step of the same drag may have changed the
    // model already.
    void readExecutions() {
        for (const auto& [id, element] : project().elements()) {
            const auto* data = element.tryAs<ExecutionData>();
            if (!data)
                continue;
            const bool hasStart = occurrence(project(), data->start) != nullptr;
            const bool hasFinish = occurrence(project(), data->finish) != nullptr;
            if (!hasStart && !hasFinish)
                continue;
            Execution e{id, nodeOf(id), hasStart ? data->start : data->finish, hasFinish ? data->finish : data->start};
            if (!itemOfEvent_.contains(e.start))
                continue; // not on this diagram
            const Placement* old = e.view ? recorded(e.view) : nullptr;
            if (old && hasStart && hasFinish && mode_ == TidyMode::Positions && !moveEnds(e, *old))
                readBar(e, *old);
            if (e.view)
                readTail(e, old);
            executions_.push_back(e);
        }
    }

    // The reply that ends this execution, which starts with the call it answers.
    bool endsWithReply(const Execution& e) const {
        const OccurrenceData* finish = occurrence(project(), e.finish);
        const MessageData* reply = finish ? message(project(), finish->message) : nullptr;
        if (!reply || reply->sort != MessageSort::Reply || reply->sendEvent != e.finish)
            return false;
        const MessageData* call = message(project(), reply->replyTo);
        return call && call->receiveEvent == e.start;
    }

    // Moves the message of an event, as if it had been dragged itself.
    void moveEvent(ElementId event, float to) {
        const auto home = homeOf(event);
        if (!home)
            return;
        int index = itemOfEvent_.at(event);
        if (items_[index].part == 1)
            --index;
        const float by = to - *home;
        for (const int i : {index, index + 1}) {
            if (i > index && !items_[index].split)
                break;
            items_[i].y += by;
            items_[i].bottom += by;
            items_[i].dragged = true;
        }
    }

    // The bar of an answered call lies between the two messages, so that dragging
    // one of its edges moves the message there. False for all other bars.
    bool moveEnds(const Execution& e, const Placement& old) {
        if (!isResized(e.view) || !endsWithReply(e))
            return false;
        const Rect& now = view().nodes.at(e.view).bounds;
        if (!same(now.min().y, old.pos.y))
            moveEvent(e.start, now.min().y);
        if (!same(now.max().y, old.pos.y + old.size.y))
            moveEvent(e.finish, now.max().y);
        return true;
    }

    // How far the bar goes on after its last event.
    void readTail(Execution& e, const Placement* old) {
        if (e.start != e.finish)
            e.tail = 0.0f;
        if (endsWithReply(e) || !hasPosition(e.view))
            return;
        const Rect& now = view().nodes.at(e.view).bounds;
        if (!old) {
            if (e.start == e.finish)
                e.tail = now.size.y;
            return;
        }
        const auto home = homeOf(e.finish);
        if (!home)
            return;
        const float bottom = isResized(e.view) ? now.max().y : old->pos.y + old->size.y;
        e.tail = std::max(bottom - *home, e.tail);
        if (isResized(e.view) && e.start != e.finish && e.tail < kSnap)
            e.tail = 0.0f; // exactly to the event
        for (std::size_t i = 0; i < items_.size(); ++i)
            if (const Placement* frame = recorded(items_[i].view);
                frame && items_[i].part == 0 && items_[i].kind != Item::Kind::Row && frame->pos.y > *home && frame->pos.y < bottom)
                e.passes.insert(static_cast<int>(i));
    }

    void readBar(Execution& e, const Placement& old) {
        const bool resized = isResized(e.view);
        const Rect bar = resized ? view().nodes.at(e.view).bounds : Rect{old.pos, old.size};
        const float top = bar.min().y;
        const float bottom = bar.max().y;
        struct Candidate {
            float y;
            ElementId event;
            ViewId container;
        };
        std::vector<Candidate> candidates;
        const ElementId covered = project().get(e.element).as<ExecutionData>().covered;
        for (const auto& [event, index] : itemOfEvent_)
            if (const auto home = homeOf(event); home && lifelineOf(project(), event) == covered)
                candidates.push_back({*home, event, recorded(items_[index].view)->container});
        std::sort(candidates.begin(), candidates.end(),
                  [](const Candidate& a, const Candidate& b) { return std::tie(a.y, a.event) < std::tie(b.y, b.event); });
        if (!resized) { // unless the model has changed meanwhile, everything is known
            const auto from = homeOf(e.start);
            const auto to = homeOf(e.finish);
            if (!from || !to)
                return;
            const ViewId container = recorded(items_[itemOfEvent_.at(e.start)].view)->container;
            const bool more = std::any_of(candidates.begin(), candidates.end(), [&](const Candidate& c) {
                return c.container == container && c.y > *to + 0.5f && c.y <= bottom + 0.5f;
            });
            if (same(*from, top) && *to <= bottom + kTolerance && !more)
                return;
        }
        const auto start = std::find_if(candidates.begin(), candidates.end(),
                                        [&](const Candidate& c) { return c.y >= top - 0.5f; });
        if (start == candidates.end())
            return;
        e.start = e.finish = start->event;
        for (auto it = start; it != candidates.end() && it->y <= bottom + 0.5f; ++it)
            if (it->container == start->container)
                e.finish = it->event;
    }

    // --- Where the user put things -------------------------------------------

    bool isWithin(int container, int fragment) const {
        for (int c = container; c > 0; c = modelParent_.at(c))
            if (containers_[c].fragment == fragment)
                return true;
        return false;
    }

    bool touches(const Item& fragment, const std::vector<int>& lines) const {
        return std::any_of(lines.begin(), lines.end(), [&](int i) {
            return lines_[i].axis >= fragment.left && lines_[i].axis <= fragment.right;
        });
    }

    std::vector<int> linesOf(const Item& item) const {
        if (!item.lines.empty())
            return item.lines;
        std::vector<int> lines;
        for (std::size_t i = 0; i < lines_.size(); ++i)
            if (lines_[i].axis >= item.left && lines_[i].axis <= item.right)
                lines.push_back(static_cast<int>(i));
        return lines;
    }

    int operandAt(const Item& fragment, float y) const {
        int result = kNone;
        for (const int c : fragment.operands)
            if (containers_[c].placed && (result == kNone || y >= containers_[c].y))
                result = c;
        return result;
    }

    // The innermost operand at this height, on one of the lifelines.
    int containerAt(const Item& item, int self) const {
        const std::vector<int> lines = linesOf(item);
        int best = 0;
        float height = 0.0f;
        for (std::size_t i = 0; i < items_.size(); ++i) {
            const Item& f = items_[i];
            const int index = static_cast<int>(i);
            if (f.kind != Item::Kind::Fragment || !f.placed || index == self || item.y < f.y || item.y >= f.bottom ||
                !touches(f, lines))
                continue;
            const int operand = operandAt(f, item.y);
            if (operand == kNone || isWithin(operand, self))
                continue;
            if (best == 0 || f.bottom - f.y < height) {
                best = operand;
                height = f.bottom - f.y;
            }
        }
        return best;
    }

    void findContainers() {
        for (std::size_t i = 0; i < items_.size(); ++i) {
            Item& item = items_[i];
            const int self = static_cast<int>(i);
            if (!item.placed)
                continue;
            if (item.part == 1) {
                item.container = items_[i - 1].container; // stays with the sending end
                item.y = item.bottom = item.y + (items_[i - 1].y - unshifted_);
                continue;
            }
            unshifted_ = item.y;
            const Placement* old = recorded(item.view);
            int container = kNone;
            Vec2 shift;
            if (old && !old->container)
                container = 0;
            else if (old)
                if (const auto it = containerByView_.find(old->container); it != containerByView_.end() && containers_[it->second].placed) {
                    container = it->second;
                    shift = shiftOf(old->container);
                }
            if (item.kind == Item::Kind::Row && view().edges.contains(item.view)) {
                if (container != kNone && !item.dragged)
                    item.y = item.bottom = item.y + shift.y; // lines do not move with a fragment by themselves
            } else if (old) {
                item.dragged = !same(shiftOf(item.view), shift);
            }
            const bool stays = container != kNone && !item.dragged && !isWithin(container, self);
            item.container = stays ? container : containerAt(item, self);
        }
        // Two fragments cannot contain each other.
        for (std::size_t i = 0; i < items_.size(); ++i) {
            if (items_[i].kind != Item::Kind::Fragment || !items_[i].placed)
                continue;
            int c = items_[i].container;
            std::size_t steps = 0;
            while (c > 0 && steps++ <= containers_.size())
                c = std::max(items_[containers_[c].fragment].container, 0);
            if (c > 0)
                items_[i].container = 0;
        }
    }

    // Making a fragment or an operand larger or smaller decides what lies in it.
    // The same goes for a new one drawn over existing messages.
    void applyResizing() {
        for (std::size_t i = 0; i < items_.size(); ++i) {
            Item& f = items_[i];
            if (f.kind != Item::Kind::Fragment || !f.placed || f.operands.empty())
                continue;
            std::vector<int> operands;
            for (const int c : f.operands)
                if (containers_[c].placed)
                    operands.push_back(c);
            if (operands.empty())
                continue;
            bool changed = !recorded(f.view) && hasRecord_;
            std::vector<float> borders{containers_[operands.front()].y};
            for (const int c : operands)
                borders.push_back(containers_[c].bottom);
            const auto move = [&](std::size_t border, float y) {
                borders[border] = y;
                changed = true;
            };
            for (std::size_t n = 0; n < operands.size(); ++n) {
                const Container& c = containers_[operands[n]];
                if (!isResized(c.view))
                    continue;
                const Placement& old = *recorded(c.view);
                if (!same(c.y, old.pos.y))
                    move(n, c.y);
                if (!same(c.bottom, old.pos.y + old.size.y))
                    move(n + 1, c.bottom);
            }
            if (isResized(f.view)) {
                const Placement& old = *recorded(f.view);
                if (!same(f.y, old.pos.y))
                    move(0, f.y + kFragmentHeader);
                if (!same(f.bottom, old.pos.y + old.size.y))
                    move(borders.size() - 1, f.bottom);
            }
            if (!changed)
                continue;
            for (std::size_t n = 1; n < borders.size(); ++n)
                borders[n] = std::max(borders[n], borders[n - 1]);
            f.y = borders.front() - kFragmentHeader;
            f.bottom = borders.back();
            for (std::size_t n = 0; n < operands.size(); ++n) {
                containers_[operands[n]].y = borders[n];
                containers_[operands[n]].bottom = borders[n + 1];
            }
            for (std::size_t j = 0; j < items_.size(); ++j) {
                Item& item = items_[j];
                const bool inside = holds(operands, item.container);
                if (j == i || !item.placed || item.part == 1 || (!inside && item.container != f.container))
                    continue;
                const bool two = item.split && j + 1 < items_.size();
                const float bottom = two ? items_[j + 1].y : item.bottom;
                const bool covers = item.y >= f.y && bottom <= f.bottom && (inside || touches(f, linesOf(item)));
                item.container = covers ? operandAt(f, item.y) : f.container;
                if (two)
                    items_[j + 1].container = item.container;
            }
        }
    }

    // --- The new order -------------------------------------------------------

    void sortByPosition() {
        for (std::size_t i = 0; i < items_.size(); ++i)
            if (items_[i].placed)
                containers_[std::max(items_[i].container, 0)].items.push_back(static_cast<int>(i));
        for (Container& c : containers_)
            std::stable_sort(c.items.begin(), c.items.end(), [&](int a, int b) {
                const Item& x = items_[a];
                const Item& y = items_[b];
                const float from = x.place.value_or(x.y), to = y.place.value_or(y.y);
                return std::tie(from, x.dragged, x.element, x.part) < std::tie(to, y.dragged, y.element, y.part);
            });
    }

    void insertAfter(int item, int previous, int container) {
        auto& items = containers_[container].items;
        const auto it = previous == kNone ? items.end() : std::find(items.begin(), items.end(), previous);
        items.insert(it == items.end() ? items.begin() : it + 1, item);
        items_[item].container = container;
        inserted_.insert(item);
    }

    // Everything without a place of its own follows its predecessor in the model.
    void insertByModel() {
        for (std::size_t i = 0; i < items_.size(); ++i)
            if (items_[i].placed)
                inserted_.insert(static_cast<int>(i));
        std::set<ElementId> bars;
        for (const Execution& e : executions_)
            bars.insert(e.element);
        for (std::size_t c = 0; c < containers_.size(); ++c) {
            const int container = static_cast<int>(c);
            int previous = kNone; // of any kind, wherever it is now
            int neighbor = kNone; // the last one still in this container
            for (const ElementId id : project().get(containers_[c].element).children) {
                if (!isTimed(project().get(id).kind) || bars.contains(id))
                    continue;
                const auto known = itemOfEvent_.find(id);
                int index = known == itemOfEvent_.end() ? kNone : known->second;
                if (index == kNone) {
                    Item hidden;
                    hidden.kind = Item::Kind::Hidden;
                    hidden.element = id;
                    hidden.events = {id};
                    index = add(std::move(hidden));
                    insertAfter(index, previous, previous == kNone ? container : items_[previous].container);
                } else if (!inserted_.contains(index)) {
                    // A reply created together with its call stays with it.
                    const bool together = previous != kNone && !recorded(items_[previous].view);
                    insertAfter(index, together ? previous : neighbor,
                                together ? items_[previous].container : container);
                }
                previous = index;
                if (items_[index].container == container)
                    neighbor = index;
            }
        }
        for (std::size_t i = 0; i < items_.size(); ++i) // owned by something else in a damaged model
            if (!inserted_.contains(static_cast<int>(i))) {
                const auto& items = containers_[0].items;
                insertAfter(static_cast<int>(i), items.empty() ? kNone : items.back(), 0);
            }
        for (std::size_t i = 0; i + 1 < items_.size(); ++i)
            if (items_[i].split && items_[i].part == 0)
                keepAfter(static_cast<int>(i), static_cast<int>(i) + 1);
        numberItems();
    }

    void removeItem(int item) {
        auto& items = containers_[items_[item].container].items;
        items.erase(std::remove(items.begin(), items.end(), item), items.end());
    }

    // Moves `second` directly behind `first` if it is before it or elsewhere.
    void keepAfter(int first, int second) {
        const auto& items = containers_[items_[first].container].items;
        const auto a = std::find(items.begin(), items.end(), first);
        if (std::find(a, items.end(), second) != items.end())
            return;
        removeItem(second);
        insertAfter(second, first, items_[first].container);
    }

    void numberItems() {
        int next = 0;
        std::vector<std::pair<int, std::size_t>> open{{0, 0}}; // container, position
        while (!open.empty()) {
            const auto [c, position] = open.back();
            if (position >= containers_[c].items.size()) {
                open.pop_back();
                continue;
            }
            ++open.back().second;
            Item& item = items_[containers_[c].items[position]];
            item.order = next++;
            for (auto it = item.operands.rbegin(); it != item.operands.rend(); ++it)
                open.emplace_back(*it, 0);
        }
    }

    // From the outside in: the containers around an item.
    std::vector<int> pathOf(int item) const {
        std::vector<int> path;
        for (int c = items_[item].container; c > 0; c = items_[containers_[c].fragment].container)
            path.push_back(c);
        path.push_back(0);
        std::reverse(path.begin(), path.end());
        return path;
    }

    // Nothing can happen on a lifeline before it is created.
    void keepCreationFirst() {
        for (std::size_t l = 0; l < lines_.size(); ++l) {
            const int create = lines_[l].create;
            if (create == kNone)
                continue;
            int first = kNone;
            for (std::size_t i = 0; i < items_.size(); ++i)
                if (static_cast<int>(i) != create && items_[i].kind == Item::Kind::Row &&
                    holds(items_[i].lines, static_cast<int>(l)) && items_[i].order < items_[create].order &&
                    (first == kNone || items_[i].order < items_[first].order))
                    first = static_cast<int>(i);
            if (first == kNone)
                continue;
            const std::vector<int> mine = pathOf(create);
            const std::vector<int> other = pathOf(first);
            std::size_t common = 0;
            while (common + 1 < mine.size() && common + 1 < other.size() && mine[common + 1] == other[common + 1])
                ++common;
            const int before = common + 1 < other.size() ? containers_[other[common + 1]].fragment : first;
            removeItem(create);
            auto& items = containers_[other[common]].items;
            items.insert(std::find(items.begin(), items.end(), before), create);
            items_[create].container = other[common];
            numberItems();
        }
    }

    void keepRepliesAfterCalls() {
        for (std::size_t i = 0; i < items_.size(); ++i) {
            const Item& reply = items_[i];
            const MessageData* m = reply.kind == Item::Kind::Row ? message(project(), reply.element) : nullptr;
            if (!m || m->sort != MessageSort::Reply || reply.part == 1)
                continue;
            const MessageData* call = message(project(), m->replyTo);
            const auto received = call ? itemOfEvent_.find(call->receiveEvent) : itemOfEvent_.end();
            if (received == itemOfEvent_.end() || items_[received->second].element != m->replyTo)
                continue;
            const int before = received->second;
            if (items_[before].order < reply.order) // also in another fragment
                continue;
            const int index = static_cast<int>(i);
            keepAfter(before, index);
            if (reply.split)
                keepAfter(index, index + 1);
            numberItems();
        }
    }

    std::vector<ElementId> elementsOf(const Item& item) const {
        if (item.kind == Item::Kind::Fragment || item.kind == Item::Kind::Block)
            return {item.element};
        std::vector<ElementId> elements;
        for (const ElementId event : item.events) {
            elements.push_back(event);
            for (const Execution& e : executions_)
                if (e.start == event)
                    elements.push_back(e.element);
        }
        return elements;
    }

    // The children that have an order, per owner; outer ones first.
    std::vector<std::pair<ElementId, std::vector<ElementId>>> order() const {
        std::vector<std::pair<ElementId, std::vector<ElementId>>> result;
        std::vector<int> open{0};
        for (std::size_t n = 0; n < open.size(); ++n) {
            const Container& c = containers_[open[n]];
            std::vector<ElementId> elements;
            for (const int i : c.items) {
                const std::vector<ElementId> own = elementsOf(items_[i]);
                elements.insert(elements.end(), own.begin(), own.end());
            }
            result.emplace_back(c.element, std::move(elements));
            for (const int i : c.items) {
                if (items_[i].kind != Item::Kind::Fragment)
                    continue;
                std::vector<ElementId> operands;
                for (const int operand : items_[i].operands)
                    operands.push_back(containers_[operand].element);
                result.emplace_back(items_[i].element, std::move(operands));
                open.insert(open.end(), items_[i].operands.begin(), items_[i].operands.end());
            }
        }
        return result;
    }

    // Lifelines are listed from left to right; hidden ones keep their place.
    void sortLifelines(std::vector<ElementId>& children) const {
        std::vector<ElementId> sorted;
        for (const Line& line : lines_)
            if (std::find(children.begin(), children.end(), line.element) != children.end() &&
                std::find(sorted.begin(), sorted.end(), line.element) == sorted.end())
                sorted.push_back(line.element);
        std::size_t next = 0;
        for (ElementId& id : children)
            if (std::find(sorted.begin(), sorted.end(), id) != sorted.end())
                id = sorted[next++];
    }

    // --- Heights -------------------------------------------------------------

    bool creates(const Item& item) const {
        return std::any_of(lines_.begin(), lines_.end(), [&](const Line& line) {
            return line.create != kNone && &items_[line.create] == &item;
        });
    }

    float minimumGap(const Item* before, const Item& item, bool outside) const {
        if (!before)
            return !outside ? kOperandTop : creates(item) ? kCreateGap : item.kind == Item::Kind::Row ? kFirstRow : kBlockGap;
        const bool row = item.kind == Item::Kind::Row;
        if (creates(*before) || creates(item))
            return kCreateGap;
        if (before->kind != Item::Kind::Row)
            return row ? kLoopHeight : kBlockGap;
        if (!row)
            return kRowGap;
        const bool chosen = item.placed && !item.fresh;
        if (item.part == 1 && before->element == item.element)
            return chosen ? kLeastLoopHeight : kLoopHeight;
        const MessageData* m = message(project(), item.element);
        if (m && m->sort == MessageSort::Reply && m->replyTo == before->element)
            return item.placed ? kLeastReplyGap : kReplyGap;
        return chosen && item.split && item.lines.size() == 1 ? kLoopGap : kRowGap;
    }

    // The lowest head among the lifelines that an item touches.
    float lowestHead(const Item& item) const {
        float head = kTop;
        for (const int line : isFrame(item) ? item.covered : item.lines)
            if (lines_[line].create == kNone)
                head = std::max(head, lines_[line].head);
        return head;
    }

    // Nothing happens on a lifeline above its head.
    float earliest(const Item& item) const {
        const float head = lowestHead(item);
        return head <= kTop ? 0.0f : head + kHeadHeight + (item.kind == Item::Kind::Row ? kFirstRow : kBlockGap);
    }

    // Distances survive as far as there is room. If something between two items
    // has gone, the hole it left is closed.
    float layoutContainer(int number, float top) {
        Container& c = containers_[number];
        c.top = top;
        const Item* before = nullptr;
        float end = top;
        float old = c.y; // where the predecessor ended before
        for (const int i : c.items) {
            Item& item = items_[i];
            if (item.kind == Item::Kind::Hidden)
                continue;
            const float least = minimumGap(before, item, number == 0);
            item.previous = before ? before->view : c.view;
            float gap = least;
            if (item.placed && c.placed) {
                gap = item.y - (stretching_ ? end : old); // the others stay where they are if they can
                if (!stretching_ && !item.dragged && item.oldGap >= 0.0f && item.oldPrevious != item.previous)
                    gap = std::min(gap, item.oldGap);
                gap = std::max(gap, least);
            }
            gap = std::max(gap, earliest(item) - end);
            item.gap = gap;
            item.top = item.end = end + gap;
            if (item.kind == Item::Kind::Fragment) {
                item.end += kFragmentHeader;
                for (const int operand : item.operands)
                    item.end = layoutContainer(operand, item.end);
            } else if (item.kind == Item::Kind::Block) {
                item.end += item.lines.empty() ? kUseHeight
                            : item.placed      ? std::max(item.bottom - item.y, kBarHeight)
                                               : kFreeBarHeight;
            }
            old = item.placed ? item.bottom : old + gap + (item.end - item.top);
            end = item.end;
            before = &item;
        }
        if (number == 0)
            c.end = end;
        else if (!before)
            c.end = top + kOperandHeight;
        else
            c.end = end + (before->kind == Item::Kind::Row ? kOperandBottom : kBlockGap);
        if (number != 0)
            for (const Execution& e : executions_) // the operand makes room for its bars
                if (const auto it = itemOfEvent_.find(e.finish); it != itemOfEvent_.end() && e.view && items_[it->second].container == number)
                    if (const int line = lineOf(project().get(e.element).as<ExecutionData>().covered); line != kNone)
                        c.end = std::max(c.end, endOf(e, line) + kBarMargin);
        return c.end;
    }

    void layoutTime() {
        layoutContainer(0, kTop + kHeadHeight);
        numberItems();
    }

    // --- Lifelines and widths ------------------------------------------------

    std::vector<int> modelCover(ElementId element) const {
        std::vector<int> lines;
        const Element& e = project().get(element);
        const auto& covered = e.kind == K::CombinedFragment ? e.as<CombinedFragmentData>().covered
                                                            : e.as<InteractionUseData>().covered;
        for (const ElementId id : covered)
            if (const int line = lineOf(id); line != kNone)
                lines.push_back(line);
        return lines;
    }

    bool isBreak(const Item& item) const {
        return item.kind == Item::Kind::Fragment &&
               project().get(item.element).as<CombinedFragmentData>().interactionOperator == InteractionOperator::Break;
    }

    // From the first to the last lifeline that a fragment or its content touches.
    void cover(int index) {
        Item& item = items_[index];
        std::vector<int> lines;
        const NodeView& node = view().nodes.at(item.view);
        if (!item.placed || node.autoSize)
            lines = modelCover(item.element);
        else
            lines = linesOf(item);
        for (const int operand : item.operands)
            for (const int i : containers_[operand].items) {
                Item& inner = items_[i];
                if (isFrame(inner))
                    cover(i);
                const auto& more = isFrame(inner) ? inner.covered : inner.lines;
                lines.insert(lines.end(), more.begin(), more.end());
            }
        if (lines.empty() && !lines_.empty()) { // the nearest one
            const float center = (item.left + item.right) * 0.5f;
            int best = 0;
            for (std::size_t i = 1; i < lines_.size(); ++i)
                if (std::abs(lines_[i].axis - center) < std::abs(lines_[best].axis - center))
                    best = static_cast<int>(i);
            lines = {best};
        }
        spread(item, lines);
    }

    static void spread(Item& item, const std::vector<int>& lines) {
        item.covered.clear();
        if (lines.empty())
            return;
        const auto [low, high] = std::minmax_element(lines.begin(), lines.end());
        for (int i = *low; i <= *high; ++i)
            item.covered.push_back(i);
    }

    // 17.12.3.7: a break covers everything that the enclosing fragment covers.
    void coverBreaks(int container, const std::vector<int>& around) {
        for (const int i : containers_[container].items) {
            Item& item = items_[i];
            if (isBreak(item))
                spread(item, around);
            for (const int operand : item.operands)
                coverBreaks(operand, item.covered);
        }
    }

    static bool isFrame(const Item& item) {
        return item.kind == Item::Kind::Fragment || (item.kind == Item::Kind::Block && item.lines.empty());
    }

    float looseEnd(const Item& item) const {
        const MessageData* m = message(project(), item.element);
        const float least = std::max(kLooseLength, textWidth(toUmlText(project(), item.element)) + 20.0f);
        const bool found = m && !occurrence(project(), m->sendEvent);
        if (item.loose == 0.0f)
            return found ? -least : least;
        return item.loose < 0.0f ? std::min(item.loose, -least) : std::max(item.loose, least);
    }

    bool isLoose(const Item& item) const {
        const MessageData* m = item.kind == Item::Kind::Row ? message(project(), item.element) : nullptr;
        return m && item.events.size() == 1 && !item.split;
    }

    // Left and right border of a fragment for the current lifelines.
    void frame(Item& item) {
        const float width = std::max(item.right - item.left, 120.0f);
        float left = item.left;
        float right = left + width;
        if (!item.covered.empty()) {
            const Line& first = lines_[item.covered.front()];
            const Line& last = lines_[item.covered.back()];
            left = first.axis - first.width * 0.5f;
            right = last.axis + last.width * 0.5f;
        } else if (item.kind == Item::Kind::Fragment) { // no lifelines at all: it keeps its size
            left += kBlockGap;
            right -= kBlockGap;
        }
        if (item.kind == Item::Kind::Block) {
            const Element* target = project().find(project().get(item.element).as<InteractionUseData>().refersTo);
            item.left = left;
            item.right = std::max(right, left + textWidth(target ? target->name : "") + 20.0f);
            return;
        }
        float text = textWidth(operatorText(project(), item.element)) + 40.0f;
        for (const int operand : item.operands) {
            text = std::max(text, textWidth(toUmlText(project(), containers_[operand].element)) + 20.0f);
            for (const int i : containers_[operand].items) {
                Item& inner = items_[i];
                if (isFrame(inner)) {
                    frame(inner);
                    left = std::min(left, inner.left);
                    right = std::max(right, inner.right);
                } else if (isLoose(inner)) {
                    const float x = lines_[inner.lines.front()].axis + looseEnd(inner);
                    left = std::min(left, x);
                    right = std::max(right, x);
                } else if (inner.kind == Item::Kind::Row && inner.split && inner.lines.size() == 1) {
                    right = std::max(right, loopEnd(inner));
                }
            }
        }
        item.left = left - kBlockGap;
        item.right = std::max(right + kBlockGap, item.left + text);
    }

    // The right end of the text beside a message to the same lifeline.
    float loopEnd(const Item& item) const {
        return lines_[item.lines.front()].axis + kLoopWidth + 2 * kBarWidth + textWidth(toUmlText(project(), item.element));
    }

    void coverAll() {
        for (const int i : containers_[0].items)
            if (isFrame(items_[i]))
                cover(i);
        std::vector<int> all;
        for (std::size_t i = 0; i < lines_.size(); ++i)
            all.push_back(static_cast<int>(i));
        coverBreaks(0, all);
        for (const int i : containers_[0].items) // a break inside may have grown
            if (items_[i].kind == Item::Kind::Fragment)
                growCover(i);
    }

    void layoutLines() {
        struct Distance {
            std::size_t from, to;
            float least;
        };
        std::vector<Distance> distances;
        const auto half = [&](std::size_t i) { return lines_[i].width * 0.5f; };
        for (std::size_t i = 0; i + 1 < lines_.size(); ++i)
            distances.push_back({i, i + 1, std::ceil(half(i) + half(i + 1) + kHeadGap)});
        for (const Item& item : items_) {
            if (item.kind != Item::Kind::Row || item.part == 1 || !message(project(), item.element))
                continue;
            const float text = textWidth(toUmlText(project(), item.element));
            const auto line = static_cast<std::size_t>(item.lines.front());
            if (item.lines.size() == 2) {
                const auto other = static_cast<std::size_t>(item.lines.back());
                const float head = creates(item) ? std::ceil(half(other)) : 0.0f;
                distances.push_back({std::min(line, other), std::max(line, other), text + 40.0f + head});
            } else if (item.split && line + 1 < lines_.size()) {
                distances.push_back({line, line + 1, std::ceil(loopEnd(item) - lines_[line].axis + kBarWidth)});
            }
        }
        // Lifelines keep their place if they can and move to the right if not.
        // The width of a fragment depends on them, so this needs a few rounds.
        for (std::size_t round = 0; round < 4 * (lines_.size() + items_.size()) + 4; ++round) {
            for (std::size_t j = 0; j < lines_.size(); ++j)
                for (const Distance& d : distances)
                    if (d.to == j)
                        lines_[j].axis = std::max(lines_[j].axis, lines_[d.from].axis + d.least);
            bool moved = false;
            const auto apart = [&](std::size_t j, float by) {
                if (by <= kTolerance)
                    return;
                lines_[j].axis += std::ceil(by);
                moved = true;
            };
            for (const int i : containers_[0].items)
                if (isFrame(items_[i]))
                    frame(items_[i]);
            for (Item& item : items_) {
                if (!isFrame(item) || item.covered.empty())
                    continue;
                const auto first = static_cast<std::size_t>(item.covered.front());
                const auto last = static_cast<std::size_t>(item.covered.back());
                if (last + 1 < lines_.size())
                    apart(last + 1, item.right + kBlockGap - lines_[last + 1].axis);
                if (first > 0)
                    apart(first, lines_[first - 1].axis + kBlockGap - item.left);
                if (moved)
                    break;
            }
            if (!moved)
                break;
        }
    }

    void growCover(int index) {
        Item& item = items_[index];
        std::vector<int> lines = item.covered;
        for (const int operand : item.operands)
            for (const int i : containers_[operand].items)
                if (isFrame(items_[i])) {
                    growCover(i);
                    lines.insert(lines.end(), items_[i].covered.begin(), items_[i].covered.end());
                }
        spread(item, lines);
    }

    // --- Writing -------------------------------------------------------------

    void writeCovered() {
        for (const Item& item : items_) {
            if (!isFrame(item))
                continue;
            const Element& e = project().get(item.element);
            const auto& old = e.kind == K::CombinedFragment ? e.as<CombinedFragmentData>().covered
                                                            : e.as<InteractionUseData>().covered;
            std::vector<ElementId> covered;
            for (const int i : item.covered)
                if (std::find(covered.begin(), covered.end(), lines_[i].element) == covered.end())
                    covered.push_back(lines_[i].element);
            for (const ElementId id : old)
                if (lineOf(id) == kNone)
                    covered.push_back(id); // not on this diagram
            if (covered == old)
                continue;
            Element& edited = tx_.edit(item.element);
            (edited.kind == K::CombinedFragment ? edited.as<CombinedFragmentData>().covered
                                                : edited.as<InteractionUseData>().covered) = std::move(covered);
        }
    }

    // An execution cannot finish before it starts.
    void fixExecutions() {
        for (Execution& e : executions_) {
            const auto finish = itemOfEvent_.find(e.finish);
            if (finish == itemOfEvent_.end())
                continue; // hidden here
            if (lifelineOf(project(), e.finish) != lifelineOf(project(), e.start) ||
                items_[finish->second].order < items_[itemOfEvent_.at(e.start)].order)
                e.finish = e.start;
        }
    }

    void place(Diagram& result, ViewId id, const Rect& bounds, ViewId parent, bool autoSize, const Item* item) {
        NodeView& node = result.nodes.at(id);
        node.bounds = bounds;
        node.parent = parent;
        node.autoSize = autoSize;
        Placement p{{}, {}, bounds.pos, bounds.size, {-1.0f, -1.0f}};
        if (item) {
            p.container = containers_[item->container].view;
            p.previous = item->previous;
            p.gap.x = item->gap;
        }
        newRecord_[id] = p;
    }

    // Where a bar stops: as long as the user made it, but before whatever comes
    // next on the lifeline. It may go on beside a whole fragment.
    float endOf(const Execution& e, int line) const {
        const auto known = itemOfEvent_.find(e.finish);
        const Item& finish = items_[known == itemOfEvent_.end() ? itemOfEvent_.at(e.start) : known->second];
        float end = finish.top + e.tail;
        float least = e.start == e.finish ? kBarHeight : 0.0f;
        for (std::size_t i = 0; i < items_.size(); ++i) {
            const Item& item = items_[i];
            if (item.top <= finish.top || !holds(isFrame(item) ? item.covered : item.lines, line))
                continue;
            if (e.passes.contains(static_cast<int>(i)) && finish.top + e.tail > item.top)
                continue;
            if (isPassed(e, item.container)) // together with the fragment around it
                continue;
            end = std::min(end, item.top - kBarMargin);
            least = std::min(least, item.top - finish.top - 2.0f); // would seem to include it
        }
        return std::max(end, finish.top + least);
    }

    bool isPassed(const Execution& e, int container) const {
        for (int c = container; c > 0; c = std::max(items_[containers_[c].fragment].container, 0))
            if (e.passes.contains(containers_[c].fragment))
                return true;
        return false;
    }

    void writeNodes(Diagram& result) {
        float bottom = std::max(containers_[0].end + kTail, kTop + kMinLine);
        for (const Line& line : lines_)
            if (line.create == kNone)
                bottom = std::max(bottom, line.head + kMinLine);
        for (const Execution& e : executions_)
            if (const int line = lineOf(project().get(e.element).as<ExecutionData>().covered);
                e.view && line != kNone)
                bottom = std::max(bottom, endOf(e, line) + kBarHeight);
        std::vector<float> ends(lines_.size(), bottom);
        for (const Item& item : items_) { // destroyed for good
            if (item.container != 0 || item.kind != Item::Kind::Row)
                continue;
            for (const ElementId event : item.events) {
                const int line = lineOfEvent(event);
                if (line == kNone || !findKind(project(), event, K::DestructionOccurrence))
                    continue;
                const bool last = std::none_of(items_.begin(), items_.end(), [&](const Item& other) {
                    return other.order > item.order && other.kind == Item::Kind::Row && holds(other.lines, line);
                });
                if (last)
                    ends[line] = item.top;
            }
        }
        for (std::size_t i = 0; i < lines_.size(); ++i) {
            const Line& line = lines_[i];
            const float top = line.create == kNone ? line.head : items_[line.create].top - kHeadHeight * 0.5f;
            const NodeView& old = result.nodes.at(line.view);
            place(result, line.view,
                  {{line.axis - line.width * 0.5f, top}, {line.width, std::max(ends[i] - top, kHeadHeight)}}, {},
                  old.autoSize, nullptr);
            newRecord_[line.view].gap.x = line.create == kNone ? line.head : -1.0f;
        }
        for (const Item& item : items_) {
            if (!item.view || !result.nodes.contains(item.view))
                continue;
            const ViewId parent = containers_[item.container].view;
            if (isFrame(item)) {
                place(result, item.view, {{item.left, item.top}, {item.right - item.left, item.end - item.top}}, parent,
                      false, &item);
                for (const int c : item.operands)
                    place(result, containers_[c].view,
                          {{item.left, containers_[c].top}, {item.right - item.left, containers_[c].end - containers_[c].top}},
                          item.view, true, nullptr);
            } else if (item.kind == Item::Kind::Row) {
                placeCross(result, item, item.view, &item);
            }
        }
        for (const Item& item : items_) // the crosses at the end of a message
            if (item.kind == Item::Kind::Row && message(project(), item.element))
                for (const ElementId event : item.events)
                    if (const ViewId node = nodeOf(event); node && findKind(project(), event, K::DestructionOccurrence))
                        placeCross(result, item, node, nullptr);
        placeBars(result);
    }

    void placeCross(Diagram& result, const Item& item, ViewId node, const Item* own) {
        const int line = lineOfEvent(result.nodes.at(node).element);
        const float x = lines_[line == kNone ? item.lines.front() : line].axis;
        const Vec2 size{kCrossSize, kCrossSize};
        const ViewId parent = containers_[item.container].view;
        place(result, node, {Vec2{x, item.top} - size * 0.5f, size},
              parent ? parent : lines_[item.lines.front()].view, true, own);
    }

    void placeBars(Diagram& result) {
        struct Bar {
            ViewId view;
            int line;
            float top, bottom;
            ViewId parent;
            const Item* item;
        };
        std::vector<Bar> bars;
        for (const Execution& e : executions_) {
            const int line = lineOf(project().get(e.element).as<ExecutionData>().covered);
            if (!e.view || line == kNone)
                continue;
            const Item& start = items_[itemOfEvent_.at(e.start)];
            const auto known = itemOfEvent_.find(e.finish);
            const Item& finish = known == itemOfEvent_.end() ? start : items_[known->second];
            const float bottom = endOf(e, line);
            const ViewId parent = start.container == finish.container ? containers_[start.container].view : ViewId{};
            bars.push_back({e.view, line, start.top, bottom, parent, nullptr});
        }
        for (const Item& item : items_)
            if (item.kind == Item::Kind::Block && !isFrame(item))
                bars.push_back({item.view, item.lines.front(), item.top, item.end, containers_[item.container].view, &item});
        for (const Bar& bar : bars) {
            const auto level = std::count_if(bars.begin(), bars.end(), [&](const Bar& other) {
                return other.line == bar.line && other.top < bar.top && other.bottom >= bar.top;
            });
            const float x = lines_[bar.line].axis - kBarWidth * 0.5f + kBarOffset * static_cast<float>(level);
            place(result, bar.view, {{x, bar.top}, {kBarWidth, bar.bottom - bar.top}},
                  bar.parent ? bar.parent : lines_[bar.line].view, false, bar.item);
        }
    }

    void writeEdges(Diagram& result) {
        for (std::size_t i = 0; i < items_.size(); ++i) {
            const Item& item = items_[i];
            if (item.kind != Item::Kind::Row || item.part == 1 || !result.edges.contains(item.view))
                continue;
            EdgeView& edge = result.edges.at(item.view);
            const MessageData& m = project().get(item.element).as<MessageData>();
            const int from = lineOfEvent(m.sendEvent);
            const int to = lineOfEvent(m.receiveEvent);
            edge.source = from == kNone || !occurrence(project(), m.sendEvent) ? ViewId{} : lines_[from].view;
            edge.target = to == kNone || !occurrence(project(), m.receiveEvent) ? ViewId{} : lines_[to].view;
            const float axis = lines_[item.lines.front()].axis;
            const float x = isLoose(item) ? axis + looseEnd(item) : axis;
            edge.bends = {{x, item.top}};
            Placement p{containers_[item.container].view, item.previous, {x, item.top}, {axis, 0.0f}, {item.gap, -1.0f}};
            if (item.split) {
                if (item.lines.size() == 1)
                    p.size.y = items_[i + 1].top - item.top;
                edge.bends.push_back({lines_[item.lines.back()].axis, items_[i + 1].top});
                p.gap.y = items_[i + 1].gap;
            }
            newRecord_[item.view] = p;
        }
    }

    Transaction& tx_;
    DiagramId id_;
    TidyMode mode_;
    ElementId interaction_;
    Record record_, newRecord_;
    bool hasRecord_ = false;
    bool stretching_ = false; // one end of a message to the same lifeline is dragged
    std::vector<float> ignored_; // vertical movements of the heads
    float together_ = 0.0f;      // how far all heads and messages have moved
    float unshifted_ = 0.0f;
    std::vector<Line> lines_; // from left to right
    std::vector<Item> items_;
    std::vector<Container> containers_; // the first one is the interaction
    std::vector<Execution> executions_;
    std::map<ElementId, ViewId> nodeByElement_;
    std::map<ViewId, Vec2> pulled_;
    std::map<ElementId, int> containerByElement_;
    std::map<ViewId, int> containerByView_;
    std::map<int, int> modelParent_; // of operands
    std::map<ElementId, int> itemOfEvent_; // also of fragments and blocks
    std::set<int> inserted_;
    std::set<ElementId> shownEvents_; // of the messages on the diagram
};

} // namespace

bool tidy(Transaction& tx, DiagramId diagram, TidyMode mode) {
    Tidy main(tx, diagram, mode);
    if (!main.prepare(true))
        return false;
    main.writeModel();
    main.writeViews(true);

    std::vector<DiagramId> others;
    const ElementId interaction = tx.project().get(diagram).context;
    for (const auto& [id, other] : tx.project().diagrams())
        if (id != diagram && other.kind == DiagramKind::Sequence && other.context == interaction)
            others.push_back(id);
    for (const DiagramId id : others) {
        Tidy current(tx, id, TidyMode::Positions);
        if (current.prepare(true) && current.matchesModel())
            continue;
        Tidy anew(tx, id, TidyMode::Model);
        if (anew.prepare(true))
            anew.writeViews(false);
    }
    return true;
}

} // namespace kuml::sequence
