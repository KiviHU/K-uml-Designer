#include "app/application.h"
#include "app/options.h"
#ifdef KUML_HAS_SETUP
#include "app/setup/wizard.h"
#endif
#include "core/sample.h"
#include "ui/document.h"
#include "i18n/translator.h"
#include "ui/settings/settings.h"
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
#include <utility>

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

// Next to the program in the build folder and on Windows, under share/ once
// installed (also inside an AppImage).
std::filesystem::path findAssets() {
    const SdlPtr<char> base(SDL_GetBasePath());
    const std::filesystem::path program = toPath(base ? base.get() : "");
    if (std::filesystem::is_directory(program / "assets"))
        return program / "assets";
    return (program / KUML_ASSETS_FROM_BIN).lexically_normal();
}

// A missing icon is not worth refusing to start.
void setWindowIcon(SDL_Window* window, const std::filesystem::path& assets) {
    const std::u8string file = (assets / "icons" / "k-uml-designer.bmp").u8string();
    const SdlPtr<SDL_Surface> icon(SDL_LoadBMP(reinterpret_cast<const char*>(file.c_str())));
    if (icon)
        SDL_SetWindowIcon(window, icon.get());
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

// Where settings and layout are kept; empty for test runs, which neither read
// nor change what belongs to the user.
std::filesystem::path prefsFolder(const Options& options) {
    if (!options.prefs.empty()) {
        std::filesystem::path folder = toPath(options.prefs.c_str());
        std::filesystem::create_directories(folder);
        return folder;
    }
    if (options.frames > 0)
        return {};
    const SdlPtr<char> prefs(SDL_GetPrefPath("K-uml", "K-uml Designer"));
    return prefs ? toPath(prefs.get()) : std::filesystem::path();
}

// Loads the settings and writes them back when they change. Language and theme
// from the command line are used but never saved.
class SettingsStore {
public:
    SettingsStore(const std::filesystem::path& folder, const Options& options) {
        if (!folder.empty()) {
            file_ = folder / "settings.json";
            saved_ = loadSettings(file_);
        }
        initial_ = saved_;
        if (!options.language.empty())
            initial_.language = options.language;
        if (!options.theme.empty())
            initial_.theme = options.theme == "light" ? ThemeId::Light : ThemeId::Dark;
    }
    const Settings& initial() const { return initial_; }

    void update(const Settings& current) {
        Settings wanted = current;
        if (wanted.language == initial_.language)
            wanted.language = saved_.language;
        if (wanted.theme == initial_.theme)
            wanted.theme = saved_.theme;
        initial_.language = current.language; // once changed, it is the user's own choice
        initial_.theme = current.theme;
        if (file_.empty() || wanted == saved_)
            return;
        saved_ = std::move(wanted);
        try {
            saveSettings(saved_, file_);
        } catch (const std::exception& e) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "%s", e.what()); // not worth losing work for
        }
    }

private:
    std::filesystem::path file_;
    Settings saved_;
    Settings initial_;
};

SdlPtr<SDL_Window> openWindow(const char* title, int width, int height) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SdlPtr<SDL_Window> window(SDL_CreateWindow(
        title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI));
    if (!window)
        throw std::runtime_error(std::string("Cannot open a window: ") + SDL_GetError());
    return window;
}

// Draws `app` until it wants to end; `title` is asked in every frame.
template <class App, class Title, class AfterFrame>
void showUntilDone(SDL_Window* window, SDL_GLContext gl, const Options& options, App& app, Title&& title,
                   AfterFrame&& afterFrame) {
    std::string shown;
    ImGuiIO& io = ImGui::GetIO();

    bool running = true;
    for (int frame = 1; running; ++frame) {
        for (SDL_Event event; SDL_PollEvent(&event);) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT ||
                (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE &&
                 event.window.windowID == SDL_GetWindowID(window)))
                app.requestQuit();
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        app.drawFrame();
        ImGui::Render();

        if (std::string wanted = title(); wanted != shown) {
            shown = std::move(wanted);
            SDL_SetWindowTitle(window, shown.c_str());
        }
        afterFrame();

        glViewport(0, 0, static_cast<int>(io.DisplaySize.x * io.DisplayFramebufferScale.x),
                   static_cast<int>(io.DisplaySize.y * io.DisplayFramebufferScale.y));
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        const bool last = options.frames > 0 && frame >= options.frames;
        if (last && !options.screenshot.empty())
            saveScreenshot(window, options.screenshot);

        if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
            ImGui::UpdatePlatformWindows();
            ImGui::RenderPlatformWindowsDefault();
            SDL_GL_MakeCurrent(window, gl);
        }
        SDL_GL_SwapWindow(window);
        running = !last && !app.wantsQuit();
    }
}

