#include "diagrams/activity/lanes.h"

#include "canvas/canvas_fonts.h"
#include "canvas/node_bounds.h"
#include "canvas/node_edit.h"
#include "core/command/model_edits.h"
#include "diagrams/activity/activity_model.h"
#include "i18n/translator.h"
#include "layout/layout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace kuml::activity {

namespace {

using Ids = std::vector<ViewId>;
constexpr float kInfinity = std::numeric_limits<float>::infinity();
constexpr Vec2 kLaneSize{200, 300};

// Enough for the height of a header, which depends only on the number of lines.
// The real measurer needs a running user interface.
class HeaderMeasurer : public ITextMeasurer {
public:
    Vec2 measure(std::string_view, FontStyle) const override { return {0.0f, kCanvasFontSize}; }
};

const NodeView* findNode(const Diagram& diagram, ViewId id) {
    const auto it = diagram.nodes.find(id);
    return it == diagram.nodes.end() ? nullptr : &it->second;
}

// The view of a partition of the activity that the diagram shows. After
// syncViews() the parent of such a view is another one, never itself.
bool isLane(const Project& project, const Diagram& diagram, const NodeView* node) {
    const Element* element = node ? project.find(node->element) : nullptr;
    return isPartition(element) && activityOf(project, element->id) == diagram.context;
}

// This file computes as if all lanes were vertical. These two lead from the
// diagram to that and back again.
Vec2 upright(const Diagram& diagram, Vec2 v) { return diagram.leftToRight ? turned(v) : v; }
Rect upright(const Diagram& diagram, const Rect& r) { return diagram.leftToRight ? turned(r) : r; }

Rect boundsOf(const Diagram& diagram, ViewId id) { return upright(diagram, diagram.nodes.at(id).bounds); }

void setBounds(Transaction& tx, DiagramId id, const DiagramType& type, NodeBounds bounds) {
    for (auto& [view, rect] : bounds)
        rect = upright(tx.project().get(id), rect);
    if (!bounds.empty())
        setNodeBounds(tx, id, type, bounds);
}

Vec2 leastSize(const Project& project, const Diagram& diagram, const DiagramType& type, const NodeView& lane) {
    return upright(diagram, type.describe(project, lane).minSize);
}

// Where the contents of a lane may begin, from its top left corner.
Vec2 contentOffset(const Project& project, const DiagramType& type, const NodeView& lane) {
    return {kContainerPadding, headerHeight(type.describe(project, lane), HeaderMeasurer{}) + kContainerPadding};
}

// The lanes of every level; those without a parent are found under the empty id.
std::map<ViewId, Ids> lanesByParent(const Project& project, const Diagram& diagram) {
    std::map<ViewId, Ids> levels;
    for (const auto& [id, node] : diagram.nodes)
        if (isLane(project, diagram, &node))
            levels[isLane(project, diagram, findNode(diagram, node.parent)) ? node.parent : ViewId{}].push_back(id);
    return levels;
}

Ids lanesIn(const Project& project, const Diagram& diagram, ViewId outer) {
    const auto levels = lanesByParent(project, diagram);
    const auto it = levels.find(outer);
    return it == levels.end() ? Ids{} : it->second;
}

void shiftNodes(Transaction& tx, DiagramId id, const DiagramType& type, const std::set<ViewId>& roots, Vec2 by) {
    if (by == Vec2{})
        return;
    const Diagram& diagram = tx.project().get(id);
    NodeBounds moved;
    for (const ViewId view : withDescendants(diagram, roots)) {
        const Rect r = boundsOf(diagram, view);
        moved.emplace(view, Rect{r.pos + by, r.size});
    }
    setBounds(tx, id, type, std::move(moved));
}

// Into the free space below the contents of the lane.
void moveInside(Transaction& tx, DiagramId id, const DiagramType& type, ViewId node, ViewId lane) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const NodeView& outer = diagram.nodes.at(lane);
    Vec2 to = boundsOf(diagram, lane).pos + contentOffset(project, type, outer);
    for (const auto& [other, view] : diagram.nodes)
        if (view.parent == lane && other != node)
            to.y = std::max(to.y, boundsOf(diagram, other).max().y + kContainerPadding);
    shiftNodes(tx, id, type, {node}, to - boundsOf(diagram, node).pos);
    encloseNode(tx, id, type, node);
}

