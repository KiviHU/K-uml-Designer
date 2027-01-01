#include "canvas/canvas.h"

#include "canvas/canvas_fonts.h"
#include "canvas/edge_ends.h"
#include "canvas/imgui_painter.h"
#include "canvas/node_bounds.h"
#include "i18n/translator.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace kuml {

namespace {

constexpr float kDragThreshold = 4.0f; // pixels
constexpr float kAlignDistance = 6.0f; // pixels
constexpr float kMinZoom = 0.1f;
constexpr float kMaxZoom = 8.0f;
constexpr const char* kMergeKey = "canvas.drag"; // drags are separated by breakMerge()

Vec2 fromIm(ImVec2 v) { return {v.x, v.y}; }
float distance(Vec2 a, Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

EdgeSide sideOf(const EdgeHandle& handle) {
    return handle.kind == EdgeHandleKind::Source ? EdgeSide::Source : EdgeSide::Target;
}

bool isEnd(const EdgeHandle& handle) {
    return handle.kind == EdgeHandleKind::Source || handle.kind == EdgeHandleKind::Target;
}

ImGuiMouseCursor resizeCursor(ResizeHandle h) {
    if (h.x == 0)
        return ImGuiMouseCursor_ResizeNS;
    if (h.y == 0)
        return ImGuiMouseCursor_ResizeEW;
    return h.x == h.y ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeNESW;
}

} // namespace

struct Canvas::Frame {
    const CanvasInput& input;
    DiagramId diagram;
    const ITextMeasurer& measurer;
    RouteCache& routes;
    ImDrawList& list;
    Rect screen;             // of the canvas
    Vec2 mouse;              // in world coordinates
    bool hovered = false;
    const Tool* tool = nullptr;
    CanvasEvents events;
    Scene scene;
    std::set<ViewId> selected; // existing views only

    const Diagram& view() const { return input.project.get(diagram); }

    // After every change of the project or the selection.
    void refresh() {
        scene = buildScene(input.project, view(), input.type, measurer, &routes);
        selected.clear();
        if (input.selection.diagram != diagram)
            return;
        for (const ViewId id : input.selection.views)
            if (view().nodes.contains(id) || view().edges.contains(id))
                selected.insert(id);
    }

    void select(std::set<ViewId> views, ViewId main = {}) {
        Selection& s = input.selection;
        s.diagram = diagram;
        s.views = std::move(views);
        if (!main && s.views.size() == 1)
            main = *s.views.begin();
        s.element = {};
        if (const auto n = view().nodes.find(main); n != view().nodes.end())
            s.element = n->second.element;
        else if (const auto e = view().edges.find(main); e != view().edges.end())
            s.element = e->second.element;
        selected = s.views;
    }

    // One change of the diagram, as its own undo step or as part of a drag.
    template <class Change>
    bool change(const char* labelKey, const char* mergeKey, Change&& apply) {
        bool changed = false;
        {
            Transaction tx(input.project);
            if (apply(tx)) {
                input.type.normalize(tx, diagram);
                changed = tx.commit(input.stack, labelKey, mergeKey);
            }
        }
        refresh();
        return changed;
    }
};

float Canvas::grid(const Frame&) const {
    return options_.snapToGrid && !ImGui::GetIO().KeyAlt ? options_.gridSize : 0.0f;
}

CanvasEvents Canvas::draw(DiagramId diagram, const CanvasInput& input) {
    const ImVec2 size = ImGui::GetContentRegionAvail();
    if (size.x < 1.0f || size.y < 1.0f || !input.project.find(diagram))
        return {};

    viewport_.origin = fromIm(ImGui::GetCursorScreenPos());
    size_ = fromIm(size);
    ImGui::InvisibleButton("##canvas", size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY); // no scrolling of the window
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelX);

    const ImGuiTextMeasurer measurer;
    Frame f{input, diagram, measurer, routes_, *ImGui::GetWindowDrawList(), {viewport_.origin, fromIm(size)}, {},
            ImGui::IsItemHovered(), nullptr, {}, {}, {}};
    const std::vector<Tool> tools = input.type.tools();
    for (const Tool& tool : tools)
        if (tool.id == input.activeTool)
            f.tool = &tool;
    f.refresh();

    showRequested(f);

    // A drag ends when its basis is gone: another diagram or tool, or a change
    // that did not come from here, such as an undo.
    if (drag_.action != Action::None &&
        (diagram != diagram_ || drag_.revision != input.stack.revision() ||
         (drag_.action == Action::Connect && tool_ != input.activeTool)))
        drag_ = {};
    diagram_ = diagram;
    tool_ = input.activeTool;

