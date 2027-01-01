#pragma once

#include "ui/app_context.h"

#include <filesystem>
#include <optional>

namespace kuml {

// Writes unsaved changes to a file of their own every two minutes: for
// "shop.kuml" it is "shop.autosave.kuml" next to it. The file is deleted when the
// project is saved or given up, so one that is found later comes from a program
// that ended unexpectedly.
class Autosave {
public:
    static constexpr double kInterval = 120.0; // seconds

    // Where projects go that have never been saved. Without it nothing happens.
    void setFolder(std::filesystem::path folder) { folder_ = std::move(folder); }

    // Once per frame. Sets context.error if writing starts to fail.
    void update(AppContext& context, double now);
    // The project has been saved, replaced or given up.
    void forget();

    struct Offer {
        std::filesystem::path autosave;
        std::filesystem::path project; // empty: never saved
    };
    std::optional<Offer> offerFor(const std::filesystem::path& project) const; // only if newer
    std::optional<Offer> offerUntitled() const;                                // the newest one
    // False, with context.error, if the file cannot be read.
    bool restore(AppContext& context, const Offer& offer);
    void discard(const Offer& offer);

private:
    std::filesystem::path folder_;
    std::filesystem::path file_; // belongs to the open project; empty: none yet
    std::optional<std::size_t> written_; // revision in the file
    std::optional<double> due_;
    bool failed_ = false;
};

std::filesystem::path autosavePath(const std::filesystem::path& project);

} // namespace kuml
