#include "layout/layout.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <string>

using namespace kuml;

namespace {

const FixedTextMeasurer kMeasurer;

NodeContent content(NodeShape shape, std::vector<std::vector<std::string>> compartments) {
    NodeContent result;
    result.shape = shape;
    result.minSize = {};
    for (const auto& texts : compartments) {
        auto& lines = result.compartments.emplace_back();
        for (const std::string& text : texts)
            lines.push_back({text, FontStyle::Regular, false, lines.empty()});
    }
    return result;
}

// Independent of the implementation: is the point inside the drawn shape and
// clear of its decoration?
bool insideShape(NodeShape shape, const Rect& r, Vec2 p) {
    const Vec2 c = r.center();
    const float dx = std::abs(p.x - c.x) / (r.size.x / 2);
    const float dy = std::abs(p.y - c.y) / (r.size.y / 2);
    switch (shape) {
    case NodeShape::Ellipse: return dx * dx + dy * dy <= 1.0f;
    case NodeShape::Diamond: return dx + dy <= 1.0f;
    case NodeShape::Folder: return r.contains(p) && p.y >= r.pos.y + kFolderTabHeight;
    case NodeShape::Actor: return r.contains(p) && p.y >= r.pos.y + kActorFigureHeight;
    case NodeShape::Note: return r.contains(p) && (r.max().x - p.x) + (p.y - r.pos.y) >= kNoteFold;
    default: return r.contains(p);
    }
}

void checkTextFits(const NodeContent& c) {
    const Rect bounds{{100, 50}, fitSize(c, kMeasurer)};
    const TextPlacement placement = placeText(c, bounds, kMeasurer);
    REQUIRE(placement.lines.size() == c.compartments.size());
    std::vector<Rect> all;
    for (std::size_t i = 0; i < placement.lines.size(); ++i) {
        REQUIRE(placement.lines[i].size() == c.compartments[i].size());
        for (std::size_t k = 0; k < placement.lines[i].size(); ++k) {
            const Rect line = placement.lines[i][k];
            CAPTURE(c.compartments[i][k].text);
            CHECK(line.size == kMeasurer.measure(c.compartments[i][k].text, FontStyle::Regular)); // one line, not cut
            for (const Vec2 corner : {line.min(), line.max(), Vec2{line.pos.x, line.max().y}, Vec2{line.max().x, line.pos.y}})
                CHECK(insideShape(c.shape, bounds, corner));
            for (const Rect& other : all)
                CHECK_FALSE(line.intersects(other));
            all.push_back(line);
        }
    }
}

struct TestDiagram {
    Diagram diagram;
    std::map<ViewId, NodeContent> contents;

    ViewId add(Rect bounds, NodeContent c, ViewId parent = {}) {
        const ViewId id{diagram.nodes.size() + 1};
        diagram.nodes[id] = {id, {}, parent, bounds, true};
        contents[id] = std::move(c);
        return id;
    }
    NodeBounds fit(const std::vector<ViewId>& nodes = {}) const {
        return fitToContent(diagram, nodes, [&](const NodeView& node) { return contents.at(node.id); }, kMeasurer);
    }
    void apply(const NodeBounds& changes) {
        for (const auto& [id, bounds] : changes)
            diagram.nodes.at(id).bounds = bounds;
    }
};

NodeContent container(std::string title) {
    NodeContent c = content(NodeShape::RoundedRectangle, {{std::move(title)}});
    c.isContainer = true;
    return c;
}

bool encloses(const Rect& outer, const Rect& inner, float top) {
    return inner.pos.x >= outer.pos.x + kContainerPadding && inner.pos.y >= outer.pos.y + top + kContainerPadding &&
           inner.max().x <= outer.max().x - kContainerPadding && inner.max().y <= outer.max().y - kContainerPadding;
}

} // namespace

TEST_CASE("every line fits into every shape") {
    for (const NodeShape shape : {NodeShape::Rectangle, NodeShape::RoundedRectangle, NodeShape::Ellipse,
                                  NodeShape::Diamond, NodeShape::Folder, NodeShape::Note, NodeShape::Actor}) {
        CAPTURE(static_cast<int>(shape));
        checkTextFits(content(shape, {{"X"}}));
        checkTextFits(content(shape, {{"Order"}}));
        checkTextFits(content(shape, {{"árvíztűrő tükörfúrógép", "Straßenbahnhaltestellenverzeichnis für Übergrößen"}}));
        checkTextFits(content(shape, {{"Rendelés"}, {"- megrendelő : Ügyfél", "- tételek : Tétel[0..*]"}, {}, {"+ összegez() : Valós"}}));
        for (int length = 0; length < 60; ++length)
            checkTextFits(content(shape, {{std::string(static_cast<std::size_t>(length), 'w')}}));
    }
}

