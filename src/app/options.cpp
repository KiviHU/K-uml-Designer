#include "app/options.h"

#include <stdexcept>
#include <string_view>

namespace kuml {

Options parseOptions(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view name = argv[i];
        const auto value = [&]() -> std::string {
            if (++i >= argc)
                throw std::invalid_argument(std::string(name) + " needs a value");
            return argv[i];
        };
        if (name == "--sample")
            options.sample = true;
        else if (name == "--lang")
            options.language = value();
        else if (name == "--theme")
            options.theme = value();
        else if (name == "--prefs")
            options.prefs = value();
        else if (name == "--settings")
            options.settings = true;
        else if (name == "--frames")
            options.frames = std::stoi(value());
        else if (name == "--screenshot")
            options.screenshot = value();
#ifdef KUML_HAS_SETUP
        else if (name == "--setup")
            options.setup = true;
        else if (name == "--uninstall")
            options.uninstall = true;
        else if (name == "--quiet")
            options.quiet = true;
        else if (name == "--folder")
            options.folder = value();
#endif
        else if (!name.starts_with('-') && options.file.empty())
            options.file = name;
        else
            throw std::invalid_argument("Unknown option: " + std::string(name));
    }
    if (!options.theme.empty() && options.theme != "dark" && options.theme != "light")
        throw std::invalid_argument("Unknown theme: " + options.theme);
    if (options.setup && options.uninstall)
        throw std::invalid_argument("--setup and --uninstall exclude each other");
    if ((options.quiet && !options.setup && !options.uninstall) ||
        (!options.folder.empty() && !(options.setup && options.quiet)))
        throw std::invalid_argument("--quiet needs --setup or --uninstall, and --folder needs --setup --quiet");
    if (!options.screenshot.empty() && options.frames <= 0)
        options.frames = 5; // windows need a few frames to settle
    return options;
}

} // namespace kuml
