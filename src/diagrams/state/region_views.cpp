#include "diagrams/state/region_views.h"

#include "canvas/canvas_fonts.h"
#include "canvas/node_bounds.h"
#include "canvas/node_edit.h"
#include "diagrams/state/state_model.h"
#include "layout/layout.h"

#include <algorithm>
#include <limits>
#include <map>
#include <numeric>
#include <optional>

namespace kuml::state {

namespace {

constexpr float kInfinity = std::numeric_limits<float>::infinity();

// Enough for the height of a header, which depends only on the number of lines.
// The real measurer needs a running user interface.
class LineHeight : public ITextMeasurer {
public:
    Vec2 measure(std::string_view, FontStyle) const override { return {0.0f, kCanvasFontSize}; }
};

// Where the contents of a container may begin, from its top left corner.
Vec2 contentOffset(const Project& project, const DiagramType& type, const NodeView& container) {
    return {kContainerPadding, headerHeight(type.describe(project, container), LineHeight{}) + kContainerPadding};
}

const NodeView* findNode(const Diagram& diagram, ViewId id) {
    const auto it = diagram.nodes.find(id);
    return it == diagram.nodes.end() ? nullptr : &it->second;
}

bool isRegionView(const Project& project, const NodeView& node) {
    const Element* element = project.find(node.element);
    return element && element->kind == ElementKind::Region;
}

float overlap(float lowA, float sizeA, float lowB, float sizeB) { // part of the smaller one
    const float shared = std::min(lowA + sizeA, lowB + sizeB) - std::max(lowA, lowB);
    const float smaller = std::min(sizeA, sizeB);
    return smaller > 0.0f ? std::clamp(shared / smaller, 0.0f, 1.0f) : 0.0f;
}

using Views = std::map<ElementId, ViewId>;

Views viewsByElement(const Diagram& diagram) {
    Views views;
    for (const auto& [id, node] : diagram.nodes)
        views.emplace(node.element, id); // the first one counts
    return views;
}

// The view that has to enclose this one: that of the nearest owner shown.
ViewId wantedParent(const Project& project, const Diagram& diagram, const Views& views, const NodeView& node) {
    const Element* element = project.find(node.element);
    const NodeView* current = findNode(diagram, node.parent);
    for (const Element* e = element ? project.find(element->owner) : nullptr; e && e->id != diagram.context;
         e = project.find(e->owner)) {
        if (current && current->element == e->id)
            return node.parent; // there may be several views of the same state
        if (const auto it = views.find(e->id); it != views.end())
            return it->second;
    }
    return {};
}

// Gives every region of `owner` a view. Existing contents stay where they are.
void addRegionViews(Transaction& tx, DiagramId id, const DiagramType& type, ElementId owner, ViewId ownerView) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    std::optional<Rect> last;
    for (const ElementId region : regionsOf(project, owner)) {
        if (const ViewId existing = findView(diagram, region)) {
            last = diagram.nodes.at(existing).bounds;
            continue;
        }
        const NodeView* outer = findNode(diagram, ownerView);
        std::optional<Rect> contents;
        for (const auto& [viewId, node] : diagram.nodes) {
            const Element* element = project.find(node.element);
            if (element && element->owner == region && node.parent == ownerView)
                contents = contents ? unite(*contents, node.bounds) : node.bounds;
        }
        const ViewId view = tx.addNode(id, region, {}, ownerView).id;
        const Vec2 least = type.describe(project, diagram.nodes.at(view)).minSize;
        Rect bounds{{}, least};
        if (contents) {
            const Vec2 low = contents->pos - contentOffset(project, type, diagram.nodes.at(view));
            const Vec2 high = contents->max() + Vec2{kContainerPadding, kContainerPadding};
            bounds = {low, {std::max(high.x - low.x, least.x), std::max(high.y - low.y, least.y)}};
        } else if (last) {
            bounds = {{last->pos.x, last->max().y + kRegionGap}, {std::max(last->size.x, least.x), least.y}};
        } else if (outer) {
            bounds.pos = outer->bounds.pos + contentOffset(project, type, *outer);
            bounds.size.x = std::max(least.x, outer->bounds.max().x - kContainerPadding - bounds.pos.x);
        }
        tx.edit(id).nodes.at(view).bounds = bounds;
        last = bounds;
        encloseNode(tx, id, type, view);
    }
}

} // namespace

ViewId findView(const Diagram& diagram, ElementId element) {
    for (const auto& [id, node] : diagram.nodes)
        if (node.element == element)
            return id;
    return {};
}

