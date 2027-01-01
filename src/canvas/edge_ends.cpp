#include "canvas/edge_ends.h"

#include <algorithm>
#include <cmath>

namespace kuml {

EndShape endShape(EdgeEnd end, Vec2 tip, Vec2 direction) {
    const Vec2 back = direction * -1.0f;
    const Vec2 side{-direction.y, direction.x};
    const auto at = [&](float along, float across) { return tip + back * along + side * across; };
    const Points diamond{tip, at(9, 5.5f), at(18, 0), at(9, -5.5f)};

    EndShape shape;
    switch (end) {
    case EdgeEnd::None:
        break;
    case EdgeEnd::OpenArrow:
        shape.strokes = {{at(11, 5), tip, at(11, -5)}};
        break;
    case EdgeEnd::FilledArrow:
        shape = {{}, {tip, at(11, 5), at(11, -5)}, EndFill::Line, {}, 10.0f};
        break;
    case EdgeEnd::HollowTriangle:
        shape = {{}, {tip, at(14, 8), at(14, -8)}, EndFill::Background, {}, 14.0f};
        break;
    case EdgeEnd::HollowDiamond:
        shape = {{}, diamond, EndFill::Background, {}, 18.0f};
        break;
    case EdgeEnd::FilledDiamond:
        shape = {{}, diamond, EndFill::Line, {}, 17.0f};
        break;
    case EdgeEnd::Cross: // not navigable: a small x on the line
        shape.strokes = {{at(6, 4), at(14, -4)}, {at(6, -4), at(14, 4)}};
        break;
    case EdgeEnd::Circle: // lost and found messages: a filled dot
        shape.circle = Rect{at(5, 0) - Vec2{5, 5}, {10, 10}};
        shape.fill = EndFill::Line;
        shape.inset = 5.0f;
        break;
    case EdgeEnd::Square: // the start of an object flow, like a pin
        shape = {{}, {at(0, 5), at(10, 5), at(10, -5), at(0, -5)}, EndFill::Background, {}, 10.0f};
        break;
    }
    return shape;
}

float markLength(EdgeEnd first, EdgeEnd second) {
    float length = 0.0f;
    switch (first) {
    case EdgeEnd::None: break;
    case EdgeEnd::Circle:
    case EdgeEnd::Square: length = 10.0f; break;
    case EdgeEnd::HollowDiamond:
    case EdgeEnd::FilledDiamond: length = 18.0f; break;
    case EdgeEnd::HollowTriangle: length = 14.0f; break;
    case EdgeEnd::OpenArrow:
    case EdgeEnd::FilledArrow: length = 11.0f; break;
    case EdgeEnd::Cross: length = 14.0f; break;
    }
    return second == EdgeEnd::None ? length : length + markLength(second, EdgeEnd::None);
}

EndMarks endMarks(EdgeEnd first, EdgeEnd second, Vec2 tip, Vec2 direction) {
    EndMarks marks;
    marks.shapes[0] = endShape(first, tip, direction);
    marks.inset = marks.shapes[0].inset;
    if (second == EdgeEnd::None)
        return marks;
    const float length = markLength(first, EdgeEnd::None);
    marks.shapes[1] = endShape(second, tip - direction * length, direction);
    // A filled head covers the line; other marks sit on it.
    if (marks.shapes[1].inset > 0.0f)
        marks.inset = length + marks.shapes[1].inset;
    return marks;
}

Points trimmed(const Points& points, float atStart, float atEnd) {
    const float total = length(points);
    if (points.size() < 2 || total <= 0.0f)
        return points;
    const float from = std::min(atStart, total);
    const float to = std::max(from, total - atEnd);
    Points result{positionAt(points, from / total).point};
    float before = 0.0f;
    for (std::size_t i = 1; i + 1 < points.size(); ++i) {
        before += length({points[i - 1], points[i]});
        if (before > from && before < to)
            result.push_back(points[i]);
    }
    result.push_back(positionAt(points, to / total).point);
    return result;
}

std::vector<std::pair<Vec2, Vec2>> dashes(const Points& points, float on, float off) {
    std::vector<std::pair<Vec2, Vec2>> result;
    if (on <= 0.0f || off <= 0.0f) {
        for (std::size_t i = 1; i < points.size(); ++i)
            result.emplace_back(points[i - 1], points[i]);
        return result;
    }
    float phase = 0.0f; // position in the pattern
    for (std::size_t i = 1; i < points.size(); ++i) {
        const Vec2 d = points[i] - points[i - 1];
        const float len = std::hypot(d.x, d.y);
        if (len <= 0.0f)
            continue;
        const Vec2 unit = d * (1.0f / len);
        for (float done = 0.0f; done < len;) {
            const bool visible = phase < on;
            // At least a little progress, whatever the rounding does.
            const float step = std::max(std::min((visible ? on : on + off) - phase, len - done), 1e-3f);
            if (visible)
                result.emplace_back(points[i - 1] + unit * done, points[i - 1] + unit * std::min(done + step, len));
            done += step;
            phase += step;
            if (phase >= on + off)
                phase = 0.0f;
        }
    }
    return result;
}

} // namespace kuml
