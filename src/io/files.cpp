#include "io/files.h"

#include <fstream>
#include <ios>
#include <stdexcept>
#include <system_error>

namespace kuml {

namespace {

// For messages. path.string() can throw on Windows.
std::string display(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

} // namespace

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot open " + display(path));
    std::string text;
    char buffer[65536];
    while (file.read(buffer, sizeof buffer) || file.gcount() > 0)
        text.append(buffer, static_cast<std::size_t>(file.gcount()));
    if (file.bad())
        throw std::runtime_error("Cannot read " + display(path));
    return text;
}

void writeFile(const std::filesystem::path& path, const std::string& text) {
    namespace fs = std::filesystem;

    // Renaming over a symbolic link would replace the link, not the file.
    std::error_code error;
    fs::path target = fs::is_symlink(path, error) ? fs::weakly_canonical(path, error) : path;
    if (error || target.empty())
        target = path;
    fs::path temporary = target;
    temporary += ".tmp";

    const auto giveUp = [&](const std::string& reason) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw std::runtime_error("Cannot save " + display(path) + ": " + reason);
    };
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file)
        throw std::runtime_error("Cannot save " + display(path) + ": cannot create " + display(temporary));
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    if (!file)
        giveUp("writing failed; the disk may be full");
    if (const fs::file_status old = fs::status(target, error); fs::is_regular_file(old))
        fs::permissions(temporary, old.permissions(), error); // best effort
    fs::rename(temporary, target, error);
    if (error)
        giveUp(error.message());
}

} // namespace kuml
