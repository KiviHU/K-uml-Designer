#pragma once

// The look of the nodes, following 14.2.4.

#include "canvas/painter.h"
#include "core/project.h"
#include "layout/node_content.h"

namespace kuml::state {

NodeContent describeNode(const Project& project, const NodeView& node);
void drawNode(Painter& painter, const Project& project, const Diagram& diagram, const NodeView& node);

} // namespace kuml::state