// Computes the bounds of all lanes and their contents.
class LaneBlocks {
public:
    LaneBlocks(const Project& project, const Diagram& diagram, const DiagramType& type)
        : project_(project), diagram_(diagram), type_(type), levels_(lanesByParent(project, diagram)) {
        for (const auto& [id, node] : diagram.nodes) {
            bounds_.emplace(id, boundsOf(diagram, id));
            if (isLane(project, diagram, &node)) {
                offset_.emplace(id, contentOffset(project, type, node));
                if (!node.autoSize)
                    resized_.insert(id);
            }
        }
        for (const auto& [id, node] : diagram.nodes)
            if (offset_.contains(node.parent))
                children_[node.parent].push_back(id);
    }

    NodeBounds run() {
        std::vector<ViewId> order = drawingOrder(diagram_);
        for (auto it = order.rbegin(); it != order.rend(); ++it) // from the inside out
            if (levels_.contains(*it))
                arrangeLevel(*it);
        if (levels_.contains(ViewId{}))
            arrangeLevel({});
        for (const ViewId outer : order)
            if (levels_.contains(outer))
                fillHeight(outer);

        NodeBounds changed;
        for (const auto& [id, rect] : bounds_) {
            const Rect old = boundsOf(diagram_, id);
            const auto differs = [](float a, float b) { return std::abs(a - b) > 0.01f; };
            if (differs(rect.pos.x, old.pos.x) || differs(rect.pos.y, old.pos.y) ||
                differs(rect.size.x, old.size.x) || differs(rect.size.y, old.size.y))
                changed.emplace(id, rect);
        }
        return changed;
    }

private:
    const Ids& childrenOf(ViewId lane) const {
        static const Ids none;
        const auto it = children_.find(lane);
        return it == children_.end() ? none : it->second;
    }
    float minHeight(ViewId lane) const { return leastSize(project_, diagram_, type_, diagram_.nodes.at(lane)).y; }

    // The highest possible bottom edge and the lowest possible top edge.
    float neededBottom(ViewId lane) const {
        float bottom = bounds_.at(lane).pos.y + minHeight(lane);
        for (const ViewId child : childrenOf(lane))
            bottom = std::max(bottom, (offset_.contains(child) ? neededBottom(child) : bounds_.at(child).max().y) +
                                          kContainerPadding);
        return bottom;
    }
    float neededTop(ViewId lane) const {
        float top = kInfinity;
        for (const ViewId child : childrenOf(lane))
            top = std::min(top, bounds_.at(child).pos.y - offset_.at(lane).y);
        return top;
    }

    void setTop(ViewId lane, float top) {
        Rect& r = bounds_.at(lane);
        r.size.y += r.pos.y - top;
        r.pos.y = top;
    }

