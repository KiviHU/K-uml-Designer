#pragma once

#include "core/ids.h"

#include <set>

namespace kuml {

// What the user has selected. Panels share one instance. It is not part of the
// project and may contain ids that no longer exist after an undo.
struct Selection {
    DiagramId diagram;      // the active diagram
    std::set<ViewId> views; // nodes and edges on it
    ElementId element;      // shown in the Properties panel

    void clear() {
        views.clear();
        element = {};
    }
};

} // namespace kuml
