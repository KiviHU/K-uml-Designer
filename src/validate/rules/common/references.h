#pragma once

#include "core/model/element.h"

#include <algorithm>
#include <type_traits>
#include <variant>
#include <vector>

namespace kuml {

// Calls visit(field, ids) for every reference field of the element data. `field`
// is the property name of UML, `ids` the list of ids or a single id. Works with
// const and mutable data. Every type of ElementData is listed on purpose: a new
// one does not compile until somebody decides what it refers to.
template <class Data, class Visitor>
void forEachReference(Data& data, Visitor&& visit) {
    std::visit(
        [&](auto& d) {
            using T = std::remove_cvref_t<decltype(d)>;
            if constexpr (std::is_same_v<T, CommentData>) {
                visit("annotatedElement", d.annotatedElements);
            } else if constexpr (std::is_same_v<T, PropertyData>) {
                visit("type", d.type);
                visit("association", d.association);
            } else if constexpr (std::is_same_v<T, ParameterData>) {
                visit("type", d.type);
            } else if constexpr (std::is_same_v<T, AssociationData>) {
                visit("memberEnd", d.memberEnds[0]);
                visit("memberEnd", d.memberEnds[1]);
            } else if constexpr (std::is_same_v<T, RelationshipData> || std::is_same_v<T, TransitionData> ||
                                 std::is_same_v<T, ActivityEdgeData> || std::is_same_v<T, ExtendData>) {
                visit("source", d.source);
                visit("target", d.target);
                if constexpr (std::is_same_v<T, TransitionData>)
                    for (auto& trigger : d.triggers)
                        visit("trigger", trigger.event);
                if constexpr (std::is_same_v<T, ExtendData>)
                    visit("extensionLocation", d.extensionPoints);
            } else if constexpr (std::is_same_v<T, UseCaseData>) {
                visit("subject", d.subjects);
            } else if constexpr (std::is_same_v<T, BehaviorData>) {
                visit("context", d.context);
                visit("specification", d.specifies);
            } else if constexpr (std::is_same_v<T, StateData>) {
                visit("submachine", d.submachine);
            } else if constexpr (std::is_same_v<T, ActionData>) {
                visit("operation", d.operation);
            } else if constexpr (std::is_same_v<T, ObjectNodeData>) {
                visit("type", d.type);
                visit("parameter", d.parameter);
            } else if constexpr (std::is_same_v<T, PartitionData>) {
                visit("represents", d.represents);
                visit("node", d.nodes);
            } else if constexpr (std::is_same_v<T, LifelineData>) {
                visit("represents", d.represents);
            } else if constexpr (std::is_same_v<T, MessageData>) {
                visit("sendEvent", d.sendEvent);
                visit("receiveEvent", d.receiveEvent);
                visit("signature", d.signature);
                visit("replyTo", d.replyTo);
            } else if constexpr (std::is_same_v<T, OccurrenceData>) {
                visit("covered", d.covered);
                visit("message", d.message);
            } else if constexpr (std::is_same_v<T, ExecutionData>) {
                visit("covered", d.covered);
                visit("start", d.start);
                visit("finish", d.finish);
            } else if constexpr (std::is_same_v<T, CombinedFragmentData>) {
                visit("covered", d.covered);
            } else if constexpr (std::is_same_v<T, InteractionUseData>) {
                visit("refersTo", d.refersTo);
                visit("covered", d.covered);
            } else {
                static_assert(std::is_same_v<T, NoData> || std::is_same_v<T, ClassifierData> ||
                                  std::is_same_v<T, OperationData> || std::is_same_v<T, PseudostateData> ||
                                  std::is_same_v<T, OperandData>,
                              "list the reference fields of this type");
            }
        },
        data);
}

} // namespace kuml
