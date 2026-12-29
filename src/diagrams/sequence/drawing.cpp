#include "core/query/query.h"
#include "diagrams/common/node_drawing.h"
#include "diagrams/sequence/metrics.h"
#include "diagrams/sequence/model.h"
#include "diagrams/sequence/sequence_type.h"
#include "layout/layout.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace kuml::sequence {

namespace {

using K = ElementKind;
constexpr Color kTransparent{0.0f, 0.0f, 0.0f, 0.0f};

const NodeView* lifelineView(const Diagram& diagram, ElementId lifeline) {
    for (const auto& [id, node] : diagram.nodes)
        if (lifeline && node.element == lifeline)
            return &node;
    return nullptr;
}

const ExecutionData* execution(const Project& project, const NodeView& node) {
    const Element* element = project.find(node.element);
    return element ? element->tryAs<ExecutionData>() : nullptr;
}

// How far executions on this lifeline reach to the left and right of it at a
// height; nested ones are shifted (17.2.4.4).
struct Reach {
    float left = 0.0f, right = 0.0f;
};

float barLeft(const Project& project, const Diagram& diagram, const NodeView& bar, ElementId lifeline) {
    float level = 0.0f;
    const float top = bar.bounds.min().y;
    for (const auto& [id, other] : diagram.nodes) {
        if (other.bounds.min().y >= top || other.bounds.max().y < top)
            continue; // cheap tests first, this runs for every line on every frame
        if (const ExecutionData* data = execution(project, other); data && data->covered == lifeline)
            level += 1.0f;
    }
    return level * kBarOffset - kBarWidth * 0.5f;
}

Reach reachAt(const Project& project, const Diagram& diagram, ElementId lifeline, float y) {
    Reach reach;
    for (const auto& [id, node] : diagram.nodes) {
        if (node.bounds.min().y > y || node.bounds.max().y < y)
            continue;
        const ExecutionData* data = execution(project, node);
        if (!data || data->covered != lifeline)
            continue;
        const float left = barLeft(project, diagram, node, lifeline);
        reach.left = std::min(reach.left, left);
        reach.right = std::max(reach.right, left + kBarWidth);
    }
    return reach;
}

// A message that nobody has placed yet, for example in an imported diagram. It
// gets its real place with the first change of the diagram.
float provisionalHeight(const Project& project, const Diagram& diagram, const MessageData& data) {
    const ElementId event = occurrence(project, data.sendEvent) ? data.sendEvent : data.receiveEvent;
    float rank = 0.0f;
    if (const Element* owner = project.find(containerOf(project, event)))
        for (const ElementId id : owner->children) {
            if (id == event)
                break;
            const OccurrenceData* other = occurrence(project, id);
            const MessageData* before = other ? message(project, other->message) : nullptr;
            rank += before && (before->sendEvent == id || !occurrence(project, before->sendEvent)) ? 1.0f : 0.0f;
        }
    float top = kTop;
    if (const NodeView* view = lifelineView(diagram, lifelineOf(project, event)))
        top = view->bounds.pos.y;
    return top + kHeadHeight + kFirstRow + rank * kReplyGap;
}

void drawTab(Painter& painter, const Rect& frame, const std::string& text) {
    const Vec2 size = painter.measurer().measure(text, FontStyle::Bold);
    const Vec2 low = frame.min();
    const float right = low.x + size.x + 20.0f;
    const float bottom = low.y + kTabHeight;
    const Stroke border = nodeStyle(painter.colors()).border;
    painter.polygon(std::array{low, Vec2{right, low.y}, Vec2{right, bottom - 7.0f}, Vec2{right - 7.0f, bottom},
                               Vec2{low.x, bottom}},
                    painter.colors().headerFill, border);
    painter.text({low.x + kNodePadding, low.y + (kTabHeight - size.y) * 0.5f}, text, painter.colors().text,
                 FontStyle::Bold);
}

} // namespace

