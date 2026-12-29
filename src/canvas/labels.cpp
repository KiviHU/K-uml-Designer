#include "canvas/labels.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace kuml {

namespace {

constexpr float kGap = 5.0f;     // between the line and a label
constexpr float kEndGap = 6.0f;  // between a node and a label
constexpr float kBetween = 2.0f; // between two labels

struct Slot {
    float anchorT = 0.5f;
    bool above = true; // or to the right of a vertical line
};

Slot slotOf(LabelRole role) {
    switch (role) {
    case LabelRole::SourceMultiplicity: return {0.0f, true};
    case LabelRole::SourceRole: return {0.0f, false};
    case LabelRole::TargetMultiplicity: return {1.0f, true};
    case LabelRole::TargetRole: return {1.0f, false};
    case LabelRole::Guard:
    case LabelRole::Weight: return {0.5f, false};
    case LabelRole::Name:
    case LabelRole::Stereotype: break;
    }
    return {0.5f, true};
}

// The middle of the longest segment, where a label has the most room and cannot
// end up at a corner. Of equal ones, the segment closest to the middle.
float middleOf(const Points& route) {
    const float total = length(route);
    float best = 0.5f;
    float longest = 0.0f;
    float before = 0.0f;
    for (std::size_t i = 1; i < route.size(); ++i) {
        const float len = length({route[i - 1], route[i]});
        const float t = total > 0.0f ? (before + len * 0.5f) / total : 0.5f;
        const bool closer = std::abs(t - 0.5f) < std::abs(best - 0.5f);
        if (len > longest + 0.5f || (len > longest - 0.5f && closer)) {
            longest = std::max(longest, len);
            best = t;
        }
        before += len;
    }
    return best;
}

// How far a box of this size reaches from its centre in direction d.
float reach(Vec2 size, Vec2 d) { return (std::abs(d.x) * size.x + std::abs(d.y) * size.y) * 0.5f; }

bool isFree(const Rect& box, std::span<const Rect> avoid, const std::vector<PlacedLabel>& placed) {
    const Rect wide{box.pos - Vec2{kBetween, kBetween} * 0.5f, box.size + Vec2{kBetween, kBetween}};
    return std::none_of(avoid.begin(), avoid.end(), [&](const Rect& r) { return r.intersects(box); }) &&
           std::none_of(placed.begin(), placed.end(),
                        [&](const PlacedLabel& p) { return p.bounds.intersects(wide); });
}

// The free position closest to the wanted one: moved along the line in the
// direction `away` and, at right angles to it, further from the line.
Vec2 freePlace(Vec2 center, Vec2 size, Vec2 away, Vec2 normal, std::span<const Rect> avoid,
               const std::vector<PlacedLabel>& placed) {
    constexpr float kStep = 4.0f;
    constexpr int kSteps = 40;
    for (int distance = 0; distance <= 2 * kSteps; ++distance) {
        for (int out = 0; out <= std::min(distance, kSteps); ++out) {
            const int along = distance - out;
            if (along > kSteps)
                continue;
            const Vec2 at = center + away * (static_cast<float>(along) * kStep) +
                            normal * (static_cast<float>(out) * kStep);
            if (isFree({at - size * 0.5f, size}, avoid, placed))
                return at;
        }
    }
    return center;
}

} // namespace

std::vector<PlacedLabel> placeLabels(const Points& route, std::span<const LabelRequest> labels,
                                     const std::vector<LabelView>& stored, std::span<const Rect> avoid) {
    std::vector<PlacedLabel> result;
    std::map<std::pair<float, bool>, float> used; // room taken per slot
    // Those the user has placed stay where they are; the others keep clear.
    for (const bool moved : {true, false}) {
        for (const LabelRequest& label : labels) {
            const auto own = std::find_if(stored.begin(), stored.end(),
                                          [&](const LabelView& v) { return v.role == label.role; });
            if (label.text.empty() || (own != stored.end()) != moved)
                continue;
            PlacedLabel placed{label.role, label.text, {}, {}, moved};
            Vec2 center;
            if (moved) {
                placed.anchor = positionAt(route, own->anchorT).point;
                center = placed.anchor + own->offset;
            } else {
                const Slot slot = slotOf(label.role);
                const bool atEnd = slot.anchorT != 0.5f;
                const LinePosition line = positionAt(route, atEnd ? slot.anchorT : middleOf(route));
                placed.anchor = line.point;
                // The normal that points up, or right for a vertical line.
                Vec2 normal{line.direction.y, -line.direction.x};
                if (normal.y > 0.01f || (std::abs(normal.y) <= 0.01f && normal.x < 0.0f))
                    normal = normal * -1.0f;
                if (!slot.above)
                    normal = normal * -1.0f;
                const Vec2 away = line.direction * (slot.anchorT == 1.0f ? -1.0f : 1.0f);
                const bool vertical = std::abs(line.direction.y) > std::abs(line.direction.x);
                float& taken = used[{slot.anchorT, slot.above}];
                center = placed.anchor + normal * (reach(label.size, normal) + kGap);
                // Beside a vertical line labels are stacked like lines of text,
                // otherwise further from the line.
                if (vertical)
                    center.y += atEnd && away.y < 0.0f ? -taken : taken;
                else
                    center = center + normal * taken;
                taken += (vertical ? label.size.y : 2.0f * reach(label.size, normal)) + kBetween;
                if (atEnd) // away from the node
                    center = center + away * (reach(label.size, away) + kEndGap);
                center = freePlace(center, label.size, away, normal, avoid, result);
            }
            placed.bounds = {center - label.size * 0.5f, label.size};
            result.push_back(std::move(placed));
        }
    }
    // In the order of the requests, as they are drawn and hit in it.
    std::vector<PlacedLabel> ordered;
    for (const LabelRequest& label : labels)
        for (PlacedLabel& placed : result)
            if (placed.role == label.role && !label.text.empty())
                ordered.push_back(std::move(placed));
    return ordered;
}

LabelView dragLabel(const Points& route, LabelRole role, Vec2 center) {
    const float fixed = slotOf(role).anchorT;
    const float t = fixed == 0.5f ? closestPoint(route, center).t : fixed;
    return {role, t, center - positionAt(route, t).point};
}

void storeLabel(std::vector<LabelView>& labels, const LabelView& label) {
    for (LabelView& existing : labels) {
        if (existing.role == label.role) {
            existing = label;
            return;
        }
    }
    labels.push_back(label);
}

Vec2 closestOnRect(const Rect& rect, Vec2 to) {
    return {std::clamp(to.x, rect.min().x, rect.max().x), std::clamp(to.y, rect.min().y, rect.max().y)};
}

} // namespace kuml
