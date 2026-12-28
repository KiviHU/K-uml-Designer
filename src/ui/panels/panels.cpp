#include "ui/panels/panel.h"

#include "i18n/translator.h"

#include <imgui.h>

#include <utility>

namespace kuml {

namespace {

// Stands in until task L provides the real panel.
class PlaceholderPanel : public Panel {
public:
    explicit PlaceholderPanel(std::string id) : id_(std::move(id)) {}
    std::string id() const override { return id_; }
    void draw(AppContext&) override { ImGui::TextDisabled("%s", tr("panel.placeholder")); }

private:
    std::string id_;
};

} // namespace

std::vector<std::unique_ptr<Panel>> createPanels() {
    std::vector<std::unique_ptr<Panel>> panels;
    panels.push_back(createToolboxPanel());
    panels.push_back(createExplorerPanel());
    panels.push_back(createDiagramPanel());
    // TODO(L)
    panels.push_back(std::make_unique<PlaceholderPanel>("properties"));
    panels.push_back(createProblemsPanel());
    panels.push_back(createMinimapPanel());
    return panels;
}

std::string windowName(const std::string& panelId) {
    return std::string(tr("panel." + panelId)) + "###" + panelId;
}

} // namespace kuml
