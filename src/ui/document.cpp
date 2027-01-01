#include "ui/document.h"

#include "canvas/canvas_fonts.h"
#include "canvas/node_bounds.h"
#include "core/command/merge.h"
#include "i18n/translator.h"
#include "io/files.h"
#include "io/kuml/kuml_file.h"
#include "io/xmi/xmi_file.h"
#include "ui/panels/selecting.h"

#include <algorithm>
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

// --- Diagrams for a model that came without them -----------------------------------

using K = ElementKind;

// Everything below `top`, owners before what they own.
std::vector<ElementId> below(const Project& project, ElementId top) {
    std::vector<ElementId> result;
    std::vector<ElementId> open{top};
    while (!open.empty()) {
        const ElementId id = open.back();
        open.pop_back();
        if (id != top)
            result.push_back(id);
        const auto& children = project.get(id).children;
        open.insert(open.end(), children.rbegin(), children.rend());
    }
    return result;
}

bool shownInClassDiagram(const Element& element) {
    switch (element.kind) {
    case K::Class: case K::Interface: case K::DataType: case K::Enumeration: case K::Signal:
        return true;
    case K::PrimitiveType: // the predefined ones are not drawn
        return !element.externalId.empty();
    default:
        return false;
    }
}

struct DiagramPlan {
    DiagramKind kind;
    ElementId context;
    std::vector<ElementId> nodes; // shown first, in this order
    std::vector<ElementId> lines;
};

std::vector<DiagramPlan> planDiagrams(const Project& project) {
    std::vector<DiagramPlan> plans;
    std::vector<ElementId> all = below(project, project.root());
    std::vector<ElementId> relationships;
    for (const ElementId id : all)
        if (isRelationship(project.get(id).kind))
            relationships.push_back(id);

    std::vector<ElementId> packages{project.root()};
    DiagramPlan useCases{DiagramKind::UseCase, project.root(), {}, relationships};
    std::vector<ElementId> actors, cases, subjects;
    for (const ElementId id : all) {
        const Element& element = project.get(id);
        if (element.kind == K::Package)
            packages.push_back(id);
        else if (element.kind == K::Actor)
            actors.push_back(id);
        else if (element.kind == K::UseCase) {
            cases.push_back(id);
            for (const ElementId subject : element.as<UseCaseData>().subjects)
                if (project.find(subject) && std::ranges::find(subjects, subject) == subjects.end())
                    subjects.push_back(subject);
        }
    }

    for (const ElementId package : packages) {
        DiagramPlan plan{DiagramKind::Class, package, {}, relationships};
        for (const ElementId id : project.get(package).children)
            if (shownInClassDiagram(project.get(id)))
                plan.nodes.push_back(id);
        if (plan.nodes.empty())
            continue;
        for (const ElementId id : project.get(package).children)
            if (project.get(id).kind == K::Comment)
                plan.nodes.push_back(id);
        plans.push_back(std::move(plan));
    }

    if (!cases.empty()) { // the boundaries first, so that the use cases find them
        useCases.nodes = subjects;
        useCases.nodes.insert(useCases.nodes.end(), cases.begin(), cases.end());
        useCases.nodes.insert(useCases.nodes.end(), actors.begin(), actors.end());
        plans.push_back(std::move(useCases));
    }

    for (const ElementId id : all) {
        const Element& element = project.get(id);
        if (!isBehavior(element.kind))
            continue;
        DiagramPlan plan{element.kind == K::StateMachine ? DiagramKind::StateMachine
                         : element.kind == K::Activity   ? DiagramKind::Activity
                                                         : DiagramKind::Sequence,
                         id, {}, {}};
        std::vector<ElementId> partitions, nodes;
        for (const ElementId inner : below(project, id)) {
            const K kind = project.get(inner).kind;
            if (kind == K::ActivityPartition)
                partitions.push_back(inner);
            else if (kind == K::Transition || kind == K::ControlFlow || kind == K::ObjectFlow || kind == K::Message)
                plan.lines.push_back(inner);
            else if (kind != K::Region && kind != K::Property && kind != K::Parameter &&
                     kind != K::InteractionOperand && kind != K::MessageOccurrence)
                nodes.push_back(inner);
        }
        plan.nodes = std::move(partitions);
        plan.nodes.insert(plan.nodes.end(), nodes.begin(), nodes.end());
        plans.push_back(std::move(plan));
    }
    return plans;
}

// Laying out takes quadratic time, so a huge or hostile model must not freeze the
// program: what is beyond these limits can still be put on a diagram by hand.
constexpr std::size_t kMaxNodes = 3000;
constexpr std::size_t kMaxDiagrams = 200;