TEST_CASE("accented letters count as one character") {
    CHECK(fitSize(content(NodeShape::Rectangle, {{"őűßäé"}}), kMeasurer) ==
          fitSize(content(NodeShape::Rectangle, {{"ousae"}}), kMeasurer));
}

TEST_CASE("sizes are the smallest possible") {
    CHECK(fitSize(content(NodeShape::Rectangle, {{"1234"}, {"12"}}), kMeasurer) == Vec2{48, 64});
    CHECK(fitSize(content(NodeShape::Diamond, {{"1234"}}), kMeasurer) == Vec2{96, 64});
    NodeContent c = content(NodeShape::Ellipse, {});
    CHECK(fitSize(c, kMeasurer) == Vec2{});
    c.minSize = {30, 20};
    CHECK(fitSize(c, kMeasurer) == Vec2{30, 20});
    c = content(NodeShape::Fixed, {{"a long text that is ignored"}});
    c.minSize = {20, 20};
    CHECK(fitSize(c, kMeasurer) == Vec2{20, 20});
    CHECK(placeText(c, {}, kMeasurer).lines.empty());
    CHECK(fitSize(content(NodeShape::Actor, {}), kMeasurer) == Vec2{kActorFigureWidth, kActorFigureHeight});
}

TEST_CASE("fit to content works from the inside out") {
    TestDiagram t;
    const ViewId outer = t.add({{0, 0}, {900, 900}}, container("Külső állapot"));
    const ViewId inner = t.add({{50, 60}, {10, 10}}, container("Belső állapot"), outer);
    const ViewId leaf = t.add({{100, 130}, {500, 5}}, content(NodeShape::Ellipse, {{"Zahlung prüfen"}}), inner);
    const ViewId apart = t.add({{1000, 0}, {1, 1}}, content(NodeShape::Rectangle, {{"Order"}}));

    NodeBounds result = t.fit();
    REQUIRE(result.size() == 4);
    CHECK(result.at(leaf) == Rect{{100, 130}, fitSize(t.contents.at(leaf), kMeasurer)});
    CHECK(result.at(outer).pos == Vec2{0, 0});
    CHECK(result.at(inner).pos == Vec2{50, 60});
    CHECK(result.at(apart).pos == Vec2{1000, 0});
    CHECK(encloses(result.at(inner), result.at(leaf), 32));
    CHECK(encloses(result.at(outer), result.at(inner), 32));
    CHECK(result.at(outer).size.x < 900); // also shrinks

    t.apply(result);
    CHECK(t.fit().empty());
}

TEST_CASE("only the given nodes are fitted; containers around them grow but never shrink") {
    TestDiagram t;
    const ViewId outer = t.add({{0, 0}, {300, 120}}, container("S"));
    const ViewId leaf = t.add({{100, 60}, {10, 10}}, content(NodeShape::Rectangle, {{"short"}}), outer);
    t.add({{20, 60}, {10, 10}}, content(NodeShape::Rectangle, {{"sibling"}}), outer);

    NodeBounds result = t.fit({leaf});
    CHECK(result.size() == 1);
    CHECK(result.contains(leaf));

    t.contents[leaf] = content(NodeShape::Rectangle, {{"a very long name that needs a lot of space"}});
    result = t.fit({leaf});
    REQUIRE(result.size() == 2);
    CHECK(result.at(outer).pos == Vec2{0, 0});
    CHECK(result.at(outer).size.y == 120);
    CHECK(encloses(result.at(outer), result.at(leaf), 32));

    CHECK(t.fit({ViewId{999}}).empty()); // a selected edge, or a deleted node
}

TEST_CASE("a container extends upwards and to the left when a child covers its header") {
    TestDiagram t;
    const ViewId outer = t.add({{100, 100}, {50, 50}}, container("Header"));
    const ViewId leaf = t.add({{90, 105}, {10, 10}}, content(NodeShape::Rectangle, {{"child"}}), outer);
    const NodeBounds result = t.fit();
    CHECK(result.at(leaf).pos == Vec2{90, 105}); // children never move
    CHECK(encloses(result.at(outer), result.at(leaf), 32));
}

TEST_CASE("fitting survives an empty diagram and broken parents") {
    TestDiagram t;
    CHECK(t.fit().empty());
    const ViewId a = t.add({{0, 0}, {1, 1}}, container("a"), ViewId{2});
    const ViewId b = t.add({{0, 0}, {1, 1}}, container("b"), a);
    t.add({{0, 0}, {1, 1}}, container("c"), ViewId{77});
    t.add({{0, 0}, {1, 1}}, container("self"), ViewId{4});
    CHECK(t.fit().size() == 4);
    CHECK(t.fit({b}).contains(b));
}
