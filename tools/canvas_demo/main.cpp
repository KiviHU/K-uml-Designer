// Shows the sample project on the canvas, for trying out the interaction.
//
//   canvas_demo [--diagram <n>] [--light] [--lang <code>] [--zoom <z>] [--select]
//               [--tool <id>] [--drag <x0,y0,x1,y1>] [--stress <nodes>]
//               [--frames <n>] [--screenshot <file.bmp>]
//
// --drag holds the left button from one world position to another, so that a
// screenshot can show what a drag looks like.

#include "canvas/canvas.h"
#include "canvas/canvas_fonts.h"
#include "core/sample.h"
#include "demo_diagram_type.h"
#include "i18n/translator.h"

#include <SDL.h>
#include <SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl2.h>

#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace kuml;

struct Options {
    int diagram = 0;
    bool light = false;
    bool select = false; // everything, to show the handles
    float zoom = 0.0f;   // 0: fit
    int frames = 0;
    int stress = 0; // --stress <n>: a diagram with n nodes, to measure speed
    std::string tool;
    std::vector<float> drag;
    std::string language = "en";
    std::string screenshot;
};

Options parse(int argc, char** argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string name = argv[i];
        const auto value = [&]() -> std::string {
            if (++i >= argc)
                throw std::invalid_argument(name + " needs a value");
            return argv[i];
        };
        if (name == "--diagram")
            o.diagram = std::stoi(value());
        else if (name == "--light")
            o.light = true;
        else if (name == "--select")
            o.select = true;
        else if (name == "--zoom")
            o.zoom = std::stof(value());
        else if (name == "--frames")
            o.frames = std::stoi(value());
        else if (name == "--stress")
            o.stress = std::stoi(value());
        else if (name == "--tool")
            o.tool = value();
        else if (name == "--drag") {
            std::stringstream numbers(value());
            for (std::string n; std::getline(numbers, n, ',');)
                o.drag.push_back(std::stof(n));
            if (o.drag.size() != 4)
                throw std::invalid_argument("--drag needs four numbers");
        } else if (name == "--lang")
            o.language = value();
        else if (name == "--screenshot")
            o.screenshot = value();
        else
            throw std::invalid_argument("Unknown option: " + name);
    }
    if (!o.screenshot.empty() && o.frames <= 0)
        o.frames = 10;
    return o;
}

DiagramColors demoColors(bool light) {
    const auto grey = [](float v) { return Color{v, v, v, 1.0f}; };
    DiagramColors c;
    c.background = grey(light ? 0.98f : 0.12f);
    c.grid = grey(light ? 0.88f : 0.20f);
    c.nodeFill = grey(light ? 1.0f : 0.20f);
    c.headerFill = grey(light ? 0.93f : 0.27f);
    c.nodeBorder = c.edge = grey(light ? 0.25f : 0.65f);
    c.text = grey(light ? 0.10f : 0.92f);
    c.selection = light ? Color{0.10f, 0.42f, 0.80f, 1.0f} : Color{0.26f, 0.59f, 0.98f, 1.0f};
    c.error = {0.90f, 0.25f, 0.25f, 1.0f};
    return c;
}

