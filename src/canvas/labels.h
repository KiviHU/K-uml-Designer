#pragma once

// Placement of the texts along a line. Pure functions without ImGui.

#include "canvas/route.h"

#include <span>
#include <string>
#include <vector>

namespace kuml {

struct PlacedLabel {
    LabelRole role = LabelRole::Name;
    std::string text;
    Rect bounds;
    Vec2 anchor;        // the point on the line it belongs to
    bool moved = false; // placed by the user
};

struct LabelRequest {
    LabelRole role = LabelRole::Name;
    std::string text;
    Vec2 size;
};

// Default positions: names beside the middle of the line, multiplicities and
// roles beside its ends. `stored` overrides them. Default positions do not
// overlap each other or the rectangles in `avoid`, such as the end nodes.
std::vector<PlacedLabel> placeLabels(const Points& route, std::span<const LabelRequest> labels,
                                     const std::vector<LabelView>& stored, std::span<const Rect> avoid = {});

// The value to store after the label's centre was dragged to `center`. Labels of
// an end stay anchored to that end, the others to the nearest point of the line.
LabelView dragLabel(const Points& route, LabelRole role, Vec2 center);

// Replaces the stored value of the same role or adds it.
void storeLabel(std::vector<LabelView>& labels, const LabelView& label);

// Where the leader line leaves the label.
Vec2 closestOnRect(const Rect& rect, Vec2 to);

} // namespace kuml
