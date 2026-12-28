#pragma once

// A simple stand-in for the diagram types of tasks G to K. It draws the
// elements of every diagram kind in a plain way. Also used by the tests.

#include "canvas/diagram_type.h"

#include <algorithm>
#include <array>
#include <string>

namespace kuml {

class DemoDiagramType : public DiagramType {
public:
    explicit DemoDiagramType(DiagramKind kind = DiagramKind::Class) : kind_(kind) {}

    DiagramKind kind() const override { return kind_; }

    std::vector<Tool> tools() const override {
        return {{"demo.class", "element.Class", false},
                {"demo.package", "element.Package", false},
                {"demo.association", "element.Association", true},
                {"demo.generalization", "element.Generalization", true},
                {"demo.dependency", "element.Dependency", true}};
    }

    NodeContent describe(const Project& project, const NodeView& node) const override {
        using K = ElementKind;
        NodeContent content;
        const Element* element = project.find(node.element);
        if (!element)
            return content;
        const bool isAbstract = element->tryAs<ClassifierData>() && element->as<ClassifierData>().isAbstract;
        content.compartments = {
            {{element->name, isAbstract ? FontStyle::BoldItalic : FontStyle::Bold, false, true}}};
        switch (element->kind) {
        case K::UseCase:
            content.shape = NodeShape::Ellipse;
            break;
        case K::Actor:
            content.shape = NodeShape::Actor;
            break;
        case K::State: case K::CallOperationAction: case K::Action:
            content.shape = NodeShape::RoundedRectangle;
            break;
        case K::DecisionNode: case K::MergeNode:
            content.shape = NodeShape::Diamond;
            break;
        case K::Comment:
            content.shape = NodeShape::Note;
            break;
        case K::Package:
            content.shape = NodeShape::Folder;
            content.isContainer = true;
            break;
        case K::Pseudostate: case K::InitialNode: case K::ActivityFinalNode: case K::FinalState:
            content.shape = NodeShape::Fixed;
            content.minSize = {20, 20};
            break;
        case K::Class: case K::Interface:
            content.minSize = {120, 60}; // also the size of a new one
            content.compartments.resize(3);
            for (const ElementId id : element->children) {
                const Element& child = project.get(id);
                if (const auto* p = child.tryAs<PropertyData>())
                    content.compartments[1].push_back({sign(child.visibility) + child.name, {}, p->isStatic});
                else if (const auto* o = child.tryAs<OperationData>())
                    content.compartments[2].push_back({sign(child.visibility) + child.name + "()",
                                                       o->isAbstract ? FontStyle::Italic : FontStyle::Regular,
                                                       o->isStatic});
            }
            break;
        default:
            break;
        }
        return content;
    }

    void drawNode(Painter& painter, const Project& project, const Diagram&, const NodeView& node) const override {
        const DiagramColors& c = painter.colors();
        const Stroke border{c.nodeBorder, 1.2f};
        const Rect& r = node.bounds;
        const NodeContent content = describe(project, node);
        float top = r.min().y + 6.0f;
        bool separators = false;
        switch (content.shape) {
        case NodeShape::Ellipse:
            painter.ellipse(r, c.nodeFill, border);
            top = r.center().y - 8.0f;
            break;
        case NodeShape::Diamond: {
            const Vec2 m = r.center();
            painter.polygon(std::array{Vec2{m.x, r.min().y}, Vec2{r.max().x, m.y}, Vec2{m.x, r.max().y},
                                       Vec2{r.min().x, m.y}},
                            c.nodeFill, border);
            top = m.y - 8.0f;
            break;
        }
        case NodeShape::Fixed:
            painter.ellipse(r, c.nodeBorder, border);
            return;
        case NodeShape::Actor: {
            const float x = r.center().x;
            const float head = 8.0f;
            const float y = r.min().y;
            painter.ellipse({{x - head, y}, {2 * head, 2 * head}}, c.nodeFill, border);
            painter.line({x, y + 16}, {x, y + 46}, border);
            painter.line({x - 16, y + 26}, {x + 16, y + 26}, border);
            painter.line({x, y + 46}, {x - 13, y + 66}, border);
            painter.line({x, y + 46}, {x + 13, y + 66}, border);
            top = y + 72.0f;
            break;
        }
        case NodeShape::RoundedRectangle:
            painter.rect(r, c.nodeFill, border, 10.0f);
            break;
        case NodeShape::Folder:
            painter.rect(r, c.background, {c.nodeBorder, 1.2f, true});
            break;
        default:
            painter.rect(r, c.nodeFill, border);
            painter.rect({r.pos, {r.size.x, 26.0f}}, c.headerFill, border);
            separators = true;
            break;
        }
        for (std::size_t i = 0; i < content.compartments.size(); ++i) {
            if (i > 0 && separators) {
                top += i == 1 ? 0.0f : 5.0f;
                painter.line({r.min().x, top + 4}, {r.max().x, top + 4}, border);
                top += 8.0f;
            }
            for (const TextLine& line : content.compartments[i]) {
                const float width = painter.measurer().measure(line.text, line.style).x;
                const float x = line.centered ? r.center().x - width * 0.5f : r.min().x + 8.0f;
                painter.text({x, top}, line.text, c.text, line.style, line.underline);
                top += 17.0f;
            }
        }
    }