// All line ends, routes and shapes on one diagram.
void addGallery(Project& project, CommandStack& stack) {
    using K = ElementKind;
    Transaction tx(project);
    const ElementId root = project.root();
    const DiagramId id = tx.createDiagram(DiagramKind::Class, root, "Gallery").id;
    const auto node = [&](K kind, const std::string& name, Rect bounds, ViewId parent = {}) {
        return tx.addNode(id, tx.create(kind, root, name).id, bounds, parent).id;
    };
    const auto line = [&](ViewId a, ViewId b, const std::string& ends, const std::string& name,
                          K kind = K::Dependency) -> EdgeView& {
        Element& e = tx.create(kind, root, name);
        e.stereotype = ends;
        return tx.addEdge(id, e.id, a, b);
    };
    const char* names[] = {"none", "open", "filled", "triangle", "diamond", "filled diamond", "cross", "circle"};
    for (int i = 0; i < 8; ++i) {
        const float y = 40.0f + static_cast<float>(i) * 50.0f;
        const ViewId a = node(K::Class, "A", {{40, y}, {60, 30}});
        const ViewId b = node(K::Class, "B", {{260, y}, {60, 30}});
        line(a, b, std::to_string(i) + "/" + std::to_string(i), names[i]);
    }
    const ViewId package = node(K::Package, "Package", {{380, 40}, {300, 200}});
    const ViewId inner = node(K::Class, "Őrült űrhajó", {{400, 90}, {130, 60}}, package);
    const ViewId state = node(K::State, "State", {{580, 160}, {80, 50}}, package);
    line(inner, state, "", "inside", K::Dependency);
    line(inner, inner, "", "self", K::Association);
    const ViewId oval = node(K::UseCase, "Use case", {{420, 300}, {150, 60}});
    const ViewId diamond = node(K::DecisionNode, "", {{700, 300}, {60, 60}});
    const ViewId far = node(K::Class, "Far", {{820, 420}, {100, 60}});
    EdgeView& free = line(oval, diamond, "", "free", K::Generalization);
    free.style = RouteStyle::Free;
    free.bends = {{620, 260}, {660, 380}};
    line(oval, far, "", "«include»", K::Dependency).style = RouteStyle::Free;
    line(diamond, far, "", "", K::InterfaceRealization);
    tx.commit(stack, "edit.create_sample");
}

DiagramId addStress(Project& project, CommandStack& stack, int count) {
    Transaction tx(project);
    const DiagramId id = tx.createDiagram(DiagramKind::Class, project.root(), "Stress").id;
    std::vector<ViewId> nodes;
    for (int i = 0; i < count; ++i) {
        const ElementId e = tx.create(ElementKind::Class, project.root(), "Class" + std::to_string(i)).id;
        for (int j = 0; j < 4; ++j)
            tx.create(ElementKind::Property, e, "attribute" + std::to_string(j));
        nodes.push_back(tx.addNode(id, e, {{static_cast<float>(i % 25) * 220.0f, static_cast<float>(i / 25) * 180.0f},
                                           {160, 110}}).id);
    }
    for (int i = 0; i < count * 8 / 5; ++i) {
        const ElementId e = tx.create(ElementKind::Dependency, project.root(), "uses").id;
        tx.addEdge(id, e, nodes[i % count], nodes[(i * 7 + 1) % count]);
    }
    tx.commit(stack, "edit.create_sample");
    return id;
}

void saveScreenshot(SDL_Window* window, const std::string& file) {
    int width = 0;
    int height = 0;
    SDL_GL_GetDrawableSize(window, &width, &height);
    SDL_Surface* image = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_RGBA32);
    if (!image)
        throw std::runtime_error(SDL_GetError());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    for (int y = 0; y < height; ++y)
        glReadPixels(0, height - 1 - y, width, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                     static_cast<unsigned char*>(image->pixels) + y * image->pitch);
    const bool saved = SDL_SaveBMP(image, file.c_str()) == 0;
    SDL_FreeSurface(image);
    if (!saved)
        throw std::runtime_error(SDL_GetError());
}

struct Demo {
    explicit Demo(const Options& o) : options(o), colors(demoColors(o.light)) {
        addGallery(project, stack);
        if (options.stress > 0)
            addStress(project, stack, options.stress);
        stack.clear();
        for (const auto& [id, diagram] : project.diagrams())
            diagrams.push_back(id);
        current = options.stress > 0
                      ? diagrams.back()
                      : diagrams.at(static_cast<std::size_t>(options.diagram) % diagrams.size());
        if (options.select) {
            selection.diagram = current;
            for (const auto& [id, edge] : project.get(current).edges)
                selection.views.insert(id);
        }
        tool = options.tool;
        for (const DiagramId id : diagrams)
            canvases[id].zoomToFit();
        if (options.zoom > 0.0f) {
            canvases[current] = {};
            canvases[current].viewport().zoom = options.zoom;
        }
    }

