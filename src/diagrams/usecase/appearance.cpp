#include "diagrams/class/class_diagram.h"
#include "diagrams/common/node_drawing.h"
#include "diagrams/usecase/usecase_diagram.h"
#include "diagrams/usecase/usecase_model.h"
#include "layout/layout.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>

namespace kuml {

namespace {

using K = ElementKind;

std::string inGuillemets(std::string_view keyword) { return "«" + std::string(keyword) + "»"; }

std::vector<TextLine> nameLines(const Element& element, bool centered) {
    const auto* classifier = element.tryAs<ClassifierData>();
    std::vector<TextLine> lines;
    if (!element.stereotype.empty())
        lines.push_back({inGuillemets(element.stereotype), FontStyle::Regular, false, centered});
    lines.push_back({element.name, classifier && classifier->isAbstract ? FontStyle::BoldItalic : FontStyle::Bold,
                     false, centered});
    return lines;
}

// The keyword where the metaclass of a subject is not a plain class (18.1.4).
std::string_view keywordOf(ElementKind kind) {
    switch (kind) {
    case K::Interface: return "interface";
    case K::DataType: return "dataType";
    case K::PrimitiveType: return "primitive";
    case K::Enumeration: return "enumeration";
    case K::Signal: return "signal";
    default: return {};
    }
}

void describeUseCase(const Project& project, const Element& useCase, NodeContent& content) {
    content.shape = NodeShape::Ellipse;
    content.minSize = {140.0f, 60.0f};
    content.compartments = {nameLines(useCase, true)};
    const std::vector<ElementId> points = usecase::extensionPointsOf(project, useCase.id);
    if (points.empty())
        return;
    std::vector<TextLine> lines{{"extension points", FontStyle::Bold, false, true}}; // notation, not translated
    for (const ElementId point : points)
        lines.push_back({project.get(point).name, FontStyle::Regular, false, true});
    content.compartments.push_back(std::move(lines));
}

// Figure 18.3 has both lines in a note; here they are labels of the line.
void describeExtend(const Project& project, const ExtendData& extend, std::vector<EdgeLabel>& labels) {
    if (!extend.condition.empty()) {
        const bool braces = extend.condition.front() == '{' && extend.condition.back() == '}';
        labels.push_back({LabelRole::Guard, "condition: " + (braces ? extend.condition : '{' + extend.condition + '}')});
    }
    std::string names;
    std::size_t count = 0;
    for (const ElementId id : extend.extensionPoints)
        if (const Element* point = project.find(id)) {
            names += (count == 0 ? "" : ", ") + point->name;
            ++count;
        }
    if (count == 0)
        return;
    // Beside a vertical line the canvas puts both next to each other without a gap.
    const std::string gap = extend.condition.empty() ? "" : "  ";
    labels.push_back({LabelRole::Weight, gap + (count == 1 ? "extension point: " : "extension points: ") + names + gap});
}

} // namespace

NodeContent UseCaseDiagramType::describe(const Project& project, const NodeView& node) const {
    NodeContent content;
    content.minSize = {120.0f, 40.0f};
    const Element* element = project.find(node.element);
    if (!element)
        return content;
    if (element->kind == K::Comment)
        return ClassDiagramType().describe(project, node);
    if (element->kind == K::Actor) {
        content.shape = NodeShape::Actor;
        content.minSize = {60.0f, 90.0f};
        content.compartments = {nameLines(*element, true)};
    } else if (element->kind == K::UseCase) {
        describeUseCase(project, *element, content);
    } else {
        // The name is in the top left corner and there is no line below it (18.1.4).
        content.compartments = {nameLines(*element, false)};
        if (const std::string_view keyword = keywordOf(element->kind); !keyword.empty())
            content.compartments[0].insert(content.compartments[0].begin(), TextLine{inGuillemets(keyword)});
        if (usecase::isSubjectKind(element->kind)) {
            content.minSize = {200.0f, 140.0f};
            content.isContainer = true;
        }
    }
    return content;
}

void UseCaseDiagramType::drawNode(Painter& painter, const Project& project, const Diagram&,
                                  const NodeView& node) const {
    const NodeContent content = describe(project, node);
    NodeStyle style = nodeStyle(painter.colors());
    if (content.isContainer)
        style.fill.a *= 0.4f; // what it covers stays visible
    if (content.shape != NodeShape::Ellipse || content.compartments.size() < 2) {
        drawNodeContent(painter, content, node.bounds, style);
        return;
    }
    // The common drawing would extend the separators to the corners of the bounds.
    NodeContent outline = content;
    outline.compartments.clear();
    drawNodeOutline(painter, outline, node.bounds, style);
    const Vec2 center = node.bounds.center();
    const Vec2 radius = node.bounds.size * 0.5f;
    for (const float y : placeText(content, node.bounds, painter.measurer()).separators) {
        const float t = radius.y > 0.0f ? (y - center.y) / radius.y : 1.0f;
        const float half = radius.x * std::sqrt(std::max(0.0f, 1.0f - t * t));
        painter.line({center.x - half, y}, {center.x + half, y}, style.border);
    }
    drawNodeText(painter, content, node.bounds);
}

EdgeAppearance UseCaseDiagramType::edgeAppearance(const Project& project, const EdgeView& edge) const {
    const Element* element = project.find(edge.element);
    if (element && (element->kind == K::Include || element->kind == K::Extend))
        return {true, EdgeEnd::None, EdgeEnd::OpenArrow};
    return ClassDiagramType().edgeAppearance(project, edge);
}

std::vector<EdgeLabel> UseCaseDiagramType::edgeLabels(const Project& project, const EdgeView& edge) const {
    const Element* element = project.find(edge.element);
    if (!element || (element->kind != K::Include && element->kind != K::Extend))
        return ClassDiagramType().edgeLabels(project, edge);
    std::vector<EdgeLabel> labels;
    if (!element->name.empty())
        labels.push_back({LabelRole::Name, element->name});
    std::string keywords = inGuillemets(element->kind == K::Include ? "include" : "extend");
    if (!element->stereotype.empty())
        keywords += ' ' + inGuillemets(element->stereotype);
    labels.push_back({LabelRole::Stereotype, std::move(keywords)});
    if (const auto* extend = element->tryAs<ExtendData>())
        describeExtend(project, *extend, labels);
    return labels;
}

} // namespace kuml
