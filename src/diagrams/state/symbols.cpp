#include "diagrams/state/symbols.h"

#include "core/query/query.h"
#include "diagrams/common/node_drawing.h"
#include "diagrams/state/region_views.h"
#include "diagrams/state/state_model.h"
#include "layout/layout.h"

#include <algorithm>
#include <cmath>

namespace kuml::state {

namespace {

constexpr Color kNothing{0.0f, 0.0f, 0.0f, 0.0f};

void addBehavior(std::vector<TextLine>& lines, const char* label, const std::string& expression) {
    if (!expression.empty())
        lines.push_back({std::string(label) + " / " + expression});
}

// Name, and below it the behaviors and internal transitions (14.2.4.4).
void describeState(const Project& project, const Element& state, NodeContent& content) {
    content.shape = NodeShape::RoundedRectangle;
    content.minSize = {100, 40};
    // Simple states too: dropping something into one makes it composite.
    content.isContainer = canHaveRegions(&state) || !regionsOf(project, state.id).empty();
    std::string name = state.name;
    std::vector<TextLine> lines;
    if (const auto* data = state.tryAs<StateData>()) {
        if (data->submachine) { // 14.2.4.4.2
            const Element* machine = project.find(data->submachine);
            name += " : " + (machine ? machine->name : std::string());
        }
        addBehavior(lines, "entry", data->entry);
        addBehavior(lines, "do", data->doActivity);
        addBehavior(lines, "exit", data->exit);
    }
    for (const ElementId id : internalTransitions(project, state))
        if (std::string text = toUmlText(project, id); !text.empty())
            lines.push_back({std::move(text)});
    content.compartments = {{{name, FontStyle::Bold, false, true}}};
    if (!lines.empty())
        content.compartments.push_back(std::move(lines));
}

void describePseudostate(PseudostateKind kind, const Rect& bounds, NodeContent& content) {
    content.shape = NodeShape::Fixed;
    switch (kind) {
    case PseudostateKind::Initial: content.minSize = {20, 20}; break;
    case PseudostateKind::Junction: content.minSize = {14, 14}; break;
    case PseudostateKind::ShallowHistory: case PseudostateKind::DeepHistory: content.minSize = {28, 28}; break;
    case PseudostateKind::EntryPoint: case PseudostateKind::ExitPoint: content.minSize = {18, 18}; break;
    case PseudostateKind::Terminate: content.minSize = {20, 20}; break;
    case PseudostateKind::Fork: case PseudostateKind::Join: // the longer side decides the direction
        content.minSize = bounds.size.y > bounds.size.x ? Vec2{8, 60} : Vec2{60, 8};
        break;
    case PseudostateKind::Choice:
        content.shape = NodeShape::Diamond;
        content.minSize = {30, 30};
        break;
    }
}

Rect shrunk(const Rect& r, float factor) { return {r.center() - r.size * (factor * 0.5f), r.size * factor}; }

void drawPseudostate(Painter& painter, PseudostateKind kind, const Rect& r) {
    const NodeStyle style = nodeStyle(painter.colors());
    const Color& ink = painter.colors().nodeBorder;
    const auto letter = [&](const char* text) {
        painter.ellipse(r, style.fill, style.border);
        const Vec2 size = painter.measurer().measure(text, FontStyle::Bold);
        painter.text(r.center() - size * 0.5f, text, painter.colors().text, FontStyle::Bold);
    };
    const auto cross = [&](const Rect& box) {
        const Stroke stroke{ink, 1.6f, false};
        painter.line(box.min(), box.max(), stroke);
        painter.line({box.max().x, box.min().y}, {box.min().x, box.max().y}, stroke);
    };
    switch (kind) {
    case PseudostateKind::Initial: case PseudostateKind::Junction:
        painter.ellipse(r, ink, style.border);
        break;
    case PseudostateKind::ShallowHistory: letter("H"); break;
    case PseudostateKind::DeepHistory: letter("H*"); break;
    case PseudostateKind::EntryPoint: painter.ellipse(r, style.fill, style.border); break;
    case PseudostateKind::ExitPoint:
        painter.ellipse(r, style.fill, style.border);
        cross(shrunk(r, 0.7071f)); // its corners lie on the circle
        break;
    case PseudostateKind::Terminate: cross(r); break;
    case PseudostateKind::Fork: case PseudostateKind::Join: painter.rect(r, ink, style.border); break;
    case PseudostateKind::Choice: break; // a diamond, drawn from its content
    }
}

// The name of a symbol has no room inside it. It is put below, or above if that
// would leave the container, and moved sideways to stay inside.
void drawSymbolName(Painter& painter, const Diagram& diagram, const NodeView& node, const std::string& name) {
    if (name.empty())
        return;
    const Vec2 size = painter.measurer().measure(name, FontStyle::Regular);
    const Rect& r = node.bounds;
    Vec2 at{r.center().x - size.x * 0.5f, r.max().y};
    if (const auto it = diagram.nodes.find(node.parent); it != diagram.nodes.end()) {
        const Rect& outer = it->second.bounds;
        if (at.y + size.y > outer.max().y)
            at.y = r.min().y - size.y;
        at.x = std::max(outer.min().x + 2.0f, std::min(at.x, outer.max().x - 2.0f - size.x));
    }
    painter.text(at, name, painter.colors().text);
}

// The icon of a decomposition that is not shown here: two connected states (figure 14.8).
void drawHiddenIcon(Painter& painter, const Rect& r) {
    const NodeStyle style = nodeStyle(painter.colors());
    const Vec2 corner = r.max() - Vec2{38, 13};
    painter.line(corner + Vec2{10, 4}, corner + Vec2{18, 4}, style.border);
    painter.ellipse({corner, {10, 8}}, style.fill, style.border);
    painter.ellipse({corner + Vec2{18, 0}, {10, 8}}, style.fill, style.border);
}

void drawState(Painter& painter, const Project& project, const Diagram& diagram, const NodeView& node) {
    const NodeContent content = describeNode(project, node);
    const NodeStyle style = nodeStyle(painter.colors());
    const Rect& r = node.bounds;
    bool inner = false;
    std::vector<Rect> regions;
    for (const auto& [id, child] : diagram.nodes) {
        if (child.parent != node.id)
            continue;
        inner = true;
        const Element* element = project.find(child.element);
        if (element && element->kind == ElementKind::Region)
            regions.push_back(child.bounds);
    }
    drawNodeOutline(painter, content, r, style);
    const float header = headerHeight(content, painter.measurer());

    // A name alone looks better in the middle.
    Rect text = r;
    if (!inner && content.compartments.size() == 1)
        text = {{r.pos.x, r.pos.y + std::max(0.0f, std::floor((r.size.y - header) * 0.5f))}, {r.size.x, header}};
    drawNodeText(painter, content, text);

    if (!inner) {
        const std::vector<ElementId> all = regionsOf(project, node.element);
        const bool hidden = std::any_of(all.begin(), all.end(), [&](ElementId region) {
            const auto& children = project.get(region).children;
            return std::any_of(children.begin(), children.end(),
                               [&](ElementId id) { return isVertex(project.find(id)); });
        });
        if (hidden)
            drawHiddenIcon(painter, r);
        return;
    }
    // The texts are separated from the regions by a solid line (14.2.4.3).
    const float top = std::min(r.pos.y + header, r.max().y);
    painter.line({r.min().x, top}, {r.max().x, top}, style.border);
    const RegionOrder order = orderRegions(regions);
    const Stroke dashed{style.border.color, style.border.width, true};
    for (std::size_t i = 1; i < order.indices.size(); ++i) {
        const Rect& before = regions[order.indices[i - 1]];
        const Rect& after = regions[order.indices[i]];
        if (order.beside) {
            const float x = std::clamp((before.max().x + after.min().x) * 0.5f, r.min().x, r.max().x);
            painter.line({x, top}, {x, r.max().y}, dashed);
        } else {
            const float y = std::clamp((before.max().y + after.min().y) * 0.5f, top, std::max(top, r.max().y));
            painter.line({r.min().x, y}, {r.max().x, y}, dashed);
        }
    }
}

} // namespace

NodeContent describeNode(const Project& project, const NodeView& node) {
    NodeContent content;
    const Element* element = project.find(node.element);
    if (!element)
        return content;
    if (const auto* pseudostate = element->tryAs<PseudostateData>()) {
        describePseudostate(pseudostate->kind, node.bounds, content);
        return content;
    }
    switch (element->kind) {
    case ElementKind::State:
        describeState(project, *element, content);
        break;
    case ElementKind::FinalState:
        content.shape = NodeShape::Fixed;
        content.minSize = {24, 24};
        break;
    case ElementKind::Region:
        content.isContainer = true;
        content.minSize = {120, 60};
        if (!element->name.empty())
            content.compartments = {{{element->name, FontStyle::Italic}}};
        break;
    default:
        content.compartments = {{{element->name, FontStyle::Bold, false, true}}};
        break;
    }
    return content;
}

void drawNode(Painter& painter, const Project& project, const Diagram& diagram, const NodeView& node) {
    const Element* element = project.find(node.element);
    const NodeStyle style = nodeStyle(painter.colors());
    if (element && element->kind == ElementKind::State) {
        drawState(painter, project, diagram, node);
        return;
    }
    if (element && element->kind == ElementKind::Region) {
        // Inside a state the state draws the dividing lines. The regions of the
        // state machine have nothing around them, so they get a dashed frame.
        if (!diagram.nodes.contains(node.parent))
            painter.rect(node.bounds, kNothing, {style.border.color, style.border.width, true});
        drawNodeText(painter, describeNode(project, node), node.bounds);
        return;
    }
    drawNodeContent(painter, describeNode(project, node), node.bounds, style);
    if (!isVertex(element))
        return;
    if (const auto* pseudostate = element->tryAs<PseudostateData>()) {
        drawPseudostate(painter, pseudostate->kind, node.bounds);
    } else {
        painter.ellipse(node.bounds, style.fill, style.border);
        painter.ellipse(shrunk(node.bounds, 0.6f), style.border.color, style.border);
    }
    drawSymbolName(painter, diagram, node, element->name);
}

} // namespace kuml::state