    void simulateDrag(int frame) {
        if (options.drag.empty() || frame < 3) // the canvas needs its position first
            return;
        const Vec2 from{options.drag[0], options.drag[1]};
        const Vec2 to{options.drag[2], options.drag[3]};
        const Vec2 p = canvases[current].viewport().toScreen(frame < 6 ? from : to);
        ImGui::GetIO().AddMousePosEvent(p.x, p.y);
        if (frame == 4)
            ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    }

    void draw() {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGui::Begin("demo", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
        const DemoDiagramType type(project.get(current).kind);

        const auto button = [](const std::string& text, bool active) {
            if (active)
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            const bool pressed = ImGui::Button(text.c_str());
            if (active)
                ImGui::PopStyleColor();
            ImGui::SameLine();
            return pressed;
        };
        for (const DiagramId id : diagrams)
            if (button(project.get(id).name + "##" + std::to_string(id.value), id == current))
                current = id;
        ImGui::NewLine();
        for (const Tool& t : type.tools())
            if (button(tr(t.labelKey), tool == t.id))
                tool = tool == t.id ? "" : t.id;
        const ImGuiIO& io = ImGui::GetIO();
        const bool undo = io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z);
        const bool redo = io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y);
        const std::string next = stack.undoEdit() ? tr(stack.undoEdit()->labelKey()) : "";
        if (button("Undo: " + next + "###undo", false) || undo)
            stack.undo(project);
        if (button("Redo", false) || redo)
            stack.redo(project);
        Canvas& canvas = canvases[current];
        ImGui::Text("%.0f%%  %s", canvas.viewport().zoom * 100.0f, message.c_str());

        const CanvasEvents events = canvas.draw(current, {project, stack, selection, type, colors, tool});
        if (events.toolFinished)
            tool.clear();
        if (events.doubleClicked)
            message = "double click: " + std::to_string(events.doubleClicked.value);
        ImGui::End();
    }

    Options options;
    DiagramColors colors;
    Project project = makeSampleProject();
    CommandStack stack;
    Selection selection;
    std::vector<DiagramId> diagrams;
    DiagramId current;
    std::map<DiagramId, Canvas> canvases;
    std::string tool;
    std::string message;
};

void run(const Options& options) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0)
        throw std::runtime_error(SDL_GetError());
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_Window* window =
        SDL_CreateWindow("Canvas demo", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1100, 700,
                         SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_GLContext gl = window ? SDL_GL_CreateContext(window) : nullptr;
    if (!gl)
        throw std::runtime_error(SDL_GetError());

    const std::filesystem::path assets = KUML_ASSETS_DIR;
    translator().load(assets / "lang");
    translator().setLanguage(options.language);
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplSDL2_InitForOpenGL(window, gl);
    ImGui_ImplOpenGL3_Init("#version 330 core");
    loadCanvasFonts(assets / "fonts");
    if (options.light)
        ImGui::StyleColorsLight();

    {
        Demo demo(options);
        double seconds = 0.0;
        int frame = 0;
        for (bool running = true; running;) {
            ++frame;
            for (SDL_Event event; SDL_PollEvent(&event);) {
                ImGui_ImplSDL2_ProcessEvent(&event);
                running = running && event.type != SDL_QUIT;
            }
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            demo.simulateDrag(frame);
            ImGui::NewFrame();
            const auto start = std::chrono::steady_clock::now();
            demo.draw();
            seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            ImGui::Render();
            const ImVec2 size = ImGui::GetIO().DisplaySize;
            const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
            glViewport(0, 0, static_cast<int>(size.x * scale.x), static_cast<int>(size.y * scale.y));
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            const bool last = options.frames > 0 && frame >= options.frames;
            if (last && !options.screenshot.empty())
                saveScreenshot(window, options.screenshot);
            SDL_GL_SwapWindow(window);
            running = running && !last;
        }
        std::printf("%.2f ms per frame for the canvas\n", seconds * 1000.0 / frame);
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(gl);
    SDL_DestroyWindow(window);
    SDL_Quit();
}

} // namespace

int main(int argc, char** argv) {
    try {
        run(parse(argc, argv));
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