    navigate(f);
    f.mouse = viewport_.toWorld(fromIm(ImGui::GetMousePos()));
    acceptDrop(f);
    if (f.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        press(f);
    updateDrag(f);
    contextMenu(f);

    const Rect& r = f.screen;
    f.list.PushClipRect(toIm(r.min()), toIm(r.max()), true);
    f.list.AddRectFilled(toIm(r.min()), toIm(r.max()), toIm(input.colors.background));
    drawGrid(f);
    ImGuiPainter painter(f.list, viewport_, input.colors, measurer);
    drawContent(f, painter);
    drawOverlay(f, painter);
    f.list.PopClipRect();
    return f.events;
}

void Canvas::showRequested(const Frame& f) {
    if (fitRequested_) {
        fitRequested_ = false;
        if (const auto bounds = f.scene.bounds()) {
            const Rect area = grow(*bounds, 30.0f);
            const float zoom = std::min(size_.x / area.size.x, size_.y / area.size.y);
            viewport_.zoom = std::clamp(zoom, kMinZoom, 1.0f);
            centerOn(area.center());
        }
    }
    std::optional<Rect> wanted;
    const auto add = [&](const Rect& r) { wanted = wanted ? unite(*wanted, r) : r; };
    for (const ViewId id : std::exchange(reveal_, {})) {
        if (const SceneNode* node = f.scene.node(id))
            add(node->outline.bounds);
        else if (const SceneEdge* edge = f.scene.edge(id))
            add(edge->bounds);
    }
    const Rect visible = visibleArea();
    if (wanted && !(visible.contains(wanted->min()) && visible.contains(wanted->max())))
        centerOn(wanted->center());
}

// --- Input ---------------------------------------------------------------------

void Canvas::navigate(Frame& f) {
    const ImGuiIO& io = ImGui::GetIO();
    if (f.hovered) {
        if (io.MouseWheel != 0.0f && !io.KeyShift) {
            float zoom = std::clamp(viewport_.zoom * std::pow(1.1f, io.MouseWheel), kMinZoom, kMaxZoom);
            if (std::abs(zoom - 1.0f) < 0.02f)
                zoom = 1.0f; // rounding errors must not blur 100%
            viewport_.zoomAt(fromIm(io.MousePos), zoom);
        }
        const float sideways = io.MouseWheelH + (io.KeyShift ? io.MouseWheel : 0.0f);
        viewport_.scroll.x -= sideways * 60.0f * pixel();
    }
    const bool space = ImGui::IsKeyDown(ImGuiKey_Space) && !io.WantTextInput;
    if (f.hovered && space && drag_.action == Action::None && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        begin(f, Action::Pan, {});
    const bool panning =
        drag_.action == Action::Pan || (ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) ||
                                                                  ImGui::IsMouseDragging(ImGuiMouseButton_Right)));
    if (panning) {
        viewport_.scroll = viewport_.scroll - fromIm(io.MouseDelta) * pixel();
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }
    if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        if (drag_.action != Action::None)
            cancelDrag(f);
        else if (!f.input.activeTool.empty())
            f.events.toolFinished = true;
    }
}

void Canvas::begin(Frame& f, Action action, ViewId view) {
    drag_ = {};
    drag_.action = action;
    drag_.view = view;
    drag_.press = drag_.grabbed = viewport_.toWorld(fromIm(ImGui::GetMousePos()));
    drag_.revision = f.input.stack.revision();
    if (action != Action::Pan) {
        drag_.before = f.view();
        drag_.scene = f.scene;
        drag_.selected = f.selected;
        f.input.stack.breakMerge();
    }
}

