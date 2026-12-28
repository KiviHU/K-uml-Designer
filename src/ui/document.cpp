#include "ui/document.h"

#include "i18n/translator.h"
#include "io/files.h"
#include "io/kuml/kuml_file.h"
#include "io/xmi/xmi_file.h"

#include <exception>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

namespace {

std::string nameOf(const std::filesystem::path& file) {
    const std::u8string name = file.filename().u8string();
    return {name.begin(), name.end()};
}

void fail(AppContext& context, const char* key, const std::filesystem::path& file, const std::exception& e) {
    context.error = tr(key, {{"file", nameOf(file)}});
    context.errorDetail = e.what();
}

void report(AppContext& context, const char* key, const std::filesystem::path& file,
            const std::vector<XmiMessage>& warnings) {
    context.report = {};
    if (warnings.empty())
        return;
    context.report.summary = tr(key, {{"file", nameOf(file)}, {"count", std::to_string(warnings.size())}});
    for (const XmiMessage& warning : warnings)
        context.report.lines.push_back(tr(warning.messageKey, warning.args));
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

bool importDocument(AppContext& context, const std::filesystem::path& file) {
    try {
        XmiImportResult result = importXmi(readFile(file));
        setProject(context, std::move(result.project));
        context.stack.markUnsaved();
        report(context, "app.report.import", file, result.warnings);
        return true;
    } catch (const std::exception& e) {
        fail(context, "app.error.import", file, e);
        return false;
    }
}

bool exportDocument(AppContext& context, const std::filesystem::path& file) {
    try {
        const XmiExportResult result = exportXmi(context.project, {});
        writeFile(file, result.text);
        report(context, "app.report.export", file, result.warnings);
        return true;
    } catch (const std::exception& e) {
        fail(context, "app.error.export", file, e);
        return false;
    }
}

bool isXmiFile(const std::filesystem::path& file) {
    const std::filesystem::path extension = file.extension();
    return extension == ".xmi" || extension == ".uml" || extension == ".xml";
}

std::filesystem::path withXmiExtension(std::filesystem::path file) {
    if (!isXmiFile(file))
        file += ".xmi";
    return file;
}

std::filesystem::path withKumlExtension(std::filesystem::path file) {
    if (file.extension() != ".kuml")
        file += ".kuml";
    return file;
}

} // namespace kuml
