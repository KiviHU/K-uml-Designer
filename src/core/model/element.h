#pragma once

// The semantic model. Metaclass and property names follow UML 2.5.1; clause
// numbers refer to formal/2017-12-05. Everything here is a plain value type:
// copyable and comparable, without pointers to other elements.

#include "core/ids.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace kuml {

enum class ElementKind : std::uint8_t {
    // Structure
    Package, Class, Interface, DataType, PrimitiveType, Enumeration, Signal, Comment,
    Property, Operation, Parameter, EnumerationLiteral,
    Association, Generalization, InterfaceRealization, Dependency,
    // Use cases (clause 18)
    Actor, UseCase, ExtensionPoint, Include, Extend,
    // State machines (clause 14)
    StateMachine, Region, State, FinalState, Pseudostate, Transition,
    // Activities (clauses 15 and 16)
    Activity, Action, CallOperationAction, ObjectNode, ActivityParameterNode,
    InitialNode, ActivityFinalNode, FlowFinalNode, DecisionNode, MergeNode, ForkNode, JoinNode,
    ActivityPartition, ControlFlow, ObjectFlow,
    // Interactions (clause 17)
    Interaction, Lifeline, Message, MessageOccurrence, ExecutionSpecification,
    DestructionOccurrence, CombinedFragment, InteractionOperand, InteractionUse,
};

enum class Visibility : std::uint8_t { Public, Private, Protected, Package };
enum class Aggregation : std::uint8_t { None, Shared, Composite };
enum class Navigability : std::uint8_t { Unspecified, Navigable, NotNavigable };
enum class ParameterDirection : std::uint8_t { In, Out, InOut, Return };

// 7.5: lower..upper, where an empty upper bound means '*'.
struct Multiplicity {
    std::uint32_t lower = 1;
    std::optional<std::uint32_t> upper = 1;
    friend bool operator==(const Multiplicity&, const Multiplicity&) = default;
};

// For kinds whose only data are the common fields of Element.
struct NoData {
    friend bool operator==(const NoData&, const NoData&) = default;
};

// Class, Interface, DataType, PrimitiveType, Enumeration, Signal, Actor.
// Attributes, operations and literals are the element's children.
struct ClassifierData {
    bool isAbstract = false;
    bool isLeaf = false; // isFinalSpecialization
    friend bool operator==(const ClassifierData&, const ClassifierData&) = default;
};

struct CommentData {
    std::string body;
    std::vector<ElementId> annotatedElements;
    friend bool operator==(const CommentData&, const CommentData&) = default;
};

// Attribute, association end, or the connectable element behind a lifeline.
struct PropertyData {
    ElementId type;
    std::optional<Multiplicity> multiplicity; // empty: not specified, counts as 1
    std::string defaultValue;
    Aggregation aggregation = Aggregation::None;
    Navigability navigability = Navigability::Unspecified; // association ends only
    ElementId association;                                 // set on association ends
    bool isStatic = false;
    bool isReadOnly = false;
    bool isDerived = false;
    bool isOrdered = false;
    bool isUnique = true;
    friend bool operator==(const PropertyData&, const PropertyData&) = default;
};

// Parameters are children; the return value is the Parameter with direction Return.
struct OperationData {
    bool isStatic = false;
    bool isAbstract = false;
    bool isQuery = false;
    bool isLeaf = false;
    friend bool operator==(const OperationData&, const OperationData&) = default;
};

struct ParameterData {
    ElementId type;
    ParameterDirection direction = ParameterDirection::In;
    std::optional<Multiplicity> multiplicity;
    std::string defaultValue;
    friend bool operator==(const ParameterData&, const ParameterData&) = default;
};

// The ends are Property elements, owned either by the association or by the
// classifier at the opposite end (11.5). memberEnds[i].type is the classifier
// that end i touches.
struct AssociationData {
    std::array<ElementId, 2> memberEnds;
    bool isDerived = false;
    friend bool operator==(const AssociationData&, const AssociationData&) = default;
};

// Generalization (specific -> general), InterfaceRealization (class -> interface),
// Dependency (client -> supplier), Include (including -> included).
struct RelationshipData {
    ElementId source;
    ElementId target;
    friend bool operator==(const RelationshipData&, const RelationshipData&) = default;
};

struct UseCaseData {
    std::vector<ElementId> subjects;
    friend bool operator==(const UseCaseData&, const UseCaseData&) = default;
};

// Extension points are children of the extended use case.
struct ExtendData {
    ElementId source; // extension
    ElementId target; // extendedCase
    std::string condition;
    std::vector<ElementId> extensionPoints;
    friend bool operator==(const ExtendData&, const ExtendData&) = default;
};

// StateMachine, Activity, Interaction.
struct BehaviorData {
    ElementId context;   // the Class whose behavior this is
    ElementId specifies; // the UseCase or Operation it elaborates, if any
    friend bool operator==(const BehaviorData&, const BehaviorData&) = default;
};

// Regions are children of the state; a state without regions is simple.
struct StateData {
    std::string entry;
    std::string doActivity;
    std::string exit;
    ElementId submachine;
    friend bool operator==(const StateData&, const StateData&) = default;
};

enum class PseudostateKind : std::uint8_t {
    Initial, DeepHistory, ShallowHistory, Join, Fork, Junction, Choice, EntryPoint, ExitPoint, Terminate,
};

struct PseudostateData {
    PseudostateKind kind = PseudostateKind::Initial;
    friend bool operator==(const PseudostateData&, const PseudostateData&) = default;
};