void Canvas::press(Frame& f) {
    if (drag_.action == Action::Connect) { // the second click
        updateTarget(f);
        finishConnect(f);
        return;
    }
    if (drag_.action != Action::None)
        return;
    if (f.tool) {
        if (!f.tool->isEdge)
            createNode(f);
        else if (const SceneNode* node = nodeAt(f.scene, f.mouse); node || f.tool->looseEnds)
            begin(f, Action::Connect, node ? node->id : ViewId{});
        return;
    }

    const Hit hit = hitTest(f.scene, f.selected, f.mouse, pixel());
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && hit.kind != HitKind::Nothing) {
        if (hit.kind == HitKind::EdgeHandle && hit.handle.kind == EdgeHandleKind::Corner) {
            const Points bends = removeCorner(editShape(*f.scene.edge(hit.view)), hit.handle.index);
            f.input.stack.breakMerge();
            f.change("canvas.edit.line", "", [&](Transaction& tx) {
                tx.edit(f.diagram).edges.at(hit.view).bends = bends;
                return true;
            });
        } else {
            f.events.doubleClicked = hit.view;
        }
        return;
    }

    const bool adding = io.KeyCtrl || io.KeyShift;
    if (hit.kind == HitKind::Nothing) {
        if (!adding)
            f.select({});
        begin(f, Action::Frame, {});
        return;
    }
    const bool onHandle = hit.kind == HitKind::EdgeHandle || hit.kind == HitKind::ResizeHandle;
    const bool wasSelected = f.selected.contains(hit.view);
    if (!onHandle) {
        std::set<ViewId> views = f.selected;
        if (adding && wasSelected) {
            views.erase(hit.view);
            f.select(std::move(views));
            return;
        }
        if (!adding && !wasSelected)
            views.clear();
        views.insert(hit.view);
        f.select(std::move(views), hit.view);
    }

    switch (hit.kind) {
    case HitKind::Nothing:
        break;
    case HitKind::Node:
        begin(f, Action::Move, hit.view);
        break;
    case HitKind::ResizeHandle:
        begin(f, Action::Resize, hit.view);
        drag_.resize = hit.resize;
        break;
    case HitKind::EdgeHandle:
        begin(f, Action::EdgeHandle, hit.view);
        drag_.handle = hit.handle;
        drag_.grabbed = hit.handle.position;
        break;
    case HitKind::Edge:
        // The line itself works like its middle handle.
        begin(f, f.scene.edge(hit.view)->fixed ? Action::FixedEdge : Action::EdgeHandle, hit.view);
        drag_.handle = {EdgeHandleKind::Middle, hit.line.segment, hit.line.point};
        drag_.grabbed = hit.line.point;
        break;
    case HitKind::Label:
        begin(f, Action::Label, hit.view);
        drag_.role = hit.role;
        for (const PlacedLabel& label : f.scene.edge(hit.view)->labels)
            if (label.role == hit.role)
                drag_.grabbed = label.bounds.center();
        break;
    }
    drag_.collapse = !adding && wasSelected && !onHandle && f.selected.size() > 1;
}

void Canvas::updateDrag(Frame& f) {
    if (drag_.action == Action::None) {
        if (!f.hovered)
            return;
        if (f.tool) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            return;
        }
        const Hit hit = hitTest(f.scene, f.selected, f.mouse, pixel());
        if (hit.kind == HitKind::ResizeHandle)
            ImGui::SetMouseCursor(resizeCursor(hit.resize));
        else if (hit.kind == HitKind::EdgeHandle || hit.kind == HitKind::Label)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        return;
    }
    if (!drag_.moved && distance(f.mouse, drag_.press) >= kDragThreshold * pixel())
        drag_.moved = true;

    if (drag_.action == Action::Connect || (drag_.action == Action::EdgeHandle && isEnd(drag_.handle)))
        updateTarget(f);
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (drag_.moved)
            applyDrag(f, f.mouse - drag_.press);
        return;
    }
    if (!drag_.sticky) {
        if (drag_.moved)
            applyDrag(f, f.mouse - drag_.press); // the mouse may move and release in one frame
        release(f);
    }
}

void Canvas::updateTarget(Frame& f) {
    const SceneNode* node = nodeAt(f.scene, f.mouse);
    const ViewId id = node ? node->id : ViewId{};
    if (drag_.action == Action::Connect && id != drag_.view)
        drag_.left = true;
    if (drag_.action == Action::Connect) {
        drag_.hovered = id;
        const bool possible = f.tool && (f.tool->looseEnds ? (id || drag_.view) : (id && drag_.view));
        drag_.allowed = possible && f.input.type.canConnect(f.input.project, f.view(), request(f));
        return;
    }
    if (id == drag_.hovered)
        return; // the following test is slow
    drag_.hovered = id;
    drag_.allowed =
        id && f.input.type.canReconnect(f.input.project, f.diagram, drag_.view, sideOf(drag_.handle), id);
}

EdgeRequest Canvas::request(const Frame& f) const {
    return {f.tool->id, drag_.view, drag_.hovered, drag_.press, f.mouse};
}

