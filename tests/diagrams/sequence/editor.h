#pragma once

// Edits a sequence diagram the way the canvas does, without a window.

#include "../../core/builder.h"
#include "core/command/model_edits.h"
#include "core/query/query.h"
#include "diagrams/sequence/model.h"
#include "diagrams/sequence/record.h"
#include "diagrams/sequence/sequence_type.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

namespace kuml::test {

struct SequenceEditor : Builder {
    using K = ElementKind;
    sequence::SequenceDiagramType type;
    ElementId interaction = add(K::Interaction, root(), "Main");
    DiagramId diagram =
        change([&](Transaction& tx) { return tx.createDiagram(DiagramKind::Sequence, interaction, "Main").id; });

    const Diagram& view() const { return project.get(diagram); }
    const Rect& bounds(ViewId id) const { return view().nodes.at(id).bounds; }
    const EdgeView& edge(ViewId id) const { return view().edges.at(id); }
    float height(ViewId id) const { return edge(id).bends.front().y; }
    float axis(ViewId id) const { return bounds(id).center().x; }
    ElementId elementOf(ViewId id) const {
        const auto node = view().nodes.find(id);
        return node != view().nodes.end() ? node->second.element : edge(id).element;
    }
    const MessageData& message(ViewId id) const { return project.get(elementOf(id)).as<MessageData>(); }
    ViewId viewOf(ElementId element) const {
        for (const auto& [id, node] : view().nodes)
            if (node.element == element)
                return id;
        for (const auto& [id, line] : view().edges)
            if (line.element == element)
                return id;
        return {};
    }
    ViewId replyTo(ViewId call) const { return viewOf(sequence::replyOf(project, elementOf(call))); }
    std::vector<ElementId> all(K kind) const {
        std::vector<ElementId> result;
        for (const auto& [id, element] : project.elements())
            if (element.kind == kind)
                result.push_back(id);
        return result;
    }
    // What the canvas would find below the mouse: the innermost node.
    ViewId nodeAt(Vec2 at) const {
        ViewId best;
        for (const auto& [id, node] : view().nodes)
            if (node.bounds.contains(at) &&
                (!best || node.bounds.size.x * node.bounds.size.y <
                              bounds(best).size.x * bounds(best).size.y))
                best = id;
        return best;
    }

    template <class F> auto edit(F&& f) {
        const auto result = change([&](Transaction& tx) {
            const auto r = f(tx);
            type.normalize(tx, diagram);
            return r;
        });
        checkConsistent();
        return result;
    }
    ViewId node(const std::string& tool, Vec2 at) {
        return edit([&](Transaction& tx) { return type.createNode(tx, diagram, "sequence." + tool, at, nodeAt(at)); });
    }
    ViewId lifeline(float x, ElementId classifier = {}) {
        const ViewId id = node("lifeline", {x, 40});
        if (classifier)
            edit([&](Transaction& tx) {
                setLifelineClass(tx, elementOf(id), classifier);
                return true;
            });
        return id;
    }
    bool canConnect(const EdgeRequest& r) const { return type.canConnect(project, view(), r); }
    EdgeRequest request(const std::string& tool, ViewId from, ViewId to, float y) const {
        EdgeRequest r{"sequence." + tool, from, to, {}, {}};
        r.from = {from ? axis(from) : axis(to) - 90.0f, y};
        r.to = {to ? axis(to) : axis(from) + 90.0f, y};
        return r;
    }
    ViewId connect(const EdgeRequest& r) {
        if (!canConnect(r))
            return {};
        return edit([&](Transaction& tx) { return type.createEdge(tx, diagram, r); });
    }
    ViewId connect(const std::string& tool, ViewId from, ViewId to, float y) {
        return connect(request(tool, from, to, y));
    }
    void shift(Transaction& tx, ViewId id, Vec2 by) const {
        Diagram& d = tx.edit(diagram);
        if (const auto line = d.edges.find(id); line != d.edges.end()) {
            for (Vec2& bend : line->second.bends)
                bend = bend + by;
            return;
        }
        for (auto& [other, moved] : d.nodes) { // with everything inside
            const NodeView* n = &moved;
            for (int depth = 0; n && depth < 20; ++depth) {
                if (n->id == id) {
                    moved.bounds.pos = moved.bounds.pos + by;
                    break;
                }
                const auto parent = d.nodes.find(n->parent);
                n = parent == d.nodes.end() ? nullptr : &parent->second;
            }
        }
    }
    void drag(ViewId id, Vec2 by) {
        edit([&](Transaction& tx) {
            shift(tx, id, by);
            return true;
        });
    }
    void erase(ViewId id) {
        change([&](Transaction& tx) {
            eraseElement(tx, elementOf(id));
            return true;
        });
    }
    bool hasMenu(ViewId id, const std::string& label) const {
        const auto actions = type.menuActions(project, view(), id);
        return std::any_of(actions.begin(), actions.end(),
                           [&](const MenuAction& a) { return a.enabled && a.labelKey == label; });
    }
    bool menu(ViewId id, std::string label, bool isKey = true) {
        if (isKey)
            label = "diagram_sequence.menu." + label;
        for (const MenuAction& action : type.menuActions(project, view(), id))
            if (action.labelKey == label && action.enabled)
                return edit([&](Transaction& tx) { return action.apply(tx); });
        FAIL("no menu entry " << label);
        return false;
    }

