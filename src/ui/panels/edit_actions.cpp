#include "ui/panels/edit_actions.h"

#include "canvas/canvas_fonts.h"
#include "canvas/node_bounds.h"
#include "core/command/model_edits.h"
#include "i18n/translator.h"
#include "ui/panels/selecting.h"
#include "ui/theme/icons.h"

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

// Takes the annotation away that a line without an element stands for: between a
// comment and what it comments on. Lines for it on other diagrams go too.
void eraseAnnotations(Transaction& tx, DiagramId diagram, const std::set<ViewId>& lines) {
    const Project& project = tx.project();
    std::vector<std::pair<ElementId, ElementId>> pairs; // comment, annotated
    if (const Diagram* shown = project.find(diagram))
        for (const ViewId line : lines) {
            const auto edge = shown->edges.find(line);
            if (edge == shown->edges.end() || edge->second.element)
                continue;
            const auto source = shown->nodes.find(edge->second.source);
            const auto target = shown->nodes.find(edge->second.target);
            if (source != shown->nodes.end() && target != shown->nodes.end()) {
                pairs.emplace_back(source->second.element, target->second.element);
                pairs.emplace_back(target->second.element, source->second.element);
            }
        }
    for (const auto& [comment, annotated] : pairs) {
        const Element* element = project.find(comment);
        const auto* data = element ? element->tryAs<CommentData>() : nullptr;
        if (!data || std::ranges::find(data->annotatedElements, annotated) == data->annotatedElements.end())
            continue;
        std::erase(tx.edit(comment).as<CommentData>().annotatedElements, annotated);
        std::vector<std::pair<DiagramId, std::set<ViewId>>> stale;
        for (const auto& [id, other] : project.diagrams()) {
            const auto shows = [&](ViewId node, ElementId of) {
                const auto found = other.nodes.find(node);
                return found != other.nodes.end() && found->second.element == of;
            };
            std::set<ViewId> views;
            for (const auto& [view, edge] : other.edges)
                if (!edge.element && ((shows(edge.source, comment) && shows(edge.target, annotated)) ||
                                      (shows(edge.source, annotated) && shows(edge.target, comment))))
                    views.insert(view);
            if (!views.empty())
                stale.emplace_back(id, std::move(views));
        }
        for (const auto& [id, views] : stale)
            eraseViews(tx, id, views);
    }
}

// Deletes at once, or asks first if that has effects elsewhere.
void erase(AppContext& context, std::set<ElementId> elements, std::set<ViewId> lines) {
    elements.erase(context.project.root());
    std::erase_if(elements, [&](ElementId id) { return !context.project.find(id); });
    if (elements.empty() && lines.empty())
        return;
    Deletion deletion{std::move(elements), std::move(lines), context.selection.diagram};
    if (deletionEffects(context.project, deletion.elements, deletion.diagram).empty())
        eraseNow(context, deletion);
    else
        askBeforeDeleting(context, std::move(deletion));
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
    erase(context, std::move(elements), std::move(orphans));
}

} // namespace

void eraseNow(AppContext& context, const Deletion& deletion) {
    commit(context, "edit.delete", [&](Transaction& tx) {
        eraseAnnotations(tx, deletion.diagram, deletion.lines);
        eraseElements(tx, deletion.elements);
        if (context.project.find(deletion.diagram))
            eraseViews(tx, deletion.diagram, deletion.lines);
        updateDiagrams(tx, context.diagramTypes, kMeasurer); // e.g. the class that lost an attribute
        return true;
    });
    context.selection.clear();
}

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
    case Command::Back: goBack(context); return true;
    case Command::Forward: goForward(context); return true;
    case Command::Validate: context.validateNow = true; return true;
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
    // A behavior made for a use case is linked to it (PLAN.md 3.1).
    const Element* useCase = context.project.find(place);
    if (useCase && (useCase->kind != ElementKind::UseCase || kind == DiagramKind::Class ||
                    kind == DiagramKind::UseCase))
        useCase = nullptr;
    const ElementId specifies = useCase ? useCase->id : ElementId{};
    if (useCase)
        for (const ElementId subject : useCase->as<UseCaseData>().subjects) {
            const Element* owner = context.project.find(subject);
            if (owner && owner->kind == ElementKind::Class) {
                place = subject;
                break;
            }
        }
    DiagramId created;
    commit(context, "app.edit.create_diagram", [&](Transaction& tx) {
        created = createDiagramFor(tx, kind, place, name);
        if (specifies)
            tx.edit(tx.project().get(created).context).as<BehaviorData>().specifies = specifies;
        return true;
    });
    selectDiagram(context, created);
}

void createPackage(AppContext& context, ElementId place) {
    const Project& project = context.project;
    const Element* owner = project.find(place);
    while (owner && owner->kind != ElementKind::Package)
        owner = project.find(owner->owner);
    const ElementId package = owner ? owner->id : project.root();
    ElementId created;
    commit(context, "app.edit.create_package", [&](Transaction& tx) {
        created = tx.create(ElementKind::Package, package,
                            freeChildName(project, package, typeName(ElementKind::Package))).id;
        return true;
    });
    selectElement(context, created);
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
        if (iconMenuItem(iconFor(kind), typeName(kind)))
            chosen = kind;
    return chosen;
}

} // namespace kuml