void Canvas::applyDrag(Frame& f, Vec2 delta) {
    const float snap = grid(f);
    const float tolerance = snap > 0.0f ? kAlignDistance * pixel() : 0.0f;
    const Vec2 to = drag_.grabbed + delta;
    const Diagram& before = drag_.before;
    const SceneEdge* edge = drag_.scene.edge(drag_.view);
    const SceneNode* node = drag_.scene.node(drag_.view);

    // Applies a change to the state at the start of the drag.
    const auto change = [&](const char* labelKey, auto&& apply) {
        f.change(labelKey, kMergeKey, [&](Transaction& tx) {
            Diagram& d = tx.edit(f.diagram);
            d.nodes = before.nodes;
            d.edges = before.edges;
            apply(d);
            return true;
        });
        drag_.revision = f.input.stack.revision();
    };
    // Lines stay attached to nodes whose bounds have changed.
    const auto followAll = [&](Diagram& d, const std::set<ViewId>& nodes, std::optional<Vec2> shift) {
        for (const SceneEdge& e : drag_.scene.edges) {
            EdgeView& view = d.edges.at(e.id);
            const bool source = nodes.contains(view.source);
            const bool target = nodes.contains(view.target);
            if (!source && !target)
                continue;
            if (e.fixed) {
                if (shift && source && target)
                    for (Vec2& bend : view.bends)
                        bend = bend + *shift;
                continue;
            }
            const auto outline = [&](ViewId id, NodeOutline o) {
                o.bounds = d.nodes.at(id).bounds;
                return o;
            };
            view.bends = followNodes(e.shape, outline(view.source, e.shape.source), outline(view.target, e.shape.target));
        }
    };

    switch (drag_.action) {
    case Action::None:
    case Action::Pan:
    case Action::Connect:
        break;
    case Action::Frame: {
        const Rect frame = rectFromCorners(drag_.press, f.mouse);
        std::set<ViewId> views = drag_.selected;
        const auto inside = [&](const Rect& r) { return frame.contains(r.min()) && frame.contains(r.max()); };
        for (const SceneNode& n : f.scene.nodes)
            if (inside(n.outline.bounds))
                views.insert(n.id);
        for (const SceneEdge& e : f.scene.edges)
            if (inside(e.bounds))
                views.insert(e.id);
        if (views != f.selected)
            f.select(std::move(views));
        break;
    }
    case Action::Move: {
        const Vec2 start = before.nodes.at(drag_.view).bounds.pos;
        Vec2 shift = snapToGrid(start + delta, snap) - start;
        std::set<ViewId> nodes = withDescendants(before, drag_.selected);
        const DiagramType::Companions along = f.input.type.dragCompanions(f.input.project, before, nodes, shift);
        change("edit.move", [&](Diagram& d) {
            for (const ViewId id : nodes)
                d.nodes.at(id).bounds.pos = d.nodes.at(id).bounds.pos + shift;
            for (const ViewId id : along.nodes)
                d.nodes.at(id).bounds.pos = d.nodes.at(id).bounds.pos + along.shift;
            nodes.insert(along.nodes.begin(), along.nodes.end());
            followAll(d, nodes, shift);
        });
        break;
    }
    case Action::Resize: {
        std::optional<Rect> children;
        if (node->isContainer)
            for (const auto& [id, child] : before.nodes)
                if (child.parent == drag_.view)
                    children = children ? unite(*children, child.bounds) : child.bounds;
        const Rect bounds = resize(node->outline.bounds, drag_.resize, delta, node->minSize, snap, children);
        change("canvas.edit.resize", [&](Diagram& d) {
            NodeView& view = d.nodes.at(drag_.view);
            if (view.bounds == bounds)
                return;
            view.bounds = bounds;
            view.autoSize = false; // otherwise the next text change undoes it
            followAll(d, {drag_.view}, std::nullopt);
        });
        break;
    }
    case Action::EdgeHandle: {
        if (isEnd(drag_.handle)) { // only a preview until the release, unless the line changes its shape
            if (!edge->fixed)
                break;
            const Vec2 by = snapToGrid(to, snap) - drag_.grabbed;
            Diagram stretched = before;
            const bool was = drag_.stretched;
            drag_.stretched = f.input.type.stretchEdge(f.input.project, stretched, drag_.view, sideOf(drag_.handle),
                                                       by, drag_.hovered);
            if (was || drag_.stretched)
                change("canvas.edit.line", [&](Diagram& d) {
                    if (drag_.stretched)
                        d.edges = stretched.edges;
                });
            break;
        }
        const bool corner = drag_.handle.kind == EdgeHandleKind::Corner;
        const std::size_t index = drag_.handle.index;
        const Vec2 snapped = corner ? snapCorner(edge->route, index, to, snap, tolerance)
                                    : snapSegment(edge->route, index, to, snap, tolerance);
        const Points bends = corner ? moveCorner(editShape(*edge), index, snapped)
                                    : moveSegment(editShape(*edge), index, snapped);
        change("canvas.edit.line", [&](Diagram& d) { d.edges.at(drag_.view).bends = bends; });
        break;
    }
    case Action::FixedEdge: {
        change("canvas.edit.line", [&](Diagram& d) {
            Points& bends = d.edges.at(drag_.view).bends;
            if (bends.empty())
                bends.push_back(drag_.grabbed);
            const Vec2 shift = snapToGrid(bends.front() + delta, snap) - bends.front();
            for (Vec2& bend : bends)
                bend = bend + shift;
        });
        break;
    }
    case Action::Label: {
        const LabelView label = dragLabel(edge->route, drag_.role, to);
        change("canvas.edit.label", [&](Diagram& d) { storeLabel(d.edges.at(drag_.view).labels, label); });
        break;
    }
    }
}

