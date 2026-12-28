#pragma once

#include "ui/app_context.h"

#include <memory>
#include <string>
#include <vector>

namespace kuml {

// A dockable window.
class Panel {
public:
    virtual ~Panel() = default;
    // Never translated and never changed: the saved window layout depends on it.
    virtual std::string id() const = 0; // "properties"; the title is "panel.properties"
    virtual void draw(AppContext& context) = 0; // inside Begin/End

    bool visible = true;
};

std::vector<std::unique_ptr<Panel>> createPanels();

std::unique_ptr<Panel> createToolboxPanel();
std::unique_ptr<Panel> createExplorerPanel();
std::unique_ptr<Panel> createProblemsPanel();

// "Translated title###id". The part after ### is the identity of the window,
// so changing the language keeps the layout.
std::string windowName(const std::string& panelId);

// ImGui drag and drop payload of an element dragged from the Model Explorer.
// The data is one ElementId, copied by value.
inline constexpr const char* kElementPayload = "KUML_ELEMENT";

} // namespace kuml
