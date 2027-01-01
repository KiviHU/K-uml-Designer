#pragma once

// The one list of the fields of every element payload. Saving, loading and
// everything that follows references is built on it, so a new field only has to
// be added here. tests/core/test_fields.cpp fails if one is missing.

#include "core/model/element.h"

#include <concepts>
#include <type_traits>
#include <utility>
#include <variant>

namespace kuml {

template <class T, class Data>
concept MaybeConst = std::same_as<std::remove_const_t<T>, Data>;

// visitFields(data, visit) calls visit(name, member) for each field in order.
template <class V> void visitFields(MaybeConst<NoData> auto&, V&&) {}

template <class V> void visitFields(MaybeConst<ClassifierData> auto& d, V&& visit) {
    visit("isAbstract", d.isAbstract);
    visit("isLeaf", d.isLeaf);
}

template <class V> void visitFields(MaybeConst<CommentData> auto& d, V&& visit) {
    visit("body", d.body);
    visit("annotatedElements", d.annotatedElements);
}

template <class V> void visitFields(MaybeConst<PropertyData> auto& d, V&& visit) {
    visit("type", d.type);
    visit("multiplicity", d.multiplicity);
    visit("defaultValue", d.defaultValue);
    visit("aggregation", d.aggregation);
    visit("navigability", d.navigability);
    visit("association", d.association);
    visit("isStatic", d.isStatic);
    visit("isReadOnly", d.isReadOnly);
    visit("isDerived", d.isDerived);
    visit("isOrdered", d.isOrdered);
    visit("isUnique", d.isUnique);
}

template <class V> void visitFields(MaybeConst<OperationData> auto& d, V&& visit) {
    visit("isStatic", d.isStatic);
    visit("isAbstract", d.isAbstract);
    visit("isQuery", d.isQuery);
    visit("isLeaf", d.isLeaf);
}

template <class V> void visitFields(MaybeConst<ParameterData> auto& d, V&& visit) {
    visit("type", d.type);
    visit("direction", d.direction);
    visit("multiplicity", d.multiplicity);
    visit("defaultValue", d.defaultValue);
}

template <class V> void visitFields(MaybeConst<AssociationData> auto& d, V&& visit) {
    visit("memberEnds", d.memberEnds);
    visit("isDerived", d.isDerived);
}

template <class V> void visitFields(MaybeConst<RelationshipData> auto& d, V&& visit) {
    visit("source", d.source);
    visit("target", d.target);
}

template <class V> void visitFields(MaybeConst<UseCaseData> auto& d, V&& visit) {
    visit("subjects", d.subjects);
}

template <class V> void visitFields(MaybeConst<ExtendData> auto& d, V&& visit) {
    visit("source", d.source);
    visit("target", d.target);
    visit("condition", d.condition);
    visit("extensionPoints", d.extensionPoints);
}

template <class V> void visitFields(MaybeConst<BehaviorData> auto& d, V&& visit) {
    visit("context", d.context);
    visit("specifies", d.specifies);
}

template <class V> void visitFields(MaybeConst<StateData> auto& d, V&& visit) {
    visit("entry", d.entry);
    visit("doActivity", d.doActivity);
    visit("exit", d.exit);
    visit("submachine", d.submachine);
}

template <class V> void visitFields(MaybeConst<PseudostateData> auto& d, V&& visit) {
    visit("kind", d.kind);
}

template <class V> void visitFields(MaybeConst<Trigger> auto& d, V&& visit) {
    visit("kind", d.kind);
    visit("event", d.event);
    visit("expression", d.expression);
}

template <class V> void visitFields(MaybeConst<TransitionData> auto& d, V&& visit) {
    visit("source", d.source);
    visit("target", d.target);
    visit("triggers", d.triggers);
    visit("guard", d.guard);
    visit("effect", d.effect);
    visit("kind", d.kind);
}

template <class V> void visitFields(MaybeConst<ActionData> auto& d, V&& visit) {
    visit("body", d.body);
    visit("operation", d.operation);
}

template <class V> void visitFields(MaybeConst<ObjectNodeData> auto& d, V&& visit) {
    visit("type", d.type);
    visit("parameter", d.parameter);
}

template <class V> void visitFields(MaybeConst<PartitionData> auto& d, V&& visit) {
    visit("represents", d.represents);
    visit("nodes", d.nodes);
}

template <class V> void visitFields(MaybeConst<ActivityEdgeData> auto& d, V&& visit) {
    visit("source", d.source);
    visit("target", d.target);
    visit("guard", d.guard);
    visit("weight", d.weight);
}

template <class V> void visitFields(MaybeConst<LifelineData> auto& d, V&& visit) {
    visit("represents", d.represents);
    visit("selector", d.selector);
}

template <class V> void visitFields(MaybeConst<MessageData> auto& d, V&& visit) {
    visit("sort", d.sort);
    visit("sendEvent", d.sendEvent);
    visit("receiveEvent", d.receiveEvent);
    visit("signature", d.signature);
    visit("replyTo", d.replyTo);
    visit("arguments", d.arguments);
}

template <class V> void visitFields(MaybeConst<OccurrenceData> auto& d, V&& visit) {
    visit("covered", d.covered);
    visit("message", d.message);
}

template <class V> void visitFields(MaybeConst<ExecutionData> auto& d, V&& visit) {
    visit("covered", d.covered);
    visit("start", d.start);
    visit("finish", d.finish);
}

template <class V> void visitFields(MaybeConst<CombinedFragmentData> auto& d, V&& visit) {
    visit("interactionOperator", d.interactionOperator);
    visit("covered", d.covered);
}

template <class V> void visitFields(MaybeConst<OperandData> auto& d, V&& visit) {
    visit("guard", d.guard);
    visit("minInt", d.minInt);
    visit("maxInt", d.maxInt);
}

template <class V> void visitFields(MaybeConst<InteractionUseData> auto& d, V&& visit) {
    visit("refersTo", d.refersTo);
    visit("covered", d.covered);
}

// Calls visit(fieldName, id) for every reference an element holds, in field
// order and without the empty ones. Owner and children are not references. The
// ids may point to elements that do not exist.
template <class V>
void visitReferences(const Element& element, V&& visit) {
    const auto one = [&](const char* name, ElementId id) {
        if (id)
            visit(name, id);
    };
    std::visit(
        [&](const auto& data) {
            visitFields(data, [&](const char* name, const auto& field) {
                using F = std::remove_cvref_t<decltype(field)>;
                if constexpr (std::same_as<F, ElementId>) {
                    one(name, field);
                } else if constexpr (std::same_as<F, std::vector<ElementId>> ||
                                     std::same_as<F, std::array<ElementId, 2>>) {
                    for (const ElementId id : field)
                        one(name, id);
                } else if constexpr (std::same_as<F, std::vector<Trigger>>) {
                    for (const Trigger& trigger : field)
                        one(name, trigger.event);
                }
            });
        },
        element.data);
}

// Calls visit(id) for every reference, also the empty ones; it may change them.
template <class V>
void editReferences(ElementData& data, V&& visit) {
    std::visit(
        [&](auto& alternative) {
            visitFields(alternative, [&](const char*, auto& field) {
                using F = std::remove_cvref_t<decltype(field)>;
                if constexpr (std::same_as<F, ElementId>) {
                    visit(field);
                } else if constexpr (std::same_as<F, std::vector<ElementId>> ||
                                     std::same_as<F, std::array<ElementId, 2>>) {
                    for (ElementId& id : field)
                        visit(id);
                } else if constexpr (std::same_as<F, std::vector<Trigger>>) {
                    for (Trigger& trigger : field)
                        visit(trigger.event);
                }
            });
        },
        data);
}

} // namespace kuml
