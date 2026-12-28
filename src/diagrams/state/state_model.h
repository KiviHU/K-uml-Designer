#pragma once

// Questions about state machines and small repairs of their ownership. Models
// may be damaged: ids can be missing or belong to other kinds of elements.

#include "core/command/transaction.h"
#include "core/project.h"

#include <string>
#include <vector>

namespace kuml::state {

// State, FinalState or Pseudostate: what a transition can connect (14.2.3.3).
bool isVertex(const Element* element);
bool isPseudostate(const Element* element, PseudostateKind kind);
// Entry and exit points belong to a state or state machine, not to a region (14.5.6.5).
bool isConnectionPoint(const Element* element);
// A State that may contain regions: neither final nor a submachine state (14.5.9.8).
bool canHaveRegions(const Element* element);

// The nearest state machine around the element, or the element itself.
ElementId machineOf(const Project& project, ElementId element);
std::vector<ElementId> regionsOf(const Project& project, ElementId owner);
// Whether `element` is somewhere below `ancestor`; false if they are the same.
bool isInside(const Project& project, ElementId element, ElementId ancestor);
// Whether both can be active at the same time: they lie in different regions of
// one state or state machine. No transition may connect them.
bool areOrthogonal(const Project& project, ElementId a, ElementId b);
// The suggested owner of a transition (14.2.3.8.5): the innermost region that
// contains both ends.
ElementId commonRegion(const Project& project, ElementId source, ElementId target);
// Whether a transition may be of kind Local (14.2.3.8.1, 14.5.11.8).
bool canBeLocal(const Project& project, ElementId source, ElementId target);

std::vector<ElementId> outgoing(const Project& project, ElementId vertex);
std::vector<ElementId> incoming(const Project& project, ElementId vertex);
// Internal transitions of a state. They have no line of their own (14.2.4.9).
std::vector<ElementId> internalTransitions(const Project& project, const Element& state);

// Whether the machine contains `other`, directly or through submachine states.
bool usesMachine(const Project& project, ElementId machine, ElementId other);

// "State 1", "State 2", ...: the first name not used in the state machine.
std::string freeName(const Project& project, ElementId machine, const std::string& base);

// Moves the transition to commonRegion() and corrects its kind after one of its
// ends has changed or moved.
void adaptTransition(Transaction& tx, ElementId transition);

} // namespace kuml::state
