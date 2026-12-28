#pragma once

#include <string>

namespace kuml {

struct Options {
    std::string file;       // <file>: open this .kuml project, or import .xmi, .uml or .xml
    bool sample = false;    // --sample: open the sample project
    std::string language;   // --lang <code>: only for this run
    std::string theme;      // --theme dark|light: only for this run
    std::string prefs;      // --prefs <folder>: keep settings and layout there
    bool settings = false;  // --settings: open the settings window
    int frames = 0;         // --frames <n>: quit after n frames; without --prefs nothing is loaded or saved
    std::string screenshot; // --screenshot <file.bmp>: written after the last frame
};

// Throws std::invalid_argument with a message for the user.
Options parseOptions(int argc, char** argv);

} // namespace kuml
