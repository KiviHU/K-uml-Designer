#include "canvas/route.h"

#include "canvas/node_edit.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace kuml {

namespace {

constexpr float kAligned = 0.01f;   // coordinates closer than this count as equal
constexpr float kMinDistance = 20.0f; // of a self loop from its node

float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
float norm(Vec2 a) { return std::hypot(a.x, a.y); }
bool same(float a, float b) { return std::abs(a - b) <= kAligned; }

// True if a -> b is horizontal. For diagonal input, the longer axis decides.
bool isHorizontal(Vec2 a, Vec2 b) { return std::abs(a.y - b.y) <= std::abs(a.x - b.x); }

struct Range {
    float low = 0.0f;
    float high = 0.0f;
    bool contains(float v) const { return v >= low && v <= high; }
    float clamp(float v) const { return std::clamp(v, low, high); }
    float middle() const { return (low + high) * 0.5f; }
};

Range xRange(const Rect& r) { return {r.min().x, r.max().x}; }
Range yRange(const Rect& r) { return {r.min().y, r.max().y}; }

bool isRound(const NodeOutline& node) {
    // Fixed covers circles (initial, final, junction) and bars (fork, join).
    if (node.shape == NodeShape::Fixed) {
        const Vec2 s = node.bounds.size;
        return s.x < s.y * 1.5f && s.y < s.x * 1.5f;
    }
    return node.shape == NodeShape::Ellipse;
}

// The part of a side where new connections are placed: not too close to a
// corner, where the line would look detached.
Range inset(Range range, const NodeOutline& node) {
    const float size = range.high - range.low;
    const bool pointed = isRound(node) || node.shape == NodeShape::Diamond;
    const float margin = pointed ? size * 0.15f : std::min(4.0f, size * 0.25f);
    return {range.low + margin, range.high - margin};
}

// Half the extent of the shape along one axis, at `offset` from its centre on
// the other axis.
float halfExtent(const NodeOutline& node, float half, float offset, float otherHalf) {
    if (otherHalf <= 0.0f)
        return half;
    const float ratio = std::min(std::abs(offset) / otherHalf, 1.0f);
    if (isRound(node))
        return half * std::sqrt(1.0f - ratio * ratio);
    if (node.shape == NodeShape::Diamond)
        return half * (1.0f - ratio);
    return half;
}

// The border point on the left or right side at height y.
Vec2 sidePoint(const NodeOutline& node, float y, bool right) {
    const Vec2 c = node.bounds.center();
    const Vec2 half = node.bounds.size * 0.5f;
    const float dx = halfExtent(node, half.x, y - c.y, half.y);
    return {right ? c.x + dx : c.x - dx, y};
}

// The border point on the top or bottom side at x.
Vec2 topPoint(const NodeOutline& node, float x, bool bottom) {
    const Vec2 c = node.bounds.center();
    const Vec2 half = node.bounds.size * 0.5f;
    const float dy = halfExtent(node, half.y, x - c.x, half.x);
    return {x, bottom ? c.y + dy : c.y - dy};
}

bool containsRect(const Rect& outer, const Rect& inner) {
    return outer.contains(inner.min()) && outer.contains(inner.max());
}

// The shortest horizontal or vertical way from a point inside the node to its
// border that does not run back towards `previous`.
Vec2 exitPoint(const NodeOutline& node, Vec2 inside, std::optional<Vec2> previous) {
    const Vec2 candidates[] = {sidePoint(node, inside.y, true), sidePoint(node, inside.y, false),
                               topPoint(node, inside.x, true), topPoint(node, inside.x, false)};
    Vec2 best = candidates[0];
    float bestDistance = std::numeric_limits<float>::max();
    for (const Vec2 candidate : candidates) {
        const float distance = norm(candidate - inside);
        if (previous && dot(candidate - inside, *previous - inside) > 0.0f)
            continue;
        if (distance < bestDistance) {
            best = candidate;
            bestDistance = distance;
        }
    }
    return best;
}

// The points that lead from the border of `node` to its nearest bend `p`: the
// end point and, if p is beside neither pair of sides, one corner. `next` is the
// point after p; the corner is placed so that p lies on a straight line.
Points attach(const NodeOutline& node, Vec2 p, Vec2 next) {
    if (node.bounds.contains(p))
        return {exitPoint(node, p, next)};
    const Vec2 c = node.bounds.center();
    if (yRange(node.bounds).contains(p.y))
        return {sidePoint(node, p.y, p.x > c.x)};
    if (xRange(node.bounds).contains(p.x))
        return {topPoint(node, p.x, p.y > c.y)};
    if (isHorizontal(p, next)) {
        const float x = inset(xRange(node.bounds), node).clamp(p.x);
        return {topPoint(node, x, p.y > c.y), {x, p.y}};
    }
    const float y = inset(yRange(node.bounds), node).clamp(p.y);
    return {sidePoint(node, y, p.x > c.x), {p.x, y}};
}

Points defaultSelfLoop(const NodeOutline& node, float lane, float sourceStub, float targetStub) {
    const Rect& r = node.bounds;
    const float y = r.min().y + r.size.y * 0.25f;
    const float x = r.max().x - r.size.x * 0.25f;
    const float outX = r.max().x + std::max(kMinDistance, sourceStub) + lane;
    const float outY = r.min().y - std::max(kMinDistance, targetStub) - lane;
    return {sidePoint(node, y, true), {outX, y}, {outX, outY}, {x, outY}, topPoint(node, x, false)};
}

// Orthogonal line without bends.
Points defaultOrthogonal(const NodeOutline& a, const NodeOutline& b, float lane) {
    if (containsRect(a.bounds, b.bounds)) {
        const Vec2 c = b.bounds.center();
        const Vec2 out = exitPoint(a, c, std::nullopt);
        if (isHorizontal(c, out)) {
            const float y = inset(yRange(b.bounds), b).clamp(c.y + lane);
            return {sidePoint(a, y, out.x > c.x), sidePoint(b, y, out.x > c.x)};
        }
        const float x = inset(xRange(b.bounds), b).clamp(c.x + lane);
        return {topPoint(a, x, out.y > c.y), topPoint(b, x, out.y > c.y)};
    }
    if (containsRect(b.bounds, a.bounds)) {
        Points points = defaultOrthogonal(b, a, lane);
        std::reverse(points.begin(), points.end());
        return points;
    }

    const Vec2 ca = a.bounds.center();
    const Vec2 cb = b.bounds.center();
    const auto overlap = [](Range p, Range q) {
        return Range{std::max(p.low, q.low), std::min(p.high, q.high)};
    };
    const Range xs = overlap(xRange(a.bounds), xRange(b.bounds));
    const Range ys = overlap(yRange(a.bounds), yRange(b.bounds));
    // A negative overlap is the gap between the nodes.
    const float gapX = xs.low - xs.high;
    const float gapY = ys.low - ys.high;
    const bool right = cb.x > ca.x;
    const bool down = cb.y > ca.y;
    if (gapY < 0.0f && (gapX >= 0.0f || gapY < gapX)) {
        const float y = Range{ys.low, ys.high}.clamp(ys.middle() + lane);
        return {sidePoint(a, y, right), sidePoint(b, y, !right)};
    }
    if (gapX < 0.0f) {
        const float x = Range{xs.low, xs.high}.clamp(xs.middle() + lane);
        return {topPoint(a, x, down), topPoint(b, x, !down)};
    }
    // The middle pieces of parallel lines must not cross the outer ones.
    const float turn = right == down ? -lane : lane;
    const auto shifted = [&](float v, const NodeOutline& node, Range side) {
        return inset(side, node).clamp(v + lane);
    };
    if (gapX >= gapY) {
        const float x = xs.middle() + turn;
        const float from = shifted(ca.y, a, yRange(a.bounds));
        const float to = shifted(cb.y, b, yRange(b.bounds));
        return {sidePoint(a, from, right), {x, from}, {x, to}, sidePoint(b, to, !right)};
    }
    const float y = ys.middle() + turn;
    const float from = shifted(ca.x, a, xRange(a.bounds));
    const float to = shifted(cb.x, b, xRange(b.bounds));
    return {topPoint(a, from, down), {from, y}, {to, y}, topPoint(b, to, !down)};
}

// Corners covered by a node are skipped, unless the node encloses the other end.
Points visibleBends(const EdgeShape& edge) {
    auto first = edge.bends.begin();
    auto last = edge.bends.end();
    const Rect& s = edge.source.bounds;
    const Rect& t = edge.target.bounds;
    if (edge.selfLoop || !containsRect(s, t))
        while (first != last && s.contains(*first))
            ++first;
    if (edge.selfLoop || !containsRect(t, s))
        while (first != last && t.contains(*(last - 1)))
            --last;
    return {first, last};
}

Points orthogonalRoute(const EdgeShape& edge, const Points& bends) {
    if (bends.empty())
        return defaultOrthogonal(edge.source, edge.target, edge.lane);

    // Join bends that are not aligned, going on in the current direction first.
    Points body{bends.front()};
    for (std::size_t i = 1; i < bends.size(); ++i) {
        const Vec2 from = body.back();
        const Vec2 to = bends[i];
        if (!same(from.x, to.x) && !same(from.y, to.y)) {
            const bool horizontal = body.size() > 1 ? isHorizontal(body[body.size() - 2], from)
                                                    : yRange(edge.source.bounds).contains(from.y);
            body.push_back(horizontal ? Vec2{to.x, from.y} : Vec2{from.x, to.y});
        }
        body.push_back(to);
    }

    // A single bend has no segment of its own; take the direction towards the target.
    Vec2 next = body.size() > 1 ? body[1] : Vec2{};
    if (body.size() == 1) {
        const Vec2 p = body.front();
        const bool horizontal = yRange(edge.target.bounds).contains(p.y);
        next = horizontal ? Vec2{edge.target.bounds.center().x, p.y}
                          : Vec2{p.x, edge.target.bounds.center().y};
    }
    Points route = attach(edge.source, body.front(), next);
    route.insert(route.end(), body.begin(), body.end());
    const Points end = attach(edge.target, body.back(), route[route.size() - 2]);
    route.insert(route.end(), end.rbegin(), end.rend());
    return route;
}

Points freeRoute(const EdgeShape& edge, const Points& bends) {
    if (!bends.empty()) {
        Points route{borderPoint(edge.source, bends.front())};
        route.insert(route.end(), bends.begin(), bends.end());
        route.push_back(borderPoint(edge.target, bends.back()));
        return route;
    }
    const Vec2 s = edge.source.bounds.center();
    const Vec2 t = edge.target.bounds.center();
    if (containsRect(edge.source.bounds, edge.target.bounds)) {
        const Vec2 end = borderPoint(edge.source, t);
        return {end, borderPoint(edge.target, end)};
    }
    if (containsRect(edge.target.bounds, edge.source.bounds)) {
        const Vec2 end = borderPoint(edge.target, s);
        return {borderPoint(edge.source, end), end};
    }
    return {borderPoint(edge.source, t), borderPoint(edge.target, s)};
}

Points withBends(const EdgeShape& edge, Points bends) {
    EdgeShape changed = edge;
    changed.bends = std::move(bends);
    return computeRoute(changed);
}

// Turns a list of wanted corners into the bends to store.
Points finish(const EdgeShape& edge, Points corners, float tolerance = 0.5f) {
    Points route = withBends(edge, std::move(corners));
    if (edge.style == RouteStyle::Free)
        route = simplify(route, tolerance);
    Points bends(route.begin() + 1, route.end() - 1);
    // A straight line that is not where the default line would be keeps one
    // point, as its position would be lost otherwise.
    if (bends.empty() && edge.style == RouteStyle::Orthogonal) {
        const Points standard = withBends(edge, {});
        if (standard.size() != 2 || norm(standard.front() - route.front()) > kAligned)
            bends.push_back((route.front() + route.back()) * 0.5f);
    }
    return bends;
}

} // namespace

