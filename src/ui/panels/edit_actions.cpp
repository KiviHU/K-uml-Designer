#include "ui/panels/edit_actions.h"

#include "canvas/canvas_fonts.h"
#include "canvas/node_bounds.h"
#include "core/command/model_edits.h"
#include "i18n/translator.h"
#include "ui/panels/selecting.h"

#include <imgui.h>

#include <algorithm>
#include <iterator>

namespace kuml {

namespace {

const ImGuiTextMeasurer kMeasurer{};

// `change` gets a transaction and says whether it did anything.
template <class Change>
bool commit(AppContext& context, const char* label, Change&& change) {
    context.stack.breakMerge();
    Transaction tx(context.project);
    return change(tx) && tx.commit(context.stack, label);
}

void erase(AppContext& context, std::set<ElementId> elements, const std::set<ViewId>& views) {
    elements.erase(context.project.root());
    std::erase_if(elements, [&](ElementId id) { return !context.project.find(id); });
    if (elements.empty() && views.empty())
        return;
    commit(context, "edit.delete", [&](Transaction& tx) {
        eraseElements(tx, elements);
        if (context.project.find(context.selection.diagram))
            eraseViews(tx, context.selection.diagram, views);
        updateDiagrams(tx, context.diagramTypes, kMeasurer); // e.g. the class that lost an attribute
        return true;
    });
    context.selection.clear();
}

void deleteSelection(AppContext& context) {
    std::set<ElementId> elements;
    std::set<ViewId> orphans; // lines without an element of their own
    if (const Diagram* diagram = context.project.find(context.selection.diagram)) {
        const auto add = [&](ViewId id, ElementId element) {
            if (context.project.find(element))
                elements.insert(element);
            else
                orphans.insert(id);
        };
        for (const ViewId id : context.selection.views) {
            if (const auto node = diagram->nodes.find(id); node != diagram->nodes.end())
                add(id, node->second.element);
            else if (const auto edge = diagram->edges.find(id); edge != diagram->edges.end())
                add(id, edge->second.element);
        }
    }
    if (elements.empty() && orphans.empty())
        elements.insert(context.selection.element);
    erase(context, std::move(elements), orphans);
}

} // namespace

bool runEditCommand(AppContext& context, Command command) {
    const DiagramId id = context.selection.diagram;
    const Diagram* diagram = context.project.find(id);
    const DiagramType* type = diagram ? context.diagramTypes.find(diagram->kind) : nullptr;
    const auto change = [&](const char* label, auto&& apply) {
        if (type)
            commit(context, label, [&](Transaction& tx) {
                if (!apply(tx))
                    return false;
                type->normalize(tx, id);
                return true;
            });
    };
    switch (command) {
    case Command::Undo: context.stack.undo(context.project); return true;
    case Command::Redo: context.stack.redo(context.project); return true;
    case Command::Delete: deleteSelection(context); return true;
    case Command::RemoveView:
        if (diagram)
            commit(context, "query.edit.remove_view", [&](Transaction& tx) {
                eraseViews(tx, id, context.selection.views);
                updateDiagrams(tx, context.diagramTypes, kMeasurer);
                return true;
            });
        context.selection.clear();
        return true;
    case Command::FitToContent:
        change("canvas.edit.fit", [&](Transaction& tx) {
            std::vector<ViewId> nodes;
            std::ranges::copy_if(context.selection.views, std::back_inserter(nodes),
                                 [&](ViewId view) { return diagram->nodes.contains(view); });
            return fitNodes(tx, id, *type, kMeasurer, nodes);
        });
        return true;
    case Command::Arrange:
        change("canvas.edit.arrange", [&](Transaction& tx) { return arrangeNodes(tx, id, *type, kMeasurer); });
        context.canvases[id].zoomToFit();
        return true;
    case Command::ZoomToFit: context.canvases[id].zoomToFit(); return true;
    default: return false;
    }
}

void createDiagram(AppContext& context, DiagramKind kind, ElementId place) {
    const auto taken = [&](const std::string& name) {
        return std::ranges::any_of(context.project.diagrams(), [&](const auto& d) { return d.second.name == name; });
    };
    const std::string base = typeName(kind);
    std::string name = base;
    for (int i = 2; taken(name); ++i)
        name = base + " " + std::to_string(i);
    if (!context.project.find(place))
        place = context.project.root();
    DiagramId created;
    commit(context, "app.edit.create_diagram", [&](Transaction& tx) {
        created = createDiagramFor(tx, kind, place, name);
        return true;
    });
    selectDiagram(context, created);
}

void deleteDiagram(AppContext& context, DiagramId diagram) {
    commit(context, "edit.delete", [&](Transaction& tx) {
        tx.erase(diagram);
        return true;
    });
}

void deleteElement(AppContext& context, ElementId element) { erase(context, {element}, {}); }

std::optional<DiagramKind> diagramKindMenu() {
    std::optional<DiagramKind> chosen;
    for (const DiagramKind kind : {DiagramKind::Class, DiagramKind::UseCase, DiagramKind::StateMachine,
                                   DiagramKind::Activity, DiagramKind::Sequence})
        if (ImGui::MenuItem(typeName(kind).c_str()))
            chosen = kind;
    return chosen;
}

} // namespace kuml
