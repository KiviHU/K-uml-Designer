#include "diagrams/activity/activity_model.h"

#include "core/query/query.h"
#include "core/query/uml_text.h"
#include "i18n/translator.h"

#include <set>

namespace kuml::activity {

namespace {

using K = ElementKind;

struct Kinds {
    std::size_t control = 0;
    std::size_t object = 0;
    void add(K kind) { ++(kind == K::ObjectFlow ? object : control); }
};

Kinds kindsOf(const Project& project, const std::vector<ElementId>& flows) {
    Kinds kinds;
    for (const ElementId id : flows)
        kinds.add(project.get(id).kind);
    return kinds;
}

// Whether the kinds of the flows at a control node go together.
bool kindsFit(K node, const Kinds& in, const Kinds& out) {
    const bool mixedOut = out.control > 0 && out.object > 0;
    switch (node) {
    case K::ForkNode: case K::MergeNode: // 15.7.17.4, 15.7.21.4
        return in.control + out.control == 0 || in.object + out.object == 0;
    case K::JoinNode: // 15.7.20.6
        return in.control + in.object == 0 || (in.object > 0 ? out.control == 0 : out.object == 0);
    case K::DecisionNode:
        // The outgoing flows are like the primary incoming one. A second incoming
        // one may be the decisionInputFlow, which is an object flow (15.3.3.6).
        if (mixedOut)
            return false;
        if (in.control > 0)
            return out.object == 0;
        return in.object == 0 || out.control == 0;
    default:
        return true;
    }
}

// Whether this side of the parameter node can have a flow (15.4.3.2).
bool parameterAllows(const Project& project, const Flows& flows, const Element& node, bool leaving) {
    if (node.kind != K::ActivityParameterNode)
        return true;
    if (!(leaving ? flows.into(node.id) : flows.from(node.id)).empty())
        return false;
    const Element* parameter = project.find(node.as<ObjectNodeData>().parameter);
    const auto* data = parameter ? parameter->tryAs<ParameterData>() : nullptr;
    if (!data || data->direction == ParameterDirection::InOut)
        return true;
    return leaving == (data->direction == ParameterDirection::In);
}

bool fits(const Project& project, const Flows& flows, K kind, const Element& source, const Element& target) {
    // A token cannot rest at a control node, and an action would wait for itself.
    if (source.id == target.id && source.kind != K::ObjectNode)
        return false;
    if (target.kind == K::InitialNode || isFinal(&source))
        return false;
    if (kind == K::ControlFlow) {
        if (isObjectNode(&source) || isObjectNode(&target)) // 15.7.9.4
            return false;
    } else if (source.kind == K::InitialNode || (isAction(&source) && isAction(&target))) {
        return false; // the pins between two actions are not part of the model
    }
    if (!parameterAllows(project, flows, source, true) || !parameterAllows(project, flows, target, false))
        return false;

    const auto& leaving = flows.from(source.id);
    const auto& arriving = flows.into(target.id);
    if ((source.kind == K::MergeNode || source.kind == K::JoinNode) && !leaving.empty())
        return false;
    if ((target.kind == K::ForkNode && !arriving.empty()) || (target.kind == K::DecisionNode && arriving.size() > 1))
        return false;
    Kinds out = kindsOf(project, leaving);
    Kinds in = kindsOf(project, arriving);
    out.add(kind);
    in.add(kind);
    return kindsFit(source.kind, kindsOf(project, flows.into(source.id)), out) &&
           kindsFit(target.kind, in, kindsOf(project, flows.from(target.id)));
}

} // namespace

std::optional<K> flowKind(const Project& project, K wanted, ElementId sourceId, ElementId targetId) {
    const Element* source = project.find(sourceId);
    const Element* target = project.find(targetId);
    if (!isActivityNode(source) || !isActivityNode(target))
        return std::nullopt;
    const ElementId activity = activityOf(project, sourceId);
    if (!activity || activity != activityOf(project, targetId)) // 15.7.2.8
        return std::nullopt;
    const Flows flows(project);
    if (fits(project, flows, wanted, *source, *target))
        return wanted;
    if (wanted == K::ControlFlow && fits(project, flows, K::ObjectFlow, *source, *target))
        return K::ObjectFlow;
    return std::nullopt;
}

bool isPartition(const Element* element) { return element && element->kind == K::ActivityPartition; }

bool isWithin(const Project& project, ElementId id, ElementId ancestor) {
    for (const Element* e = project.find(id); e; e = project.find(e->owner))
        if (e->id == ancestor)
            return true;
    return false;
}

std::vector<ElementId> partitionsOf(const Project& project, ElementId node) {
    std::vector<ElementId> result;
    for (const auto& [id, element] : project.elements())
        if (const auto* data = element.tryAs<PartitionData>();
            data && std::find(data->nodes.begin(), data->nodes.end(), node) != data->nodes.end())
            result.push_back(id);
    return result;
}

void assignPartition(Transaction& tx, ElementId node, ElementId partition) {
    bool member = false;
    for (const ElementId id : partitionsOf(tx.project(), node)) {
        if (id == partition)
            member = true;
        else
            std::erase(tx.edit(id).as<PartitionData>().nodes, node);
    }
    if (partition && !member)
        tx.edit(partition).as<PartitionData>().nodes.push_back(node);
}

ElementId responsibleFor(const Project& project, ElementId node) {
    for (const ElementId partition : partitionsOf(project, node))
        for (const Element* e = project.find(partition); isPartition(e); e = project.find(e->owner))
            if (const ElementId represented = e->as<PartitionData>().represents; project.find(represented))
                return represented;
    const Element* activity = project.find(activityOf(project, node));
    const auto* data = activity ? activity->tryAs<BehaviorData>() : nullptr;
    return data && project.find(data->context) ? data->context : ElementId{};
}

std::vector<ElementId> callableOperations(const Project& project, ElementId action) {
    const Element* activity = project.find(activityOf(project, action));
    const auto* data = activity ? activity->tryAs<BehaviorData>() : nullptr;
    const ElementId caller = data ? data->context : ElementId{};
    if (const ElementId receiver = responsibleFor(project, action))
        if (std::vector<ElementId> found = accessibleOperations(project, caller, receiver); !found.empty())
            return found;
    std::vector<ElementId> result;
    std::set<ElementId> seen; // inherited ones are found several times
    for (const auto& [id, element] : project.elements())
        if (isTypeKind(element.kind) && !element.children.empty())
            for (const ElementId operation : accessibleOperations(project, caller, id))
                if (seen.insert(operation).second)
                    result.push_back(operation);
    return result;
}

bool isDefaultName(const std::string& name, const char* key) {
    const std::string base = tr(key);
    return name.starts_with(base) && std::all_of(name.begin() + static_cast<std::ptrdiff_t>(base.size()), name.end(),
                                                 [](char c) { return c >= '0' && c <= '9'; });
}

void syncParameters(Transaction& tx, ElementId activityId) {
    const Project& project = tx.project();
    const Element* activity = project.find(activityId);
    if (!activity)
        return;
    const std::set<ElementId> touched = tx.touchedElements();
    if (touched.empty())
        return;
    const std::vector<ElementId> children = activity->children;
    std::map<ElementId, std::vector<ElementId>> nodesOf; // by parameter
    for (const ElementId id : children) {
        const Element* node = project.find(id);
        if (!node || node->kind != K::ActivityParameterNode)
            continue;
        const Element* parameter = project.find(node->as<ObjectNodeData>().parameter);
        if (parameter && parameter->owner == activityId && parameter->tryAs<ParameterData>())
            nodesOf[parameter->id].push_back(id);
    }
    const auto parameterNamed = [&](const std::string& name) {
        return std::any_of(children.begin(), children.end(), [&](ElementId id) {
            const Element* child = project.find(id);
            return child && child->kind == K::Parameter && child->name == name;
        });
    };
    for (const auto& [parameter, nodes] : nodesOf) {
        const auto node = std::find_if(nodes.begin(), nodes.end(), [&](ElementId id) { return touched.contains(id); });
        bool changed = touched.contains(parameter);
        if (!changed && node == nodes.end())
            continue;
        if (!changed) {
            const std::string name = project.get(*node).name;
            const ElementId type = project.get(*node).as<ObjectNodeData>().type;
            const Element& old = project.get(parameter);
            const bool sameName = old.name == name;
            const bool sameType = old.as<ParameterData>().type == type;
            if (sameName && sameType)
                continue;
            // If both differ, the node was given another parameter. An inout
            // parameter may have two nodes with names of their own.
            if (sameName)
                tx.edit(parameter).as<ParameterData>().type = type;
            else if (sameType && nodes.size() == 1 && !name.empty() && !parameterNamed(name))
                tx.edit(parameter).name = name;
            else if (sameType)
                continue;
            changed = true;
        }
        const std::string name = project.get(parameter).name;
        const ElementId type = project.get(parameter).as<ParameterData>().type;
        for (const ElementId id : nodes) {
            if (project.get(id).as<ObjectNodeData>().type != type)
                tx.edit(id).as<ObjectNodeData>().type = type;
            if (nodes.size() == 1 && project.get(id).name != name)
                tx.edit(id).name = name;
        }
    }
}

} // namespace kuml::activity