NodeContent SequenceDiagramType::describe(const Project& project, const NodeView& node) const {
    NodeContent content;
    const Element* element = project.find(node.element);
    if (!element)
        return content;
    switch (element->kind) {
    case K::Lifeline:
        content.compartments = {{{toUmlText(project, element->id), FontStyle::Regular, false, true}}};
        content.minSize = {kHeadWidth, std::max(node.bounds.size.y, kHeadHeight)};
        break;
    case K::CombinedFragment:
        content.compartments = {{{operatorText(project, element->id), FontStyle::Bold}}};
        content.minSize = {kHeadWidth, kFragmentHeader + kOperandHeight};
        break;
    case K::InteractionOperand:
        if (std::string guard = toUmlText(project, element->id); !guard.empty())
            content.compartments = {{{std::move(guard)}}};
        content.minSize = {kHeadWidth, kOperandHeight};
        content.isContainer = true;
        break;
    case K::InteractionUse: {
        const Element* target = project.find(element->as<InteractionUseData>().refersTo);
        content.compartments = {{{"ref", FontStyle::Bold}},
                                {{target ? target->name : element->name, FontStyle::Regular, false, true}}};
        content.minSize = {kHeadWidth, kUseHeight};
        break;
    }
    case K::ExecutionSpecification:
        content.shape = NodeShape::Fixed;
        content.minSize = {kBarWidth, kBarHeight};
        break;
    case K::DestructionOccurrence:
        content.shape = NodeShape::Fixed;
        content.minSize = {kCrossSize, kCrossSize};
        break;
    default:
        content.compartments = {{{toUmlText(project, element->id)}}};
        break;
    }
    return content;
}

void SequenceDiagramType::drawNode(Painter& painter, const Project& project, const Diagram& diagram,
                                   const NodeView& node) const {
    const Element* element = project.find(node.element);
    if (!element)
        return;
    const DiagramColors& colors = painter.colors();
    const NodeStyle style = nodeStyle(colors);
    const Rect& r = node.bounds;
    const auto axisOf = [&](ElementId lifeline) {
        const NodeView* line = lifelineView(diagram, lifeline);
        return line ? line->bounds.center().x : r.center().x;
    };
    switch (element->kind) {
    case K::Lifeline: {
        NodeStyle head = style;
        head.fill = colors.headerFill;
        drawNodeContent(painter, describe(project, node), {r.pos, {r.size.x, kHeadHeight}}, head);
        // An interaction use hides the lifelines behind it.
        const float x = r.center().x;
        float y = r.min().y + kHeadHeight;
        std::vector<std::pair<float, float>> covers;
        for (const auto& [id, other] : diagram.nodes)
            if (other.bounds.min().x <= x && other.bounds.max().x >= x &&
                findKind(project, other.element, K::InteractionUse))
                covers.emplace_back(other.bounds.min().y, other.bounds.max().y);
        covers.emplace_back(r.max().y, r.max().y);
        std::sort(covers.begin(), covers.end());
        for (const auto& [top, bottom] : covers) {
            if (std::min(top, r.max().y) > y)
                painter.line({x, y}, {x, std::min(top, r.max().y)}, {colors.nodeBorder, 1.0f, true});
            y = std::max(y, bottom);
        }
        break;
    }
    case K::CombinedFragment:
        painter.rect(r, kTransparent, style.border);
        drawTab(painter, r, operatorText(project, element->id));
        break;
    case K::InteractionOperand: {
        const auto fragment = diagram.nodes.find(node.parent);
        if (fragment != diagram.nodes.end() && r.min().y > fragment->second.bounds.min().y + kFragmentHeader + 1.0f)
            painter.line(r.min(), {r.max().x, r.min().y}, {style.border.color, style.border.width, true});
        const NodeContent content = describe(project, node);
        for (const auto& lines : placeText(content, r, painter.measurer()).lines)
            for (const Rect& line : lines) // lifelines must not cross the guard
                painter.rect({line.pos - Vec2{2, 0}, line.size + Vec2{4, 0}}, colors.background, {kTransparent, 0.0f});
        drawNodeText(painter, content, r);
        break;
    }
    case K::InteractionUse: {
        painter.rect(r, style.fill, style.border);
        drawTab(painter, r, "ref");
        const NodeContent content = describe(project, node);
        const TextPlacement text = placeText(content, r, painter.measurer());
        painter.text(text.lines[1][0].pos, content.compartments[1][0].text, colors.text);
        break;
    }
    case K::ExecutionSpecification: {
        const ElementId lifeline = element->as<ExecutionData>().covered;
        const float left = axisOf(lifeline) + barLeft(project, diagram, node, lifeline);
        painter.rect({{left, r.pos.y}, {kBarWidth, r.size.y}}, style.fill, style.border);
        break;
    }
    case K::DestructionOccurrence: { // 17.4.4.2
        const float half = kCrossSize * 0.5f;
        const Vec2 c{axisOf(element->as<OccurrenceData>().covered), r.center().y};
        const Stroke stroke{colors.nodeBorder, 2.0f, false};
        painter.line({c.x - half, c.y - half}, {c.x + half, c.y + half}, stroke);
        painter.line({c.x - half, c.y + half}, {c.x + half, c.y - half}, stroke);
        break;
    }
    default:
        drawNodeContent(painter, describe(project, node), r, style);
        break;
    }
}

