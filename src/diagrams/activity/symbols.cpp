#include "diagrams/activity/symbols.h"

#include "diagrams/activity/activity_model.h"
#include "diagrams/common/node_drawing.h"
#include "layout/layout.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace kuml::activity {

namespace {

using K = ElementKind;

constexpr Color kNothing{0.0f, 0.0f, 0.0f, 0.0f};
constexpr float kNotch = kNodePadding; // of a signal: the text begins right of it

std::string nameOf(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element ? element->name : std::string();
}

TextLine centered(std::string text, FontStyle style = FontStyle::Regular) {
    return {std::move(text), style, false, true};
}

// 15.4.4.1: the name, the type, or "name : Type".
std::string objectText(const Project& project, const Element& node) {
    const std::string type = nameOf(project, node.as<ObjectNodeData>().type);
    if (type.empty() || node.name.empty())
        return node.name + type;
    return node.name + " : " + type;
}

// 16.3.4.2: the name of the operation with its owner below, or the name of the
// action with both below.
std::vector<TextLine> actionText(const Project& project, const Element& action) {
    const auto& data = action.as<ActionData>();
    if (const Element* operation = action.kind == K::CallOperationAction ? project.find(data.operation) : nullptr) {
        const bool own = !action.name.empty() && action.name != operation->name;
        return {centered(own ? action.name : operation->name),
                centered('(' + nameOf(project, operation->owner) + "::" + (own ? operation->name : "") + ')')};
    }
    std::vector<TextLine> lines;
    if (action.name.empty() && !data.body.empty()) {
        for (std::size_t from = 0; from <= data.body.size();) {
            const std::size_t to = std::min(data.body.find('\n', from), data.body.size());
            std::string line = data.body.substr(from, to - from);
            if (line.ends_with('\r'))
                line.pop_back();
            lines.push_back(centered(std::move(line)));
            from = to + 1;
        }
    } else {
        lines.push_back(centered(action.name));
    }
    return lines;
}

std::string partitionText(const Project& project, const Element& partition) {
    const std::string represented = nameOf(project, partition.as<PartitionData>().represents);
    if (represented.empty() || partition.name == represented)
        return partition.name;
    return partition.name.empty() ? represented : partition.name + " : " + represented;
}

bool isSignalNode(const Project& project, const Element& node) {
    const auto* data = isObjectNode(&node) ? node.tryAs<ObjectNodeData>() : nullptr;
    const Element* type = data ? project.find(data->type) : nullptr;
    return type && type->kind == K::Signal;
}

// Figure 15.49, on the right. The outline is not convex, so it is filled in two halves.
void drawSignal(Painter& painter, const Rect& r, const NodeStyle& style) {
    const float notch = std::min(kNotch, r.size.x * 0.5f);
    const Vec2 low = r.min(), high = r.max();
    const float middle = r.center().y;
    const Vec2 inner{low.x + notch, middle}, tip{high.x, middle};
    const Vec2 top{high.x - notch, low.y}, bottom{high.x - notch, high.y};
    const Stroke none{kNothing, 0.0f, false};
    painter.polygon(std::array{low, top, tip, inner}, style.fill, none);
    painter.polygon(std::array{inner, tip, bottom, Vec2{low.x, high.y}}, style.fill, none);
    painter.polyline(std::array{low, top, tip, bottom, Vec2{low.x, high.y}, inner, low}, style.border);
}

void drawControlNode(Painter& painter, K kind, const Rect& r) {
    const NodeStyle style = nodeStyle(painter.colors());
    const Color& ink = painter.colors().nodeBorder;
    const auto shrunk = [&](float factor) {
        return Rect{r.center() - r.size * (factor * 0.5f), r.size * factor};
    };
    switch (kind) {
    case K::InitialNode: painter.ellipse(r, ink, style.border); break;
    case K::ActivityFinalNode:
        painter.ellipse(r, style.fill, style.border);
        painter.ellipse(shrunk(0.6f), ink, style.border);
        break;
    case K::FlowFinalNode: {
        painter.ellipse(r, style.fill, style.border);
        const Rect box = shrunk(0.7071f); // its corners lie on the circle
        painter.line(box.min(), box.max(), style.border);
        painter.line({box.max().x, box.min().y}, {box.min().x, box.max().y}, style.border);
        break;
    }
    case K::ForkNode: case K::JoinNode: painter.rect(r, ink, style.border); break;
    default: break; // a diamond, drawn from its content
    }
}

// Beside the symbol, on the side where the partition has room for it; otherwise
// below, as far inside as possible. Above the middle, where flows leave.
void drawSymbolName(Painter& painter, const Diagram& diagram, const NodeView& node, const std::string& name) {
    if (name.empty())
        return;
    const Vec2 size = painter.measurer().measure(name, FontStyle::Regular);
    const Rect& r = node.bounds;
    constexpr float kGap = 5.0f;
    Vec2 at{r.max().x + kGap, r.center().y - size.y - 2.0f};
    if (const auto it = diagram.nodes.find(node.parent); it != diagram.nodes.end()) {
        const Rect& outer = it->second.bounds;
        if (at.x + size.x > outer.max().x) {
            at.x = r.min().x - kGap - size.x;
            if (at.x < outer.min().x)
                at = {std::max(outer.min().x + 2.0f,
                               std::min(r.center().x - size.x * 0.5f, outer.max().x - 2.0f - size.x)),
                      r.max().y};
        }
    }
    painter.text(at, name, painter.colors().text);
}

} // namespace