void Canvas::release(Frame& f) {
    if (drag_.action == Action::Connect) {
        // A click on the source, or a drag that never left it, asks for a second
        // click on the target.
        if (drag_.left)
            finishConnect(f);
        else
            drag_.sticky = true;
        return;
    }
    if (drag_.action == Action::EdgeHandle && isEnd(drag_.handle) && drag_.moved && drag_.allowed &&
        !drag_.stretched) {
        const EdgeSide side = sideOf(drag_.handle);
        const SceneEdge& edge = *drag_.scene.edge(drag_.view);
        const NodeOutline target = drag_.scene.node(drag_.hovered)->outline;
        const EdgeView old = drag_.before.edges.at(drag_.view);
        const ViewId other = side == EdgeSide::Source ? old.target : old.source;
        const bool same = (side == EdgeSide::Source ? old.source : old.target) == drag_.hovered;
        // Self loops and other lines have too little in common to keep corners.
        const bool loop = edge.shape.selfLoop || other == drag_.hovered;
        if (!same)
            f.change("canvas.edit.line_end", "", [&](Transaction& tx) {
                if (!f.input.type.reconnect(tx, f.diagram, drag_.view, side, drag_.hovered))
                    return false;
                if (!edge.fixed)
                    tx.edit(f.diagram).edges.at(drag_.view).bends =
                        loop ? Points{}
                             : followNodes(edge.shape, side == EdgeSide::Source ? target : edge.shape.source,
                                           side == EdgeSide::Target ? target : edge.shape.target);
                return true;
            });
    }
    if (drag_.action == Action::Move && drag_.moved)
        reparentDropped(f);
    if (!drag_.moved && drag_.collapse)
        f.select({drag_.view});
    f.input.stack.breakMerge();
    drag_ = {};
}

void Canvas::cancelDrag(Frame& f) {
    if (drag_.action == Action::Frame) {
        f.select(drag_.selected);
    } else if (drag_.action != Action::Pan && drag_.action != Action::Connect && drag_.moved &&
               f.input.stack.canUndo()) {
        // Back to the start under the same merge key: the undo step disappears.
        f.change("edit.move", kMergeKey, [&](Transaction& tx) {
            Diagram& d = tx.edit(f.diagram);
            d.nodes = drag_.before.nodes;
            d.edges = drag_.before.edges;
            return true;
        });
    }
    f.input.stack.breakMerge();
    drag_ = {};
}

// Part of the same undo step as the move.
void Canvas::reparentDropped(Frame& f) {
    const Diagram& before = drag_.before;
    const std::set<ViewId> moved = withDescendants(before, drag_.selected);
    ViewId parent;
    for (const SceneNode& node : f.scene.nodes) // the innermost container comes last
        if (node.isContainer && !moved.contains(node.id) && node.outline.bounds.contains(f.mouse))
            parent = node.id;
    std::vector<ViewId> changed; // not those that come along with their parent
    for (const ViewId id : drag_.selected)
        if (const auto it = before.nodes.find(id); it != before.nodes.end())
            if (const ViewId old = it->second.parent; old != parent && !moved.contains(old))
                changed.push_back(id);
    if (changed.empty())
        return;
    f.change("edit.move", kMergeKey, [&](Transaction& tx) {
        bool any = false;
        for (const ViewId id : changed)
            any |= f.input.type.reparent(tx, f.diagram, id, parent);
        return any;
    });
}

void Canvas::acceptDrop(Frame& f) {
    if (!ImGui::BeginDragDropTarget())
        return;
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kElementPayload);
        payload && payload->DataSize == static_cast<int>(sizeof(ElementId))) {
        ElementId element;
        std::memcpy(&element, payload->Data, sizeof element);
        ViewId created;
        f.input.stack.breakMerge();
        f.change("canvas.edit.show_element", "", [&](Transaction& tx) {
            created = f.input.type.dropElement(tx, f.diagram, element, snapToGrid(f.mouse, grid(f)));
            if (created)
                refitNodes(tx, f.diagram, f.input.type, f.measurer);
            return static_cast<bool>(created);
        });
        if (created)
            f.select({created});
    }
    ImGui::EndDragDropTarget();
}