// Returns the number of diagrams that were not made.
std::size_t createDiagrams(Project& project, const DiagramTypeRegistry& types) {
    const ImGuiTextMeasurer measurer;
    Transaction tx(project);
    std::size_t made = 0;
    std::size_t skipped = 0;
    for (const DiagramPlan& plan : planDiagrams(project)) {
        const DiagramType* type = types.find(plan.kind);
        if (!type)
            continue;
        if (made == kMaxDiagrams || plan.nodes.size() > kMaxNodes) {
            ++skipped;
            continue;
        }
        ++made;
        const std::string name = project.get(plan.context).name;
        const DiagramId diagram = tx.createDiagram(plan.kind, plan.context, name).id;

        // A first grid; the automatic layout places everything properly.
        constexpr int kColumns = 4;
        int shown = 0;
        const auto place = [&] {
            const Vec2 position{40.0f + 260.0f * static_cast<float>(shown % kColumns),
                                40.0f + 180.0f * static_cast<float>(shown / kColumns)};
            ++shown;
            return position;
        };
        for (const ElementId id : plan.nodes) {
            const Element& element = project.get(id);
            if (plan.kind == DiagramKind::UseCase && element.kind == K::UseCase) {
                // Into the boundary of each subject, or anywhere without one.
                bool placed = false;
                for (const ElementId subject : element.as<UseCaseData>().subjects)
                    for (const auto& [view, node] : project.get(diagram).nodes)
                        if (node.element == subject) {
                            const Vec2 inside = node.bounds.pos + Vec2{20.0f, 40.0f};
                            type->dropElement(tx, diagram, id, inside);
                            placed = true;
                            break;
                        }
                if (placed)
                    continue;
            }
            type->dropElement(tx, diagram, id, place());
        }
        for (const ElementId id : plan.lines)
            type->dropElement(tx, diagram, id, {});

        if (project.get(diagram).nodes.empty()) {
            type->normalize(tx, diagram);
            continue;
        }
        fitNodes(tx, diagram, *type, measurer, {});
        if (plan.kind != DiagramKind::Sequence) // its positions follow from the model
            arrangeNodes(tx, diagram, *type, measurer);
        type->normalize(tx, diagram);
    }
    CommandStack unused; // the diagrams belong to the import
    tx.commit(unused, "edit.create");
    return skipped;
}

// The model of an XMI file, with diagrams.
XmiImportResult readXmi(const AppContext& context, const std::filesystem::path& file) {
    XmiImportResult result = importXmi(readFile(file));
    if (!result.hasLayout)
        if (const std::size_t skipped = createDiagrams(result.project, context.diagramTypes))
            result.warnings.push_back({"xmi.import.diagrams_skipped", {{"count", std::to_string(skipped)}}});
    return result;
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
    context.propertiesDialog.reset();
    context.navigation.reset();
    context.insertion.reset();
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
        XmiImportResult result = readXmi(context, file);
        setProject(context, std::move(result.project));
        context.stack.markUnsaved();
        report(context, "app.report.import", file, result.warnings);
        return true;
    } catch (const std::exception& e) {
        fail(context, "app.error.import", file, e);
        return false;
    }
}

bool readForInsertion(AppContext& context, const std::filesystem::path& file) {
    try {
        InsertionOffer offer;
        if (isXmiFile(file)) {
            XmiImportResult result = readXmi(context, file);
            offer.project = std::move(result.project);
            report(context, "app.report.import", file, result.warnings);
        } else {
            offer.project = loadKuml(file);
        }
        const std::u8string stem = file.stem().u8string();
        offer.name = {stem.begin(), stem.end()};
        for (const auto& [id, diagram] : offer.project.diagrams())
            offer.chosen.insert(id);
        context.insertion = std::move(offer);
        return true;
    } catch (const std::exception& e) {
        fail(context, "app.error.import", file, e);
        return false;
    }
}

void insertChosen(AppContext& context) {
    if (!context.insertion)
        return;
    const InsertionOffer offer = *std::exchange(context.insertion, std::nullopt);
    context.stack.breakMerge();
    Transaction tx(context.project);
    const MergeResult result = mergeProject(tx, offer.project, offer.chosen, offer.name);
    for (const DiagramId id : result.diagrams)
        if (const DiagramType* type = context.diagramTypes.find(context.project.get(id).kind)) {
            type->viewsRenamed(tx, id, result.views.at(id));
            type->normalize(tx, id);
        }
    tx.commit(context.stack, "app.edit.insert");
    if (!result.diagrams.empty())
        selectDiagram(context, result.diagrams.front());
    else
        selectElement(context, result.package);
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