Vec2 sidePort(const NodeOutline& node, NodeSide side, float at) {
    if (side == NodeSide::Left || side == NodeSide::Right)
        return sidePoint(node, at, side == NodeSide::Right);
    return topPoint(node, at, side == NodeSide::Bottom);
}

std::pair<float, float> portRange(const NodeOutline& node, NodeSide side) {
    const bool vertical = side == NodeSide::Left || side == NodeSide::Right;
    const Range r = inset(vertical ? yRange(node.bounds) : xRange(node.bounds), node);
    return {r.low, r.high};
}

Vec2 borderPoint(const NodeOutline& node, Vec2 toward) {
    const Vec2 c = node.bounds.center();
    const Vec2 half = node.bounds.size * 0.5f;
    Vec2 d = toward - c;
    if (norm(d) <= kAligned)
        d = {1.0f, 0.0f};
    if (half.x <= 0.0f || half.y <= 0.0f)
        return c;
    const Vec2 scaled{std::abs(d.x) / half.x, std::abs(d.y) / half.y};
    float size = std::max(scaled.x, scaled.y);
    if (isRound(node))
        size = norm(scaled);
    else if (node.shape == NodeShape::Diamond)
        size = scaled.x + scaled.y;
    return c + d * (1.0f / size);
}

Points computeRoute(const EdgeShape& edge) {
    const Points bends = visibleBends(edge);
    if (edge.selfLoop && bends.size() < 2)
        return defaultSelfLoop(edge.source, std::max(edge.lane, 0.0f), edge.sourceStub, edge.targetStub);
    if (edge.style == RouteStyle::Free)
        return freeRoute(edge, bends);
    return simplify(orthogonalRoute(edge, bends));
}

