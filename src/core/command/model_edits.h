#pragma once

// Changes that must keep several elements and views consistent. They work on an
// open Transaction, so they can be combined into one undo step:
//
//     Transaction tx(project);
//     eraseElements(tx, {classId});
//     tx.commit(stack, "edit.delete");
//
// Undo labels: "edit.delete" and "query.edit.*" in assets/lang/*/query.json.

#include "core/command/transaction.h"

#include <set>
#include <string>

namespace kuml {

// Everything that disappears together with the given elements:
//  - their children;
//  - relationships, transitions, flows and messages attached to them;
//  - both ends of an erased association, and the association of an erased end;
//  - what lies on an erased lifeline, its hidden Property, and the occurrences
//    of an erased message.
// Show it before deleting, together with findUsages(). Ids that do not exist
// are ignored.
std::set<ElementId> elementsErasedWith(const Project& project, const std::set<ElementId>& elements);

// Erases these elements and everything in elementsErasedWith(), their views on
// all diagrams, and the diagrams whose context disappears. References held by
// remaining elements are cleared; a trigger without its event is removed.
// Throws std::invalid_argument for the root package.
void eraseElements(Transaction& tx, const std::set<ElementId>& elements);
inline void eraseElement(Transaction& tx, ElementId element) { eraseElements(tx, {element}); }

// Erases only nodes and edges, never elements. Edges that end at an erased view
// go too. A nested node goes if its element belongs to the erased one (a state
// inside a composite state); otherwise it stays and moves up to the next
// enclosing node (an action in a partition). Unknown ids are ignored.
void eraseViews(Transaction& tx, DiagramId diagram, const std::set<ViewId>& views);

// Sets the class behind a lifeline. The hidden Property is created when needed.
// A Property that is not private to this lifeline, such as an attribute of a
// class, is never changed: the lifeline gets its own instead. Throws
// std::invalid_argument if either argument has the wrong kind or is missing.
void setLifelineClass(Transaction& tx, ElementId lifeline, ElementId classifier);
void clearLifelineClass(Transaction& tx, ElementId lifeline);

// An association below `owner` with two unnamed ends that it owns itself:
// memberEnds[0] touches `first` and memberEnds[1] touches `second`. Both may be
// the same classifier. Throws std::invalid_argument if one is not a classifier.
ElementId createAssociation(Transaction& tx, ElementId owner, ElementId first, ElementId second,
                            std::string name = {});

// `base`, or `base` with the first number from 2 that no child of `owner` has.
std::string freeChildName(const Project& project, ElementId owner, const std::string& base);

// A new diagram for `place`, any existing element. Class and use case diagrams
// belong to the nearest package. The others show a behavior: `place` itself or
// the nearest one around it if it has the right kind, otherwise a new one, which
// also gets `name`. A new behavior belongs to the nearest class or package.
DiagramId createDiagramFor(Transaction& tx, DiagramKind kind, ElementId place, const std::string& name);

} // namespace kuml
