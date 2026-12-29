#pragma once

// Questions about activities that only the diagram needs, and edits that keep
// the model consistent. See also validate/rules/activity/activity_edits.h.

#include "core/command/transaction.h"
#include "validate/rules/activity/activity_edits.h"

#include <optional>
#include <string>
#include <vector>

namespace kuml::activity {

// The kind of flow that the tool for `wanted` draws between two nodes. The tool
// for control flows turns to an object flow where only that is possible. Empty
// if no such flow may exist (15.3.3, 15.4.3 and the constraints in 15.7).
std::optional<ElementKind> flowKind(const Project& project, ElementKind wanted, ElementId source, ElementId target);

bool isPartition(const Element* element);
// Whether `element` is `ancestor` or somewhere below it.
bool isWithin(const Project& project, ElementId element, ElementId ancestor);
// The partitions that list this node themselves, not their superpartitions.
std::vector<ElementId> partitionsOf(const Project& project, ElementId node);
// The node leaves its partitions and joins this one, if it is not empty.
void assignPartition(Transaction& tx, ElementId node, ElementId partition);

// The nearest class or actor that is responsible for the node: of its partition,
// or the class whose behavior the activity is.
ElementId responsibleFor(const Project& project, ElementId node);
// What a CallOperationAction may call: the accessible operations of the class
// responsible for it, or of all classes if there is none or it has none.
std::vector<ElementId> callableOperations(const Project& project, ElementId action);

// Whether the program made up this name: the translation of the key, perhaps
// with a number.
bool isDefaultName(const std::string& name, const char* key);

// An ActivityParameterNode has the type of its parameter (15.7.6.5), and here
// also its name. Carries a change of this transaction over from one to the other.
void syncParameters(Transaction& tx, ElementId activity);

} // namespace kuml::activity
