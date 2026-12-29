#include "ui/panels/selecting.h"

#include "i18n/translator.h"
#include "ui/panels/navigation.h"

#include <set>
#include <type_traits>
#include <utility>

namespace kuml {

namespace {

std::set<ViewId> viewsOf(const Diagram& diagram, ElementId element) {
    std::set<ViewId> views;
    for (const auto& [id, node] : diagram.nodes)
        if (node.element == element)
            views.insert(id);
    for (const auto& [id, edge] : diagram.edges)
        if (edge.element == element)
            views.insert(id);
    return views;
}

// The elements that a relationship connects; empty ids for other elements.
std::pair<ElementId, ElementId> ends(const Project& project, const Element& element) {
    return std::visit(
        [&](const auto& data) -> std::pair<ElementId, ElementId> {
            using T = std::decay_t<decltype(data)>;
            if constexpr (std::is_same_v<T, RelationshipData> || std::is_same_v<T, ExtendData> ||
                          std::is_same_v<T, TransitionData> || std::is_same_v<T, ActivityEdgeData>) {
                return {data.source, data.target};
            } else if constexpr (std::is_same_v<T, AssociationData>) {
                const auto type = [&](ElementId end) {
                    const Element* property = project.find(end);
                    const PropertyData* p = property ? property->tryAs<PropertyData>() : nullptr;
                    return p ? p->type : ElementId{};
                };
                return {type(data.memberEnds[0]), type(data.memberEnds[1])};
            } else {
                return {};
            }
        },
        element.data);
}

} // namespace

void selectElement(AppContext& context, ElementId element) {
    context.selection.clear();
    if (!context.project.find(element))
        return;
    context.selection.element = element;
    if (const Diagram* diagram = context.project.find(context.selection.diagram))
        context.selection.views = viewsOf(*diagram, element);
}

void revealElement(AppContext& context, ElementId element) {
    const Project& project = context.project;
    const Diagram* active = project.find(context.selection.diagram);
    for (const Element* e = project.find(element); e; e = project.find(e->owner)) {
        if (active && !viewsOf(*active, e->id).empty())
            break;
        const Diagram* found = nullptr;
        for (const auto& [id, diagram] : project.diagrams()) {
            if (!viewsOf(diagram, e->id).empty()) {
                found = &diagram;
                break;
            }
        }
        if (found) {
            selectDiagram(context, found->id);
            break;
        }
    }
    selectElement(context, element);
    if (!context.selection.views.empty())
        context.canvases[context.selection.diagram].reveal(context.selection.views);
}

void selectDiagram(AppContext& context, DiagramId diagram) {
    recordVisit(context, diagram);
    context.selection.clear();
    context.selection.diagram = diagram;
}

std::string displayName(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    if (!element || !element->name.empty())
        return element ? element->name : std::string();
    const auto [source, target] = ends(project, *element);
    const Element* from = project.find(source);
    const Element* to = project.find(target);
    if (!from || !to)
        return {};
    const auto label = [](const Element& e) { return e.name.empty() ? typeName(e.kind) : e.name; };
    return label(*from) + " -> " + label(*to);
}

std::string typeName(ElementKind kind) { return tr(std::string("element.") + kindName(kind)); }

std::string typeName(DiagramKind kind) {
    switch (kind) {
    case DiagramKind::Class: return tr("diagram.kind.Class");
    case DiagramKind::UseCase: return tr("diagram.kind.UseCase");
    case DiagramKind::StateMachine: return tr("diagram.kind.StateMachine");
    case DiagramKind::Activity: return tr("diagram.kind.Activity");
    case DiagramKind::Sequence: return tr("diagram.kind.Sequence");
    }
    return {};
}

} // namespace kuml
