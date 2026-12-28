#pragma once

// Which relationships of the model could be shown on a class diagram.

#include "core/command/transaction.h"

#include <optional>
#include <utility>
#include <vector>

namespace kuml {

// Packages, comments and the classifiers of a class diagram.
bool isClassNode(ElementKind kind);
bool isClassBox(ElementKind kind); // without packages and comments

// A line between two nodes that is not drawn yet. An empty element stands for
// the line of a comment.
struct MissingLine {
    ElementId element;
    ViewId source;
    ViewId target;
};

// What a line of a class diagram connects; empty for other kinds of elements and
// for damaged ones.
std::optional<std::pair<ElementId, ElementId>> endsOf(const Project& project, const Element& relationship);

bool isAnnotated(const Project& project, ElementId comment, ElementId element);
const NodeView* findNode(const Diagram& diagram, ViewId id);
const NodeView* firstNodeOf(const Diagram& diagram, ElementId element);
bool isShown(const Diagram& diagram, ElementId relationship);
bool isAnchorShown(const Diagram& diagram, ElementId comment, ElementId element);

// The lines between this node and the others (or itself) that the model has but
// the diagram does not show.
std::vector<MissingLine> missingLines(const Project& project, const Diagram& diagram, ViewId node);
void showMissingLines(Transaction& tx, DiagramId diagram, ViewId node);

} // namespace kuml