Points moveCorner(const EdgeShape& edge, std::size_t corner, Vec2 to) {
    Points p = computeRoute(edge);
    if (corner == 0 || corner + 1 >= p.size())
        return edge.bends;
    if (edge.style == RouteStyle::Free) {
        p[corner] = to;
        return finish(edge, {p.begin() + 1, p.end() - 1}, 3.0f);
    }

    const bool horizontalBefore = isHorizontal(p[corner - 1], p[corner]);
    const bool horizontalAfter = isHorizontal(p[corner], p[corner + 1]);
    p[corner] = to;
    (horizontalBefore ? p[corner - 1].y : p[corner - 1].x) = horizontalBefore ? to.y : to.x;
    (horizontalAfter ? p[corner + 1].y : p[corner + 1].x) = horizontalAfter ? to.y : to.x;

    Points corners(p.begin() + 1, p.end() - 1);
    // An end slides along its side. Past the end of the side it needs one more
    // corner to come from the neighbouring side.
    const auto beyond = [](const NodeOutline& node, Vec2 end, bool horizontal) {
        return horizontal ? !yRange(node.bounds).contains(end.y) : !xRange(node.bounds).contains(end.x);
    };
    const auto around = [](const NodeOutline& node, Vec2 end, bool horizontal) {
        const Vec2 c = node.bounds.center();
        return horizontal ? Vec2{c.x, end.y} : Vec2{end.x, c.y};
    };
    if (corner == 1 && beyond(edge.source, p.front(), horizontalBefore))
        corners.insert(corners.begin(), around(edge.source, p.front(), horizontalBefore));
    if (corner + 2 == p.size() && beyond(edge.target, p.back(), horizontalAfter))
        corners.push_back(around(edge.target, p.back(), horizontalAfter));
    return finish(edge, std::move(corners));
}

