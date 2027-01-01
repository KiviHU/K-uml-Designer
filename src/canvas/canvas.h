#pragma once

// The interactive drawing area. Implemented by task B.
//
// Mouse: left button selects, drags and draws a selection frame; Ctrl or Shift
// adds to the selection; Alt switches snapping off. The wheel zooms, the middle
// or right button (or Space and left) moves the view. Escape cancels a drag.
//
// Edges with DiagramType::fixedRoute() have no corners. Dragging such a line
// moves its `bends`, or stores the position as the only bend if there are none,
// and a new one starts with the point where the drag began. The diagram type
// may read the position from there in fixedRoute() and normalize().

#include "canvas/diagram_type.h"
#include "canvas/router.h"
#include "canvas/scene.h"
#include "canvas/viewport.h"
#include "core/view/selection.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>

namespace kuml {

class ImGuiPainter;

struct CanvasInput {
    Project& project;
    CommandStack& stack;
    Selection& selection;
    const DiagramType& type;
    const DiagramColors& colors;
    std::string activeTool; // empty: select and move
    // More entries for the context menu, drawn while it is open. Must not change
    // the project before draw() returns.
    std::function<void()> menu;
};

// Dropping an element from elsewhere: the ImGui payload is one ElementId by value.
inline constexpr const char* kElementPayload = "KUML_ELEMENT";

struct CanvasEvents {
    ViewId doubleClicked; // opens the properties dialog
    bool toolFinished = false;
};

struct CanvasOptions {
    bool showGrid = true;
    bool snapToGrid = true;
    float gridSize = 10.0f; // world units
    GridStyle gridStyle = GridStyle::Lines;
};

class Canvas {
public:
    // Fills the remaining space of the current ImGui window.
    CanvasEvents draw(DiagramId diagram, const CanvasInput& input);
    Viewport& viewport() { return viewport_; }
    // For others who draw the same diagram, so that no line is routed twice.
    RouteCache& routes() { return routes_; }

    CanvasOptions& options() { return options_; }
    // Shows the whole diagram; takes effect in the next draw().
    void zoomToFit() { fitRequested_ = true; }
    // Moves the view so that these are visible; does nothing if they already are.
    void reveal(std::set<ViewId> views) { reveal_ = std::move(views); }
    // The part of the diagram shown by the latest draw().
    Rect visibleArea() const { return {viewport_.scroll, size_ * (1.0f / viewport_.zoom)}; }
    void centerOn(Vec2 world) { viewport_.scroll = world - visibleArea().size * 0.5f; }

private:
    enum class Action : std::uint8_t { None, Pan, Frame, Move, Resize, EdgeHandle, FixedEdge, Label, Connect };

    // What happens between pressing and releasing the mouse button. Every frame
    // starts again from the state at the press, so the result depends only on
    // where the mouse is, not on how it got there.
    struct Drag {
        Action action = Action::None;
        ViewId view;               // the grabbed view, or the source of a new edge
        EdgeHandle handle;
        ResizeHandle resize;
        LabelRole role = LabelRole::Name;
        Vec2 press;                // world position of the mouse
        Vec2 grabbed;              // of the grabbed thing itself
        bool moved = false;        // far enough to count as a drag
        bool collapse = false;     // a click without movement selects only `view`
        bool sticky = false;       // Connect: waits for a second click instead of a release
        bool left = false;         // Connect: the mouse has left the source
        Diagram before;
        Scene scene;               // of `before`
        std::set<ViewId> selected; // Frame: selected before
        std::size_t revision = 0;  // of the stack after our last commit
        ViewId hovered;            // Connect and line ends: the node below the mouse
        bool allowed = false;      // whether it may be connected
        bool stretched = false;    // line ends: changes the shape of the line instead
    };

    struct Frame; // the values that belong to one call of draw()

    void navigate(Frame& f);
    void press(Frame& f);
    void updateDrag(Frame& f);
    void applyDrag(Frame& f, Vec2 delta);
    void release(Frame& f);
    void cancelDrag(Frame& f);
    void begin(Frame& f, Action action, ViewId view);
    void updateTarget(Frame& f);
    void createNode(Frame& f);
    void acceptDrop(Frame& f);
    void reparentDropped(Frame& f);
    void showRequested(const Frame& f);
    EdgeRequest request(const Frame& f) const;
    void finishConnect(Frame& f);
    void contextMenu(Frame& f);
    void drawGrid(Frame& f) const;
    void drawContent(Frame& f, ImGuiPainter& painter) const;
    void drawEdge(Frame& f, ImGuiPainter& painter, const SceneEdge& edge, bool selected) const;
    void drawOverlay(Frame& f, ImGuiPainter& painter) const;
    float pixel() const { return 1.0f / viewport_.zoom; }
    float grid(const Frame& f) const;

    RouteCache routes_;
    Viewport viewport_;
    CanvasOptions options_;
    Drag drag_;
    DiagramId diagram_; // shown in the previous frame
    std::string tool_;  // active in the previous frame
    bool fitRequested_ = false;
    std::set<ViewId> reveal_;
    Vec2 size_; // in pixels
    std::optional<LabelRole> menuLabel_; // the label the context menu was opened on
};

} // namespace kuml
