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
        else if (name == "--frames")
            options.frames = std::stoi(value());
        else if (name == "--screenshot")
            options.screenshot = value();
        else
            throw std::invalid_argument("Unknown option: " + std::string(name));
    }
    if (!options.screenshot.empty() && options.frames <= 0)
        options.frames = 5; // windows need a few frames to settle
    return options;
}

} // namespace kuml
