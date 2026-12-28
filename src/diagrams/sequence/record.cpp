#include "diagrams/sequence/record.h"

#include <cmath>
#include <utility>
#include <vector>

namespace kuml::sequence {

namespace {

// An id in two floats, each of which holds 20 bits exactly.
constexpr std::uint64_t kPart = 1U << 20U;
constexpr std::size_t kEntry = 6; // points per view

Vec2 encode(ViewId id) {
    return {static_cast<float>(id.value % kPart), static_cast<float>(id.value / kPart)};
}

ViewId decode(Vec2 v) {
    const auto part = [](float f) {
        return f >= 0.0f && f < static_cast<float>(kPart) ? static_cast<std::uint64_t>(f) : 0;
    };
    return ViewId{part(v.x) + part(v.y) * kPart};
}

bool finite(Vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); }

} // namespace

bool isRecord(const EdgeView& edge) { return !edge.element && !edge.source && !edge.target; }

std::optional<Record> readRecord(const Diagram& diagram) {
    for (const auto& [id, edge] : diagram.edges) {
        if (!isRecord(edge))
            continue;
        Record record;
        for (std::size_t i = 0; i + kEntry <= edge.bends.size(); i += kEntry) {
            const Vec2* p = edge.bends.data() + i;
            const Placement placement{decode(p[1]), decode(p[2]), p[3], p[4], p[5]};
            if (finite(placement.pos) && finite(placement.size) && finite(placement.gap))
                record.emplace(decode(p[0]), placement);
        }
        return record;
    }
    return std::nullopt;
}

void writeRecord(Transaction& tx, DiagramId diagram, const Record& record) {
    std::vector<Vec2> points;
    points.reserve(record.size() * kEntry);
    for (const auto& [id, p] : record)
        points.insert(points.end(), {encode(id), encode(p.container), encode(p.previous), p.pos, p.size, p.gap});
    for (const auto& [id, edge] : tx.project().get(diagram).edges)
        if (isRecord(edge)) {
            if (edge.bends != points)
                tx.edit(diagram).edges.at(id).bends = std::move(points);
            return;
        }
    tx.addEdge(diagram, {}, {}, {}).bends = std::move(points);
}

} // namespace kuml::sequence
