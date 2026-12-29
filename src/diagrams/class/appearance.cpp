#include "core/query/query.h"
#include "diagrams/class/class_diagram.h"
#include "diagrams/class/links.h"
#include "diagrams/common/node_drawing.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace kuml {

namespace {

std::string inGuillemets(std::string_view keyword) { return "«" + std::string(keyword) + "»"; }

// Annex C; a class has none (9.2.4).
std::string_view keywordOf(ElementKind kind) {
    switch (kind) {
    case ElementKind::Interface: return "interface";
    case ElementKind::DataType: return "dataType";
    case ElementKind::PrimitiveType: return "primitive";
    case ElementKind::Enumeration: return "enumeration";
    case ElementKind::Signal: return "signal";
    default: return {};
    }
}

std::vector<TextLine> nameCompartment(const Element& element) {
    std::string keywords;
    if (const std::string_view keyword = keywordOf(element.kind); !keyword.empty())
        keywords = inGuillemets(keyword);
    if (!element.stereotype.empty())
        keywords += (keywords.empty() ? "" : " ") + inGuillemets(element.stereotype);
    std::vector<TextLine> lines;
    if (!keywords.empty())
        lines.push_back({keywords, FontStyle::Regular, false, true});
    const auto* classifier = element.tryAs<ClassifierData>();
    const bool isAbstract = classifier && classifier->isAbstract;
    lines.push_back({element.name, isAbstract ? FontStyle::BoldItalic : FontStyle::Bold, false, true});
    return lines;
}

std::vector<TextLine> splitLines(const std::string& text) {
    std::vector<TextLine> lines;
    for (std::size_t start = 0; start <= text.size();) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        std::string line = text.substr(start, end - start);
        if (line.ends_with('\r'))
            line.pop_back();
        lines.push_back({std::move(line)});
        start = end + 1;
    }
    return lines;
}

void describeBox(const Project& project, const Element& element, NodeContent& content) {
    content.minSize = {120.0f, 60.0f};
    std::vector<TextLine> attributes;
    std::vector<TextLine> operations;
    std::vector<TextLine> literals;
    for (const ElementId id : element.children) {
        const Element* child = project.find(id);
        if (!child)
            continue;
        if (const auto* property = child->tryAs<PropertyData>()) {
            // Association ends are shown at their line (11.5.4).
            if (!project.find(property->association))
                attributes.push_back({toUmlText(project, id), FontStyle::Regular, property->isStatic});
        } else if (const auto* operation = child->tryAs<OperationData>()) {
            operations.push_back({toUmlText(project, id), operation->isAbstract ? FontStyle::Italic : FontStyle::Regular,
                                  operation->isStatic});
        } else if (child->kind == ElementKind::EnumerationLiteral) {
            literals.push_back({child->name});
        }
    }
    // Compartments that are typically empty for a kind are left out then (10.2.4).
    const ElementKind kind = element.kind;
    const bool isEnumeration = kind == ElementKind::Enumeration;
    const bool isPlain = isEnumeration || kind == ElementKind::PrimitiveType;
    if (!attributes.empty() || !operations.empty() || !isPlain)
        content.compartments.push_back(std::move(attributes));
    if (!operations.empty() || (!isPlain && kind != ElementKind::Signal))
        content.compartments.push_back(std::move(operations));
    if (isEnumeration || !literals.empty())
        content.compartments.push_back(std::move(literals));
}

// Whether the end at member end `index` is navigable; 11.5.4.
EdgeEnd navigabilityMark(const Project& project, const AssociationData& association, std::size_t index) {
    const Element* end = project.find(association.memberEnds[index]);
    const auto* property = end ? end->tryAs<PropertyData>() : nullptr;
    if (!property)
        return EdgeEnd::None;
    // An end owned by a classifier is always navigable.
    const Element* owner = project.find(end->owner);
    if (property->navigability == Navigability::Navigable || (owner && owner->kind != ElementKind::Association))
        return EdgeEnd::OpenArrow;
    return property->navigability == Navigability::NotNavigable ? EdgeEnd::Cross : EdgeEnd::None;
}

// The marks of the line at member end `index`: the one at the tip and the one
// behind it. A diamond goes first and keeps the navigability.
std::pair<EdgeEnd, EdgeEnd> associationEnd(const Project& project, const AssociationData& association,
                                           std::size_t index) {
    const EdgeEnd navigability = navigabilityMark(project, association, index);
    const Element* opposite = project.find(association.memberEnds[1 - index]);
    if (const auto* other = opposite ? opposite->tryAs<PropertyData>() : nullptr) {
        if (other->aggregation == Aggregation::Shared)
            return {EdgeEnd::HollowDiamond, navigability};
        if (other->aggregation == Aggregation::Composite)
            return {EdgeEnd::FilledDiamond, navigability};
    }
    return {navigability, EdgeEnd::None};
}