enum class TriggerKind : std::uint8_t { Call, Signal, Change, Time, Any };
enum class TransitionKind : std::uint8_t { External, Internal, Local };

struct Trigger {
    TriggerKind kind = TriggerKind::Call;
    ElementId event;        // Operation for Call, Signal for Signal
    std::string expression; // text for Change and Time
    friend bool operator==(const Trigger&, const Trigger&) = default;
};

struct TransitionData {
    ElementId source;
    ElementId target;
    std::vector<Trigger> triggers;
    std::string guard; // without the square brackets
    std::string effect;
    TransitionKind kind = TransitionKind::External;
    friend bool operator==(const TransitionData&, const TransitionData&) = default;
};

// Action (opaque) and CallOperationAction.
struct ActionData {
    std::string body;
    ElementId operation; // CallOperationAction only
    friend bool operator==(const ActionData&, const ActionData&) = default;
};

// ObjectNode and ActivityParameterNode.
struct ObjectNodeData {
    ElementId type;
    ElementId parameter; // ActivityParameterNode: Parameter owned by the activity
    friend bool operator==(const ObjectNodeData&, const ObjectNodeData&) = default;
};

struct PartitionData {
    ElementId represents;
    std::vector<ElementId> nodes; // nodes stay owned by the activity (15.6)
    friend bool operator==(const PartitionData&, const PartitionData&) = default;
};

// ControlFlow and ObjectFlow.
struct ActivityEdgeData {
    ElementId source;
    ElementId target;
    std::string guard; // without the square brackets
    std::string weight;
    friend bool operator==(const ActivityEdgeData&, const ActivityEdgeData&) = default;
};

// A lifeline cannot refer to a class directly (17.4.3.1). It represents a
// Property owned by the interaction, and that property's type is the class.
struct LifelineData {
    ElementId represents;
    std::string selector;
    friend bool operator==(const LifelineData&, const LifelineData&) = default;
};

enum class MessageSort : std::uint8_t {
    SynchCall, AsynchCall, AsynchSignal, CreateMessage, DeleteMessage, Reply,
};

// An empty sendEvent makes it a found message, an empty receiveEvent a lost one.
struct MessageData {
    MessageSort sort = MessageSort::SynchCall;
    ElementId sendEvent;    // MessageOccurrence
    ElementId receiveEvent; // MessageOccurrence or DestructionOccurrence
    ElementId signature;    // Operation, or Signal for AsynchSignal
    ElementId replyTo;      // Reply: the call it answers
    std::vector<std::string> arguments;
    friend bool operator==(const MessageData&, const MessageData&) = default;
};

// The time order is the order of children in the owning Interaction or
// InteractionOperand. Positions on the diagram are derived from it.
struct OccurrenceData { // MessageOccurrence, DestructionOccurrence
    ElementId covered;  // Lifeline
    ElementId message;
    friend bool operator==(const OccurrenceData&, const OccurrenceData&) = default;
};

struct ExecutionData {
    ElementId covered;
    ElementId start; // occurrences
    ElementId finish;
    friend bool operator==(const ExecutionData&, const ExecutionData&) = default;
};

enum class InteractionOperator : std::uint8_t { Alt, Opt, Loop, Par, Break };

// Operands are children, in order.
struct CombinedFragmentData {
    InteractionOperator interactionOperator = InteractionOperator::Alt;
    std::vector<ElementId> covered;
    friend bool operator==(const CombinedFragmentData&, const CombinedFragmentData&) = default;
};

struct OperandData {
    std::string guard; // without the square brackets
    std::string minInt; // Loop only
    std::string maxInt;
    friend bool operator==(const OperandData&, const OperandData&) = default;
};

struct InteractionUseData {
    ElementId refersTo;
    std::vector<ElementId> covered;
    friend bool operator==(const InteractionUseData&, const InteractionUseData&) = default;
};

using ElementData =
    std::variant<NoData, ClassifierData, CommentData, PropertyData, OperationData, ParameterData,
                 AssociationData, RelationshipData, UseCaseData, ExtendData, BehaviorData, StateData,
                 PseudostateData, TransitionData, ActionData, ObjectNodeData, PartitionData,
                 ActivityEdgeData, LifelineData, MessageData, OccurrenceData, ExecutionData,
                 CombinedFragmentData, OperandData, InteractionUseData>;

struct Element {
    ElementId id;
    ElementKind kind = ElementKind::Class;
    ElementId owner;                 // empty only for the root package
    std::vector<ElementId> children; // ordered; children[i].owner == id
    std::string name;
    Visibility visibility = Visibility::Public;
    std::string stereotype;
    std::string documentation;
    std::string externalId; // xmi:id of an imported element
    ElementData data;

    template <class T> T& as() { return std::get<T>(data); }
    template <class T> const T& as() const { return std::get<T>(data); }
    template <class T> const T* tryAs() const { return std::get_if<T>(&data); }

    friend bool operator==(const Element&, const Element&) = default;
};

// The payload alternative that belongs to a kind, default-initialised.
ElementData defaultData(ElementKind kind);

// Stable English identifier such as "InterfaceRealization". Used in files; for
// display use the i18n key "element.<kindName>".
const char* kindName(ElementKind kind);
std::optional<ElementKind> kindFromName(const std::string& name);

bool isClassifier(ElementKind kind);
bool isBehavior(ElementKind kind);
// Drawn as a line between two elements.
bool isRelationship(ElementKind kind);

} // namespace kuml
