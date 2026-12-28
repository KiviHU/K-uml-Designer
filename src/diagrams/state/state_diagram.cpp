#include "diagrams/state/state_diagram.h"

#include "canvas/node_bounds.h"
#include "canvas/node_edit.h"
#include "core/command/model_edits.h"
#include "core/query/query.h"
#include "diagrams/state/region_views.h"
#include "diagrams/state/state_model.h"
#include "diagrams/state/symbols.h"
#include "i18n/translator.h"
#include "layout/layout.h"

#include <algorithm>
#include <array>
#include <optional>
#include <set>

namespace kuml {

using namespace state;

namespace {

constexpr const char* kTransitionTool = "state.transition";
constexpr const char* kRegionTool = "state.region";

struct NodeTool {
    const char* id;
    const char* labelKey;
    ElementKind element;
    PseudostateKind pseudostate = PseudostateKind::Initial;
    const char* nameKey = nullptr; // of the default name; others start unnamed
};

constexpr std::array kNodeTools{
    NodeTool{"state.state", "element.State", ElementKind::State, {}, "element.State"},
    NodeTool{kRegionTool, "element.Region", ElementKind::Region},
    NodeTool{"state.final", "element.FinalState", ElementKind::FinalState},
    NodeTool{"state.initial", "diagram_state.initial", ElementKind::Pseudostate, PseudostateKind::Initial},
    NodeTool{"state.choice", "diagram_state.choice", ElementKind::Pseudostate, PseudostateKind::Choice},
    NodeTool{"state.junction", "diagram_state.junction", ElementKind::Pseudostate, PseudostateKind::Junction},
    NodeTool{"state.fork", "diagram_state.fork", ElementKind::Pseudostate, PseudostateKind::Fork},
    NodeTool{"state.join", "diagram_state.join", ElementKind::Pseudostate, PseudostateKind::Join},
    NodeTool{"state.shallow_history", "diagram_state.shallow_history", ElementKind::Pseudostate,
             PseudostateKind::ShallowHistory},
    NodeTool{"state.deep_history", "diagram_state.deep_history", ElementKind::Pseudostate,
             PseudostateKind::DeepHistory},
    NodeTool{"state.entry_point", "diagram_state.entry_point", ElementKind::Pseudostate,
             PseudostateKind::EntryPoint, "diagram_state.entry_name"},
    NodeTool{"state.exit_point", "diagram_state.exit_point", ElementKind::Pseudostate,
             PseudostateKind::ExitPoint, "diagram_state.exit_name"},
    NodeTool{"state.terminate", "diagram_state.terminate", ElementKind::Pseudostate, PseudostateKind::Terminate},
};

const NodeView* findNode(const Diagram& diagram, ViewId id) {
    const auto it = diagram.nodes.find(id);
    return it == diagram.nodes.end() ? nullptr : &it->second;
}

const TransitionData* transitionOf(const Project& project, ElementId id) {
    const Element* element = project.find(id);
    return element ? element->tryAs<TransitionData>() : nullptr;
}

// Nearly on the border, where 14.2.4.6 wants entry and exit points, but inside:
// a container grows until it encloses its child nodes with this distance.
Vec2 besideBorder(const Rect& state, float header, Vec2 position, Vec2 size) {
    const Vec2 low{state.min().x + kContainerPadding, state.min().y + header + kContainerPadding};
    const Vec2 high = state.max() - size - Vec2{kContainerPadding, kContainerPadding};
    const auto inside = [](float v, float from, float to) { return std::max(from, std::min(v, to)); };
    const Vec2 at{inside(position.x, low.x, high.x), inside(position.y, low.y, high.y)};
    const float left = position.x - state.min().x;
    const float right = state.max().x - position.x;
    const float bottom = state.max().y - position.y;
    if (bottom < std::min(left, right))
        return {at.x, std::max(low.y, high.y)};
    return {left <= right ? low.x : std::max(low.x, high.x), at.y};
}

// Shows the transitions of `vertices` whose ends are both visible.
void addMissingEdges(Transaction& tx, DiagramId id, const std::set<ElementId>& vertices) {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    std::set<ElementId> shown;
    for (const auto& [view, edge] : diagram.edges)
        shown.insert(edge.element);
    for (const auto& [transition, element] : project.elements()) {
        const auto* t = element.tryAs<TransitionData>();
        if (!t || t->kind == TransitionKind::Internal || shown.contains(transition) ||
            !(vertices.contains(t->source) || vertices.contains(t->target)))
            continue;
        const ViewId source = findView(diagram, t->source);
        const ViewId target = findView(diagram, t->target);
        if (source && target)
            tx.addEdge(id, transition, source, target);
    }
}

} // namespace

std::vector<Tool> StateDiagramType::tools() const {
    std::vector<Tool> tools;
    for (const NodeTool& tool : kNodeTools)
        tools.push_back({tool.id, tool.labelKey, false});
    tools.push_back({kTransitionTool, "element.Transition", true});
    return tools;
}

// --- Appearance ----------------------------------------------------------------

NodeContent StateDiagramType::describe(const Project& project, const NodeView& node) const {
    return describeNode(project, node);
}

void StateDiagramType::drawNode(Painter& painter, const Project& project, const Diagram& diagram,
                                const NodeView& node) const {
    state::drawNode(painter, project, diagram, node);
}

EdgeAppearance StateDiagramType::edgeAppearance(const Project&, const EdgeView&) const {
    return {false, EdgeEnd::None, EdgeEnd::OpenArrow};
}

std::vector<EdgeLabel> StateDiagramType::edgeLabels(const Project& project, const EdgeView& edge) const {
    const TransitionData* t = transitionOf(project, edge.element);
    if (!t)
        return {};
    std::string text = toUmlText(project, edge.element);
    // toUmlText() writes "trigger [guard] / effect". The guard is searched from
    // the end, because a trigger may contain brackets as well.
    const std::string guard = '[' + t->guard + ']';
    const std::string effect = t->effect.empty() ? std::string() : "/ " + t->effect;
    const std::string tail = effect.empty() ? guard : guard + ' ' + effect;
    if (t->guard.empty() || !text.ends_with(tail))
        return {{LabelRole::Name, std::move(text)}};
    text.erase(text.size() - tail.size()); // leaves "trigger " or nothing
    text += effect;
    if (text.ends_with(' '))
        text.pop_back();
    return {{LabelRole::Name, std::move(text)}, {LabelRole::Guard, guard}};
}

// --- Nodes -----------------------------------------------------------------------

ViewId StateDiagramType::createNode(Transaction& tx, DiagramId id, const std::string& toolId, Vec2 position,
                                    ViewId parent) const {
    const auto tool = std::find_if(kNodeTools.begin(), kNodeTools.end(),
                                   [&](const NodeTool& t) { return toolId == t.id; });
    if (tool == kNodeTools.end())
        return {};
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    syncViews(tx, id, *this);

    if (tool->element == ElementKind::Region) {
        const Place place = placeAt(tx, id, parent, position, true); // the state itself
        return place.owner ? findView(diagram, addRegion(tx, id, *this, place.owner)) : ViewId{};
    }

    const bool connectionPoint = tool->pseudostate == PseudostateKind::EntryPoint ||
                                 tool->pseudostate == PseudostateKind::ExitPoint;
    const Place place = placeAt(tx, id, parent, position, connectionPoint);
    if (!place.owner)
        return {};
    std::string name = tool->nameKey ? freeName(project, diagram.context, tr(tool->nameKey)) : std::string();
    Element& element = tx.create(tool->element, place.owner, std::move(name));
    if (tool->element == ElementKind::Pseudostate)
        element.as<PseudostateData>().kind = tool->pseudostate;
    const ViewId view = tx.addNode(id, element.id, {position, {}}, place.view).id;
    NodeView& node = tx.edit(id).nodes.at(view);
    node.bounds.size = describe(project, node).minSize;
    if (const NodeView* outer = findNode(diagram, place.view); outer && connectionPoint) {
        // Without the texts, whose height needs a measurer. encloseNode() leaves room for them.
        node.bounds.pos = besideBorder(outer->bounds, 0.0f, position, node.bounds.size);
    }
    encloseNode(tx, id, *this, view);
    return view;
}

bool StateDiagramType::reparent(Transaction& tx, DiagramId id, ViewId view, ViewId parent) const {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const NodeView* node = findNode(diagram, view);
    const Element* element = node ? project.find(node->element) : nullptr;
    if (!isVertex(element))
        return false; // a region stays in its state
    const NodeView* outer = findNode(diagram, parent);
    if (outer && (outer->element == element->id || isInside(project, outer->element, element->id)))
        return false;
    const bool connectionPoint = isConnectionPoint(element);
    if (connectionPoint)
        // Just outside the border is still at the border (14.2.4.4.1).
        if (const NodeView* old = findNode(diagram, node->parent);
            old && grow(old->bounds, kContainerPadding).intersects(node->bounds))
            return false;

    const Place place = placeAt(tx, id, parent, node->bounds.center(), connectionPoint);
    if (!place.owner || place.owner == element->owner)
        return false;
    const ElementId moved = element->id;
    tx.move(moved, place.owner);
    tx.edit(id).nodes.at(view).parent = place.view;

    std::vector<ElementId> attached;
    for (const auto& [other, candidate] : project.elements())
        if (const auto* t = candidate.tryAs<TransitionData>())
            for (const ElementId end : {t->source, t->target})
                if (end == moved || isInside(project, end, moved)) {
                    attached.push_back(other);
                    break;
                }
    for (const ElementId transition : attached)
        adaptTransition(tx, transition);
    syncViews(tx, id, *this);
    encloseNode(tx, id, *this, view);
    return true;
}

void StateDiagramType::normalize(Transaction& tx, DiagramId id) const {
    if (!tx.project().find(id))
        return;
    syncViews(tx, id, *this);
    separateRegions(tx, id, *this);
}

// --- Transitions ------------------------------------------------------------------

bool StateDiagramType::canConnect(const Project& project, const Diagram& diagram, const EdgeRequest& request) const {
    using P = PseudostateKind;
    const NodeView* from = findNode(diagram, request.source);
    const NodeView* to = findNode(diagram, request.target);
    if (request.toolId != kTransitionTool || !from || !to)
        return false;
    const Element* source = project.find(from->element);
    const Element* target = project.find(to->element);
    if (!isVertex(source) || !isVertex(target))
        return false;
    const ElementId machine = machineOf(project, source->id);
    if (!machine || machine != machineOf(project, target->id)) // 14.5.11.8, transition_vertices
        return false;
    const auto ofMachine = [&](const Element* e) { return e->owner == machine; };

    if (source->kind == ElementKind::FinalState || isPseudostate(source, P::Terminate) ||
        isPseudostate(target, P::Initial))
        return false;
    // The outside of the state machine is not on its own diagram.
    if ((isPseudostate(source, P::ExitPoint) && ofMachine(source)) ||
        (isPseudostate(target, P::EntryPoint) && ofMachine(target)))
        return false;
    // Compound transitions have no cycles (14.2.3.8.4).
    if (source == target && source->kind != ElementKind::State)
        return false;
    if (areOrthogonal(project, source->id, target->id))
        return false;
    // Leads from an entry point into its state (14.2.3.7).
    if (isPseudostate(source, P::EntryPoint) && !isInside(project, target->id, source->owner))
        return false;
    // Fork and join segments end at states (14.5.11.8).
    const auto isState = [](const Element* e) { return e->kind != ElementKind::Pseudostate; };
    if ((isPseudostate(source, P::Fork) && !isState(target)) || (isPseudostate(target, P::Join) && !isState(source)))
        return false;

    // 14.5.6.7
    const bool single = isPseudostate(source, P::Initial) || isPseudostate(source, P::ShallowHistory) ||
                        isPseudostate(source, P::DeepHistory) || isPseudostate(source, P::Join);
    if (single && !outgoing(project, source->id).empty())
        return false;
    if (isPseudostate(target, P::Fork) && !incoming(project, target->id).empty())
        return false;
    if (isPseudostate(source, P::Fork))
        for (const ElementId other : outgoing(project, source->id))
            if (!areOrthogonal(project, transitionOf(project, other)->target, target->id))
                return false;
    if (isPseudostate(target, P::Join))
        for (const ElementId other : incoming(project, target->id))
            if (!areOrthogonal(project, transitionOf(project, other)->source, source->id))
                return false;
    return true;
}

ViewId StateDiagramType::createEdge(Transaction& tx, DiagramId id, const EdgeRequest& request) const {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    if (!canConnect(project, diagram, request))
        return {};
    const ElementId source = diagram.nodes.at(request.source).element;
    const ElementId target = diagram.nodes.at(request.target).element;
    const ElementId region = commonRegion(project, source, target);
    if (!region)
        return {};
    Element& element = tx.create(ElementKind::Transition, region);
    auto& data = element.as<TransitionData>();
    data.source = source;
    data.target = target;
    // Such a line starts at the inner side of the border: figure 14.34.
    data.kind = canBeLocal(project, source, target) ? TransitionKind::Local : TransitionKind::External;
    return tx.addEdge(id, element.id, request.source, request.target).id;
}

bool StateDiagramType::reconnect(Transaction& tx, DiagramId id, ViewId edge, EdgeSide side, ViewId node) const {
    if (!DiagramType::reconnect(tx, id, edge, side, node))
        return false;
    adaptTransition(tx, tx.project().get(id).edges.at(edge).element);
    return true;
}

// --- Elements from the Model Explorer --------------------------------------------------

ViewId StateDiagramType::showVertex(Transaction& tx, DiagramId id, ElementId elementId, Vec2 position) const {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    if (const ViewId existing = findView(diagram, elementId))
        return existing;

    // The states around it have to be there, or it would seem to be outside.
    ElementId outer;
    for (const Element* e = project.find(project.get(elementId).owner); e && e->id != diagram.context;
         e = project.find(e->owner))
        if (e->kind == ElementKind::State) {
            outer = e->id;
            break;
        }
    const bool outerShown = !outer || findView(diagram, outer);
    if (!outerShown)
        showVertex(tx, id, outer, position - Vec2{kContainerPadding, 4 * kContainerPadding});

    const ViewId view = tx.addNode(id, elementId, {position, {}}).id;
    NodeView& node = tx.edit(id).nodes.at(view);
    node.bounds.size = describe(project, node).minSize;
    syncViews(tx, id, *this);
    if (const NodeView* container = findNode(diagram, node.parent);
        container && outerShown && !container->bounds.contains(position))
        // Dropped somewhere else: below the other contents.
        tx.edit(id).nodes.at(view).bounds.pos = {container->bounds.pos.x + kContainerPadding,
                                                 container->bounds.max().y};
    encloseNode(tx, id, *this, view);
    addMissingEdges(tx, id, {elementId});
    return view;
}

ViewId StateDiagramType::dropElement(Transaction& tx, DiagramId id, ElementId elementId, Vec2 position) const {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const Element* element = project.find(elementId);
    const Element* machine = project.find(diagram.context);
    if (!element || !machine || machine->kind != ElementKind::StateMachine)
        return {};

    if (isVertex(element))
        return machineOf(project, elementId) == machine->id ? showVertex(tx, id, elementId, position) : ViewId{};

    if (const auto* t = element->tryAs<TransitionData>()) {
        for (const auto& [view, edge] : diagram.edges)
            if (edge.element == elementId)
                return view;
        const ViewId source = findView(diagram, t->source);
        const ViewId target = findView(diagram, t->target);
        if (t->kind == TransitionKind::Internal || !source || !target)
            return {};
        return tx.addEdge(id, elementId, source, target).id;
    }

    // A state machine that contains this one would never end.
    if (element->kind != ElementKind::StateMachine || usesMachine(project, elementId, machine->id))
        return {};
    ViewId container;
    for (const ViewId view : drawingOrder(diagram)) { // the innermost comes last
        const NodeView& node = diagram.nodes.at(view);
        if (node.bounds.contains(position) && describe(project, node).isContainer)
            container = view;
    }
    const ViewId view = createNode(tx, id, "state.state", position, container);
    if (view)
        tx.edit(diagram.nodes.at(view).element).as<StateData>().submachine = elementId;
    return view;
}

// --- Context menu ------------------------------------------------------------------------

std::vector<MenuAction> StateDiagramType::transitionActions(const Project& project, const Diagram& diagram,
                                                            const EdgeView& edge) const {
    const TransitionData* t = transitionOf(project, edge.element);
    if (!t || !isVertex(project.find(t->source)) || !isVertex(project.find(t->target)))
        return {};
    const DiagramId id = diagram.id;
    const ViewId view = edge.id;
    const ElementId transition = edge.element;
    const Element* source = project.find(t->source);
    const bool local = canBeLocal(project, t->source, t->target);

    const auto setKind = [id, view, transition](Transaction& tx, TransitionKind kind) {
        if (tx.project().get(transition).as<TransitionData>().kind == kind)
            return false;
        tx.edit(transition).as<TransitionData>().kind = kind;
        // The part next to the source lies outside of an external transition and
        // inside of a local one (14.2.4.9).
        const Diagram& current = tx.project().get(id);
        const EdgeView& line = current.edges.at(view);
        const NodeView* from = findNode(current, line.source);
        const NodeView* to = findNode(current, line.target);
        if (from && to && from != to && from->bounds.contains(to->bounds.center())) {
            std::vector<Vec2> bends;
            if (kind == TransitionKind::External) {
                const float x = from->bounds.max().x + 2 * kContainerPadding;
                bends = {{x, from->bounds.min().y + kContainerPadding}, {x, to->bounds.center().y}};
            }
            tx.edit(id).edges.at(view).bends = std::move(bends);
        }
        return true;
    };
    MenuAction external{"diagram_state.menu.external",
                        [setKind](Transaction& tx) { return setKind(tx, TransitionKind::External); },
                        !isPseudostate(source, PseudostateKind::EntryPoint), t->kind == TransitionKind::External};
    MenuAction inner{"diagram_state.menu.local",
                     [setKind](Transaction& tx) { return setKind(tx, TransitionKind::Local); }, local,
                     t->kind == TransitionKind::Local};
    MenuAction internal{"diagram_state.menu.internal",
                        [transition](Transaction& tx) {
                            tx.edit(transition).as<TransitionData>().kind = TransitionKind::Internal;
                            // Shown as text in the state, on every diagram (14.2.4.9).
                            std::vector<std::pair<DiagramId, ViewId>> lines;
                            for (const auto& [other, d] : tx.project().diagrams())
                                for (const auto& [line, e] : d.edges)
                                    if (e.element == transition)
                                        lines.emplace_back(other, line);
                            for (const auto& [other, line] : lines)
                                tx.edit(other).edges.erase(line);
                            return true;
                        },
                        t->source == t->target && source->kind == ElementKind::State,
                        t->kind == TransitionKind::Internal};
    return {std::move(external), std::move(inner), std::move(internal)};
}

std::vector<MenuAction> StateDiagramType::menuActions(const Project& project, const Diagram& diagram,
                                                      ViewId view) const {
    if (const auto edge = diagram.edges.find(view); edge != diagram.edges.end())
        return transitionActions(project, diagram, edge->second);
    const NodeView* node = findNode(diagram, view);
    const Element* element = node ? project.find(node->element) : nullptr;
    if (!element)
        return {};
    const DiagramId id = diagram.id;
    const ElementId elementId = element->id;
    const auto addTo = [this, id](ElementId owner) {
        return [this, id, owner](Transaction& tx) { return static_cast<bool>(addRegion(tx, id, *this, owner)); };
    };
    const auto remove = [this, id](std::vector<ElementId> regions) {
        return [this, id, regions = std::move(regions)](Transaction& tx) {
            eraseElements(tx, {regions.begin(), regions.end()});
            syncViews(tx, id, *this);
            return !regions.empty();
        };
    };

    if (element->kind == ElementKind::Region) {
        const std::vector<ElementId> removable = removableRegions(project, element->owner);
        const bool empty = std::find(removable.begin(), removable.end(), elementId) != removable.end();
        return {{"diagram_state.menu.add_region", addTo(element->owner)},
                {"diagram_state.menu.remove_region", remove({elementId}), empty}};
    }
    if (element->kind == ElementKind::State) {
        std::vector<ElementId> removable = removableRegions(project, elementId);
        const bool any = !removable.empty();
        std::vector<MenuAction> actions{
            {"diagram_state.menu.add_region", addTo(elementId), canHaveRegions(element)},
            {"diagram_state.menu.remove_empty_regions", remove(std::move(removable)), any}};
        if (const auto* data = element->tryAs<StateData>(); data && data->submachine)
            actions.push_back({"diagram_state.menu.detach_submachine", [elementId](Transaction& tx) {
                                   tx.edit(elementId).as<StateData>().submachine = {};
                                   return true;
                               }});
        if (const std::vector<ElementId> internal = internalTransitions(project, *element); !internal.empty())
            actions.push_back({"diagram_state.menu.show_internal", [id, view, internal](Transaction& tx) {
                                   for (const ElementId transition : internal) {
                                       tx.edit(transition).as<TransitionData>().kind = TransitionKind::External;
                                       tx.addEdge(id, transition, view, view);
                                   }
                                   return true;
                               }});
        return actions;
    }
    if (isPseudostate(element, PseudostateKind::Fork) || isPseudostate(element, PseudostateKind::Join))
        return {{"diagram_state.menu.rotate", [this, id, view](Transaction& tx) {
                     const Rect old = tx.project().get(id).nodes.at(view).bounds;
                     const Vec2 size{old.size.y, old.size.x};
                     return setNodeBounds(tx, id, *this, {{view, {old.center() - size * 0.5f, size}}});
                 }}};
    return {};
}

} // namespace kuml
