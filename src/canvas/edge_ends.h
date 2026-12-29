#pragma once

// Arrow heads, diamonds and dashes. Pure functions without ImGui.

#include "canvas/diagram_type.h"
#include "canvas/route.h"

#include <array>
#include <utility>
#include <vector>

namespace kuml {

enum class EndFill { None, Background, Line };

struct EndShape {
    std::vector<Points> strokes; // open lines
    Points outline;              // closed and convex; empty if there is none
    EndFill fill = EndFill::None;
    std::optional<Rect> circle;
    float inset = 0.0f; // the line stops this far before the tip
};

// `direction` is the unit vector of the line towards the tip.
EndShape endShape(EdgeEnd end, Vec2 tip, Vec2 direction);

// Up to two marks at one end of a line, the first at the tip.
struct EndMarks {
    std::array<EndShape, 2> shapes;
    float inset = 0.0f;
};
EndMarks endMarks(EdgeEnd first, EdgeEnd second, Vec2 tip, Vec2 direction);

// How far the marks of one end reach along the line.
float markLength(EdgeEnd first, EdgeEnd second);

// Shortens the line at both ends.
Points trimmed(const Points& points, float atStart, float atEnd);

// The visible pieces of a dashed line. The pattern continues around corners.
std::vector<std::pair<Vec2, Vec2>> dashes(const Points& points, float on, float off);

} // namespace kuml
