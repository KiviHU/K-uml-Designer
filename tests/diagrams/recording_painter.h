#pragma once

#include "canvas/painter.h"

#include <string>
#include <vector>

namespace kuml::test {

// Remembers what was drawn. Every character is 8 x 16 units.
class RecordingPainter : public Painter {
public:
    struct Text {
        Rect bounds;
        std::string text;
        FontStyle style;
        bool underline;
    };
    std::vector<Text> texts;
    std::vector<Rect> rects, ellipses;
    std::vector<std::vector<Vec2>> polygons, lines;

    const DiagramColors& colors() const override { return colors_; }
    const ITextMeasurer& measurer() const override { return measurer_; }
    void line(Vec2 a, Vec2 b, const Stroke&) override { lines.push_back({a, b}); }
    void polyline(std::span<const Vec2> p, const Stroke&) override { lines.emplace_back(p.begin(), p.end()); }
    void rect(const Rect& r, const Color&, const Stroke&, float) override { rects.push_back(r); }
    void ellipse(const Rect& r, const Color&, const Stroke&) override { ellipses.push_back(r); }
    void polygon(std::span<const Vec2> p, const Color&, const Stroke&) override {
        polygons.emplace_back(p.begin(), p.end());
    }
    void text(Vec2 at, std::string_view text, const Color&, FontStyle style, bool underline) override {
        texts.push_back({{at, measurer_.measure(text, style)}, std::string(text), style, underline});
    }
    void textUpwards(Vec2 at, std::string_view text, const Color&, FontStyle style) override {
        texts.push_back({{at, turned(measurer_.measure(text, style))}, std::string(text), style, false});
    }

private:
    DiagramColors colors_;
    FixedTextMeasurer measurer_;
};

} // namespace kuml::test
