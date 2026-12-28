#pragma once

#include "layout/text_measurer.h"

#include <cstdint>
#include <string>
#include <vector>

namespace kuml {

enum class NodeShape : std::uint8_t {
    Rectangle, RoundedRectangle, Ellipse, Diamond,
    Folder,  // package
    Note,    // comment with a folded corner
    Actor,   // stick figure with the text below
    Fixed,   // control nodes and pseudostates: minSize, text is ignored
};

struct TextLine {
    std::string text;
    FontStyle style = FontStyle::Regular;
    bool underline = false; // static features
    bool centered = false;
    friend bool operator==(const TextLine&, const TextLine&) = default;
};

// What a node shows. Produced by the diagram type and used for both drawing
// and sizing, so the two can never disagree.
struct NodeContent {
    NodeShape shape = NodeShape::Rectangle;
    std::vector<std::vector<TextLine>> compartments; // separated by lines
    Vec2 minSize{40.0f, 30.0f};
    bool isContainer = false; // must also enclose its child nodes
};

} // namespace kuml
