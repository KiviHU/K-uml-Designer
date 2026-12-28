#include "ui/panels/panel.h"

#include "i18n/translator.h"

namespace kuml {

std::vector<std::unique_ptr<Panel>> createPanels() {
    std::vector<std::unique_ptr<Panel>> panels;
    panels.push_back(createToolboxPanel());
    panels.push_back(createExplorerPanel());
    panels.push_back(createDiagramPanel());
    panels.push_back(createPropertiesPanel());
    panels.push_back(createProblemsPanel());
    panels.push_back(createMinimapPanel());
    return panels;
}

std::string windowName(const std::string& panelId) {
    return std::string(tr("panel." + panelId)) + "###" + panelId;
}

} // namespace kuml
