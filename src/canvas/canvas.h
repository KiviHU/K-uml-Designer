#pragma once

// The interactive drawing area. Implemented by task B.

#include "canvas/diagram_type.h"
#include "canvas/viewport.h"
#include "core/view/selection.h"

#include <string>

namespace kuml {

struct CanvasInput {
    Project& project;
    CommandStack& stack;
    Selection& selection;
    const DiagramType& type;
    const DiagramColors& colors;
    std::string activeTool; // empty: select and move
};

struct CanvasEvents {
    ViewId doubleClicked; // opens the properties dialog
    bool toolFinished = false;
};

class Canvas {
public:
    // Fills the remaining space of the current ImGui window.
    CanvasEvents draw(DiagramId diagram, const CanvasInput& input);
    Viewport& viewport() { return viewport_; }

private:
    Viewport viewport_;
};

} // namespace kuml