Points moveSegment(const EdgeShape& edge, std::size_t segment, Vec2 to) {
    Points p = computeRoute(edge);
    if (segment + 1 >= p.size())
        return edge.bends;
    if (edge.style == RouteStyle::Free) {
        p.insert(p.begin() + static_cast<std::ptrdiff_t>(segment) + 1, to);
        return finish(edge, {p.begin() + 1, p.end() - 1}, 3.0f);
    }

    const bool horizontal = isHorizontal(p[segment], p[segment + 1]);
    for (const std::size_t i : {segment, segment + 1})
        (horizontal ? p[i].y : p[i].x) = horizontal ? to.y : to.x;

    Points corners(p.begin() + 1, p.end() - 1);
    const auto beyond = [&](const NodeOutline& node) {
        return horizontal ? !yRange(node.bounds).contains(to.y) : !xRange(node.bounds).contains(to.x);
    };
    const auto around = [&](const NodeOutline& node) {
        const Vec2 c = node.bounds.center();
        return horizontal ? Vec2{c.x, to.y} : Vec2{to.x, c.y};
    };
    if (p.size() == 2)
        corners.push_back((p.front() + p.back()) * 0.5f);
    if (segment == 0 && beyond(edge.source))
        corners.insert(corners.begin(), around(edge.source));
    if (segment + 2 == p.size() && beyond(edge.target))
        corners.push_back(around(edge.target));
    return finish(edge, std::move(corners));
}

