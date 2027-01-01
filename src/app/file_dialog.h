#pragma once

#include <filesystem>
#include <future>
#include <optional>
#include <string>

namespace kuml {

// The file dialog of the operating system. It runs in its own thread, because a
// window that stops answering meanwhile is reported as frozen by the desktop.
class FileDialog {
public:
    enum class Mode { Open, Save, Folder }; // Folder ignores the filter
    struct Request {
        Mode mode = Mode::Open;
        std::string filterName; // "K-uml project"
        std::string extension;  // "kuml"
        std::string folder;     // UTF-8; may be empty
        std::string fileName;   // suggestion for saving
    };
    struct Result {
        std::optional<std::filesystem::path> file; // empty: cancelled or failed
        std::string error;                         // technical text; empty: no error
    };

    void open(Request request); // only while !isOpen()
    bool isOpen() const { return result_.valid(); }
    std::optional<Result> poll(); // once, when the user has finished

private:
    std::future<Result> result_;
};

} // namespace kuml