// 17.4.4.1
EdgeAppearance SequenceDiagramType::edgeAppearance(const Project& project, const EdgeView& edge) const {
    EdgeAppearance look{false, EdgeEnd::None, EdgeEnd::OpenArrow};
    const MessageData* data = message(project, edge.element);
    if (!data)
        return look;
    switch (data->sort) {
    case MessageSort::SynchCall: look.target = EdgeEnd::FilledArrow; break;
    case MessageSort::CreateMessage: case MessageSort::Reply: look.dashed = true; break;
    case MessageSort::AsynchCall: case MessageSort::AsynchSignal: case MessageSort::DeleteMessage: break;
    }
    if (!occurrence(project, data->sendEvent))
        look.source = EdgeEnd::Circle;
    if (!occurrence(project, data->receiveEvent)) { // lost: the head touches the dot
        look.targetExtra = look.target;
        look.target = EdgeEnd::Circle;
    }
    return look;
}

std::vector<EdgeLabel> SequenceDiagramType::edgeLabels(const Project& project, const EdgeView& edge) const {
    if (!message(project, edge.element))
        return {};
    return {{LabelRole::Name, toUmlText(project, edge.element)}};
}

std::optional<std::vector<Vec2>> SequenceDiagramType::fixedRoute(const Project& project, const Diagram& diagram,
                                                                 const EdgeView& edge) const {
    const MessageData* data = message(project, edge.element);
    const auto from = diagram.nodes.find(edge.source);
    const auto to = diagram.nodes.find(edge.target);
    const bool hasFrom = from != diagram.nodes.end();
    const bool hasTo = to != diagram.nodes.end();
    if (!data || (!hasFrom && !hasTo))
        return std::nullopt;
    const float y = edge.bends.empty() ? provisionalHeight(project, diagram, *data) : edge.bends.front().y;
    // Where the line leaves or meets a lifeline, seen from `other`.
    const auto end = [&](const NodeView& line, float height, bool toRight) {
        const Reach reach = reachAt(project, diagram, line.element, height);
        return line.bounds.center().x + (toRight ? reach.right : reach.left);
    };
    if (hasFrom && hasTo && edge.source == edge.target) {
        const float below = edge.bends.size() > 1 ? std::max(edge.bends[1].y, y + 10.0f) : y + kLoopHeight;
        const float start = end(from->second, y, true);
        const float finish = end(from->second, below, true);
        const float x = std::max(start, finish) + kLoopWidth;
        return std::vector<Vec2>{{start, y}, {x, y}, {x, below}, {finish, below}};
    }
    if (!hasFrom || !hasTo) {
        const NodeView& line = hasFrom ? from->second : to->second;
        const float axis = line.bounds.center().x;
        const float x = edge.bends.empty() ? axis + (hasFrom ? kLooseLength : -kLooseLength) : edge.bends.front().x;
        const Vec2 near{end(line, y, x > axis), y};
        return hasFrom ? std::vector<Vec2>{near, {x, y}} : std::vector<Vec2>{{x, y}, near};
    }
    const bool toRight = to->second.bounds.center().x > from->second.bounds.center().x;
    const float below = edge.bends.size() > 1 ? std::max(edge.bends[1].y, y) : y;
    float target = end(to->second, below, !toRight);
    if (data->sort == MessageSort::CreateMessage && below < to->second.bounds.min().y + kHeadHeight + 0.5f)
        target = toRight ? to->second.bounds.min().x : to->second.bounds.max().x; // points to the head
    return std::vector<Vec2>{{end(from->second, y, toRight), y}, {target, below}};
}

} // namespace kuml::sequence
