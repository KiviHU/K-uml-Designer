#pragma once

// Everything visible on a diagram with its final position: the input for both
// drawing and hit testing. Independent of ImGui.

#include "canvas/diagram_type.h"
#include "canvas/labels.h"
#include "canvas/node_edit.h"
#include "canvas/route.h"
#include "canvas/router.h"

#include <set>

namespace kuml {

struct SceneNode {
    ViewId id;
    NodeOutline outline;
    Vec2 minSize;
    bool isContainer = false;
};

struct SceneEdge {
    ViewId id;
    EdgeShape shape;
    Points route;
    bool fixed = false; // the diagram type decides the route
    EdgeAppearance appearance;
    std::vector<PlacedLabel> labels;
    Rect bounds; // of the route
};

struct Scene {
    std::vector<SceneNode> nodes; // enclosing nodes first
    std::vector<SceneEdge> edges; // without those that lack an end

    const SceneNode* node(ViewId id) const;
    const SceneEdge* edge(ViewId id) const;
    std::optional<Rect> bounds() const;
};

// Lines without bends are routed around nodes. A cache kept between calls saves
// routing them again; without one, a shared cache is used.
Scene buildScene(const Project& project, const Diagram& diagram, const DiagramType& type,
                 const ITextMeasurer& measurer, RouteCache* cache = nullptr);

// The shape to edit a line by: a routed line gets its visible corners as bends.
EdgeShape editShape(const SceneEdge& edge);

enum class HitKind { Nothing, Node, Edge, Label, EdgeHandle, ResizeHandle };
struct Hit {
    HitKind kind = HitKind::Nothing;
    ViewId view;
    EdgeHandle handle;                // EdgeHandle
    LineHit line;                     // Edge
    LabelRole role = LabelRole::Name; // Label
    ResizeHandle resize;              // ResizeHandle
};

// The handles a selected edge shows; `pixel` is the size of a pixel in world units.
std::vector<EdgeHandle> visibleHandles(const SceneEdge& edge, float pixel);

// The topmost thing at a point. Handles exist only on selected views.
Hit hitTest(const Scene& scene, const std::set<ViewId>& selected, Vec2 at, float pixel);
const SceneNode* nodeAt(const Scene& scene, Vec2 at);

} // namespace kuml
