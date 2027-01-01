#pragma once

// Installing for one user on Linux, without administrator rights. What is
// installed is the folder that holds the running program ("payload"), laid out by
// `cmake --install`: bin/k-uml-designer, share/...
//
// A list of the installed files stays in the folder; only those are ever removed.

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace kuml::setup {

// What belongs to the user rather than to the installed folder.
struct Home {
    std::filesystem::path folder; // $HOME
    std::filesystem::path data;   // $XDG_DATA_HOME: menu entry, icons and file type
};
Home currentHome(); // throws std::runtime_error without $HOME

std::filesystem::path programIn(const std::filesystem::path& folder);
bool isComplete(const std::filesystem::path& folder);  // holds a program that can be installed
bool isInstalled(const std::filesystem::path& folder); // by this class

std::filesystem::path defaultFolder(const Home& home);
// The folder of the program inside a folder that the user has chosen.
std::filesystem::path folderInside(const std::filesystem::path& chosen);

// Copies one file per step, so that a window can show the progress. All
// functions throw std::runtime_error with English technical text.
class Installation {
public:
    // `integrate`: also add a menu entry and open .kuml files with the program.
    Installation(std::filesystem::path payload, std::filesystem::path folder, Home home, bool integrate);

    bool step(); // false when everything is done
    void run() {
        while (step()) {}
    }
    float progress() const; // 0 to 1
    void undo() noexcept;   // after an error; leaves an older version alone

private:
    void finish();

    std::filesystem::path payload_;
    std::filesystem::path folder_;
    Home home_;
    bool integrate_;
    bool update_ = false; // an older version is there
    bool finished_ = false;
    std::vector<std::string> files_; // relative to both folders
    std::vector<std::string> old_;
    std::size_t next_ = 0;
};

// Removes the installed files, the folders that are then empty, and the menu entry
// if it starts this program. Settings and projects stay.
void uninstall(const std::filesystem::path& folder, const Home& home);

// Starts a program that goes on when this one ends.
void startDetached(const std::filesystem::path& program);

// The text of a menu entry for the program in `folder`, made from the one in the payload.
std::string desktopEntry(const std::string& original, const std::filesystem::path& folder);

} // namespace kuml::setup