    // A stereotype such as "3/5" selects the line ends, to show all of them.
    EdgeAppearance edgeAppearance(const Project& project, const EdgeView& edge) const override {
        const Element* element = project.find(edge.element);
        if (!element)
            return {};
        if (element->stereotype.size() == 3)
            return {false, static_cast<EdgeEnd>(element->stereotype[0] - '0'),
                    static_cast<EdgeEnd>(element->stereotype[2] - '0')};
        switch (element->kind) {
        case ElementKind::Generalization: return {false, EdgeEnd::None, EdgeEnd::HollowTriangle};
        case ElementKind::InterfaceRealization: return {true, EdgeEnd::None, EdgeEnd::HollowTriangle};
        case ElementKind::Dependency: return {true, EdgeEnd::None, EdgeEnd::OpenArrow};
        case ElementKind::Message: return {false, EdgeEnd::None, EdgeEnd::FilledArrow};
        default: return {false, EdgeEnd::None, EdgeEnd::OpenArrow};
        }
    }

    std::vector<EdgeLabel> edgeLabels(const Project& project, const EdgeView& edge) const override {
        std::vector<EdgeLabel> labels;
        const Element* element = project.find(edge.element);
        if (!element)
            return labels;
        labels.push_back({LabelRole::Name, element->name});
        if (const auto* association = element->tryAs<AssociationData>()) {
            const LabelRole roles[2][2] = {{LabelRole::SourceMultiplicity, LabelRole::SourceRole},
                                           {LabelRole::TargetMultiplicity, LabelRole::TargetRole}};
            for (int i = 0; i < 2; ++i) {
                const Element* end = project.find(association->memberEnds[i]);
                if (!end)
                    continue;
                if (const auto& m = end->as<PropertyData>().multiplicity)
                    labels.push_back({roles[i][0], std::to_string(m->lower) + ".." +
                                                       (m->upper ? std::to_string(*m->upper) : "*")});
                labels.push_back({roles[i][1], end->name});
            }
        }
        return labels;
    }

    // Messages are straight lines at the height of their only bend.
    std::optional<std::vector<Vec2>> fixedRoute(const Project&, const Diagram& diagram,
                                                const EdgeView& edge) const override {
        if (kind_ != DiagramKind::Sequence)
            return std::nullopt;
        const auto source = diagram.nodes.find(edge.source);
        const auto target = diagram.nodes.find(edge.target);
        if (source == diagram.nodes.end() || target == diagram.nodes.end())
            return std::nullopt;
        const float y = edge.bends.empty() ? source->second.bounds.pos.y + 60.0f : edge.bends[0].y;
        return std::vector<Vec2>{{source->second.bounds.center().x, y}, {target->second.bounds.center().x, y}};
    }

    ViewId createNode(Transaction& tx, DiagramId diagram, const std::string& toolId, Vec2 position,
                      ViewId parent) const override {
        const bool package = toolId == "demo.package";
        const ElementId owner = tx.project().root();
        const ElementId element =
            package ? tx.create(ElementKind::Package, owner, "Package").id
                    : tx.create(ElementKind::Class, owner, "Class").id;
        return tx.addNode(diagram, element, {position, package ? Vec2{240, 160} : Vec2{120, 60}}, parent).id;
    }

    // Packages cannot be connected; a class has at most one superclass.
    bool canConnect(const Project& project, const Diagram& diagram, const EdgeRequest& request) const override {
        const auto& [toolId, source, target, from, to] = request;
        const Element* s = project.find(diagram.nodes.at(source).element);
        const Element* t = project.find(diagram.nodes.at(target).element);
        if (!s || !t || s->kind == ElementKind::Package || t->kind == ElementKind::Package)
            return false;
        if (toolId != "demo.generalization")
            return true;
        return source != target &&
               std::none_of(diagram.edges.begin(), diagram.edges.end(), [&](const auto& entry) {
                   const Element* e = project.find(entry.second.element);
                   return e && e->kind == ElementKind::Generalization && entry.second.source == source;
               });
    }

    ViewId createEdge(Transaction& tx, DiagramId diagram, const EdgeRequest& request) const override {
        const auto& [toolId, source, target, from, to] = request;
        const auto& nodes = tx.project().get(diagram).nodes;
        const ElementId s = nodes.at(source).element;
        const ElementId t = nodes.at(target).element;
        ElementId element;
        if (toolId == "demo.association") {
            element = tx.create(ElementKind::Association, tx.project().root()).id;
            AssociationData data;
            for (int i = 0; i < 2; ++i) {
                Element& end = tx.create(ElementKind::Property, element);
                end.as<PropertyData>().type = i == 0 ? s : t;
                end.as<PropertyData>().association = element;
                data.memberEnds[i] = end.id;
            }
            tx.edit(element).as<AssociationData>() = data;
        } else {
            const auto kind =
                toolId == "demo.generalization" ? ElementKind::Generalization : ElementKind::Dependency;
            Element& created = tx.create(kind, s);
            created.as<RelationshipData>() = {s, t};
            element = created.id;
        }
        return tx.addEdge(diagram, element, source, target).id;
    }

    ViewId dropElement(Transaction&, DiagramId, ElementId, Vec2) const override { return {}; }

private:
    static std::string sign(Visibility visibility) {
        return std::string(1, "+-#~"[static_cast<int>(visibility)]) + " ";
    }

    DiagramKind kind_;
};

} // namespace kuml