void Canvas::createNode(Frame& f) {
    ViewId parent;
    for (const SceneNode& node : f.scene.nodes) // the innermost container comes last
        if (node.isContainer && node.outline.bounds.contains(f.mouse))
            parent = node.id;
    const Vec2 position = snapToGrid(f.mouse, grid(f));
    ViewId created;
    f.input.stack.breakMerge();
    f.change("canvas.edit.create_node", "", [&](Transaction& tx) {
        created = f.input.type.createNode(tx, f.diagram, f.tool->id, position, parent);
        if (created)
            refitNodes(tx, f.diagram, f.input.type, f.measurer);
        return static_cast<bool>(created);
    });
    if (created) {
        f.select({created});
        f.events.toolFinished = true;
    }
}

void Canvas::finishConnect(Frame& f) {
    if (drag_.allowed && f.tool) {
        ViewId created;
        f.input.stack.breakMerge();
        f.change("canvas.edit.create_edge", "", [&](Transaction& tx) {
            created = f.input.type.createEdge(tx, f.diagram, request(f));
            if (!created)
                return false;
            const Diagram& d = f.view();
            const auto it = d.edges.find(created);
            if (it != d.edges.end() && it->second.bends.empty() &&
                f.input.type.fixedRoute(f.input.project, d, it->second))
                tx.edit(f.diagram).edges.at(created).bends = {drag_.press};
            return true;
        });
        if (created) {
            f.select({created});
            f.events.toolFinished = true;
        }
    }
    drag_ = {};
}

void Canvas::contextMenu(Frame& f) {
    constexpr const char* kPopup = "canvas_menu";
    // Moving the view with the right button does not open the menu.
    const ImGuiIO& io = ImGui::GetIO();
    const bool clicked = ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
                         io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] <
                             io.MouseDragThreshold * io.MouseDragThreshold;
    if (f.hovered && clicked) {
        if (drag_.action != Action::None) {
            cancelDrag(f);
            return;
        }
        const Hit hit = hitTest(f.scene, f.selected, f.mouse, pixel());
        menuLabel_ = hit.kind == HitKind::Label ? std::optional(hit.role) : std::nullopt;
        if (hit.kind == HitKind::Nothing)
            f.select({});
        else if (!f.selected.contains(hit.view) || hit.kind == HitKind::Label)
            f.select({hit.view});
        ImGui::OpenPopup(kPopup);
    }
    if (!ImGui::BeginPopup(kPopup))
        return;

    std::vector<ViewId> lines;
    std::size_t movedLabels = 0;
    bool labelMoved = false;
    bool hasStyle = false;
    std::set<RouteStyle> styles;
    for (const SceneEdge& edge : f.scene.edges) {
        if (!f.selected.contains(edge.id))
            continue;
        lines.push_back(edge.id);
        const auto& labels = f.view().edges.at(edge.id).labels;
        movedLabels += labels.size();
        for (const LabelView& label : labels)
            labelMoved |= menuLabel_ == label.role;
        if (!edge.fixed) {
            hasStyle = true;
            styles.insert(edge.shape.style);
        }
    }
    const auto changeLines = [&](const char* labelKey, auto&& apply) {
        f.input.stack.breakMerge();
        const Scene scene = f.scene;
        f.change(labelKey, "", [&](Transaction& tx) {
            Diagram& d = tx.edit(f.diagram);
            for (const ViewId id : lines)
                apply(d.edges.at(id), *scene.edge(id));
            return true;
        });
    };
    if (!lines.empty()) {
        if (menuLabel_ && ImGui::MenuItem(tr("canvas.menu.reset_label"), nullptr, false, labelMoved))
            changeLines("canvas.edit.reset_label", [&](EdgeView& edge, const SceneEdge&) {
                std::erase_if(edge.labels, [&](const LabelView& label) { return label.role == menuLabel_; });
            });
        if (ImGui::MenuItem(tr("canvas.menu.reset_all_labels"), nullptr, false, movedLabels > 0))
            changeLines("canvas.edit.reset_label", [](EdgeView& edge, const SceneEdge&) { edge.labels.clear(); });
        ImGui::Separator();
        if (hasStyle) {
            for (const auto& [style, key] : {std::pair{RouteStyle::Orthogonal, "canvas.menu.orthogonal"},
                                             std::pair{RouteStyle::Free, "canvas.menu.free"}}) {
                if (ImGui::MenuItem(tr(key), nullptr, styles == std::set{style}))
                    changeLines("canvas.edit.line_style", [style = style](EdgeView& edge, const SceneEdge& scene) {
                        if (scene.fixed)
                            return;
                        edge.bends = convertStyle(scene.shape, style);
                        edge.style = style;
                    });
            }
            ImGui::Separator();
        }
    }
    if (f.selected.size() <= 1) {
        const ViewId only = f.selected.empty() ? ViewId{} : *f.selected.begin();
        const std::vector<MenuAction> actions = f.input.type.menuActions(f.input.project, f.view(), only);
        const MenuAction* chosen = nullptr;
        for (const MenuAction& action : actions)
            if (ImGui::MenuItem(tr(action.labelKey), nullptr, action.checked, action.enabled))
                chosen = &action;
        if (!actions.empty())
            ImGui::Separator();
        if (chosen) {
            f.input.stack.breakMerge();
            f.change(chosen->labelKey.c_str(), "", [&](Transaction& tx) {
                if (!chosen->apply(tx))
                    return false;
                refitNodes(tx, f.diagram, f.input.type, f.measurer);
                return true;
            });
        }
    }
    if (f.input.menu) {
        f.input.menu();
        ImGui::Separator();
    }
    if (ImGui::MenuItem(tr("canvas.menu.zoom_to_fit")))
        zoomToFit();
    if (ImGui::MenuItem(tr("canvas.menu.zoom_100")))
        viewport_.zoomAt(f.screen.center(), 1.0f);
    ImGui::Separator();
    ImGui::MenuItem(tr("canvas.menu.show_grid"), nullptr, &options_.showGrid);
    ImGui::MenuItem(tr("canvas.menu.snap_to_grid"), nullptr, &options_.snapToGrid);
    ImGui::EndPopup();
}

