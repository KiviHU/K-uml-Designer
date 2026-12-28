#include "core/model/element.h"

#include <iterator>
#include <utility>

namespace kuml {

namespace {

// In the order of ElementKind.
constexpr const char* kNames[] = {
    "Package", "Class", "Interface", "DataType", "PrimitiveType", "Enumeration", "Signal", "Comment",
    "Property", "Operation", "Parameter", "EnumerationLiteral",
    "Association", "Generalization", "InterfaceRealization", "Dependency",
    "Actor", "UseCase", "ExtensionPoint", "Include", "Extend",
    "StateMachine", "Region", "State", "FinalState", "Pseudostate", "Transition",
    "Activity", "Action", "CallOperationAction", "ObjectNode", "ActivityParameterNode",
    "InitialNode", "ActivityFinalNode", "FlowFinalNode", "DecisionNode", "MergeNode", "ForkNode", "JoinNode",
    "ActivityPartition", "ControlFlow", "ObjectFlow",
    "Interaction", "Lifeline", "Message", "MessageOccurrence", "ExecutionSpecification",
    "DestructionOccurrence", "CombinedFragment", "InteractionOperand", "InteractionUse",
};
static_assert(std::size(kNames) == static_cast<std::size_t>(ElementKind::InteractionUse) + 1);

} // namespace

ElementData defaultData(ElementKind kind) {
    using K = ElementKind;
    switch (kind) {
    case K::Class: case K::Interface: case K::DataType: case K::PrimitiveType:
    case K::Enumeration: case K::Signal: case K::Actor:
        return ClassifierData{};
    case K::Comment: return CommentData{};
    case K::Property: return PropertyData{};
    case K::Operation: return OperationData{};
    case K::Parameter: return ParameterData{};
    case K::Association: return AssociationData{};
    case K::Generalization: case K::InterfaceRealization: case K::Dependency: case K::Include:
        return RelationshipData{};
    case K::UseCase: return UseCaseData{};
    case K::Extend: return ExtendData{};
    case K::StateMachine: case K::Activity: case K::Interaction:
        return BehaviorData{};
    case K::State: return StateData{};
    case K::Pseudostate: return PseudostateData{};
    case K::Transition: return TransitionData{};
    case K::Action: case K::CallOperationAction: return ActionData{};
    case K::ObjectNode: case K::ActivityParameterNode: return ObjectNodeData{};
    case K::ActivityPartition: return PartitionData{};
    case K::ControlFlow: case K::ObjectFlow: return ActivityEdgeData{};
    case K::Lifeline: return LifelineData{};
    case K::Message: return MessageData{};
    case K::MessageOccurrence: case K::DestructionOccurrence: return OccurrenceData{};
    case K::ExecutionSpecification: return ExecutionData{};
    case K::CombinedFragment: return CombinedFragmentData{};
    case K::InteractionOperand: return OperandData{};
    case K::InteractionUse: return InteractionUseData{};
    case K::Package: case K::EnumerationLiteral: case K::ExtensionPoint: case K::Region:
    case K::FinalState: case K::InitialNode: case K::ActivityFinalNode: case K::FlowFinalNode:
    case K::DecisionNode: case K::MergeNode: case K::ForkNode: case K::JoinNode:
        return NoData{};
    }
    return NoData{};
}

const char* kindName(ElementKind kind) { return kNames[static_cast<std::size_t>(kind)]; }

std::optional<ElementKind> kindFromName(const std::string& name) {
    for (std::size_t i = 0; i < std::size(kNames); ++i)
        if (name == kNames[i])
            return static_cast<ElementKind>(i);
    return std::nullopt;
}

bool isClassifier(ElementKind kind) {
    using K = ElementKind;
    switch (kind) {
    case K::Class: case K::Interface: case K::DataType: case K::PrimitiveType: case K::Enumeration:
    case K::Signal: case K::Actor: case K::UseCase: case K::Association:
        return true;
    default:
        return isBehavior(kind);
    }
}

bool isBehavior(ElementKind kind) {
    return kind == ElementKind::StateMachine || kind == ElementKind::Activity ||
           kind == ElementKind::Interaction;
}

bool isRelationship(ElementKind kind) {
    using K = ElementKind;
    switch (kind) {
    case K::Association: case K::Generalization: case K::InterfaceRealization: case K::Dependency:
    case K::Include: case K::Extend: case K::Transition: case K::ControlFlow: case K::ObjectFlow:
    case K::Message:
        return true;
    default:
        return false;
    }
}

} // namespace kuml
