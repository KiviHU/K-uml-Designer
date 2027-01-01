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

    // Linux only; see setup/installation.h.
    bool setup = false;     // --setup: install this copy of the program
    bool uninstall = false; // --uninstall: remove it from where it is installed
    bool quiet = false;     // --quiet: do either without a window and without asking
    std::string folder;     // --folder <folder>: where --setup --quiet installs to
};

#ifdef __linux__ // on Windows the installer is a program of its own
#define KUML_HAS_SETUP 1
#endif

// Throws std::invalid_argument with a message for the user.
Options parseOptions(int argc, char** argv);

} // namespace kuml
