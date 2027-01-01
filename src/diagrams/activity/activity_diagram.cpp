#include "diagrams/activity/activity_diagram.h"

#include "canvas/node_bounds.h"
#include "canvas/node_edit.h"
#include "core/command/model_edits.h"
#include "core/query/query.h"
#include "core/query/uml_text.h"
#include "diagrams/activity/activity_model.h"
#include "diagrams/activity/lanes.h"
#include "diagrams/activity/symbols.h"
#include "i18n/translator.h"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <tuple>

namespace kuml {

using namespace activity;

namespace {

using K = ElementKind;

struct ToolEntry {
    const char* id;
    const char* labelKey;
    ElementKind element;
    bool named = false; // starts with a default name; control nodes usually have none
};

constexpr std::array kNodeTools{
    ToolEntry{"activity.action", "element.Action", K::Action, true},
    ToolEntry{"activity.call", "element.CallOperationAction", K::CallOperationAction, true},
    ToolEntry{"activity.object", "element.ObjectNode", K::ObjectNode, true},
    ToolEntry{"activity.parameter", "element.ActivityParameterNode", K::ActivityParameterNode, true},
    ToolEntry{"activity.initial", "element.InitialNode", K::InitialNode},
    ToolEntry{"activity.final", "element.ActivityFinalNode", K::ActivityFinalNode},
    ToolEntry{"activity.flow_final", "element.FlowFinalNode", K::FlowFinalNode},
    ToolEntry{"activity.decision", "element.DecisionNode", K::DecisionNode},
    ToolEntry{"activity.merge", "element.MergeNode", K::MergeNode},
    ToolEntry{"activity.fork", "element.ForkNode", K::ForkNode},
    ToolEntry{"activity.join", "element.JoinNode", K::JoinNode},
    ToolEntry{"activity.partition", "element.ActivityPartition", K::ActivityPartition, true},
};
constexpr std::array kEdgeTools{
    ToolEntry{"activity.control_flow", "element.ControlFlow", K::ControlFlow},
    ToolEntry{"activity.object_flow", "element.ObjectFlow", K::ObjectFlow},
};

template <class Tools> const ToolEntry* findTool(const Tools& tools, const std::string& id) {
    for (const ToolEntry& tool : tools)
        if (id == tool.id)
            return &tool;
    return nullptr;
}

const NodeView* findNode(const Diagram& diagram, ViewId id) {
    const auto it = diagram.nodes.find(id);
    return it == diagram.nodes.end() ? nullptr : &it->second;
}

bool showsActivity(const Project& project, const Diagram& diagram) {
    const Element* activity = project.find(diagram.context);
    return activity && activity->kind == K::Activity;
}

std::optional<ElementKind> requestedKind(const Project& project, const Diagram& diagram, const EdgeRequest& request) {
    const ToolEntry* tool = findTool(kEdgeTools, request.toolId);
    const NodeView* source = findNode(diagram, request.source);
    const NodeView* target = findNode(diagram, request.target);
    if (!tool || !source || !target)
        return std::nullopt;
    return flowKind(project, tool->element, source->element, target->element);
}

struct MissingFlow {
    ElementId element;
    ViewId source, target;
};

// The flows between this node and the others that the diagram does not show.
std::vector<MissingFlow> missingFlows(const Project& project, const Diagram& diagram, ViewId node) {
    const NodeView* view = findNode(diagram, node);
    if (!view || !isActivityNode(project.find(view->element)))
        return {};
    std::set<ElementId> shown;
    for (const auto& [id, edge] : diagram.edges)
        shown.insert(edge.element);
    const auto viewOf = [&](ElementId id) { return id == view->element ? node : findView(diagram, id); };
    std::vector<MissingFlow> result;
    for (const auto& [id, element] : project.elements()) {
        const auto* flow = element.tryAs<ActivityEdgeData>();
        if (!flow || shown.contains(id) || (flow->source != view->element && flow->target != view->element))
            continue;
        const ViewId source = viewOf(flow->source);
        const ViewId target = viewOf(flow->target);
        if (source && target)
            result.push_back({id, source, target});
    }
    return result;
}

bool showMissingFlows(Transaction& tx, DiagramId id, ViewId node) {
    const std::vector<MissingFlow> flows = missingFlows(tx.project(), tx.project().get(id), node);
    for (const MissingFlow& flow : flows)
        tx.addEdge(id, flow.element, flow.source, flow.target);
    return !flows.empty();
}

bool canBeRepresented(const Element* element) {
    return element && (element->kind == K::Class || element->kind == K::Interface || element->kind == K::Actor);
}

// A name the user has given stays; one of ours would only repeat the kind.
void represent(Transaction& tx, ElementId partition, ElementId represented) {
    Element& element = tx.edit(partition);
    element.as<PartitionData>().represents = represented;
    if (represented && isDefaultName(element.name, "element.ActivityPartition"))
        element.name.clear();
    else if (!represented && element.name.empty())
        element.name = freeChildName(tx.project(), element.owner, tr("element.ActivityPartition"));
}

void callOperation(Transaction& tx, ElementId action, ElementId operation) {
    Element& element = tx.edit(action);
    element.as<ActionData>().operation = operation;
    if (isDefaultName(element.name, "element.CallOperationAction"))
        element.name.clear(); // now the name of the operation is shown (16.3.4.2)
}

ElementId createParameter(Transaction& tx, ElementId activity, ElementId node) {
    Element& parameter = tx.create(K::Parameter, activity, tx.project().get(node).name);
    parameter.as<ParameterData>().type = tx.project().get(node).as<ObjectNodeData>().type;
    const ElementId id = parameter.id;
    tx.edit(node).as<ObjectNodeData>().parameter = id;
    return id;
}

} // namespace

std::vector<Tool> ActivityDiagramType::tools() const {
    std::vector<Tool> tools;
    for (const ToolEntry& tool : kNodeTools)
        tools.push_back({tool.id, tool.labelKey, false});
    for (const ToolEntry& tool : kEdgeTools)
        tools.push_back({tool.id, tool.labelKey, true});
    return tools;
}

// --- Appearance ----------------------------------------------------------------

NodeContent ActivityDiagramType::describe(const Project& project, const NodeView& node) const {
    return describeNode(project, node);
}

void ActivityDiagramType::drawNode(Painter& painter, const Project& project, const Diagram& diagram,
                                   const NodeView& node) const {
    activity::drawNode(painter, project, diagram, node);
}

EdgeAppearance ActivityDiagramType::edgeAppearance(const Project& project, const EdgeView& edge) const {
    // 15.2.4 draws both kinds alike. The square where objects leave, like a pin
    // (16.2.4), tells them apart.
    const Element* flow = project.find(edge.element);
    return {false, flow && flow->kind == K::ObjectFlow ? EdgeEnd::Square : EdgeEnd::None, EdgeEnd::OpenArrow};
}

std::vector<EdgeLabel> ActivityDiagramType::edgeLabels(const Project& project, const EdgeView& edge) const {
    const ActivityEdgeData* flow = flowOf(project, edge.element);
    if (!flow)
        return {};
    std::vector<EdgeLabel> labels;
    if (const std::string& name = project.get(edge.element).name; !name.empty())
        labels.push_back({LabelRole::Name, name});
    if (!flow->guard.empty())
        labels.push_back({LabelRole::Guard, '[' + flow->guard + ']'});
    if (!flow->weight.empty())
        labels.push_back({LabelRole::Weight, "{weight=" + flow->weight + '}'});
    return labels;
}

// --- Nodes -----------------------------------------------------------------------

Vec2 ActivityDiagramType::initialSize(const Project& project, const Diagram& diagram, const NodeView& node) const {
    const Vec2 size = describe(project, node).minSize;
    const Element* element = project.find(node.element);
    const bool bar = element && (element->kind == K::ForkNode || element->kind == K::JoinNode);
    return bar && diagram.leftToRight ? turned(size) : size; // across the flow
}

ViewId ActivityDiagramType::addNode(Transaction& tx, DiagramId id, ElementId element, Vec2 position,
                                    ViewId lane) const {
    const Project& project = tx.project();
    const ViewId view = tx.addNode(id, element, {position, {}}, lane).id;
    NodeView& node = tx.edit(id).nodes.at(view);
    node.bounds.size = initialSize(project, project.get(id), node);
    if (const NodeView* outer = findNode(project.get(id), lane))
        assignPartition(tx, element, outer->element);
    encloseNode(tx, id, *this, view);
    return view;
}

ViewId ActivityDiagramType::createNode(Transaction& tx, DiagramId id, const std::string& toolId, Vec2 position,
                                       ViewId parent) const {
    const ToolEntry* tool = findTool(kNodeTools, toolId);
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    if (!tool || !showsActivity(project, diagram))
        return {};
    syncViews(tx, id, *this);
    if (tool->element == K::ActivityPartition) {
        // The clicked partition itself, not one of its subpartitions.
        const NodeView* outer = findNode(diagram, parent);
        const bool usable = outer && isPartition(project.find(outer->element)) &&
                            activityOf(project, outer->element) == diagram.context;
        return createLane(tx, id, *this, {usable ? parent : ViewId{}, {}, position});
    }
    const ElementId element =
        tx.create(tool->element, diagram.context,
                  tool->named ? freeChildName(project, diagram.context, tr(tool->labelKey)) : std::string())
            .id;
    if (tool->element == K::ActivityParameterNode)
        createParameter(tx, diagram.context, element);
    return addNode(tx, id, element, position, laneAt(project, diagram, parent, position));
}

bool ActivityDiagramType::reparent(Transaction& tx, DiagramId id, ViewId view, ViewId parent) const {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const NodeView* node = findNode(diagram, view);
    const Element* element = node ? project.find(node->element) : nullptr;
    if (!element || !showsActivity(project, diagram) || activityOf(project, element->id) != diagram.context)
        return false;
    syncViews(tx, id, *this);
    if (isPartition(element)) {
        const NodeView* outer = findNode(diagram, parent);
        return moveLane(tx, id, *this, view, outer && isPartition(project.find(outer->element)) ? parent : ViewId{});
    }
    if (!isActivityNode(element))
        return false;
    const ViewId lane = laneAt(project, diagram, parent, node->bounds.center());
    if (lane == node->parent)
        return false;
    moveToLane(tx, id, *this, view, lane);
    return true;
}

DiagramType::Companions ActivityDiagramType::dragCompanions(const Project& project, const Diagram& start,
                                                            const std::set<ViewId>& nodes, Vec2& shift) const {
    return laneCompanions(project, start, nodes, shift);
}

void ActivityDiagramType::normalize(Transaction& tx, DiagramId id) const {
    const Project& project = tx.project();
    if (const Diagram* diagram = project.find(id); !diagram || !showsActivity(project, *diagram))
        return;
    syncParameters(tx, project.get(id).context);
    syncViews(tx, id, *this);
    tidyLanes(tx, id, *this);
}

// --- Flows --------------------------------------------------------------------------

bool ActivityDiagramType::canConnect(const Project& project, const Diagram& diagram,
                                     const EdgeRequest& request) const {
    return requestedKind(project, diagram, request).has_value();
}

ViewId ActivityDiagramType::createEdge(Transaction& tx, DiagramId id, const EdgeRequest& request) const {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const auto kind = requestedKind(project, diagram, request);
    if (!kind)
        return {};
    const ElementId source = diagram.nodes.at(request.source).element;
    const ElementId target = diagram.nodes.at(request.target).element;
    Element& flow = tx.create(*kind, activityOf(project, source));
    flow.as<ActivityEdgeData>().source = source;
    flow.as<ActivityEdgeData>().target = target;
    return tx.addEdge(id, flow.id, request.source, request.target).id;
}

// --- Elements from the Model Explorer --------------------------------------------------

ViewId ActivityDiagramType::showNode(Transaction& tx, DiagramId id, ElementId element, Vec2 position) const {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    if (const ViewId existing = findView(diagram, element))
        return existing;
    const ViewId view = tx.addNode(id, element, {position, {}}).id;
    NodeView& node = tx.edit(id).nodes.at(view);
    node.bounds.size = initialSize(project, project.get(id), node);
    syncViews(tx, id, *this); // into its partition, wherever that is
    encloseNode(tx, id, *this, view);
    showMissingFlows(tx, id, view);
    return view;
}

ViewId ActivityDiagramType::showPartition(Transaction& tx, DiagramId id, ElementId element, Vec2 position) const {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    if (const ViewId existing = findView(diagram, element))
        return existing;
    ViewId outer;
    for (const Element* e = project.find(project.get(element).owner); isPartition(e) && !outer;
         e = project.find(e->owner))
        outer = findView(diagram, e->id);
    const ViewId view = addLane(tx, id, *this, element, {outer, {}, position});
    syncViews(tx, id, *this);
    encloseNode(tx, id, *this, view);
    return view;
}

ViewId ActivityDiagramType::dropElement(Transaction& tx, DiagramId id, ElementId elementId, Vec2 position) const {
    const Project& project = tx.project();
    const Diagram& diagram = project.get(id);
    const Element* element = project.find(elementId);
    if (!element || !showsActivity(project, diagram))
        return {};
    const ElementId activity = diagram.context;
    const bool ours = activityOf(project, elementId) == activity;
    syncViews(tx, id, *this);

    if (isActivityNode(element))
        return ours ? showNode(tx, id, elementId, position) : ViewId{};
    if (isPartition(element))
        return ours ? showPartition(tx, id, elementId, position) : ViewId{};
    if (const ActivityEdgeData* flow = flowOf(project, elementId)) {
        for (const auto& [view, edge] : diagram.edges)
            if (edge.element == elementId)
                return view;
        const ViewId source = findView(diagram, flow->source);
        const ViewId target = findView(diagram, flow->target);
        return ours && source && target ? tx.addEdge(id, elementId, source, target).id : ViewId{};
    }

    const ViewId header = laneHeaderAt(project, diagram, *this, position);
    if (header && canBeRepresented(element)) {
        represent(tx, diagram.nodes.at(header).element, elementId);
        return header;
    }
    ViewId container;
    for (const ViewId view : drawingOrder(diagram)) // the innermost comes last
        if (const NodeView& node = diagram.nodes.at(view);
            node.bounds.contains(position) && describe(project, node).isContainer)
            container = view;
    const ViewId lane = laneAt(project, diagram, container, position);

    if (element->kind == K::Parameter && element->owner == activity) {
        const std::string name = element->name;
        const ElementId type = element->as<ParameterData>().type;
        for (const ElementId child : project.get(activity).children)
            if (const Element* node = project.find(child);
                node && node->kind == K::ActivityParameterNode && node->as<ObjectNodeData>().parameter == elementId)
                return showNode(tx, id, child, position);
        Element& node = tx.create(K::ActivityParameterNode, activity, name);
        node.as<ObjectNodeData>() = {type, elementId};
        return addNode(tx, id, node.id, position, lane);
    }
    if (element->kind == K::Operation) {
        Element& action = tx.create(K::CallOperationAction, activity);
        action.as<ActionData>().operation = elementId;
        return addNode(tx, id, action.id, position, lane);
    }
    if (element->kind == K::Actor) {
        const ViewId view = createLane(tx, id, *this, {{}, {}, position});
        represent(tx, diagram.nodes.at(view).element, elementId);
        return view;
    }
    if (isTypeKind(element->kind)) {
        Element& node = tx.create(K::ObjectNode, activity);
        node.as<ObjectNodeData>().type = elementId;
        return addNode(tx, id, node.id, position, lane);
    }
    return {};
}

// --- Context menu ------------------------------------------------------------------------

namespace {

// One entry per element, with names that can be told apart.
template <class Apply>
void addChoices(std::vector<MenuAction>& actions, const Project& project, const std::vector<ElementId>& choices,
                ElementId current, Apply apply) {
    const auto text = [&](ElementId id) {
        const Element& element = project.get(id);
        const Element* owner = element.kind == K::Operation ? project.find(element.owner) : nullptr;
        return owner ? owner->name + "::" + toUmlText(project, id) : element.name;
    };
    std::map<std::string, int> uses;
    for (const ElementId id : choices)
        ++uses[text(id)];
    std::vector<std::pair<std::string, ElementId>> entries;
    for (const ElementId id : choices)
        if (std::string label = text(id); !project.get(id).name.empty())
            entries.emplace_back(uses.at(label) > 1 ? qualifiedName(project, id) : std::move(label), id);
    std::sort(entries.begin(), entries.end());
    for (const auto& [label, id] : entries)
        actions.push_back({label, [apply, id = id](Transaction& tx) { return apply(tx, id); }, true, id == current});
}

} // namespace

std::vector<MenuAction> ActivityDiagramType::menuActions(const Project& project, const Diagram& diagram,
                                                         ViewId view) const {
    if (!showsActivity(project, diagram))
        return {};
    const DiagramId id = diagram.id;
    const MenuAction turn{diagram.leftToRight ? "diagram_activity.menu.top_to_bottom" : "diagram_activity.menu.left_to_right",
                          [this, id](Transaction& tx) {
                              turnDiagram(tx, id, *this);
                              return true;
                          },
                          true, false, true};
    if (!view)
        return {turn};
    const NodeView* node = findNode(diagram, view);
    const Element* element = node ? project.find(node->element) : nullptr;
    if (!element || activityOf(project, element->id) != diagram.context)
        return {};
    const ElementId elementId = element->id;
    std::vector<MenuAction> actions;

    if (isPartition(element)) {
        const NodeView* around = findNode(diagram, node->parent);
        const ViewId outer = around && isPartition(project.find(around->element)) ? around->id : ViewId{};
        actions.push_back({diagram.leftToRight ? "diagram_activity.menu.add_partition_below"
                                               : "diagram_activity.menu.add_partition",
                           [this, id, view, outer](Transaction& tx) {
                               return static_cast<bool>(createLane(tx, id, *this, {outer, view, {}}));
                           },
                           true, false, true});
        actions.push_back({"diagram_activity.menu.add_subpartition", [this, id, view](Transaction& tx) {
                               return static_cast<bool>(createLane(tx, id, *this, {view, {}, {}}));
                           }, true, false, true});
        actions.push_back(turn);
        const ElementId current = element->as<PartitionData>().represents;
        if (current)
            actions.push_back({"diagram_activity.menu.represents_nothing", [elementId](Transaction& tx) {
                                   represent(tx, elementId, {});
                                   return true;
                               }});
        std::vector<ElementId> choices;
        for (const auto& [other, candidate] : project.elements())
            if (canBeRepresented(&candidate))
                choices.push_back(other);
        addChoices(actions, project, choices, current, [elementId, current](Transaction& tx, ElementId chosen) {
            if (chosen == current)
                return false;
            represent(tx, elementId, chosen);
            return true;
        });
        return actions;
    }
    if (!isActivityNode(element))
        return {};

    const auto convert = [&](const char* key, ElementKind to) {
        actions.push_back({key, [elementId, to](Transaction& tx) {
                               replaceKind(tx, elementId, to);
                               return true;
                           }});
    };
    const auto rotate = [&] {
        actions.push_back({"diagram_activity.menu.rotate", [this, id, view](Transaction& tx) {
                               const Rect old = tx.project().get(id).nodes.at(view).bounds;
                               const Vec2 size{old.size.y, old.size.x};
                               return setNodeBounds(tx, id, *this, {{view, {old.center() - size * 0.5f, size}}});
                           }, true, false, true});
    };
    switch (element->kind) {
    case K::DecisionNode: convert("diagram_activity.menu.to_merge", K::MergeNode); break;
    case K::MergeNode: convert("diagram_activity.menu.to_decision", K::DecisionNode); break;
    case K::ForkNode:
        convert("diagram_activity.menu.to_join", K::JoinNode);
        rotate();
        break;
    case K::JoinNode:
        convert("diagram_activity.menu.to_fork", K::ForkNode);
        rotate();
        break;
    case K::ActivityParameterNode: {
        // Its flows show whether the parameter is an input or an output (15.4.3.2).
        const ElementId parameter = element->as<ObjectNodeData>().parameter;
        const Element* data = project.find(parameter);
        if (!data || !data->tryAs<ParameterData>())
            break;
        const Flows flows(project);
        const bool in = flows.into(elementId).empty();
        const bool out = flows.from(elementId).empty();
        using D = ParameterDirection;
        for (const auto& [direction, key, possible] :
             {std::tuple{D::In, "diagram_activity.menu.input", in}, std::tuple{D::Out, "diagram_activity.menu.output", out},
              std::tuple{D::InOut, "diagram_activity.menu.in_out", true},
              std::tuple{D::Return, "diagram_activity.menu.return", out}})
            actions.push_back({key,
                               [parameter, direction = direction](Transaction& tx) {
                                   if (tx.project().get(parameter).as<ParameterData>().direction == direction)
                                       return false;
                                   tx.edit(parameter).as<ParameterData>().direction = direction;
                                   return true;
                               },
                               possible, data->as<ParameterData>().direction == direction});
        break;
    }
    default: break;
    }
    actions.push_back({"diagram_activity.menu.show_flows",
                       [id, view](Transaction& tx) { return showMissingFlows(tx, id, view); },
                       !missingFlows(project, diagram, view).empty()});
    if (element->kind == K::CallOperationAction) {
        const ElementId current = element->as<ActionData>().operation;
        addChoices(actions, project, callableOperations(project, elementId), current,
                   [elementId, current](Transaction& tx, ElementId chosen) {
                       if (chosen == current)
                           return false;
                       callOperation(tx, elementId, chosen);
                       return true;
                   });
    }
    return actions;
}

} // namespace kuml
