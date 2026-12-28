#include "ui/document.h"

#include "i18n/translator.h"
#include "io/kuml/kuml_file.h"

#include <exception>
#include <string>
#include <utility>

namespace kuml {

namespace {

void fail(AppContext& context, const char* key, const std::filesystem::path& file, const std::exception& e) {
    const std::u8string name = file.filename().u8string();
    context.error = tr(key, {{"file", std::string(name.begin(), name.end())}});
    context.errorDetail = e.what();
}

} // namespace

void setProject(AppContext& context, Project project, std::filesystem::path file) {
    context.project = std::move(project);
    context.projectFile = std::move(file);
    context.stack.clear();
    context.selection = {};
    if (const auto& diagrams = context.project.diagrams(); !diagrams.empty())
        context.selection.diagram = diagrams.begin()->first;
    context.activeTool.clear();
    context.diagnostics.clear();
    context.validateNow = true;
    context.openDiagrams.clear();
    context.canvases.clear();
    context.openProperties = {};
}

bool openDocument(AppContext& context, const std::filesystem::path& file) {
    try {
        setProject(context, loadKuml(file), file);
        return true;
    } catch (const std::exception& e) {
        fail(context, "app.error.open", file, e);
        return false;
    }
}

bool saveDocument(AppContext& context, const std::filesystem::path& file) {
    try {
        saveKuml(context.project, file);
    } catch (const std::exception& e) {
        fail(context, "app.error.save", file, e);
        return false;
    }
    context.projectFile = file;
    context.stack.markSaved();
    return true;
}

std::filesystem::path withKumlExtension(std::filesystem::path file) {
    if (file.extension() != ".kuml")
        file += ".kuml";
    return file;
}

} // namespace kuml
