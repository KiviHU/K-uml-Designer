#pragma once

#include "core/geometry.h"
#include "layout/text_measurer.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace kuml {

struct Color {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
    friend bool operator==(const Color&, const Color&) = default;
};

enum class GridStyle : std::uint8_t { Dots, Lines };

// Colours of a diagram, provided by the active theme.
struct DiagramColors {
    Color background, grid, nodeFill, nodeBorder, headerFill, text, edge, selection, error;
};

struct Stroke {
    Color color;
    float width = 1.0f;
    bool dashed = false;
};

// Drawing in world coordinates; implemented by task B on top of ImDrawList.
// Diagram types draw only through this, so they never deal with zoom.
class Painter {
public:
    virtual ~Painter() = default;
    virtual const DiagramColors& colors() const = 0;
    virtual const ITextMeasurer& measurer() const = 0;

    virtual void line(Vec2 a, Vec2 b, const Stroke& stroke) = 0;
    virtual void polyline(std::span<const Vec2> points, const Stroke& stroke) = 0;
    virtual void rect(const Rect& rect, const Color& fill, const Stroke& stroke, float rounding = 0.0f) = 0;
    virtual void ellipse(const Rect& bounds, const Color& fill, const Stroke& stroke) = 0;
    virtual void polygon(std::span<const Vec2> points, const Color& fill, const Stroke& stroke) = 0; // convex
    virtual void text(Vec2 topLeft, std::string_view text, const Color& color,
                      FontStyle style = FontStyle::Regular, bool underline = false) = 0;
    // Reads from bottom to top. It covers the measured size with width and height
    // swapped; `topLeft` is the corner of that area.
    virtual void textUpwards(Vec2 topLeft, std::string_view text, const Color& color,
                             FontStyle style = FontStyle::Regular) = 0;
};

} // namespace kuml
