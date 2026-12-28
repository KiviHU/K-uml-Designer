#pragma once

// Draws what DiagramType::describe() returns. Sizing uses the same content and
// the same placeText(), so the text always lies inside the shape.

#include "canvas/painter.h"
#include "layout/node_content.h"

namespace kuml {

struct NodeStyle {
    Color fill;
    Stroke border;
    bool header = false; // the first compartment gets the header colour (rectangles only)
};
NodeStyle nodeStyle(const DiagramColors& colors); // of the theme

// Outline, compartment lines and text. For NodeShape::Fixed it draws nothing:
// the diagram type knows what the symbol looks like.
void drawNodeContent(Painter& painter, const NodeContent& content, const Rect& bounds, const NodeStyle& style);

// The two halves of it, for nodes that draw something in between.
void drawNodeOutline(Painter& painter, const NodeContent& content, const Rect& bounds, const NodeStyle& style);
void drawNodeText(Painter& painter, const NodeContent& content, const Rect& bounds);

} // namespace kuml
