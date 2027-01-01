#include "app/file_dialog.h"

#include <nfd.hpp>

#include <chrono>
#include <utility>

namespace kuml {

namespace {

FileDialog::Result show(const FileDialog::Request& request) {
    if (NFD::Init() != NFD_OKAY) // per thread on Windows
        return {std::nullopt, NFD::GetError() ? NFD::GetError() : "NFD_Init"};
    FileDialog::Result result;
    {
        const nfdu8filteritem_t filter{request.filterName.c_str(), request.extension.c_str()};
        const char* folder = request.folder.empty() ? nullptr : request.folder.c_str();
        NFD::UniquePathU8 path;
        const nfdresult_t status = request.mode == FileDialog::Mode::Folder ? NFD::PickFolder(path, folder)
                                   : request.mode == FileDialog::Mode::Open
                                       ? NFD::OpenDialog(path, &filter, 1, folder)
                                       : NFD::SaveDialog(path, &filter, 1, folder, request.fileName.c_str());
        if (status == NFD_OKAY)
            result.file = std::filesystem::path(reinterpret_cast<const char8_t*>(path.get()));
        else if (status == NFD_ERROR)
            result.error = NFD::GetError() ? NFD::GetError() : "NFD";
    }
    NFD::Quit();
    return result;
}

} // namespace

void FileDialog::open(Request request) {
    result_ = std::async(std::launch::async, [request = std::move(request)] { return show(request); });
}

std::optional<FileDialog::Result> FileDialog::poll() {
    if (!result_.valid() || result_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return std::nullopt;
    return result_.get();
}

} // namespace kuml
