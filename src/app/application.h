#pragma once

#include "ui/app_context.h"
#include "ui/panels/panel.h"

#include <memory>
#include <vector>

namespace kuml {

// The user interface of one frame; knows nothing about SDL or OpenGL.
class Application {
public:
    Application();
    AppContext& context() { return context_; }
    void drawFrame();
    bool wantsQuit() const { return quit_; }

private:
    void drawMenu();

    AppContext context_;
    std::vector<std::unique_ptr<Panel>> panels_;
    bool resetLayout_ = false;
    bool quit_ = false;
};

} // namespace kuml
