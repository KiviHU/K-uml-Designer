#include "app/application.h"
#include "app/options.h"
#include "core/sample.h"
#include "i18n/translator.h"
#include "ui/theme/theme.h"

#include <SDL.h>
#include <SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl2.h>

#include <exception>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>

namespace {

using namespace kuml;

struct SdlDeleter {
    void operator()(char* p) const { SDL_free(p); }
    void operator()(SDL_Locale* p) const { SDL_free(p); }
    void operator()(SDL_Window* p) const { SDL_DestroyWindow(p); }
    void operator()(SDL_Surface* p) const { SDL_FreeSurface(p); }
};
template <class T>
using SdlPtr = std::unique_ptr<T, SdlDeleter>;

struct SdlSession {
    SdlSession() {
        // Panels can only leave the main window under X11: Wayland does not let
        // applications position windows. SDL_VIDEODRIVER still overrides this.
#ifdef __linux__
        if (!SDL_getenv("SDL_VIDEODRIVER"))
            SDL_SetHint(SDL_HINT_VIDEODRIVER, "x11,wayland");
#endif
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0)
            throw std::runtime_error(std::string("SDL: ") + SDL_GetError());
    }
    ~SdlSession() { SDL_Quit(); }
    SdlSession(const SdlSession&) = delete;
    SdlSession& operator=(const SdlSession&) = delete;
};

struct GlContext {
    explicit GlContext(SDL_Window* window) : handle(SDL_GL_CreateContext(window)) {
        if (!handle)
            throw std::runtime_error(std::string("OpenGL 3.3 is required: ") + SDL_GetError());
        SDL_GL_SetSwapInterval(1);
    }
    ~GlContext() { SDL_GL_DeleteContext(handle); }
    GlContext(const GlContext&) = delete;
    GlContext& operator=(const GlContext&) = delete;
    SDL_GLContext handle;
};

struct ImGuiSession {
    ImGuiSession(SDL_Window* window, SDL_GLContext gl) {
        ImGui::CreateContext();
        ImGui_ImplSDL2_InitForOpenGL(window, gl);
        ImGui_ImplOpenGL3_Init("#version 330 core");
    }
    ~ImGuiSession() {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext();
    }
    ImGuiSession(const ImGuiSession&) = delete;
    ImGuiSession& operator=(const ImGuiSession&) = delete;
};

// SDL paths are UTF-8 on every platform.
std::filesystem::path toPath(const char* utf8) {
    return std::filesystem::path(reinterpret_cast<const char8_t*>(utf8));
}

std::string systemLanguage() {
    const SdlPtr<SDL_Locale> locales(SDL_GetPreferredLocales());
    return translator().match(locales && locales->language ? locales->language : "");
}

void saveScreenshot(SDL_Window* window, const std::string& file) {
    int width = 0;
    int height = 0;
    SDL_GL_GetDrawableSize(window, &width, &height);
    const SdlPtr<SDL_Surface> image(SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_RGBA32));
    if (!image)
        throw std::runtime_error(SDL_GetError());
    // OpenGL starts at the bottom row, so the rows are read one by one.
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    for (int y = 0; y < height; ++y)
        glReadPixels(0, height - 1 - y, width, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                     static_cast<unsigned char*>(image->pixels) + y * image->pitch);
    if (SDL_SaveBMP(image.get(), file.c_str()) != 0)
        throw std::runtime_error(SDL_GetError());
}

void run(const Options& options) {
    const SdlSession sdl;

    const SdlPtr<char> base(SDL_GetBasePath());
    const std::filesystem::path assets = toPath(base ? base.get() : "") / "assets";
    translator().load(assets / "lang");
    if (options.language.empty())
        translator().setLanguage(systemLanguage());
    else if (!translator().setLanguage(options.language))
        throw std::invalid_argument("Unknown language: " + options.language);

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    const SdlPtr<SDL_Window> window(SDL_CreateWindow(
        tr("app.title"), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 800,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI));
    if (!window)
        throw std::runtime_error(std::string("Cannot open a window: ") + SDL_GetError());
    const GlContext gl(window.get());
    const ImGuiSession imgui(window.get(), gl.handle);

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_ViewportsEnable;
    // Test runs neither read nor change the user's layout.
    const SdlPtr<char> prefs(options.frames > 0 ? nullptr : SDL_GetPrefPath("K-uml", "K-uml Designer"));
    const std::string iniFile = prefs ? std::string(prefs.get()) + "layout.ini" : std::string();
    io.IniFilename = iniFile.empty() ? nullptr : iniFile.c_str();

    // u8string: ImGui expects UTF-8 file names, also on Windows.
    const std::u8string font = (assets / "fonts" / "NotoSans-Regular.ttf").u8string();
    if (!io.Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(font.c_str()), 17.0f))
        throw std::runtime_error("Cannot load the font");

    Application app;
    if (options.sample)
        app.context().project = makeSampleProject();
    applyTheme(app.context().settings);

    bool running = true;
    for (int frame = 1; running; ++frame) {
        for (SDL_Event event; SDL_PollEvent(&event);) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT ||
                (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE &&
                 event.window.windowID == SDL_GetWindowID(window.get())))
                running = false;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        app.drawFrame();
        ImGui::Render();

        glViewport(0, 0, static_cast<int>(io.DisplaySize.x * io.DisplayFramebufferScale.x),
                   static_cast<int>(io.DisplaySize.y * io.DisplayFramebufferScale.y));
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        const bool last = options.frames > 0 && frame >= options.frames;
        if (last && !options.screenshot.empty())
            saveScreenshot(window.get(), options.screenshot);

        if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
            ImGui::UpdatePlatformWindows();
            ImGui::RenderPlatformWindowsDefault();
            SDL_GL_MakeCurrent(window.get(), gl.handle);
        }
        SDL_GL_SwapWindow(window.get());
        running = running && !last && !app.wantsQuit();
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        const kuml::Options options = kuml::parseOptions(argc, argv);
        try {
            run(options);
        } catch (const std::exception& e) {
            if (options.frames <= 0) // nobody would close the box in a test run
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "K-uml Designer", e.what(), nullptr);
            throw;
        }
        return 0;
    } catch (const std::exception& e) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s", e.what());
        return 1;
    }
}
