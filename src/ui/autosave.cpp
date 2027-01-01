#include "ui/autosave.h"

#include "i18n/translator.h"
#include "io/kuml/kuml_file.h"
#include "ui/document.h"

#include <exception>
#include <string>
#include <system_error>
#include <utility>

namespace kuml {

namespace {

namespace fs = std::filesystem;

constexpr const char8_t* kEnding = u8".autosave.kuml";

void removeQuietly(const fs::path& file) {
    std::error_code ignored;
    fs::remove(file, ignored);
}

fs::path freeUntitled(const fs::path& folder) {
    std::error_code ignored;
    fs::path file = folder / (std::u8string(u8"untitled") + kEnding);
    for (int i = 2; fs::exists(file, ignored); ++i)
        file = folder / fs::path("untitled-" + std::to_string(i)).concat(kEnding);
    return file;
}

} // namespace

fs::path autosavePath(const fs::path& project) {
    fs::path file = project;
    file.replace_extension();
    file += kEnding;
    return file;
}

void Autosave::update(AppContext& context, double now) {
    if (folder_.empty())
        return;
    if (!due_)
        due_ = now + kInterval;
    if (now < *due_)
        return;
    due_ = now + kInterval;
    std::error_code ignored;
    if (!context.stack.isModified() || (written_ == context.stack.revision() && fs::exists(file_, ignored)))
        return;
    try {
        fs::path file = file_;
        if (!context.projectFile.empty()) {
            file = autosavePath(context.projectFile);
        } else if (file.empty()) {
            fs::create_directories(folder_);
            file = freeUntitled(folder_);
        }
        saveKuml(context.project, file);
        file_ = std::move(file);
        written_ = context.stack.revision();
        failed_ = false;
    } catch (const std::exception& e) {
        if (!std::exchange(failed_, true) && context.error.empty()) { // not every two minutes
            context.error = tr("app.error.autosave");
            context.errorDetail = e.what();
        }
    }
}

void Autosave::forget() {
    if (!file_.empty())
        removeQuietly(file_);
    file_.clear();
    written_.reset();
    due_.reset();
    failed_ = false;
}

std::optional<Autosave::Offer> Autosave::offerFor(const fs::path& project) const {
    if (folder_.empty())
        return std::nullopt;
    const fs::path file = autosavePath(project);
    std::error_code error;
    const auto saved = fs::last_write_time(file, error);
    if (error)
        return std::nullopt;
    const auto original = fs::last_write_time(project, error);
    if (!error && saved < original)
        return std::nullopt;
    return Offer{file, project};
}

std::optional<Autosave::Offer> Autosave::offerUntitled() const {
    std::optional<Offer> newest;
    fs::file_time_type time;
    std::error_code error;
    for (fs::directory_iterator it(folder_, error), end; !error && it != end; it.increment(error)) {
        std::error_code unknown;
        const auto written = it->last_write_time(unknown);
        if (unknown || !it->path().filename().u8string().ends_with(kEnding) || (newest && written <= time))
            continue;
        newest = Offer{it->path(), {}};
        time = written;
    }
    return newest;
}

bool Autosave::restore(AppContext& context, const Offer& offer) {
    try {
        setProject(context, loadKuml(offer.autosave), offer.project);
    } catch (const std::exception& e) {
        const std::u8string name = offer.autosave.filename().u8string();
        context.error = tr("app.error.open", {{"file", std::string(name.begin(), name.end())}});
        context.errorDetail = e.what();
        return false;
    }
    context.stack.markUnsaved();
    forget();
    file_ = offer.autosave; // kept until the project is saved
    written_ = context.stack.revision();
    return true;
}

void Autosave::discard(const Offer& offer) { removeQuietly(offer.autosave); }

} // namespace kuml
