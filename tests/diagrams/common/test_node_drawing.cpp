#include "diagrams/common/node_drawing.h"

#include "../recording_painter.h"
#include "layout/layout.h"

#include <doctest/doctest.h>

using namespace kuml;

TEST_CASE("text lies inside every shape that has the fitting size") {
    for (const NodeShape shape : {NodeShape::Rectangle, NodeShape::RoundedRectangle, NodeShape::Ellipse,
                                  NodeShape::Diamond, NodeShape::Folder, NodeShape::Note, NodeShape::Actor}) {
        CAPTURE(static_cast<int>(shape));
        NodeContent content;
        content.shape = shape;
        content.compartments = {{{"Űrlapkezelő", FontStyle::Bold, false, true}},
                                {{"+ megnyit(azonosító : Integer) : Boolean", FontStyle::Regular, true, false}}};
        test::RecordingPainter painter;
        const Rect bounds{{100, 50}, fitSize(content, painter.measurer())};
        NodeStyle style = nodeStyle(painter.colors());
        style.header = true;
        drawNodeContent(painter, content, bounds, style);
        REQUIRE(painter.texts.size() == 2);
        for (const auto& text : painter.texts) {
            CHECK(bounds.contains(text.bounds.min()));
            CHECK(bounds.contains(text.bounds.max()));
        }
        CHECK(painter.texts[0].style == FontStyle::Bold);
        CHECK(painter.texts[1].underline);
        CHECK(painter.rects.size() + painter.ellipses.size() + painter.polygons.size() > 0);
    }
}

TEST_CASE("fixed symbols are left to the diagram type") {
    NodeContent content;
    content.shape = NodeShape::Fixed;
    content.compartments = {{{"ignored"}}};
    test::RecordingPainter painter;
    drawNodeContent(painter, content, {{0, 0}, {20, 20}}, nodeStyle(painter.colors()));
    CHECK(painter.texts.empty());
    CHECK(painter.rects.empty());
}