RegionOrder orderRegions(const std::vector<Rect>& regions) {
    // Neighbours share their extent across the direction in which they follow
    // each other. If one has just grown over the other, the corners decide.
    float sharedX = 0.0f, sharedY = 0.0f;
    Vec2 low{kInfinity, kInfinity}, high{-kInfinity, -kInfinity};
    for (std::size_t i = 0; i < regions.size(); ++i) {
        const Rect& a = regions[i];
        low = {std::min(low.x, a.pos.x), std::min(low.y, a.pos.y)};
        high = {std::max(high.x, a.pos.x), std::max(high.y, a.pos.y)};
        for (std::size_t j = i + 1; j < regions.size(); ++j) {
            const Rect& b = regions[j];
            sharedX += overlap(a.pos.x, a.size.x, b.pos.x, b.size.x);
            sharedY += overlap(a.pos.y, a.size.y, b.pos.y, b.size.y);
        }
    }
    RegionOrder order;
    order.beside = sharedX != sharedY ? sharedY > sharedX : high.x - low.x > high.y - low.y;
    order.indices.resize(regions.size());
    std::iota(order.indices.begin(), order.indices.end(), std::size_t{0});
    std::stable_sort(order.indices.begin(), order.indices.end(), [&](std::size_t a, std::size_t b) {
        return order.beside ? regions[a].pos.x < regions[b].pos.x : regions[a].pos.y < regions[b].pos.y;
    });
    return order;
}

void syncViews(Transaction& tx, DiagramId id, const DiagramType& type) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);

    // Which states need region views, and which region views are left over?
    std::vector<std::pair<ElementId, ViewId>> divided;
    std::vector<ViewId> obsolete;
    if (regionsOf(project, diagram.context).size() > 1)
        divided.emplace_back(diagram.context, ViewId{});
    Views views = viewsByElement(diagram);
    for (const auto& [view, node] : diagram.nodes) {
        const Element* element = project.find(node.element);
        if (!element)
            continue;
        if (element->kind == ElementKind::State && views.at(element->id) == view &&
            regionsOf(project, element->id).size() > 1)
            divided.emplace_back(element->id, view);
        if (element->kind == ElementKind::Region &&
            (regionsOf(project, element->owner).size() < 2 || views.at(element->id) != view ||
             (element->owner != diagram.context && !views.contains(element->owner))))
            obsolete.push_back(view);
    }
    for (const auto& [owner, view] : divided)
        addRegionViews(tx, id, type, owner, view);

    views = viewsByElement(diagram);
    std::erase_if(views, [&](const auto& entry) {
        return std::find(obsolete.begin(), obsolete.end(), entry.second) != obsolete.end();
    });
    std::vector<std::pair<ViewId, ViewId>> parents;
    for (const auto& [view, node] : diagram.nodes) {
        const Element* element = project.find(node.element);
        if (!isVertex(element) && !(element && element->kind == ElementKind::Region))
            continue;
        ViewId parent = wantedParent(project, diagram, views, node);
        // Skips a region view that is about to go.
        if (std::find(obsolete.begin(), obsolete.end(), parent) != obsolete.end())
            parent = findNode(diagram, parent)->parent;
        if (parent != node.parent && parent != view)
            parents.emplace_back(view, parent);
    }
    for (const auto& [view, parent] : parents)
        tx.edit(id).nodes.at(view).parent = parent;
    for (const ViewId view : obsolete)
        tx.edit(id).nodes.erase(view);

    std::vector<ViewId> hidden;
    for (const auto& [view, edge] : diagram.edges) {
        const Element* element = project.find(edge.element);
        const auto* t = element ? element->tryAs<TransitionData>() : nullptr;
        if (t && t->kind == TransitionKind::Internal && t->source == t->target)
            hidden.push_back(view);
    }
    for (const ViewId view : hidden)
        tx.edit(id).edges.erase(view);
}

void separateRegions(Transaction& tx, DiagramId id, const DiagramType& type) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    std::map<ViewId, std::vector<ViewId>> regionsIn;
    for (const auto& [view, node] : diagram.nodes)
        if (isRegionView(project, node))
            regionsIn[node.parent].push_back(view);
    if (regionsIn.empty())
        return;

    std::map<ViewId, Rect> bounds;
    for (const auto& [view, node] : diagram.nodes)
        bounds.emplace(view, node.bounds);

    std::vector<ViewId> order = drawingOrder(diagram);
    std::reverse(order.begin(), order.end()); // from the inside out
    order.push_back({});                      // the regions of the state machine
    for (const ViewId outer : order) {
        const auto it = regionsIn.find(outer);
        if (it == regionsIn.end() || it->second.size() < 2)
            continue;
        const std::vector<ViewId>& regions = it->second;
        std::vector<Rect> areas;
        for (const ViewId region : regions)
            areas.push_back(bounds.at(region));
        const RegionOrder sorted = orderRegions(areas);

        Vec2 low{-kInfinity, -kInfinity};
        if (outer)
            low = bounds.at(outer).pos + contentOffset(project, type, diagram.nodes.at(outer));
        Vec2 high = low;
        for (const std::size_t i : sorted.indices) {
            const Vec2 pos{std::max(areas[i].pos.x, low.x), std::max(areas[i].pos.y, low.y)};
            if (pos != areas[i].pos) {
                const Vec2 shift = pos - areas[i].pos;
                for (const ViewId inside : withDescendants(diagram, {regions[i]}))
                    bounds.at(inside).pos = bounds.at(inside).pos + shift;
            }
            const Vec2 end = pos + areas[i].size;
            (sorted.beside ? low.x : low.y) = (sorted.beside ? end.x : end.y) + kRegionGap;
            high = {std::max(high.x, end.x), std::max(high.y, end.y)};
        }
        // The states around them grow to the right and downwards.
        for (const NodeView* node = findNode(diagram, outer); node; node = findNode(diagram, node->parent)) {
            Rect& area = bounds.at(node->id);
            const Vec2 corner{std::max(area.max().x, high.x + kContainerPadding),
                              std::max(area.max().y, high.y + kContainerPadding)};
            if (corner == area.max())
                break;
            area.size = corner - area.pos;
            high = corner;
        }
    }

    NodeBounds changed;
    for (const auto& [view, rect] : bounds)
        if (rect != diagram.nodes.at(view).bounds)
            changed.emplace(view, rect);
    if (!changed.empty())
        setNodeBounds(tx, id, type, changed);
}

