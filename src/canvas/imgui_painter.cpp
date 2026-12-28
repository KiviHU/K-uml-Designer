#include "canvas/imgui_painter.h"

#include "canvas/canvas_fonts.h"
#include "canvas/edge_ends.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kuml {

namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kDashOn = 7.0f;
constexpr float kDashOff = 5.0f;
constexpr float kReadable = 3.0f; // text smaller than this many pixels is not drawn

bool visible(const Stroke& stroke) { return stroke.width > 0.0f && stroke.color.a > 0.0f; }

} // namespace

float ImGuiPainter::thickness(const Stroke& stroke) const {
    return std::max(stroke.width * viewport_.zoom, 1.0f);
}

void ImGuiPainter::outline(const Stroke& stroke, bool closed) {
    if (visible(stroke) && path_.size() >= 2) {
        const ImU32 color = toIm(stroke.color);
        if (stroke.dashed) {
            if (closed)
                path_.push_back(path_.front());
            // Far zoomed out, dashes keep a visible length.
            const float scale = std::max(1.0f, 0.5f / viewport_.zoom);
            for (const auto& [a, b] : dashes(path_, kDashOn * scale, kDashOff * scale))
                list_.AddLine(toIm(viewport_.toScreen(a)), toIm(viewport_.toScreen(b)), color, thickness(stroke));
        } else {
            screen_.clear();
            for (const Vec2 p : path_)
                screen_.push_back(toIm(viewport_.toScreen(p)));
            list_.AddPolyline(screen_.data(), static_cast<int>(screen_.size()), color, thickness(stroke),
                              closed ? ImDrawFlags_Closed : ImDrawFlags_None);
        }
    }
    path_.clear();
}

void ImGuiPainter::line(Vec2 a, Vec2 b, const Stroke& stroke) {
    path_ = {a, b};
    outline(stroke, false);
}

void ImGuiPainter::polyline(std::span<const Vec2> points, const Stroke& stroke) {
    path_.assign(points.begin(), points.end());
    outline(stroke, false);
}

void ImGuiPainter::rect(const Rect& r, const Color& fill, const Stroke& stroke, float rounding) {
    const ImVec2 low = toIm(viewport_.toScreen(r.min()));
    const ImVec2 high = toIm(viewport_.toScreen(r.max()));
    const float radius = std::clamp(rounding, 0.0f, std::min(r.size.x, r.size.y) * 0.5f);
    if (fill.a > 0.0f)
        list_.AddRectFilled(low, high, toIm(fill), radius * viewport_.zoom);
    if (!visible(stroke))
        return;
    if (!stroke.dashed) {
        list_.AddRect(low, high, toIm(stroke.color), radius * viewport_.zoom, thickness(stroke));
        return;
    }
    const auto corner = [&](Vec2 center, float fromAngle) {
        constexpr int kSteps = 6;
        for (int i = 0; i <= (radius > 0.0f ? kSteps : 0); ++i) {
            const float a = fromAngle + static_cast<float>(i) / kSteps * kPi * 0.5f;
            path_.push_back(center + Vec2{std::cos(a), std::sin(a)} * radius);
        }
    };
    path_.clear();
    corner({r.min().x + radius, r.min().y + radius}, kPi);
    corner({r.max().x - radius, r.min().y + radius}, kPi * 1.5f);
    corner({r.max().x - radius, r.max().y - radius}, 0.0f);
    corner({r.min().x + radius, r.max().y - radius}, kPi * 0.5f);
    outline(stroke, true);
}

void ImGuiPainter::ellipse(const Rect& bounds, const Color& fill, const Stroke& stroke) {
    const ImVec2 center = toIm(viewport_.toScreen(bounds.center()));
    const ImVec2 radius = toIm(bounds.size * (0.5f * viewport_.zoom));
    if (fill.a > 0.0f)
        list_.AddEllipseFilled(center, radius, toIm(fill));
    if (!visible(stroke))
        return;
    if (!stroke.dashed) {
        list_.AddEllipse(center, radius, toIm(stroke.color), 0.0f, 0, thickness(stroke));
        return;
    }
    constexpr int kSteps = 48;
    path_.clear();
    for (int i = 0; i < kSteps; ++i) {
        const float a = static_cast<float>(i) / kSteps * kPi * 2.0f;
        path_.push_back(bounds.center() + Vec2{std::cos(a) * bounds.size.x, std::sin(a) * bounds.size.y} * 0.5f);
    }
    outline(stroke, true);
}

void ImGuiPainter::polygon(std::span<const Vec2> points, const Color& fill, const Stroke& stroke) {
    if (points.size() < 3)
        return;
    if (fill.a > 0.0f) {
        screen_.clear();
        for (const Vec2 p : points)
            screen_.push_back(toIm(viewport_.toScreen(p)));
        // ImGui smooths the edges of clockwise polygons only.
        float area = 0.0f;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const Vec2 a = points[i];
            const Vec2 b = points[(i + 1) % points.size()];
            area += a.x * b.y - b.x * a.y;
        }
        if (area < 0.0f)
            std::reverse(screen_.begin(), screen_.end());
        list_.AddConvexPolyFilled(screen_.data(), static_cast<int>(screen_.size()), toIm(fill));
    }
    path_.assign(points.begin(), points.end());
    outline(stroke, true);
}

void ImGuiPainter::text(Vec2 topLeft, std::string_view text, const Color& color, FontStyle style, bool underline) {
    const float size = kCanvasFontSize * viewport_.zoom;
    if (text.empty() || size < kReadable)
        return;
    list_.AddText(canvasFont(style), size, toIm(viewport_.toScreen(topLeft)), toIm(color), text.data(),
                  text.data() + text.size());
    if (underline) {
        const float width = measurer_.measure(text, style).x;
        const float y = kCanvasFontSize * 0.95f;
        line(topLeft + Vec2{0.0f, y}, topLeft + Vec2{width, y}, {color, 1.0f, false});
    }
}

} // namespace kuml
