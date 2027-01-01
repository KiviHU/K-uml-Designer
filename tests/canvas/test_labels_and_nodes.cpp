#include "canvas/edge_ends.h"
#include "canvas/labels.h"
#include "canvas/node_edit.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace kuml;

namespace {

const Points line{{0, 0}, {200, 0}};

std::vector<LabelRequest> all() {
    std::vector<LabelRequest> labels;
    for (int i = 0; i <= static_cast<int>(LabelRole::Weight); ++i)
        labels.push_back({static_cast<LabelRole>(i), "text", {30, 16}});
    return labels;
}

} // namespace

TEST_CASE("default labels neither cover each other nor the line") {
    for (const Points& route : {line, Points{{0, 0}, {0, 200}}, Points{{200, 0}, {0, 0}}, Points{{0, 200}, {0, 0}}}) {
        const auto labels = placeLabels(route, all(), {});
        REQUIRE(labels.size() == 8);
        for (std::size_t i = 0; i < labels.size(); ++i) {
            CHECK_FALSE(labels[i].bounds.intersects(rectFromCorners(route[0], route[1])));
            for (std::size_t j = i + 1; j < labels.size(); ++j)
                CHECK_FALSE(labels[i].bounds.intersects(labels[j].bounds));
        }
    }
}

TEST_CASE("a name stays clear of corners") {
    const LabelRequest name{LabelRole::Name, "name", {40, 16}};
    // The middle of this line is exactly its second corner.
    const Points route{{0, 0}, {20, 0}, {20, 120}, {160, 120}};
    const auto labels = placeLabels(route, std::span(&name, 1), {});
    CHECK(labels[0].anchor == Vec2{90, 120});
    for (std::size_t i = 1; i < route.size(); ++i)
        CHECK_FALSE(labels[0].bounds.intersects(rectFromCorners(route[i - 1], route[i])));
}

TEST_CASE("empty labels are not placed") {
    const LabelRequest empty{LabelRole::Name, "", {0, 16}};
    CHECK(placeLabels(line, std::span(&empty, 1), {}).empty());
}

TEST_CASE("a dragged label follows the line") {
    const LabelRequest guard{LabelRole::Guard, "[x]", {20, 16}};
    std::vector<LabelView> stored;
    storeLabel(stored, dragLabel(line, LabelRole::Guard, {50, 40}));
    REQUIRE(stored.size() == 1);
    CHECK(stored[0].anchorT == doctest::Approx(0.25));
    CHECK(stored[0].offset == Vec2{0, 40});

    const auto before = placeLabels(line, std::span(&guard, 1), stored);
    CHECK(before[0].moved);
    CHECK(before[0].bounds.center() == Vec2{50, 40});
    const auto after = placeLabels({{0, 100}, {200, 100}}, std::span(&guard, 1), stored);
    CHECK(after[0].bounds.center() == Vec2{50, 140});

    storeLabel(stored, dragLabel(line, LabelRole::Guard, {100, -20}));
    CHECK(stored.size() == 1);
}

TEST_CASE("labels of an end stay with that end") {
    const LabelView label = dragLabel(line, LabelRole::TargetMultiplicity, {20, 30});
    CHECK(label.anchorT == 1.0f);
    CHECK(label.offset == Vec2{-180, 30});
}

TEST_CASE("every line end points forward and stays behind the tip") {
    for (int i = 0; i <= static_cast<int>(EdgeEnd::Square); ++i) {
        CAPTURE(i);
        const EndShape shape = endShape(static_cast<EdgeEnd>(i), {100, 50}, {1, 0});
        std::vector<Vec2> points = shape.outline;
        for (const Points& stroke : shape.strokes)
            points.insert(points.end(), stroke.begin(), stroke.end());
        if (shape.circle)
            points.push_back(shape.circle->max());
        CHECK(points.empty() == (i == 0));
        for (const Vec2 p : points)
            CHECK(p.x <= 100);
    }
    CHECK(endShape(EdgeEnd::HollowTriangle, {}, {1, 0}).fill == EndFill::Background);
    CHECK(endShape(EdgeEnd::FilledDiamond, {}, {1, 0}).fill == EndFill::Line);
}