    void arrangeLevel(ViewId outer) {
        Ids& lanes = levels_.at(outer);
        std::stable_sort(lanes.begin(), lanes.end(),
                         [&](ViewId a, ViewId b) { return bounds_.at(a).center().x < bounds_.at(b).center().x; });

        bool resized = false, sameHeight = true;
        Vec2 corner{kInfinity, kInfinity};
        float wantedTop = kInfinity;
        for (const ViewId lane : lanes) {
            const Rect& r = bounds_.at(lane);
            corner = {std::min(corner.x, r.pos.x), std::min(corner.y, r.pos.y)};
            sameHeight = sameHeight && std::abs(r.size.y - bounds_.at(lanes.front()).size.y) < 0.5f;
            if (resized_.contains(lane)) {
                resized = true;
                wantedTop = std::min(wantedTop, r.pos.y);
            }
        }
        if (outer) {
            const Vec2 fixed = bounds_.at(outer).pos + offset_.at(outer);
            // The measurer may be off by a pixel from the one that sized the lanes.
            corner = {fixed.x, std::abs(corner.y - fixed.y) <= 2.0f ? corner.y : fixed.y};
        } else if (resized) {
            corner.y = wantedTop;
            for (const ViewId lane : lanes)
                corner.y = std::min(corner.y, neededTop(lane));
        }

        float x = corner.x;
        for (const ViewId lane : lanes) {
            const Rect r = bounds_.at(lane);
            // With equal heights a lane was moved, and its contents go along.
            // Otherwise one has changed its size, and the others only adapt.
            const bool moved = (sameHeight && !resized) || r.pos.y < corner.y;
            const Vec2 by{x - r.pos.x, moved && !(resized && !outer) ? corner.y - r.pos.y : 0.0f};
            if (by != Vec2{})
                for (const ViewId inside : withDescendants(diagram_, {lane}))
                    bounds_.at(inside).pos = bounds_.at(inside).pos + by;
            setTop(lane, corner.y);
            x += r.size.x;
        }

        float bottom = -kInfinity;
        for (const ViewId lane : lanes)
            if (!resized)
                bottom = std::max(bottom, bounds_.at(lane).max().y);
            else
                bottom = std::max({bottom, neededBottom(lane),
                                   resized_.contains(lane) ? bounds_.at(lane).max().y : -kInfinity});
        for (const ViewId lane : lanes)
            bounds_.at(lane).size.y = bottom - corner.y;

        if (outer) {
            Rect& r = bounds_.at(outer);
            const float right = std::max(r.max().x, x + kContainerPadding);
            float low = bottom + kContainerPadding;
            if (resized) {
                resized_.insert(outer);
                for (const ViewId child : childrenOf(outer))
                    if (!offset_.contains(child))
                        low = std::max(low, bounds_.at(child).max().y + kContainerPadding);
            } else {
                low = std::max(low, r.max().y);
            }
            r.size = Vec2{right, low} - r.pos;
        }
    }

    // Subpartitions are as high as the partition around them.
    void fillHeight(ViewId outer) {
        const Rect& around = bounds_.at(outer);
        const bool others = std::any_of(childrenOf(outer).begin(), childrenOf(outer).end(),
                                        [&](ViewId child) { return !offset_.contains(child); });
        const float top = around.pos.y + offset_.at(outer).y;
        for (const ViewId lane : levels_.at(outer)) {
            if (std::abs(bounds_.at(lane).pos.y - top) > 2.0f)
                setTop(lane, top);
            if (!others)
                bounds_.at(lane).size.y = around.max().y - kContainerPadding - bounds_.at(lane).pos.y;
        }
    }

    const Project& project_;
    const Diagram& diagram_;
    const DiagramType& type_;
    std::map<ViewId, Ids> levels_;
    std::map<ViewId, Rect> bounds_;
    std::map<ViewId, Vec2> offset_; // of the contents, for lanes only
    std::map<ViewId, Ids> children_;
    std::set<ViewId> resized_;
};

} // namespace

ViewId findView(const Diagram& diagram, ElementId element) {
    for (const auto& [id, node] : diagram.nodes)
        if (node.element == element)
            return id;
    return {};
}