// "+ /orders {ordered}": a Property (9.5.4) without what has a label of its own.
std::string roleText(const Element& end) {
    const auto& property = end.as<PropertyData>();
    std::string text;
    if (!end.name.empty()) {
        switch (end.visibility) {
        case Visibility::Public: text = "+ "; break;
        case Visibility::Private: text = "- "; break;
        case Visibility::Protected: text = "# "; break;
        case Visibility::Package: text = "~ "; break;
        }
    }
    if (property.isDerived)
        text += '/';
    text += end.name;
    std::string modifiers;
    const auto add = [&](bool set, const char* modifier) {
        if (set)
            modifiers += (modifiers.empty() ? "" : ", ") + std::string(modifier);
    };
    add(property.isReadOnly, "readOnly");
    add(property.isOrdered, "ordered");
    add(!property.isUnique, "nonunique");
    if (!modifiers.empty())
        text += (text.empty() ? "{" : " {") + modifiers + '}';
    return text;
}

} // namespace

NodeContent ClassDiagramType::describe(const Project& project, const NodeView& node) const {
    NodeContent content;
    content.minSize = {120.0f, 40.0f};
    const Element* element = project.find(node.element);
    if (!element)
        return content;
    if (const auto* comment = element->tryAs<CommentData>()) {
        content.shape = NodeShape::Note;
        content.compartments = {splitLines(comment->body)};
        return content;
    }
    content.compartments = {nameCompartment(*element)};
    if (element->kind == ElementKind::Package) {
        content.shape = NodeShape::Folder;
        content.minSize = {120.0f, 80.0f};
        content.isContainer = true;
    } else if (isClassBox(element->kind)) {
        describeBox(project, *element, content);
    }
    return content;
}

void ClassDiagramType::drawNode(Painter& painter, const Project& project, const Diagram&,
                                const NodeView& node) const {
    const NodeContent content = describe(project, node);
    NodeStyle style = nodeStyle(painter.colors());
    style.header = true;
    drawNodeContent(painter, content, node.bounds, style);
}

EdgeAppearance ClassDiagramType::edgeAppearance(const Project& project, const EdgeView& edge) const {
    if (!edge.element) // of a comment (7.2.4)
        return {true, EdgeEnd::None, EdgeEnd::None};
    const Element* element = project.find(edge.element);
    if (!element)
        return {};
    switch (element->kind) {
    case ElementKind::Generalization: return {false, EdgeEnd::None, EdgeEnd::HollowTriangle};
    case ElementKind::InterfaceRealization: return {true, EdgeEnd::None, EdgeEnd::HollowTriangle};
    case ElementKind::Dependency: return {true, EdgeEnd::None, EdgeEnd::OpenArrow};
    case ElementKind::Association: {
        const auto& association = element->as<AssociationData>();
        const auto [source, sourceExtra] = associationEnd(project, association, 0);
        const auto [target, targetExtra] = associationEnd(project, association, 1);
        return {false, source, target, sourceExtra, targetExtra};
    }
    default: return {};
    }
}

std::vector<EdgeLabel> ClassDiagramType::edgeLabels(const Project& project, const EdgeView& edge) const {
    std::vector<EdgeLabel> labels;
    const Element* element = project.find(edge.element);
    if (!element)
        return labels;
    const auto add = [&](LabelRole role, std::string text) {
        if (!text.empty())
            labels.push_back({role, std::move(text)});
    };
    const auto* association = element->tryAs<AssociationData>();
    // The keyword is above the name, and the first label is the closest to the line.
    add(LabelRole::Name, (association && association->isDerived ? "/" : "") + element->name);
    if (!element->stereotype.empty())
        add(LabelRole::Stereotype, inGuillemets(element->stereotype));
    if (!association)
        return labels;
    constexpr LabelRole kMultiplicities[] = {LabelRole::SourceMultiplicity, LabelRole::TargetMultiplicity};
    constexpr LabelRole kRoles[] = {LabelRole::SourceRole, LabelRole::TargetRole};
    for (std::size_t i = 0; i < 2; ++i) {
        const Element* end = project.find(association->memberEnds[i]);
        const auto* property = end ? end->tryAs<PropertyData>() : nullptr;
        if (!property)
            continue;
        if (property->multiplicity)
            add(kMultiplicities[i], toUmlText(*property->multiplicity));
        add(kRoles[i], roleText(*end));
    }
    return labels;
}

} // namespace kuml
