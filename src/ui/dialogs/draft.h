#pragma once

// A copy of the project to edit, whose changes go back as one undo step.

#include "core/command/transaction.h"

#include <functional>
#include <map>
#include <set>
#include <vector>

namespace kuml {

class ProjectDraft {
public:
    explicit ProjectDraft(const Project& project) : base_(project), project_(project) {}

    // Edit these like the real ones. Changes of diagrams are not taken over;
    // erasing an element removes its views anyway.
    Project& project() { return project_; }
    const Project& project() const { return project_; }
    CommandStack& stack() { return stack_; }
    bool isChanged() const { return project_.elements() != base_.elements(); }

    // Elements that differ from the state the draft started with although the
    // draft changes, erases or newly refers to them. Applying would overwrite
    // what somebody else did.
    std::vector<ElementId> conflicts(const Project& target) const;

    // Writes the changes into `target` and returns true, or does nothing and
    // returns false if there are conflicts or no changes. `prepare` runs before
    // the commit. Afterwards the draft starts from the new state. Throws what
    // `prepare` throws, without changing anything.
    bool apply(Project& target, CommandStack& stack, const char* labelKey,
               const std::function<void(Transaction&)>& prepare);

    // The id that an element of the draft got in the project. Elements created
    // in the draft get a new one when they are applied.
    ElementId applied(ElementId id) const;

private:
    struct Difference {
        std::vector<ElementId> created; // owners before their children
        std::vector<ElementId> changed;
        std::set<ElementId> erased;
    };
    Difference difference() const;

    Project base_;
    Project project_;
    CommandStack stack_;
    std::map<ElementId, ElementId> ids_; // created in the draft -> in the project
};

} // namespace kuml