void syncViews(Transaction& tx, DiagramId id, const DiagramType& type) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    std::map<ElementId, std::vector<ElementId>> partitions; // by node
    for (const auto& [element, candidate] : project.elements())
        if (isPartition(&candidate) && activityOf(project, element) == diagram.context)
            for (const ElementId node : candidate.as<PartitionData>().nodes)
                partitions[node].push_back(element);
    std::map<ElementId, ViewId> views;
    for (const auto& [view, node] : diagram.nodes)
        views.emplace(node.element, view); // the first one counts

    std::vector<std::pair<ElementId, ElementId>> joining;
    for (const auto& [view, node] : diagram.nodes)
        if (isActivityNode(project.find(node.element)) && activityOf(project, node.element) == diagram.context &&
            !partitions.contains(node.element))
            if (const NodeView* lane = findNode(diagram, node.parent); isLane(project, diagram, lane)) {
                joining.emplace_back(node.element, lane->element);
                partitions[node.element].push_back(lane->element);
            }
    for (const auto& [node, partition] : joining)
        tx.edit(partition).as<PartitionData>().nodes.push_back(node);

    std::vector<std::pair<ViewId, ViewId>> parents;
    for (const auto& [view, node] : diagram.nodes) {
        const Element* element = project.find(node.element);
        const bool lane = isPartition(element);
        if ((!lane && !isActivityNode(element)) || activityOf(project, element->id) != diagram.context)
            continue;
        const std::vector<ElementId> around = lane ? std::vector{element->owner} : partitions[element->id];
        const NodeView* current = findNode(diagram, node.parent);
        std::optional<ViewId> wanted;
        for (const ElementId start : around)
            for (const Element* e = project.find(start); isPartition(e); e = project.find(e->owner)) {
                if (current && current->element == e->id) {
                    wanted = node.parent; // there may be several views of the same partition
                    break;
                }
                if (const auto it = views.find(e->id); it != views.end()) {
                    if (!wanted)
                        wanted = it->second;
                    break;
                }
            }
        if (wanted.value_or(ViewId{}) != node.parent)
            parents.emplace_back(view, wanted.value_or(ViewId{}));
    }
    for (const auto& [view, parent] : parents)
        tx.edit(id).nodes.at(view).parent = parent;
    for (const auto& [view, parent] : parents)
        if (const NodeView* outer = findNode(diagram, parent);
            outer && !outer->bounds.contains(diagram.nodes.at(view).bounds.center()))
            moveInside(tx, id, type, view, parent);
}

void tidyLanes(Transaction& tx, DiagramId id, const DiagramType& type) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    setBounds(tx, id, type, LaneBlocks(project, diagram, type).run());
    Ids resized;
    for (const auto& [view, node] : diagram.nodes)
        if (!node.autoSize && isLane(project, diagram, &node))
            resized.push_back(view);
    for (const ViewId view : resized)
        tx.edit(id).nodes.at(view).autoSize = true;
}

ViewId laneAt(const Project& project, const Diagram& diagram, ViewId container, Vec2 position) {
    position = upright(diagram, position);
    ViewId lane;
    std::size_t steps = diagram.nodes.size(); // the parents may form a cycle
    for (const NodeView* node = findNode(diagram, container); node && steps > 0;
         node = findNode(diagram, node->parent), --steps)
        if (isLane(project, diagram, node)) {
            lane = node->id;
            break;
        }
    if (!lane)
        return {};
    const auto levels = lanesByParent(project, diagram);
    for (auto level = levels.find(lane); level != levels.end(); level = levels.find(lane)) {
        float best = kInfinity;
        for (const ViewId candidate : level->second) {
            const Rect r = boundsOf(diagram, candidate);
            const float distance = std::max({r.min().x - position.x, position.x - r.max().x, 0.0f});
            if (distance < best) {
                best = distance;
                lane = candidate;
            }
        }
        if (best == kInfinity)
            break;
    }
    return lane;
}

ViewId laneHeaderAt(const Project& project, const Diagram& diagram, const DiagramType& type, Vec2 position) {
    ViewId result;
    for (const ViewId id : drawingOrder(diagram)) { // the innermost comes last
        const NodeView& node = diagram.nodes.at(id);
        if (!isLane(project, diagram, &node))
            continue;
        const float height = contentOffset(project, type, node).y - kContainerPadding;
        const Rect r = boundsOf(diagram, id);
        if (Rect{r.pos, {r.size.x, height}}.contains(upright(diagram, position)))
            result = id;
    }
    return result;
}