void encloseNode(Transaction& tx, DiagramId id, const DiagramType& type, ViewId view) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const NodeView* node = findNode(diagram, view);
    if (!node)
        return;
    NodeBounds changed;
    Rect inner = node->bounds;
    // The parents may form a cycle in a damaged file; then nothing grows forever
    // because every container is visited once.
    for (const NodeView* outer = findNode(diagram, node->parent); outer && !changed.contains(outer->id);
         outer = findNode(diagram, outer->parent)) {
        const Vec2 low = inner.pos - contentOffset(project, type, *outer);
        const Vec2 high = inner.max() + Vec2{kContainerPadding, kContainerPadding};
        const Rect grown = unite(outer->bounds, {low, high - low});
        if (grown == outer->bounds)
            break;
        changed.emplace(outer->id, grown);
        inner = grown;
    }
    if (!changed.empty())
        setNodeBounds(tx, id, type, changed);
}

ElementId addRegion(Transaction& tx, DiagramId diagram, const DiagramType& type, ElementId owner) {
    // One region alone cannot be seen, so a simple state gets two.
    if (regionsOf(tx.project(), owner).empty())
        tx.create(ElementKind::Region, owner);
    const ElementId region = tx.create(ElementKind::Region, owner).id;
    syncViews(tx, diagram, type);
    return region;
}

std::vector<ElementId> removableRegions(const Project& project, ElementId owner) {
    const Element* element = project.find(owner);
    if (!element)
        return {};
    const std::vector<ElementId> all = regionsOf(project, owner);
    std::vector<ElementId> empty;
    for (const ElementId region : all)
        if (project.get(region).children.empty())
            empty.push_back(region);
    const bool needsOne = element->kind == ElementKind::StateMachine ||
                          std::any_of(element->children.begin(), element->children.end(),
                                      [&](ElementId id) { return isConnectionPoint(project.find(id)); });
    if (needsOne && !empty.empty() && empty.size() == all.size())
        empty.erase(empty.begin());
    return empty;
}

Place placeAt(Transaction& tx, DiagramId id, ViewId container, Vec2 position, bool connectionPoint) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const Element* machine = project.find(diagram.context);
    if (!machine || machine->kind != ElementKind::StateMachine)
        return {};

    // The nearest state or region around the position that can take the element.
    ElementId owner = machine->id;
    ViewId view;
    std::size_t steps = diagram.nodes.size(); // the parents may form a cycle
    for (const NodeView* node = findNode(diagram, container); node && steps > 0;
         node = findNode(diagram, node->parent), --steps) {
        const Element* element = project.find(node->element);
        if (!element || machineOf(project, element->id) != machine->id)
            continue;
        if (element->kind == ElementKind::Region && !connectionPoint)
            return {element->id, node->id};
        if (canHaveRegions(element)) {
            owner = element->id;
            view = node->id;
            break;
        }
    }

    if (regionsOf(project, owner).empty())
        tx.create(ElementKind::Region, owner);
    if (connectionPoint)
        return {owner, view};
    const std::vector<ElementId> regions = regionsOf(project, owner);

    // Between the regions, or on the text of the state: take the closest one.
    Place place{regions.front(), view};
    float best = kInfinity;
    for (const auto& [regionView, node] : diagram.nodes) {
        if (std::find(regions.begin(), regions.end(), node.element) == regions.end())
            continue;
        const Vec2 low = node.bounds.min() - position;
        const Vec2 high = position - node.bounds.max();
        const Vec2 d{std::max({low.x, high.x, 0.0f}), std::max({low.y, high.y, 0.0f})};
        if (const float distance = d.x * d.x + d.y * d.y; distance < best) {
            best = distance;
            place = {node.element, regionView};
        }
    }
    return place;
}

} // namespace kuml::state
