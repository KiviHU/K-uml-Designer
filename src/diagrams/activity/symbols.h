#pragma once

// The look of the nodes: 15.3.4, 15.4.4, 15.6.4 and 16.3.4.2.

#include "canvas/painter.h"
#include "core/project.h"
#include "layout/node_content.h"

namespace kuml::activity {

NodeContent describeNode(const Project& project, const NodeView& node);
void drawNode(Painter& painter, const Project& project, const Diagram& diagram, const NodeView& node);

} // namespace kuml::activity
