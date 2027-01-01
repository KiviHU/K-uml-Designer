#include "layout/hierarchy.h"
#include "layout/layout.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace kuml {

namespace {

// The text at (padding, padding) from the corner must clear the fold.
static_assert(kNoteFold <= 2 * kNodePadding);

// Slightly more than sqrt(2), so that rounding never cuts the text.
constexpr float kEllipseFactor = 1.41422f;

bool hasText(const NodeContent& content) {
    return std::any_of(content.compartments.begin(), content.compartments.end(),
                       [](const auto& compartment) { return !compartment.empty(); });
}

// All compartments below each other, each with padding on every side.
Vec2 textBlock(const NodeContent& content, const ITextMeasurer& measurer) {
    Vec2 block;
    for (const auto& compartment : content.compartments) {
        block.y += 2 * kNodePadding;
        for (const TextLine& line : compartment) {
            const Vec2 size = measurer.measure(line.text, line.style);
            block.x = std::max(block.x, size.x);
            block.y += size.y;
        }
    }
    if (!content.compartments.empty())
        block.x += 2 * kNodePadding;
    return block;
}

// The part of the shape in which compartments are placed.
Rect textArea(NodeShape shape, const Rect& r) {
    const auto below = [&](float top) {
        return Rect{{r.pos.x, r.pos.y + top}, {r.size.x, std::max(0.0f, r.size.y - top)}};
    };
    const auto centered = [&](float factor) {
        const Vec2 size = r.size * (1.0f / factor);
        return Rect{r.center() - size * 0.5f, size};
    };
    switch (shape) {
    case NodeShape::Ellipse: return centered(kEllipseFactor);
    case NodeShape::Diamond: return centered(2.0f);
    case NodeShape::Folder: return below(kFolderTabHeight);
    case NodeShape::Actor: return below(kActorFigureHeight);
    case NodeShape::Rectangle: case NodeShape::RoundedRectangle: case NodeShape::Note:
    case NodeShape::Fixed:
        break;
    }
    return r;
}

struct Extent {
    float left, top, right, bottom;
};

} // namespace

Vec2 fitSize(const NodeContent& content, const ITextMeasurer& measurer) {
    Vec2 size = textBlock(content, measurer);
    switch (content.shape) {
    case NodeShape::Rectangle: case NodeShape::RoundedRectangle: case NodeShape::Note:
        break;
    case NodeShape::Ellipse:
        size = hasText(content) ? size * kEllipseFactor : Vec2{};
        break;
    case NodeShape::Diamond:
        size = hasText(content) ? size * 2.0f : Vec2{};
        break;
    case NodeShape::Folder:
        size.y += kFolderTabHeight;
        break;
    case NodeShape::Actor:
        size = {std::max(size.x, kActorFigureWidth),
                kActorFigureHeight + (hasText(content) ? size.y : 0.0f)};
        break;
    case NodeShape::Fixed:
        size = {};
        break;
    }
    return {std::ceil(std::max(size.x, content.minSize.x)), std::ceil(std::max(size.y, content.minSize.y))};
}

float headerHeight(const NodeContent& content, const ITextMeasurer& measurer) {
    NodeContent header = content;
    header.minSize = {};
    return fitSize(header, measurer).y;
}

TextPlacement placeText(const NodeContent& content, const Rect& bounds, const ITextMeasurer& measurer) {
    TextPlacement result;
    if (content.shape == NodeShape::Fixed)
        return result;
    const Rect area = textArea(content.shape, bounds);
    float y = area.pos.y;
    if (content.shape == NodeShape::Ellipse || content.shape == NodeShape::Diamond)
        y += std::max(0.0f, (area.size.y - textBlock(content, measurer).y) / 2);
    for (const auto& compartment : content.compartments) {
        if (!result.lines.empty())
            result.separators.push_back(y);
        y += kNodePadding;
        auto& lines = result.lines.emplace_back();
        for (const TextLine& line : compartment) {
            const Vec2 size = measurer.measure(line.text, line.style);
            const float x = line.centered ? area.center().x - size.x / 2 : area.pos.x + kNodePadding;
            lines.push_back({{x, y}, size});
            y += size.y;
        }
        y += kNodePadding;
    }
    return result;
}

NodeBounds fitToContent(const Diagram& diagram, const std::vector<ViewId>& nodes,
                        const DescribeNode& describe, const ITextMeasurer& measurer) {
    const NodeTree tree(diagram);
    enum class Mode { Keep, Grow, Fit };
    std::vector<Mode> mode(tree.size(), nodes.empty() ? Mode::Fit : Mode::Keep);
    for (const ViewId id : nodes)
        if (const auto it = tree.index.find(id); it != tree.index.end()) {
            mode[it->second] = Mode::Fit;
            for (int up = tree.parent[it->second]; up != NodeTree::kNone; up = tree.parent[up])
                if (mode[up] == Mode::Keep)
                    mode[up] = Mode::Grow;
        }

    std::vector<Rect> bounds;
    for (const NodeView* node : tree.nodes)
        bounds.push_back(node->bounds);

    NodeBounds result;
    for (auto it = tree.topDown.rbegin(); it != tree.topDown.rend(); ++it) {
        const int i = *it;
        if (mode[i] == Mode::Keep)
            continue;
        NodeContent content = describe(*tree.nodes[i]);
        // Computed with the header on top, and turned back at the end.
        const bool sideways = content.isContainer && diagram.leftToRight;
        const auto upright = [sideways](const Rect& r) { return sideways ? turned(r) : r; };
        if (sideways)
            content.minSize = turned(content.minSize);
        Rect rect = upright(bounds[i]);
        if (mode[i] == Mode::Fit)
            rect.size = fitSize(content, measurer);

        std::optional<Extent> inner;
        if (content.isContainer)
            for (const int child : tree.children[i]) {
                const Vec2 low = upright(bounds[child]).min();
                const Vec2 high = upright(bounds[child]).max();
                if (!inner)
                    inner = {low.x, low.y, high.x, high.y};
                inner = {std::min(inner->left, low.x), std::min(inner->top, low.y),
                         std::max(inner->right, high.x), std::max(inner->bottom, high.y)};
            }
        if (inner) {
            const Vec2 pos{std::min(rect.pos.x, inner->left - kContainerPadding),
                           std::min(rect.pos.y, inner->top - kContainerPadding - headerHeight(content, measurer))};
            // A container that only grows keeps its right and bottom edge.
            const Vec2 own = mode[i] == Mode::Fit ? pos + rect.size : rect.max();
            rect = {pos, Vec2{std::max(own.x, inner->right + kContainerPadding),
                              std::max(own.y, inner->bottom + kContainerPadding)} - pos};
        }
        bounds[i] = upright(rect);
        if (bounds[i] != tree.nodes[i]->bounds)
            result.emplace(tree.nodes[i]->id, bounds[i]);
    }
    return result;
}

} // namespace kuml
