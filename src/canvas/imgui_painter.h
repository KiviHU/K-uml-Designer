#pragma once

#include "canvas/painter.h"
#include "canvas/viewport.h"

#include <imgui.h>

#include <vector>

namespace kuml {

inline ImVec2 toIm(Vec2 v) { return {v.x, v.y}; }
inline ImU32 toIm(const Color& c) { return ImGui::ColorConvertFloat4ToU32({c.r, c.g, c.b, c.a}); }
inline Color withAlpha(Color c, float alpha) {
    c.a *= alpha;
    return c;
}

// Draws world coordinates into an ImDrawList. Text is rasterised at its final
// size, so it stays sharp at every zoom.
class ImGuiPainter : public Painter {
public:
    ImGuiPainter(ImDrawList& list, const Viewport& viewport, const DiagramColors& colors,
                 const ITextMeasurer& measurer)
        : list_(list), viewport_(viewport), colors_(colors), measurer_(measurer) {}

    const DiagramColors& colors() const override { return colors_; }
    const ITextMeasurer& measurer() const override { return measurer_; }

    void line(Vec2 a, Vec2 b, const Stroke& stroke) override;
    void polyline(std::span<const Vec2> points, const Stroke& stroke) override;
    void rect(const Rect& rect, const Color& fill, const Stroke& stroke, float rounding = 0.0f) override;
    void ellipse(const Rect& bounds, const Color& fill, const Stroke& stroke) override;
    void polygon(std::span<const Vec2> points, const Color& fill, const Stroke& stroke) override;
    void text(Vec2 topLeft, std::string_view text, const Color& color, FontStyle style = FontStyle::Regular,
              bool underline = false) override;
    void textUpwards(Vec2 topLeft, std::string_view text, const Color& color,
                     FontStyle style = FontStyle::Regular) override;

private:
    float thickness(const Stroke& stroke) const;
    void outline(const Stroke& stroke, bool closed); // consumes path_

    ImDrawList& list_;
    const Viewport& viewport_;
    const DiagramColors& colors_;
    const ITextMeasurer& measurer_;
    std::vector<Vec2> path_; // world coordinates
    std::vector<ImVec2> screen_;
};

} // namespace kuml