NodeContent describeNode(const Project& project, const NodeView& node) {
    NodeContent content;
    const Element* element = project.find(node.element);
    if (!element)
        return content;
    content.shape = NodeShape::Fixed;
    switch (element->kind) {
    case K::Action: case K::CallOperationAction:
        content.shape = NodeShape::RoundedRectangle;
        content.minSize = {100, 40};
        content.compartments = {actionText(project, *element)};
        break;
    case K::ObjectNode: case K::ActivityParameterNode:
        content.shape = NodeShape::Rectangle;
        content.minSize = {80, 36};
        content.compartments = {{centered(objectText(project, *element))}};
        break;
    case K::ActivityPartition:
        content.shape = NodeShape::Rectangle;
        content.minSize = {120, 80};
        content.isContainer = true;
        content.compartments = {{centered(partitionText(project, *element), FontStyle::Bold)}};
        break;
    case K::InitialNode: content.minSize = {20, 20}; break;
    case K::ActivityFinalNode: case K::FlowFinalNode: content.minSize = {24, 24}; break;
    case K::DecisionNode: case K::MergeNode:
        content.shape = NodeShape::Diamond;
        content.minSize = {30, 30};
        break;
    case K::ForkNode: case K::JoinNode: // the longer side decides the direction
        content.minSize = node.bounds.size.y > node.bounds.size.x ? Vec2{6, 60} : Vec2{60, 6};
        break;
    default:
        content.shape = NodeShape::Rectangle;
        content.compartments = {{centered(element->name)}};
        break;
    }
    return content;
}

void drawNode(Painter& painter, const Project& project, const Diagram& diagram, const NodeView& node) {
    const Element* element = project.find(node.element);
    const NodeContent content = describeNode(project, node);
    const NodeStyle style = nodeStyle(painter.colors());
    const Rect& r = node.bounds;
    if (isPartition(element)) {
        // Only lines, so that whatever lies below stays visible.
        painter.rect(r, kNothing, style.border);
        if (diagram.leftToRight) {
            const float width = std::min(headerHeight(content, painter.measurer()), r.size.x);
            painter.rect({r.pos, {width, r.size.y}}, painter.colors().headerFill, style.border);
            const TextLine& name = content.compartments.front().front();
            const Rect place = placeText(content, turned(r), painter.measurer()).lines.front().front();
            painter.textUpwards(turned(place.pos), name.text, painter.colors().text, name.style);
            return;
        }
        const float header = std::min(headerHeight(content, painter.measurer()), r.size.y);
        painter.rect({r.pos, {r.size.x, header}}, painter.colors().headerFill, style.border);
        drawNodeText(painter, content, r);
        return;
    }
    if (isControlNode(element)) {
        drawNodeContent(painter, content, r, style);
        drawControlNode(painter, element->kind, r);
        drawSymbolName(painter, diagram, node, element->name);
        return;
    }
    if (element && isSignalNode(project, *element))
        drawSignal(painter, r, style);
    else
        drawNodeOutline(painter, content, r, style);
    const float text = headerHeight(content, painter.measurer());
    drawNodeText(painter, content,
                 {{r.pos.x, r.pos.y + std::max(0.0f, std::floor((r.size.y - text) * 0.5f))}, {r.size.x, text}});
}

} // namespace kuml::activity