void encloseNode(Transaction& tx, DiagramId id, const DiagramType& type, ViewId view) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const NodeView* node = findNode(diagram, view);
    if (!node)
        return;
    NodeBounds changed;
    Rect inner = boundsOf(diagram, view);
    for (const NodeView* outer = findNode(diagram, node->parent);
         isLane(project, diagram, outer) && !changed.contains(outer->id); outer = findNode(diagram, outer->parent)) {
        const Vec2 low = inner.pos - contentOffset(project, type, *outer);
        const Vec2 high = inner.max() + Vec2{kContainerPadding, kContainerPadding};
        const Rect old = boundsOf(diagram, outer->id);
        const Rect grown = unite(old, {low, high - low});
        if (grown == old)
            break;
        changed.emplace(outer->id, grown);
        inner = grown;
    }
    setBounds(tx, id, type, std::move(changed));
}

ViewId addLane(Transaction& tx, DiagramId id, const DiagramType& type, ElementId partition, const NewLane& place) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const Ids others = lanesIn(project, diagram, place.outer);
    const Vec2 position = upright(diagram, place.position.value_or(Vec2{}));
    Rect bounds{position, kLaneSize};
    if (!others.empty()) {
        Rect block = boundsOf(diagram, others.front());
        for (const ViewId other : others)
            block = unite(block, boundsOf(diagram, other));
        bounds = {{block.max().x, block.pos.y}, {kLaneSize.x, block.size.y}};
        if (findNode(diagram, place.after)) {
            const Rect left = boundsOf(diagram, place.after);
            bounds.pos.x = left.max().x;
            std::set<ViewId> later;
            for (const ViewId other : others)
                if (boundsOf(diagram, other).center().x > left.center().x)
                    later.insert(other);
            shiftNodes(tx, id, type, later, {bounds.size.x, 0.0f});
        } else if (place.position && position.x < block.center().x) {
            bounds.pos.x = block.pos.x - bounds.size.x;
        }
    } else if (const NodeView* outer = findNode(diagram, place.outer)) {
        const Rect around = boundsOf(diagram, place.outer);
        bounds.pos = around.pos + contentOffset(project, type, *outer);
        const Vec2 room = around.max() - bounds.pos - Vec2{kContainerPadding, kContainerPadding};
        const Vec2 least = leastSize(project, diagram, type, *outer);
        bounds.size = {std::max(room.x, least.x), std::max(room.y, least.y)};
    }
    return tx.addNode(id, partition, upright(diagram, bounds), place.outer).id;
}

namespace {

// 15.7.4.7: a node belongs to a partition or to one of its subpartitions, not to both.
void takeNodes(Transaction& tx, ElementId from, ElementId to) {
    const std::vector<ElementId> nodes = tx.project().get(from).as<PartitionData>().nodes;
    for (const ElementId node : nodes)
        assignPartition(tx, node, to);
}

bool hasSubpartitions(const Project& project, ElementId partition) {
    const auto& children = project.get(partition).children;
    return std::any_of(children.begin(), children.end(), [&](ElementId id) { return isPartition(project.find(id)); });
}

} // namespace