// --- Drawing -------------------------------------------------------------------

void Canvas::drawGrid(Frame& f) const {
    if (!options_.showGrid || options_.gridSize <= 0.0f)
        return;
    constexpr int kMajor = 5;
    float step = options_.gridSize;
    while (step * viewport_.zoom < 8.0f)
        step *= static_cast<float>(kMajor);
    const Vec2 low = viewport_.toWorld(f.screen.min());
    const Vec2 high = viewport_.toWorld(f.screen.max());
    const ImU32 major = toIm(f.input.colors.grid);
    const ImU32 minor = toIm(withAlpha(f.input.colors.grid, 0.45f));
    const auto first = [&](float v) { return static_cast<long long>(std::ceil(v / step)); };
    const auto last = [&](float v) { return static_cast<long long>(std::floor(v / step)); };
    for (long long i = first(low.x); i <= last(high.x); ++i) {
        const float x = std::floor(viewport_.toScreen({static_cast<float>(i) * step, 0}).x);
        if (options_.gridStyle == GridStyle::Lines) {
            f.list.AddRectFilled({x, f.screen.min().y}, {x + 1, f.screen.max().y}, i % kMajor == 0 ? major : minor);
            continue;
        }
        for (long long j = first(low.y); j <= last(high.y); ++j) {
            const float y = std::floor(viewport_.toScreen({0, static_cast<float>(j) * step}).y);
            const float size = i % kMajor == 0 && j % kMajor == 0 ? 2.0f : 1.0f;
            f.list.AddRectFilled({x, y}, {x + size, y + size}, major);
        }
    }
    if (options_.gridStyle == GridStyle::Lines) {
        for (long long j = first(low.y); j <= last(high.y); ++j) {
            const float y = std::floor(viewport_.toScreen({0, static_cast<float>(j) * step}).y);
            f.list.AddRectFilled({f.screen.min().x, y}, {f.screen.max().x, y + 1}, j % kMajor == 0 ? major : minor);
        }
    }
}

void Canvas::drawContent(Frame& f, ImGuiPainter& painter) const {
    const Vec2 low = viewport_.toWorld(f.screen.min());
    const Rect visible{low, viewport_.toWorld(f.screen.max()) - low};
    const Diagram& diagram = f.view();
    for (const SceneNode& node : f.scene.nodes)
        if (visible.intersects(grow(node.outline.bounds, 10.0f)))
            f.input.type.drawNode(painter, f.input.project, diagram, diagram.nodes.at(node.id));
    for (const bool selected : {false, true}) // selected lines on top
        for (const SceneEdge& edge : f.scene.edges)
            if (f.selected.contains(edge.id) == selected)
                drawEdge(f, painter, edge, selected);
}

