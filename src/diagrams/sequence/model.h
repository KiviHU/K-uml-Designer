#pragma once

// Questions about interactions. All of them accept damaged models: references
// may be empty, point to nothing or to an element of the wrong kind.

#include "core/project.h"

#include <string>
#include <vector>

namespace kuml::sequence {

const Element* findKind(const Project& project, ElementId id, ElementKind kind);
// MessageOccurrence or DestructionOccurrence, else null.
const OccurrenceData* occurrence(const Project& project, ElementId id);
const MessageData* message(const Project& project, ElementId id);

// Its place among the children of an Interaction or InteractionOperand is a
// place in time.
bool isTimed(ElementKind kind);

// The Interaction or InteractionOperand an event lies in, or empty.
ElementId containerOf(const Project& project, ElementId id);
std::vector<ElementId> operandsOf(const Project& project, ElementId fragment);
bool hasSeveralOperands(InteractionOperator op); // 17.12.3.7: the others have exactly one

ElementId lifelineOf(const Project& project, ElementId event);
ElementId replyOf(const Project& project, ElementId call);

// alt, opt, ... with the bounds of a loop (17.6.4.9)
std::string operatorText(const Project& project, ElementId fragment);
const char* operatorName(InteractionOperator op);

// What a call may name as its signature: the accessible operations of the receiver.
std::vector<ElementId> operationsFor(const Project& project, const MessageData& call);

} // namespace kuml::sequence
