#pragma once

#include <string>

namespace kuml {

struct Options {
    bool sample = false;    // --sample: open the sample project
    std::string language;   // --lang <code>
    int frames = 0;         // --frames <n>: quit after n frames; uses no saved settings
    std::string screenshot; // --screenshot <file.bmp>: written after the last frame
};

// Throws std::invalid_argument with a message for the user.
Options parseOptions(int argc, char** argv);

} // namespace kuml
