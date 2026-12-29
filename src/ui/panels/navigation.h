#pragma once

// Links between the diagrams (PLAN.md 3.1): going to linked diagrams, showing
// usages, the diagrams visited before, and asking before a deletion that has
// effects elsewhere.

#include "ui/app_context.h"

#include <functional>
#include <set>
#include <vector>

namespace kuml {

// Where "Go to linked diagram" leads: the diagram if set, otherwise the element
// wherever it is shown, or in the model explorer.
struct Link {
    ElementId element;
    DiagramId diagram;
    friend bool operator==(const Link&, const Link&) = default;
};
std::vector<Link> linkedTargets(const Project& project, ElementId element);
void followLink(AppContext& context, const Link& link);

// The elements that use `element`, as the user knows them: the message instead
// of its occurrence, the lifeline instead of its hidden Property.
std::vector<ElementId> usingElements(const Project& project, ElementId element);

// The "Go to linked diagram" and "Show usages" entries of a context menu. The
// chosen entry is stored in `action`, to run once nothing is being drawn.
void linkMenu(AppContext& context, ElementId element, std::function<void()>& action);

// The "New linked diagram" submenu; draws nothing unless `element` is a class or
// a use case.
void newLinkedDiagramMenu(AppContext& context, ElementId element, std::function<void()>& action);

// --- Back and forward ---------------------------------------------------------

// Call before the active diagram changes to `next`.
void recordVisit(AppContext& context, DiagramId next);
bool canGoBack(const AppContext& context);
bool canGoForward(const AppContext& context);
void goBack(AppContext& context);
void goForward(AppContext& context);

// --- Deleting -----------------------------------------------------------------

// What a deletion does beyond what the user picked.
struct DeletionEffects {
    std::vector<ElementId> erased;    // taken along
    std::vector<ElementId> users;     // lose their reference
    std::vector<DiagramId> lost;      // disappear
    std::vector<DiagramId> changed;   // other diagrams that lose a node or line
    bool empty() const { return erased.empty() && users.empty() && lost.empty() && changed.empty(); }
};
// `current` is the diagram the user is looking at; losing views there is expected.
DeletionEffects deletionEffects(const Project& project, const std::set<ElementId>& elements, DiagramId current);

// A deletion that waits for the answer of the dialog.
struct Deletion {
    std::set<ElementId> elements;
    std::set<ViewId> lines; // without an element of their own, on `diagram`
    DiagramId diagram;
};
void askBeforeDeleting(AppContext& context, Deletion deletion);
bool isDeletionPending(const AppContext& context);
// Answers the dialog: carries the deletion out or forgets it.
void answerDeletion(AppContext& context, bool erase);

// Draws the dialog while a deletion is pending. Any panel may call it; it is
// drawn once per frame.
void drawDeletionDialog(AppContext& context);

} // namespace kuml
