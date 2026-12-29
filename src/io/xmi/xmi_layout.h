#pragma once

// What makes a file of ours come back identical: the ids of the elements and
// the diagrams. Both go into annotations on the model, which other tools ignore.

#include "core/project.h"
#include "io/xmi/xmi_file.h"

#include <map>
#include <string>
#include <vector>

namespace kuml::xmi {

// "12+EAID-5 13-_k13 1*String": our id, then whether the xmi:id is the external
// id of the element (+), was generated (-), or the element is a predefined type
// that is not in the file (*).
std::string idMapText(const std::map<ElementId, std::string>& ids, const std::map<ElementId, std::string>& predefined,
                      const Project& project);

// The diagrams of the project, in the format of .kuml files.
std::string layoutText(const Project& project, std::vector<XmiMessage>& warnings);

// Gives the elements their old ids again. `find` maps an xmi:id to the element
// that was imported for it.
void restoreIds(std::map<ElementId, Element>& elements, ElementId& root, const std::string& idMap,
                const std::string& rootOrder, const std::map<std::string, ElementId>& find);

// The diagrams, without views of elements that are not there. Returns false,
// with a warning, if the text cannot be used.
bool readLayout(const std::string& text, const std::map<ElementId, Element>& elements,
                std::map<DiagramId, Diagram>& diagrams, std::vector<XmiMessage>& warnings);

} // namespace kuml::xmi
