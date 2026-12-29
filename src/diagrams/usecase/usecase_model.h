#pragma once

// Questions and changes shared by the parts of the use case diagram. All of it
// must survive damaged and cyclic models.

#include "canvas/diagram_type.h"
#include "diagrams/class/links.h"

#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace kuml::usecase {

const Element* findKind(const Project& project, ElementId id, ElementKind kind);
bool isSubjectKind(ElementKind kind); // may be shown as a system boundary
ElementId nearestPackage(const Project& project, ElementId id);

// --- Subjects ---

const Element* elementOf(const Project& project, const NodeView* node);
// The node, if it shows a system boundary.
const NodeView* findBoundary(const Project& project, const Diagram& diagram, ViewId node);
const NodeView* boundaryAt(const Project& project, const Diagram& diagram, Vec2 position); // the topmost
bool hasSubject(const Project& project, ElementId useCase, ElementId subject);
void addSubject(Transaction& tx, ElementId useCase, ElementId subject);
void removeSubject(Transaction& tx, ElementId useCase, ElementId subject);

// `wanted`, or the first place below it that overlaps no node except `ignored`.
Rect freePlace(const Diagram& diagram, Rect wanted, const std::set<ViewId>& ignored);
// Moves a node to the nearest side of a boundary.
void moveBeside(Transaction& tx, DiagramId diagram, const DiagramType& type, ViewId node, ViewId boundary);
// Takes nodes out of boundaries they do not belong in.
void tidyNesting(Transaction& tx, DiagramId diagram, const DiagramType& type);

// --- Relationships ---

std::vector<ElementId> extensionPointsOf(const Project& project, ElementId useCase);
// Keeps only extension points of the extended use case (18.2.2.5). If none is
// left and there is no choice, takes the only one.
void adaptExtensionPoints(Transaction& tx, ElementId extend);

// Whether `kind` relationships lead from one element to another, at least one.
// `except` is ignored.
bool reaches(const Project& project, ElementKind kind, ElementId from, ElementId to, ElementId except = {});
// Whether such a relationship exists already, apart from `except`.
bool hasLink(const Project& project, ElementKind kind, ElementId source, ElementId target, ElementId except = {});
// A relationship between two elements that the diagram does not show, or empty.
// Associations count in both directions.
ElementId hiddenLink(const Project& project, const Diagram& diagram, ElementKind kind, ElementId a, ElementId b);

// What a line of a use case diagram connects. Empty for damaged relationships and
// for those that do not concern an actor or a use case.
std::optional<std::pair<ElementId, ElementId>> lineEnds(const Project& project, const Element& relationship);
// As kuml::missingLines(), for the lines of a use case diagram.
std::vector<MissingLine> undrawnLines(const Project& project, const Diagram& diagram, ViewId node);
void drawMissingLines(Transaction& tx, DiagramId diagram, ViewId node);
// Attaches lines to the ends that their relationships have now.
void tidyLines(Transaction& tx, DiagramId diagram);

// The use case diagrams with a line for this relationship.
std::vector<DiagramId> diagramsShowing(const Project& project, ElementId relationship);

} // namespace kuml::usecase