    // The place of an event in time, over all fragments.
    std::vector<ElementId> timeline() const {
        std::vector<ElementId> open{interaction}, result;
        while (!open.empty()) {
            const Element& element = project.get(open.back());
            open.pop_back();
            result.push_back(element.id);
            open.insert(open.end(), element.children.rbegin(), element.children.rend());
        }
        return result;
    }
    std::size_t time(ElementId event) const {
        const auto order = timeline();
        return static_cast<std::size_t>(std::find(order.begin(), order.end(), event) - order.begin());
    }
    std::size_t time(ViewId messageView) const {
        const MessageData& m = message(messageView);
        return time(sequence::occurrence(project, m.sendEvent) ? m.sendEvent : m.receiveEvent);
    }

    void checkConsistent() {
        const Project before = project;
        {
            Transaction tx(project);
            type.normalize(tx, diagram);
            const bool changed = !(tx.project() == before);
            CHECK_FALSE_MESSAGE(changed, "tidying twice must change nothing");
        }
        const std::vector<ElementId> order = timeline();
        const auto place = [&](ElementId id) { return std::find(order.begin(), order.end(), id) - order.begin(); };
        for (const auto& [id, element] : project.elements()) {
            const auto* m = element.tryAs<MessageData>();
            if (!m)
                continue;
            const auto* send = sequence::occurrence(project, m->sendEvent);
            const auto* receive = sequence::occurrence(project, m->receiveEvent);
            CHECK((send || receive));
            if (!send || !receive)
                continue;
            CHECK(send->message == id);
            CHECK(receive->message == id);
            CHECK(project.get(m->sendEvent).owner == project.get(m->receiveEvent).owner);
            CHECK(place(m->sendEvent) < place(m->receiveEvent));
            if (const auto* call = sequence::message(project, m->replyTo))
                CHECK(place(call->receiveEvent) < place(m->sendEvent));
        }
        // Heights follow the time, in every container.
        for (const ElementId container : order) {
            const Element& owner = project.get(container);
            if (owner.kind != K::Interaction && owner.kind != K::InteractionOperand)
                continue;
            float last = -1e9f;
            for (const ElementId child : owner.children) {
                float y = last;
                if (const auto* o = sequence::occurrence(project, child)) {
                    if (const auto* m = sequence::message(project, o->message)) {
                        if (const ViewId line = viewOf(o->message)) {
                            const auto& bends = edge(line).bends;
                            REQUIRE_FALSE(bends.empty());
                            y = m->receiveEvent == child ? bends.back().y : bends.front().y;
                        }
                    } else if (const ViewId cross = viewOf(child)) {
                        y = bounds(cross).center().y;
                    }
                } else if (sequence::findKind(project, child, K::CombinedFragment) ||
                           sequence::findKind(project, child, K::InteractionUse)) {
                    if (const ViewId block = viewOf(child)) {
                        CHECK(bounds(block).min().y >= last);
                        y = bounds(block).max().y;
                    }
                }
                CHECK(y >= last - 0.01f);
                last = y;
            }
            if (const ViewId box = owner.kind == K::InteractionOperand ? viewOf(container) : ViewId{})
                CHECK(last <= bounds(box).max().y);
        }
        for (const auto& [id, n] : view().nodes) {
            CHECK(std::isfinite(n.bounds.pos.x + n.bounds.pos.y + n.bounds.size.x + n.bounds.size.y));
            const auto parent = view().nodes.find(n.parent);
            if (parent != view().nodes.end() && sequence::findKind(project, n.element, K::InteractionOperand))
                CHECK(parent->second.bounds.contains(n.bounds.center()));
        }
    }
};

} // namespace kuml::test