Points removeCorner(const EdgeShape& edge, std::size_t corner) {
    Points p = computeRoute(edge);
    if (corner == 0 || corner + 1 >= p.size())
        return edge.bends;
    const auto at = [&](std::size_t i) { return p.begin() + static_cast<std::ptrdiff_t>(i); };
    if (edge.style == RouteStyle::Free) {
        p.erase(at(corner));
        return finish(edge, {p.begin() + 1, p.end() - 1});
    }

    // Without the corner its neighbours are no longer aligned, so one of them
    // has to move. Next to a node the line leaves from the neighbouring side.
    const bool afterSource = corner == 1;
    const bool beforeTarget = corner + 2 == p.size();
    if (afterSource && beforeTarget)
        return {};
    const bool horizontalAfter = isHorizontal(p[corner], p[corner + 1]);
    if (afterSource) {
        const Vec2 c = edge.source.bounds.center();
        (horizontalAfter ? p[corner + 1].y : p[corner + 1].x) = horizontalAfter ? c.y : c.x;
        p.erase(at(corner));
    } else if (beforeTarget) {
        const Vec2 c = edge.target.bounds.center();
        (horizontalAfter ? p[corner - 1].x : p[corner - 1].y) = horizontalAfter ? c.x : c.y;
        p.erase(at(corner));
    } else {
        (horizontalAfter ? p[corner - 1].x : p[corner - 1].y) =
            horizontalAfter ? p[corner + 1].x : p[corner + 1].y;
        p.erase(at(corner), at(corner + 2));
    }
    return finish(edge, {p.begin() + 1, p.end() - 1});
}

Points convertStyle(const EdgeShape& edge, RouteStyle style) {
    if (edge.style == style || edge.bends.empty())
        return edge.bends;
    EdgeShape converted = edge;
    converted.style = style;
    // From Orthogonal, keep the corners that are visible; to Orthogonal, let the
    // missing ones be added.
    const Points route = computeRoute(edge);
    return finish(converted, {route.begin() + 1, route.end() - 1});
}

Points followNodes(const EdgeShape& before, const NodeOutline& source, const NodeOutline& target) {
    if (before.bends.empty())
        return {};
    const Vec2 shift = source.bounds.pos - before.source.bounds.pos;
    if (shift == target.bounds.pos - before.target.bounds.pos &&
        source.bounds.size == before.source.bounds.size && target.bounds.size == before.target.bounds.size) {
        Points moved = before.bends;
        for (Vec2& p : moved)
            p = p + shift;
        return moved;
    }
    EdgeShape after = before;
    after.source = source;
    after.target = target;
    if (before.style == RouteStyle::Free)
        return before.bends;

    const auto range = [](const NodeOutline& node, bool horizontal) {
        return horizontal ? yRange(node.bounds) : xRange(node.bounds);
    };
    // Unchanged while the end can slide along its side; then the corner follows.
    const auto follow = [&](const NodeOutline& node, bool horizontal, float v) {
        const Range r = range(node, horizontal);
        return r.contains(v) ? v : inset(r, node).clamp(v);
    };

    Points p = computeRoute(before);
    const bool first = isHorizontal(p[0], p[1]);
    if (p.size() == 2) { // a straight line that breaks into a step when needed
        const float v = first ? p[0].y : p[0].x;
        const Range a = range(source, !first);
        const Range b = range(target, !first);
        const Range gap{std::min(a.high, b.high), std::max(a.low, b.low)};
        if (gap.low >= gap.high)
            return {};
        const float from = follow(source, first, v);
        const float to = follow(target, first, v);
        const float m = gap.middle();
        return finish(after, first ? Points{{m, from}, {m, to}} : Points{{from, m}, {to, m}});
    }
    float& start = first ? p[1].y : p[1].x;
    start = follow(source, first, start);
    const std::size_t n = p.size();
    const bool last = isHorizontal(p[n - 2], p[n - 1]);
    float& end = last ? p[n - 2].y : p[n - 2].x;
    end = follow(target, last, end);
    return finish(after, {p.begin() + 1, p.end() - 1});
}

Points simplify(const Points& points, float tolerance) {
    Points result;
    for (const Vec2 p : points) {
        if (!result.empty() && norm(p - result.back()) <= kAligned)
            continue;
        while (result.size() >= 2) {
            const Vec2 a = result[result.size() - 2];
            const Vec2 b = result.back();
            const Vec2 along = p - a;
            const float len = norm(along);
            const Vec2 ab = b - a;
            const float off = len <= kAligned ? 0.0f : std::abs(along.x * ab.y - along.y * ab.x) / len;
            if (off > tolerance)
                break;
            result.pop_back();
        }
        if (result.empty() || norm(p - result.back()) > kAligned)
            result.push_back(p);
    }
    while (result.size() < 2) // both ends at the same place
        result.push_back(points.empty() ? Vec2{} : points.back());
    return result;
}