#ifdef KUML_HAS_SETUP

ImTextureID loadLogo(const std::filesystem::path& assets) {
    const std::string file = (assets / "icons" / "k-uml-designer.bmp").string();
    const SdlPtr<SDL_Surface> original(SDL_LoadBMP(file.c_str()));
    const SdlPtr<SDL_Surface> image(original ? SDL_ConvertSurfaceFormat(original.get(), SDL_PIXELFORMAT_RGBA32, 0)
                                             : nullptr);
    if (!image)
        return ImTextureID_Invalid; // the wizard works without it
    GLuint texture = 0; // lives as long as the window
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image->w, image->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, image->pixels);
    return texture;
}

// Installs the program from where it runs now (an AppImage is a folder while it
// runs), or removes it from there.
void runSetup(const Options& options) {
    const std::filesystem::path here =
        std::filesystem::read_symlink("/proc/self/exe").parent_path().parent_path();
    const setup::Home home = setup::currentHome();
    if (options.quiet) {
        if (options.uninstall) {
            setup::uninstall(here, home);
            return;
        }
        const std::filesystem::path folder = options.folder.empty()
                                                 ? setup::defaultFolder(home)
                                                 : std::filesystem::absolute(options.folder).lexically_normal();
        setup::Installation installation(here, folder, home, true);
        try {
            installation.run();
        } catch (...) {
            installation.undo();
            throw;
        }
        return;
    }

    const SdlSession sdl;
    const std::filesystem::path assets = findAssets();
    translator().load(assets / "lang");
    if (options.language.empty())
        translator().setLanguage(systemLanguage());
    else if (!translator().setLanguage(options.language))
        throw std::invalid_argument("Unknown language: " + options.language);
    const SdlPtr<SDL_Window> window = openWindow(tr("setup.title"), 760, 480);
    setWindowIcon(window.get(), assets);
    const GlContext gl(window.get());
    const ImGuiSession imgui(window.get(), gl.handle);
    ImGui::GetIO().IniFilename = nullptr;
    loadFonts(assets / "fonts");
    setup::Wizard wizard(options.setup ? setup::Wizard::Task::Install : setup::Wizard::Task::Uninstall, here, home,
                         loadLogo(assets));
    showUntilDone(window.get(), gl.handle, options, wizard, [&] { return wizard.title(); }, [] {});
}

#endif

void run(const Options& options) {
    const SdlSession sdl;

    const std::filesystem::path assets = findAssets();
    translator().load(assets / "lang");
    if (!options.language.empty() && !translator().setLanguage(options.language))
        throw std::invalid_argument("Unknown language: " + options.language);
    const std::filesystem::path prefs = prefsFolder(options);
    SettingsStore store(prefs, options);

    const SdlPtr<SDL_Window> window = openWindow(tr("app.title"), 1280, 800);
    setWindowIcon(window.get(), assets);
    const GlContext gl(window.get());
    // Before the ImGui session, which saves the layout when it ends.
    const std::u8string iniFile = prefs.empty() ? std::u8string() : (prefs / "layout.ini").u8string();
    const ImGuiSession imgui(window.get(), gl.handle);

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_ViewportsEnable;
    io.IniFilename = iniFile.empty() ? nullptr : reinterpret_cast<const char*>(iniFile.c_str());
    loadFonts(assets / "fonts");

    Application app(store.initial(), systemLanguage());
    if (!prefs.empty())
        app.setAutosaveFolder(prefs / "autosave");
    if (options.sample)
        setProject(app.context(), makeSampleProject());
    else if (!options.file.empty())
        app.openFile(toPath(options.file.c_str()));
    else
        app.offerRecovery();
    if (options.settings)
        app.run(Command::Settings);
    showUntilDone(window.get(), gl.handle, options, app, [&] { return windowTitle(app.context()); }, [&] {
        if (!ImGui::IsAnyItemActive()) // not at every step while a colour is dragged
            store.update(app.context().settings);
    });
    store.update(app.context().settings);
}

} // namespace

int main(int argc, char** argv) {
    try {
        const kuml::Options options = kuml::parseOptions(argc, argv);
        try {
#ifdef KUML_HAS_SETUP
            if (options.setup || options.uninstall) {
                runSetup(options);
                return 0;
            }
#endif
            run(options);
        } catch (const std::exception& e) {
            if (options.frames <= 0 && !options.quiet) // nobody would close the box in a test run
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "K-uml Designer", e.what(), nullptr);
            throw;
        }
        return 0;
    } catch (const std::exception& e) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s", e.what());
        return 1;
    }
}
