#pragma once

// Bringing diagrams of another project into this one.

#include "core/command/transaction.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace kuml {

struct MergeResult {
    ElementId package;               // new, holds everything that was copied
    std::vector<DiagramId> diagrams; // the copies, in the order of the originals
    std::map<DiagramId, std::map<ViewId, ViewId>> views; // per copy: old to new
};

// What these diagrams need: the elements they show and their context, everything
// inside and around those, and everything they refer to. Of a package only the
// needed content is listed.
std::set<ElementId> elementsNeededBy(const Project& project, const std::set<DiagramId>& diagrams);

// Copies these diagrams of `source` with all elements they need, or the whole
// model if they are all its diagrams. The copies get new ids. What lay in the root
// of `source` goes into a new package `name`, so that equal names do not clash; the
// predefined primitive types become those of this project.
//
// Some diagram types keep ids of views in their own places: call
// DiagramType::viewsRenamed() for each copy.
MergeResult mergeProject(Transaction& tx, const Project& source, const std::set<DiagramId>& diagrams,
                         const std::string& name);

} // namespace kuml
