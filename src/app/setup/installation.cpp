#include "app/setup/installation.h"

#include "io/files.h"

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace kuml::setup {

namespace {

namespace fs = std::filesystem;

constexpr const char* kName = "K-uml-Designer";
constexpr const char* kProgram = "bin/k-uml-designer";
constexpr const char* kList = "share/k-uml-designer/installed-files.txt";
constexpr const char* kEntry = "applications/k-uml-designer.desktop";
constexpr const char* kFileType = "mime/packages/k-uml-designer.xml";
constexpr const char* kIcons = "icons/hicolor";

[[noreturn]] void fail(const std::string& what, const fs::path& path, const std::error_code& error) {
    throw std::runtime_error(what + " " + path.string() + ": " + error.message());
}

std::vector<std::string> filesBelow(const fs::path& folder) {
    std::vector<std::string> files;
    std::error_code error;
    for (fs::recursive_directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        if (it->is_regular_file())
            files.push_back(it->path().lexically_relative(folder).generic_string());
    if (error)
        fail("Cannot read", folder, error);
    std::sort(files.begin(), files.end());
    return files;
}

// The list is an ordinary file that may have been changed: nothing in it may
// lead out of the folder.
std::vector<std::string> installedFiles(const fs::path& folder) {
    std::vector<std::string> files;
    std::istringstream lines(readFile(folder / kList));
    for (std::string line; std::getline(lines, line);) {
        const fs::path file(line);
        if (!line.empty() && file.is_relative() && std::find(file.begin(), file.end(), "..") == file.end())
            files.push_back(line);
    }
    return files;
}

// Under another name first: a running program cannot be overwritten, but replaced.
void copyFile(const fs::path& from, const fs::path& to) {
    std::error_code error;
    fs::create_directories(to.parent_path(), error);
    if (error)
        fail("Cannot create", to.parent_path(), error);
    fs::path temporary = to;
    temporary += ".new";
    fs::copy_file(from, temporary, fs::copy_options::overwrite_existing, error);
    if (!error)
        fs::permissions(temporary, fs::perms::owner_write, fs::perm_options::add, error);
    if (!error)
        fs::rename(temporary, to, error);
    if (error) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        fail("Cannot write", to, error);
    }
}

void removeFiles(const fs::path& folder, const std::vector<std::string>& files) {
    std::set<fs::path> parents;
    std::error_code error;
    for (const std::string& file : files) {
        // A link to elsewhere in place of a folder is not followed.
        const fs::path real = fs::weakly_canonical((folder / file).parent_path(), error);
        const fs::path root = fs::weakly_canonical(folder, error);
        const fs::path inside = real.lexically_relative(root);
        if (inside.empty() || *inside.begin() == "..")
            continue;
        fs::remove(folder / file, error);
        if (error && error != std::errc::not_a_directory) // then it was never there
            fail("Cannot remove", folder / file, error);
        for (fs::path parent = fs::path(file).parent_path(); !parent.empty(); parent = parent.parent_path())
            parents.insert(parent);
    }
    // Longer paths come later in the order, so backwards is from the inside out.
    for (auto it = parents.rbegin(); it != parents.rend(); ++it)
        if (fs::is_empty(folder / *it, error) && !error)
            fs::remove(folder / *it, error);
}

// Runs a helper of the desktop if there is one; without it the entry only
// appears later.
void runQuietly(const char* program, const fs::path& argument) {
    const std::string text = argument.string();
    const pid_t child = fork();
    if (child == 0) {
        if (const int null = open("/dev/null", O_RDWR); null >= 0) {
            dup2(null, 1);
            dup2(null, 2);
        }
        execlp(program, program, text.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    if (child > 0)
        waitpid(child, nullptr, 0);
}

void refreshDesktop(const Home& home) {
    runQuietly("update-mime-database", home.data / "mime");
    runQuietly("update-desktop-database", home.data / "applications");
}

// The program as an argument of Exec=; see "The Exec key" in the Desktop Entry
// Specification. Backslashes are doubled twice: for the quotes and for the file.
std::string execArgument(const fs::path& program) {
    std::string text = "\"";
    for (const char c : program.string()) {
        if (c == '"' || c == '`' || c == '$')
            text += "\\\\";
        else if (c == '\\')
            text += "\\\\\\";
        else if (c == '%')
            text += '%';
        text += c;
    }
    return text + '"';
}

} // namespace

Home currentHome() {
    const char* home = std::getenv("HOME");
    if (!home || !fs::path(home).is_absolute())
        throw std::runtime_error("HOME is not set");
    const char* data = std::getenv("XDG_DATA_HOME");
    return {home, data && fs::path(data).is_absolute() ? fs::path(data) : fs::path(home) / ".local/share"};
}

fs::path programIn(const fs::path& folder) { return folder / kProgram; }

bool isComplete(const fs::path& folder) {
    std::error_code ignored;
    return fs::is_regular_file(programIn(folder), ignored) &&
           fs::is_directory(folder / "share/k-uml-designer/assets", ignored) &&
           fs::is_regular_file(folder / "share" / kEntry, ignored);
}

bool isInstalled(const fs::path& folder) {
    std::error_code ignored;
    return fs::is_regular_file(folder / kList, ignored);
}

fs::path defaultFolder(const Home& home) { return home.folder / kName; }

fs::path folderInside(const fs::path& chosen) {
    fs::path folder = chosen.lexically_normal();
    if (!folder.has_filename()) // "/opt/"
        folder = folder.parent_path();
    return folder.filename() == kName || isInstalled(folder) ? folder : folder / kName;
}

std::string desktopEntry(const std::string& original, const fs::path& folder) {
    const std::string program = execArgument(programIn(folder));
    std::istringstream lines(original);
    std::string text;
    for (std::string line; std::getline(lines, line);) {
        if (line.starts_with("Exec="))
            line = "Exec=" + program + " %f";
        text += line + '\n';
    }
    return text + "Actions=uninstall;\n\n"
                  "[Desktop Action uninstall]\n"
                  "Name=Uninstall\n"
                  "Name[hu]=Eltávolítás\n"
                  "Name[de]=Deinstallieren\n"
                  "Exec=" + program + " --uninstall\n";
}

Installation::Installation(fs::path payload, fs::path folder, Home home, bool integrate)
    : payload_(std::move(payload)), folder_(std::move(folder)), home_(std::move(home)), integrate_(integrate) {
    if (!isComplete(payload_))
        throw std::runtime_error("This program does not contain the files to install");
    if (!folder_.is_absolute() || folder_.string().find('\n') != std::string::npos)
        throw std::runtime_error("Not a usable folder: " + folder_.string());
    std::error_code error;
    if (fs::equivalent(payload_, folder_, error))
        throw std::runtime_error("The program already runs from " + folder_.string());
    for (std::string& file : filesBelow(payload_))
        if (file != kList)
            files_.push_back(std::move(file));
    files_.push_back(kList);
    update_ = isInstalled(folder_);
    if (update_)
        old_ = installedFiles(folder_);
}

float Installation::progress() const {
    return finished_ ? 1.0f : static_cast<float>(next_) / static_cast<float>(files_.size() + 1);
}

bool Installation::step() {
    if (finished_)
        return false;
    if (next_ == 0) { // first the list, so that even an interrupted installation can be removed
        std::error_code error;
        fs::create_directories((folder_ / kList).parent_path(), error);
        if (error)
            fail("Cannot create", folder_, error);
        std::set<std::string> all(files_.begin(), files_.end());
        all.insert(old_.begin(), old_.end());
        std::string list;
        for (const std::string& file : all)
            list += file + '\n';
        writeFile(folder_ / kList, list);
    }
    if (next_ + 1 < files_.size()) { // the last one is the list itself
        copyFile(payload_ / files_[next_], folder_ / files_[next_]);
        ++next_;
        return true;
    }
    finish();
    finished_ = true;
    return false;
}

void Installation::finish() {
    std::vector<std::string> gone;
    for (const std::string& file : old_)
        if (std::find(files_.begin(), files_.end(), file) == files_.end())
            gone.push_back(file);
    removeFiles(folder_, gone);
    std::string list;
    for (const std::string& file : files_)
        list += file + '\n';
    writeFile(folder_ / kList, list);
    if (!integrate_)
        return;

    const fs::path share = payload_ / "share";
    std::error_code error;
    fs::create_directories((home_.data / kEntry).parent_path(), error);
    if (error)
        fail("Cannot create", (home_.data / kEntry).parent_path(), error);
    for (const std::string& icon : filesBelow(share / kIcons))
        copyFile(share / kIcons / icon, home_.data / kIcons / icon);
    copyFile(share / kFileType, home_.data / kFileType);
    writeFile(home_.data / kEntry, desktopEntry(readFile(share / kEntry), folder_));
    refreshDesktop(home_);
}

void Installation::undo() noexcept {
    if (update_ || !isInstalled(folder_))
        return;
    try {
        uninstall(folder_, home_);
    } catch (const std::exception&) { // the first error is the one to show
    }
}

void uninstall(const fs::path& folder, const Home& home) {
    if (!isInstalled(folder))
        throw std::runtime_error("Nothing is installed in " + folder.string());
    std::vector<std::string> files = installedFiles(folder);

    // Another copy of the program may own the menu entry by now.
    std::error_code error;
    const fs::path entry = home.data / kEntry;
    if (fs::is_regular_file(entry, error) &&
        readFile(entry).find("Exec=" + execArgument(programIn(folder))) != std::string::npos) {
        std::vector<std::string> shared{kEntry, kFileType};
        for (const std::string& file : files)
            if (const std::string icons = std::string("share/") + kIcons + "/"; file.starts_with(icons))
                shared.push_back(file.substr(std::string("share/").size()));
        for (const std::string& file : shared) // the folders belong to the desktop
            fs::remove(home.data / file, error);
        refreshDesktop(home);
    }

    std::erase(files, kList);
    removeFiles(folder, files);
    removeFiles(folder, {kList}); // last, so that a failed attempt can be repeated
    if (fs::is_empty(folder, error) && !error)
        fs::remove(folder, error);
}

void startDetached(const fs::path& program) {
    const std::string path = program.string();
    const pid_t child = fork();
    if (child == 0) {
        setsid();
        if (fork() == 0) { // so that nobody has to wait for it
            for (const char* name : {"APPDIR", "APPIMAGE", "ARGV0", "OWD"}) // of the installer
                unsetenv(name);
            if (const char* home = std::getenv("HOME"); !home || chdir(home) != 0)
                _exit(127);
            execl(path.c_str(), path.c_str(), static_cast<char*>(nullptr));
        }
        _exit(0);
    }
    if (child > 0)
        waitpid(child, nullptr, 0);
}

} // namespace kuml::setup
