#include "diagrams/common/node_drawing.h"

#include "layout/layout.h"

#include <algorithm>
#include <array>

namespace kuml {

namespace {

void drawActor(Painter& painter, const Rect& bounds, const NodeStyle& style) {
    const float x = bounds.center().x;
    const float top = bounds.min().y;
    const float half = kActorFigureWidth * 0.5f;
    const float head = kActorFigureHeight * 0.15f; // radius
    const float hip = top + kActorFigureHeight * 0.65f;
    const float arms = top + kActorFigureHeight * 0.42f;
    const float feet = top + kActorFigureHeight;
    painter.ellipse({{x - head, top}, {2 * head, 2 * head}}, style.fill, style.border);
    painter.line({x, top + 2 * head}, {x, hip}, style.border);
    painter.line({x - half, arms}, {x + half, arms}, style.border);
    painter.line({x, hip}, {x - half * 0.8f, feet}, style.border);
    painter.line({x, hip}, {x + half * 0.8f, feet}, style.border);
}

} // namespace

NodeStyle nodeStyle(const DiagramColors& colors) { return {colors.nodeFill, {colors.nodeBorder, 1.2f, false}, false}; }

void drawNodeOutline(Painter& painter, const NodeContent& content, const Rect& bounds, const NodeStyle& style) {
    const Vec2 low = bounds.min();
    const Vec2 high = bounds.max();
    const Vec2 center = bounds.center();
    const TextPlacement text = placeText(content, bounds, painter.measurer());
    switch (content.shape) {
    case NodeShape::Fixed:
        return;
    case NodeShape::Rectangle:
        painter.rect(bounds, style.fill, style.border);
        if (style.header) {
            const float bottom = text.separators.empty() ? high.y : text.separators.front();
            painter.rect({low, {bounds.size.x, bottom - low.y}}, painter.colors().headerFill, style.border);
        }
        break;
    case NodeShape::RoundedRectangle:
        painter.rect(bounds, style.fill, style.border, 10.0f);
        break;
    case NodeShape::Ellipse:
        painter.ellipse(bounds, style.fill, style.border);
        break;
    case NodeShape::Diamond:
        painter.polygon(std::array{Vec2{center.x, low.y}, Vec2{high.x, center.y}, Vec2{center.x, high.y},
                                   Vec2{low.x, center.y}},
                        style.fill, style.border);
        break;
    case NodeShape::Folder: {
        const float tab = std::min(kFolderTabHeight, bounds.size.y);
        painter.rect({low, {bounds.size.x * 0.4f, tab}}, painter.colors().headerFill, style.border);
        painter.rect({{low.x, low.y + tab}, {bounds.size.x, bounds.size.y - tab}}, style.fill, style.border);
        break;
    }
    case NodeShape::Note: {
        const float fold = std::min({kNoteFold, bounds.size.x, bounds.size.y});
        const Vec2 a{high.x - fold, low.y};
        const Vec2 b{high.x, low.y + fold};
        painter.polygon(std::array{low, a, b, high, Vec2{low.x, high.y}}, style.fill, style.border);
        painter.polyline(std::array{a, Vec2{a.x, b.y}, b}, style.border);
        break;
    }
    case NodeShape::Actor:
        drawActor(painter, bounds, style);
        break;
    }
    for (const float y : text.separators)
        painter.line({low.x, y}, {high.x, y}, style.border);
}

void drawNodeText(Painter& painter, const NodeContent& content, const Rect& bounds) {
    if (content.shape == NodeShape::Fixed)
        return;
    const TextPlacement text = placeText(content, bounds, painter.measurer());
    for (std::size_t i = 0; i < content.compartments.size(); ++i)
        for (std::size_t j = 0; j < content.compartments[i].size(); ++j) {
            const TextLine& line = content.compartments[i][j];
            painter.text(text.lines[i][j].pos, line.text, painter.colors().text, line.style, line.underline);
        }
}

void drawNodeContent(Painter& painter, const NodeContent& content, const Rect& bounds, const NodeStyle& style) {
    drawNodeOutline(painter, content, bounds, style);
    drawNodeText(painter, content, bounds);
}

} // namespace kuml