ViewId createLane(Transaction& tx, DiagramId id, const DiagramType& type, const NewLane& place) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const NodeView* outer = findNode(diagram, place.outer);
    const ElementId owner = outer ? outer->element : diagram.context;
    const bool first = outer && !hasSubpartitions(project, owner);
    const ElementId partition =
        tx.create(ElementKind::ActivityPartition, owner, freeChildName(project, owner, tr("element.ActivityPartition")))
            .id;
    const ViewId view = addLane(tx, id, type, partition, place);
    if (first)
        takeNodes(tx, owner, partition);
    if (!outer) {
        std::vector<ElementId> free;
        for (const auto& [other, node] : diagram.nodes)
            if (!node.parent && isActivityNode(project.find(node.element)) &&
                activityOf(project, node.element) == diagram.context && partitionsOf(project, node.element).empty() &&
                diagram.nodes.at(view).bounds.contains(node.bounds.center()))
                free.push_back(node.element);
        for (const ElementId node : free)
            assignPartition(tx, node, partition);
    }
    syncViews(tx, id, type);
    Ids inside;
    for (const auto& [other, node] : diagram.nodes)
        if (node.parent == view)
            inside.push_back(other);
    for (const ViewId node : inside)
        encloseNode(tx, id, type, node);
    encloseNode(tx, id, type, view);
    return view;
}

void turnDiagram(Transaction& tx, DiagramId id, const DiagramType& type) {
    const Project& project = tx.project();
    struct Turned {
        ViewId id;
        bool lane;
        Rect from; // already turned, but with the old size and place
        Vec2 size;
    };
    std::vector<Turned> nodes;
    constexpr Vec2 kNowhere{kInfinity, kInfinity};
    const auto corner = [](Vec2 a, Vec2 b) { return Vec2{std::min(a.x, b.x), std::min(a.y, b.y)}; };
    Vec2 origin = kNowhere;
    for (const auto& [view, node] : project.get(id).nodes) {
        const Element* element = project.find(node.element);
        const bool bar = element && (element->kind == ElementKind::ForkNode || element->kind == ElementKind::JoinNode);
        nodes.push_back({view, isPartition(element), turned(node.bounds), bar ? turned(node.bounds.size) : node.bounds.size});
        origin = corner(origin, node.bounds.pos);
    }

    // Most nodes are wider than high, so they need more room beside each other
    // than below each other. Both axes are stretched or compressed evenly, so
    // that the gaps between neighbours do not become smaller.
    Vec2 scale;
    const auto demand = [](float& factor, float distance, float gap, float sizes) {
        factor = std::max(factor, (sizes * 0.5f + gap) / distance);
    };
    for (std::size_t i = 0; i < nodes.size(); ++i)
        for (std::size_t j = 0; j < i; ++j) {
            const Turned &a = nodes[i], &b = nodes[j];
            if (a.lane || b.lane)
                continue;
            const Vec2 by = a.from.center() - b.from.center();
            const Vec2 distance{std::abs(by.x), std::abs(by.y)};
            const Vec2 gap = distance - (a.from.size + b.from.size) * 0.5f;
            const Vec2 sizes = a.size + b.size;
            if (gap.x >= 0 && gap.y < 0 && distance.x > 1)
                demand(scale.x, distance.x, gap.x, sizes.x);
            else if (gap.y >= 0 && gap.x < 0 && distance.y > 1)
                demand(scale.y, distance.y, gap.y, sizes.y);
        }
    for (float* factor : {&scale.x, &scale.y})
        if (*factor <= 0)
            *factor = 1.0f; // nothing to compare

    const auto scaled = [&](Vec2 v) { return Vec2{v.x * scale.x, v.y * scale.y}; };
    Vec2 start = kNowhere;
    for (Turned& node : nodes) {
        if (node.lane)
            node.from = {scaled(node.from.pos), scaled(node.from.size)};
        else
            node.from = {scaled(node.from.center()) - node.size * 0.5f, node.size};
        start = corner(start, node.from.pos);
    }
    Diagram& diagram = tx.edit(id);
    diagram.leftToRight = !diagram.leftToRight;
    for (const Turned& node : nodes) {
        const Vec2 pos = node.from.pos - start + origin;
        diagram.nodes.at(node.id).bounds = {{std::round(pos.x), std::round(pos.y)}, node.from.size};
    }
    for (auto& [view, edge] : diagram.edges)
        edge.bends.clear();
    for (const Turned& node : nodes)
        if (!node.lane)
            encloseNode(tx, id, type, node.id);
    tidyLanes(tx, id, type);
}