void Canvas::drawEdge(Frame& f, ImGuiPainter& painter, const SceneEdge& edge, bool selected) const {
    const DiagramColors& colors = f.input.colors;
    const Vec2 low = viewport_.toWorld(f.screen.min());
    const Rect visible{low, viewport_.toWorld(f.screen.max()) - low};
    const Color color = selected ? colors.selection : colors.edge;

    if (visible.intersects(grow(edge.bounds, 20.0f))) {
        const LinePosition start = positionAt(edge.route, 0.0f);
        const LinePosition finish = positionAt(edge.route, 1.0f);
        const EdgeAppearance& look = edge.appearance;
        const EndMarks ends[] = {
            endMarks(look.source, look.sourceExtra, start.point, start.direction * -1.0f),
            endMarks(look.target, look.targetExtra, finish.point, finish.direction)};
        painter.polyline(trimmed(edge.route, ends[0].inset, ends[1].inset),
                         {color, selected ? 1.6f : 1.2f, edge.appearance.dashed});
        const Stroke solid{color, 1.2f, false};
        for (const EndMarks& marks : ends) {
            for (const EndShape& end : marks.shapes) {
                const Color fill = end.fill == EndFill::Line ? color : colors.background;
                for (const Points& stroke : end.strokes)
                    painter.polyline(stroke, solid);
                if (!end.outline.empty())
                    painter.polygon(end.outline, fill, solid);
                if (end.circle)
                    painter.ellipse(*end.circle, fill, solid);
            }
        }
    }
    for (const PlacedLabel& label : edge.labels) {
        if (selected && label.moved) {
            const Vec2 from = closestOnRect(label.bounds, label.anchor);
            painter.line(from, label.anchor, {withAlpha(colors.selection, 0.8f), 1.0f, true});
        }
        if (visible.intersects(label.bounds))
            painter.text(label.bounds.pos, label.text, colors.text);
    }
}

void Canvas::drawOverlay(Frame& f, ImGuiPainter& painter) const {
    const DiagramColors& colors = f.input.colors;
    const float px = pixel();
    const Color none{0, 0, 0, 0};
    const Stroke line{colors.selection, 1.5f * px, false};

    const auto highlight = [&](const SceneNode& node, const Color& color) {
        painter.rect(grow(node.outline.bounds, 3.0f * px), none, {color, 1.5f * px, false});
    };
    const auto square = [&](Vec2 at, float size, const Color& fill) {
        painter.rect({at - Vec2{size, size} * px, Vec2{size, size} * (2 * px)}, fill, line);
    };
    for (const SceneNode& node : f.scene.nodes) {
        if (!f.selected.contains(node.id))
            continue;
        highlight(node, colors.selection);
        if (f.selected.size() == 1)
            for (const ResizeHandle handle : kResizeHandles)
                square(handlePosition(node.outline.bounds, handle), 3.5f, colors.background);
    }
    for (const SceneEdge& edge : f.scene.edges) {
        if (!f.selected.contains(edge.id))
            continue;
        for (const EdgeHandle& handle : visibleHandles(edge, px)) {
            const Vec2 p = handle.position;
            if (handle.kind == EdgeHandleKind::Corner)
                square(p, 4.0f, colors.selection);
            else if (handle.kind == EdgeHandleKind::Middle)
                painter.ellipse({p - Vec2{4, 4} * px, Vec2{8, 8} * px}, colors.background, line);
            else
                painter.ellipse({p - Vec2{4.5f, 4.5f} * px, Vec2{9, 9} * px}, colors.selection, line);
        }
    }

    if (drag_.action == Action::Frame && drag_.moved)
        painter.rect(rectFromCorners(drag_.press, f.mouse), withAlpha(colors.selection, 0.12f), line);

    // The preview of a new line or of a line end on its way to another node.
    const bool connecting = drag_.action == Action::Connect;
    const bool movingEnd = drag_.action == Action::EdgeHandle && isEnd(drag_.handle) && drag_.moved &&
                           !drag_.stretched;
    if (!connecting && !movingEnd)
        return;
    const SceneNode* hovered = f.scene.node(drag_.hovered);
    const Color color = hovered && !drag_.allowed ? colors.error : colors.selection;
    NodeOutline loose{{f.mouse, {}}, NodeShape::Rectangle};
    if (hovered && drag_.allowed)
        loose = hovered->outline;
    EdgeShape shape;
    if (connecting) {
        const SceneNode* source = f.scene.node(drag_.view);
        shape.source = source ? source->outline : NodeOutline{{drag_.press, {}}, NodeShape::Rectangle};
        shape.target = loose;
        shape.selfLoop = drag_.allowed && drag_.hovered == drag_.view;
        if (drag_.hovered == drag_.view && !drag_.left)
            hovered = nullptr; // nothing has been aimed at yet
        if (drag_.hovered != drag_.view || (drag_.left && drag_.allowed))
            painter.polyline(computeRoute(shape), {color, 1.5f, true});
    } else {
        const SceneEdge* edge = f.scene.edge(drag_.view);
        if (!edge)
            return;
        shape = edge->shape;
        (drag_.handle.kind == EdgeHandleKind::Source ? shape.source : shape.target) = loose;
        shape.selfLoop = shape.source == shape.target;
        shape.bends.clear();
        painter.polyline(computeRoute(shape), {color, 1.5f, true});
    }
    if (hovered)
        highlight(*hovered, color);
    if (hovered && !drag_.allowed)
        ImGui::SetMouseCursor(ImGuiMouseCursor_NotAllowed);
}

} // namespace kuml