float length(const Points& points) {
    float sum = 0.0f;
    for (std::size_t i = 1; i < points.size(); ++i)
        sum += norm(points[i] - points[i - 1]);
    return sum;
}

LinePosition positionAt(const Points& points, float t) {
    LinePosition result;
    if (points.empty())
        return result;
    result.point = points.front();
    float rest = std::clamp(t, 0.0f, 1.0f) * length(points);
    for (std::size_t i = 1; i < points.size(); ++i) {
        const Vec2 d = points[i] - points[i - 1];
        const float len = norm(d);
        if (len <= 0.0f)
            continue;
        result.direction = d * (1.0f / len);
        result.point = points[i - 1] + result.direction * std::min(rest, len);
        if (rest <= len)
            break;
        rest -= len;
    }
    return result;
}

LineHit closestPoint(const Points& points, Vec2 to) {
    LineHit best;
    best.distance = std::numeric_limits<float>::max();
    const float total = length(points);
    float before = 0.0f;
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const Vec2 d = points[i + 1] - points[i];
        const float len = norm(d);
        const float along = len > 0.0f ? std::clamp(dot(to - points[i], d) / (len * len), 0.0f, 1.0f) : 0.0f;
        const Vec2 p = points[i] + d * along;
        const float distance = norm(to - p);
        if (distance < best.distance)
            best = {i, total > 0.0f ? (before + along * len) / total : 0.0f, p, distance};
        before += len;
    }
    return best;
}

std::vector<EdgeHandle> edgeHandles(const Points& route, float minSegment) {
    std::vector<EdgeHandle> handles;
    if (route.size() < 2)
        return handles;
    handles.push_back({EdgeHandleKind::Source, 0, route.front()});
    handles.push_back({EdgeHandleKind::Target, route.size() - 1, route.back()});
    for (std::size_t i = 1; i + 1 < route.size(); ++i)
        handles.push_back({EdgeHandleKind::Corner, i, route[i]});
    for (std::size_t i = 0; i + 1 < route.size(); ++i)
        if (norm(route[i + 1] - route[i]) >= minSegment)
            handles.push_back({EdgeHandleKind::Middle, i, (route[i] + route[i + 1]) * 0.5f});
    return handles;
}

std::optional<EdgeHandle> hitHandle(const std::vector<EdgeHandle>& handles, Vec2 at, float radius) {
    std::optional<EdgeHandle> best;
    float bestDistance = radius;
    for (const EdgeHandle& handle : handles) {
        const float distance = norm(handle.position - at);
        if (distance <= bestDistance && (!best || distance < bestDistance)) {
            best = handle;
            bestDistance = distance;
        }
    }
    return best;
}

namespace {

float align(float value, std::initializer_list<std::optional<float>> guides, float grid, float tolerance) {
    std::optional<float> best;
    for (const auto& guide : guides)
        if (guide && std::abs(*guide - value) <= (best ? std::abs(*best - value) : tolerance))
            best = guide;
    return best ? *best : snapToGrid(value, grid);
}

} // namespace

Vec2 snapCorner(const Points& route, std::size_t corner, Vec2 to, float grid, float tolerance) {
    const auto point = [&](std::size_t i) { return i < route.size() ? std::optional(route[i]) : std::nullopt; };
    const auto before = corner >= 2 ? point(corner - 2) : std::nullopt;
    const auto after = point(corner + 2);
    const auto x = [](const std::optional<Vec2>& p) { return p ? std::optional(p->x) : std::nullopt; };
    const auto y = [](const std::optional<Vec2>& p) { return p ? std::optional(p->y) : std::nullopt; };
    return {align(to.x, {x(before), x(after)}, grid, tolerance),
            align(to.y, {y(before), y(after)}, grid, tolerance)};
}

Vec2 snapSegment(const Points& route, std::size_t segment, Vec2 to, float grid, float tolerance) {
    const auto before = segment >= 1 ? std::optional(route[segment - 1]) : std::nullopt;
    const auto after = segment + 2 < route.size() ? std::optional(route[segment + 2]) : std::nullopt;
    const auto x = [](const std::optional<Vec2>& p) { return p ? std::optional(p->x) : std::nullopt; };
    const auto y = [](const std::optional<Vec2>& p) { return p ? std::optional(p->y) : std::nullopt; };
    return {align(to.x, {x(before), x(after)}, grid, tolerance),
            align(to.y, {y(before), y(after)}, grid, tolerance)};
}

} // namespace kuml