DiagramType::Companions laneCompanions(const Project& project, const Diagram& start, const std::set<ViewId>& nodes,
                                       Vec2& shift) {
    Ids others; // only the outermost lanes: the others keep to the partition around them
    bool dragged = false;
    for (const ViewId lane : lanesIn(project, start, {}))
        if (nodes.contains(lane))
            dragged = true;
        else
            others.push_back(lane);
    if (!dragged || others.empty())
        return {};
    constexpr float kSloppy = 12.0f;
    Vec2 by = upright(start, shift);
    if (by.x != 0.0f && std::abs(by.y) < kSloppy)
        by.y = 0.0f;
    shift = upright(start, by);
    if (by.y == 0.0f)
        return {};
    DiagramType::Companions result{withDescendants(start, {others.begin(), others.end()}), upright(start, Vec2{0.0f, by.y})};
    for (const ViewId node : nodes)
        result.nodes.erase(node);
    return result;
}

bool moveLane(Transaction& tx, DiagramId id, const DiagramType& type, ViewId lane, ViewId outer) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const ElementId partition = diagram.nodes.at(lane).element;
    const NodeView* around = findNode(diagram, outer);
    if (outer && !isLane(project, diagram, around))
        return false;
    const ElementId owner = around ? around->element : diagram.context;
    if (owner == project.get(partition).owner || isWithin(project, owner, partition))
        return false;
    // Dragging a lane across its neighbours changes their order.
    const ViewId level = diagram.nodes.at(lane).parent;
    std::size_t steps = diagram.nodes.size();
    for (const NodeView* node = around; node && steps > 0; node = findNode(diagram, node->parent), --steps)
        if (node->parent == level)
            return false;

    if (around && !hasSubpartitions(project, owner))
        takeNodes(tx, owner, partition);
    // First to the height of its new neighbours; tidyLanes() does the rest.
    Ids others = lanesIn(project, diagram, outer);
    std::erase(others, lane);
    const Vec2 from = boundsOf(diagram, lane).pos;
    Vec2 to = from;
    if (!others.empty())
        to.y = boundsOf(diagram, others.front()).pos.y;
    else if (around)
        to = boundsOf(diagram, outer).pos + contentOffset(project, type, *around);
    shiftNodes(tx, id, type, {lane}, to - from);
    tx.move(partition, owner);
    tx.edit(id).nodes.at(lane).parent = outer;
    syncViews(tx, id, type);
    encloseNode(tx, id, type, lane);
    return true;
}

void moveToLane(Transaction& tx, DiagramId id, const DiagramType& type, ViewId view, ViewId lane) {
    const Project& project = tx.project();
    const NodeView* outer = findNode(project.get(id), lane);
    const ElementId element = project.get(id).nodes.at(view).element;
    assignPartition(tx, element, outer ? outer->element : ElementId{});
    tx.edit(id).nodes.at(view).parent = lane;
    std::vector<DiagramId> others;
    for (const auto& [other, diagram] : project.diagrams())
        if (other != id && diagram.kind == DiagramKind::Activity && diagram.context == project.get(id).context &&
            findView(diagram, element))
            others.push_back(other);
    for (const DiagramId other : others) {
        if (!lane) {
            Ids views;
            for (const auto& [candidate, node] : project.get(other).nodes)
                if (node.element == element && node.parent)
                    views.push_back(candidate);
            for (const ViewId candidate : views)
                tx.edit(other).nodes.at(candidate).parent = {};
        }
        syncViews(tx, other, type);
        tidyLanes(tx, other, type);
    }
    syncViews(tx, id, type);
    encloseNode(tx, id, type, view);
}

} // namespace kuml::activity