TEST_CASE("the second mark of a line end stands behind the first") {
    for (const EdgeEnd first : {EdgeEnd::HollowDiamond, EdgeEnd::FilledDiamond, EdgeEnd::Circle}) {
        const float length = first == EdgeEnd::Circle ? 10.0f : 18.0f;
        for (const EdgeEnd second : {EdgeEnd::OpenArrow, EdgeEnd::FilledArrow, EdgeEnd::Cross}) {
            const EndMarks marks = endMarks(first, second, {100, 0}, {1, 0});
            std::vector<Vec2> points = marks.shapes[1].outline;
            for (const Points& stroke : marks.shapes[1].strokes)
                points.insert(points.end(), stroke.begin(), stroke.end());
            REQUIRE_FALSE(points.empty());
            for (const Vec2 p : points)
                CHECK(p.x <= 100 - length);
            CHECK(marks.inset >= marks.shapes[0].inset);
        }
    }
    CHECK(endMarks(EdgeEnd::OpenArrow, EdgeEnd::None, {}, {1, 0}).inset == 0.0f);
}

TEST_CASE("trimming and dashes") {
    CHECK(trimmed({{0, 0}, {100, 0}, {100, 100}}, 10, 20) == Points{{10, 0}, {100, 0}, {100, 80}});
    CHECK(trimmed({{0, 0}, {10, 0}}, 50, 50).size() == 2);

    float drawn = 0;
    for (const auto& [a, b] : dashes({{0, 0}, {60, 0}, {60, 60}}, 7, 5))
        drawn += std::hypot(b.x - a.x, b.y - a.y);
    CHECK(drawn == doctest::Approx(70)); // 10 times 7 of 12
}

TEST_CASE("nested nodes") {
    Diagram diagram;
    const auto add = [&](std::uint64_t id, std::uint64_t parent) {
        diagram.nodes[ViewId{id}] = {ViewId{id}, {}, ViewId{parent}, {}, true};
    };
    add(1, 3);
    add(2, 1);
    add(3, 0);
    add(4, 0);
    CHECK(withDescendants(diagram, {ViewId{3}}) == std::set{ViewId{1}, ViewId{2}, ViewId{3}});
    CHECK(withDescendants(diagram, {ViewId{99}}).empty());
    CHECK(drawingOrder(diagram) == std::vector{ViewId{3}, ViewId{4}, ViewId{1}, ViewId{2}});

    // A broken file: two nodes inside each other.
    add(5, 6);
    add(6, 5);
    CHECK(withDescendants(diagram, {ViewId{5}}).size() == 2);
    CHECK(drawingOrder(diagram).size() == 6);
}

TEST_CASE("resizing") {
    const Rect r{{100, 100}, {80, 60}};
    CHECK(resize(r, {1, 1}, {23, 18}, {40, 30}, 10) == Rect{{100, 100}, {100, 80}});
    CHECK(resize(r, {-1, 0}, {-20, 99}, {40, 30}, 10) == Rect{{80, 100}, {100, 60}});
    CHECK(resize(r, {1, 0}, {-500, 0}, {40, 30}, 10) == Rect{{100, 100}, {40, 60}});
    CHECK(resize(r, {-1, 0}, {500, 0}, {40, 30}, 0) == Rect{{140, 100}, {40, 60}});
    const Rect child{{110, 110}, {50, 40}};
    CHECK(resize(r, {1, 1}, {-500, -500}, {10, 10}, 0, child) == Rect{{100, 100}, {60, 50}});
    CHECK(handlePosition(r, {1, -1}) == Vec2{180, 100});
}
