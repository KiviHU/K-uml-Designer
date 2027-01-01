// Opening, saving, and what the menu does with diagrams and elements.

#include "../../tools/canvas_demo/demo_diagram_type.h"
#include "canvas/canvas_fonts.h"
#include "canvas/node_bounds.h"
#include "core/sample.h"
#include "diagrams/common/registry.h"
#include "ui/autosave.h"
#include "ui/document.h"
#include "ui/panels/edit_actions.h"
#include "ui/panels/panel.h"
#include "ui/panels/selecting.h"

#include "headless.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <string>

using namespace kuml;

namespace {

struct Fixture {
    Fixture() {
        context.diagramTypes.add(std::make_unique<DemoDiagramType>());
        setProject(context, makeSampleProject());
        classes = context.selection.diagram;
    }
    test::Headless ui;
    AppContext context;
    DiagramId classes;
    std::unique_ptr<Panel> panel;

    // Commands may measure text, which needs a frame.
    void run(Command command) {
        ui.frame([&] { CHECK(runEditCommand(context, command)); });
    }
    void draw(int frames = 1) {
        for (int i = 0; i < frames; ++i)
            ui.frame([&] { panel->draw(context); });
    }
    ElementId named(const std::string& name) const {
        for (const auto& [id, element] : context.project.elements())
            if (element.name == name)
                return id;
        return {};
    }
    const Diagram& diagram() const { return context.project.get(classes); }
    ViewId viewOf(ElementId element) const {
        for (const auto& [id, node] : diagram().nodes)
            if (node.element == element)
                return id;
        return {};
    }
};

struct TemporaryFolder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / u8"kuml-test-documents-Őű-";
    TemporaryFolder() {
        path += std::to_string(std::random_device{}()); // several builds may be tested at once
        std::filesystem::create_directories(path);
    }
    ~TemporaryFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

} // namespace

TEST_CASE("a saved project opens again") {
    Fixture f;
    const TemporaryFolder folder;
    selectElement(f.context, f.named("Customer"));
    f.run(Command::Delete);
    f.ui.frame([&] { answerDeletion(f.context, true); });
    CHECK(f.context.stack.isModified());
    const auto file = folder.path / withKumlExtension(u8"árvíz.v2");
    CHECK(file.filename() == std::filesystem::path(u8"árvíz.v2.kuml"));
    REQUIRE(saveDocument(f.context, file));
    CHECK_FALSE(f.context.stack.isModified());
    CHECK(f.context.projectFile == file);

    const Project saved = f.context.project;
    setProject(f.context, Project::create());
    REQUIRE(openDocument(f.context, file));
    CHECK(f.context.project == saved);
    CHECK(f.context.projectFile == file);
    CHECK(f.context.project.find(f.context.selection.diagram));
    CHECK_FALSE(f.context.stack.canUndo());
    CHECK(f.context.error.empty());
}

TEST_CASE("a failed open or save changes nothing and explains itself") {
    Fixture f;
    const TemporaryFolder folder;
    const Project before = f.context.project;
    SUBCASE("missing") { CHECK_FALSE(openDocument(f.context, folder.path / "missing.kuml")); }
    SUBCASE("broken") {
        std::ofstream(folder.path / "broken.kuml") << "{ not a project";
        CHECK_FALSE(openDocument(f.context, folder.path / "broken.kuml"));
    }
    SUBCASE("no such folder") { CHECK_FALSE(saveDocument(f.context, folder.path / "none" / "x.kuml")); }
    CHECK(f.context.project == before);
    CHECK(f.context.projectFile.empty());
    CHECK(f.context.error.find(".kuml") != std::string::npos);
    CHECK_FALSE(f.context.errorDetail.empty());
}

TEST_CASE("an exported model can be imported, and what is missing is reported") {
    Fixture f;
    const TemporaryFolder folder;
    const auto file = folder.path / withXmiExtension(u8"árvíz");
    CHECK(file.extension() == ".xmi");
    CHECK(withXmiExtension("a.uml") == std::filesystem::path("a.uml"));
    REQUIRE(exportDocument(f.context, file));
    CHECK(f.context.projectFile.empty()); // not the file of the project
    CHECK(f.context.report.lines.empty());

    const Project exported = f.context.project;
    REQUIRE(importDocument(f.context, file));
    CHECK(f.context.project == exported); // our own file brings its diagrams
    CHECK(f.context.projectFile.empty());
    CHECK(f.context.stack.isModified()); // closing must ask
    REQUIRE(saveDocument(f.context, folder.path / "imported.kuml"));
    CHECK_FALSE(f.context.stack.isModified());

    const Project before = f.context.project;
    std::ofstream(folder.path / "broken.xmi") << "<nothing";
    CHECK_FALSE(importDocument(f.context, folder.path / "broken.xmi"));
    CHECK(f.context.project == before);
    CHECK_FALSE(f.context.errorDetail.empty());
}

TEST_CASE("deleting removes from the model, removing only from the diagram") {
    Fixture f;
    const Project before = f.context.project;
    const ElementId customer = f.named("Customer");
    selectElement(f.context, customer);
    REQUIRE(isAvailable(f.context, Command::RemoveView));
    SUBCASE("remove") {
        f.run(Command::RemoveView);
        CHECK(f.context.project.find(customer));
        CHECK_FALSE(f.viewOf(customer));
        CHECK(f.diagram().edges.empty()); // the line lost its end
    }
    SUBCASE("delete") {
        f.run(Command::Delete);
        f.ui.frame([&] { answerDeletion(f.context, true); });
        CHECK_FALSE(f.context.project.find(customer));
    }
    CHECK(f.context.selection.views.empty());
    CHECK_FALSE(isAvailable(f.context, Command::Delete));
    f.run(Command::Undo);
    CHECK(f.context.project == before);
}

TEST_CASE("the root package cannot be deleted") {
    Fixture f;
    const Project before = f.context.project;
    f.context.selection.clear();
    f.context.selection.element = f.context.project.root();
    CHECK_FALSE(isAvailable(f.context, Command::Delete));
    f.run(Command::Delete);
    CHECK(f.context.project == before);
}

TEST_CASE("fit to content follows a long name, and lines stay attached") {
    Fixture f;
    const ElementId customer = f.named("Customer");
    {
        Transaction tx(f.context.project);
        tx.edit(customer).name = "Különlegesen hosszú, ékezetes osztálynév, amely nem fér ki";
        tx.commit(f.context.stack, "edit.rename");
    }
    const Project before = f.context.project;
    const float width = f.diagram().nodes.at(f.viewOf(customer)).bounds.size.x;
    f.context.selection.clear();
    f.run(Command::FitToContent);
    CHECK(f.diagram().nodes.at(f.viewOf(customer)).bounds.size.x > width);
    const Project fitted = f.context.project;
    f.run(Command::FitToContent); // nothing left to do, so no undo step
    CHECK(f.context.project == fitted);
    f.run(Command::Undo);
    CHECK(f.context.project == before);
    f.run(Command::Arrange);
    f.run(Command::Undo);
    CHECK(f.context.project == before);
}

TEST_CASE("a deletion shrinks the affected class only") {
    Fixture f;
    const auto width = [&](const char* name) { return f.diagram().nodes.at(f.viewOf(f.named(name))).bounds.size.x; };
    ElementId longOne;
    {
        Transaction tx(f.context.project);
        longOne = tx.create(ElementKind::Property, f.named("Order"), "aRatherLongAttributeNameThatNeedsMuchSpace").id;
        const ImGuiTextMeasurer measurer;
        f.ui.frame([&] { refitNodes(tx, f.context.diagramTypes, measurer); });
        tx.commit(f.context.stack, "edit.create");
    }
    const float order = width("Order");
    const float customer = width("Customer");
    f.ui.frame([&] { deleteElement(f.context, longOne); });
    CHECK(width("Order") < order);
    CHECK(width("Customer") == customer); // although it has room to spare
}

TEST_CASE("new diagrams get a fitting place, a free name and are shown") {
    Fixture f;
    const Project before = f.context.project;
    const ElementId order = f.named("Order");
    const auto create = [&](DiagramKind kind, ElementId place) -> const Diagram& {
        f.ui.frame([&] { createDiagram(f.context, kind, place); });
        return f.context.project.get(f.context.selection.diagram);
    };
    const Diagram& first = create(DiagramKind::Class, order);
    CHECK(first.context == f.context.project.root()); // the package around the class
    CHECK(first.name == "Class diagram");
    CHECK(create(DiagramKind::Class, {}).name == "Class diagram 2");

    const Diagram& states = create(DiagramKind::StateMachine, order);
    const Element& machine = f.context.project.get(states.context);
    CHECK(machine.kind == ElementKind::StateMachine);
    CHECK(machine.owner == order);
    CHECK(machine.as<BehaviorData>().context == order);
    REQUIRE(machine.children.size() == 1);
    CHECK(f.context.project.get(machine.children[0]).kind == ElementKind::Region);
    // A second diagram of the same machine.
    CHECK(create(DiagramKind::StateMachine, machine.children[0]).context == machine.id);
    CHECK(f.context.project.get(create(DiagramKind::Sequence, {}).context).kind == ElementKind::Interaction);

    while (f.context.stack.canUndo())
        f.run(Command::Undo);
    CHECK(f.context.project == before);
}

TEST_CASE("the diagram panel opens a tab for each diagram that becomes active") {
    Fixture f;
    f.panel = createDiagramPanel();
    f.draw(3);
    CHECK(f.context.openDiagrams == std::vector{f.classes});
    CHECK(f.context.canvases.size() == 1);

    // The other kinds cannot be drawn here, but have a tab.
    const DiagramId last = f.context.project.diagrams().rbegin()->first;
    selectDiagram(f.context, last);
    f.draw(4);
    CHECK(f.context.selection.diagram == last); // the old tab did not win
    CHECK(f.context.openDiagrams == std::vector{f.classes, last});
    selectDiagram(f.context, f.classes);
    f.draw(4);
    CHECK(f.context.selection.diagram == f.classes);

    // A click on the other tab activates it.
    for (float x = 10; x < 400 && f.context.selection.diagram != last; x += 15)
        f.ui.click({x, 18}, [&] { f.panel->draw(f.context); });
    CHECK(f.context.selection.diagram == last);

    f.ui.frame([&] { deleteDiagram(f.context, last); });
    f.context.selection.diagram = f.classes; // Application does this
    f.draw(2);
    CHECK(f.context.openDiagrams == std::vector{f.classes});
}

TEST_CASE("without a diagram the panel offers to create one") {
    Fixture f;
    setProject(f.context, Project::create());
    f.panel = createDiagramPanel();
    CHECK(f.ui.clickUntil(30, [&] { f.panel->draw(f.context); },
                          [&] { return !f.context.project.diagrams().empty(); }));
    CHECK(f.context.selection.diagram == f.context.project.diagrams().begin()->first);
}

TEST_CASE("a click on the minimap moves the canvas") {
    Fixture f;
    f.panel = createDiagramPanel();
    f.draw(3);
    const Vec2 before = f.context.canvases.at(f.classes).viewport().scroll;
    const auto minimap = createMinimapPanel();
    f.ui.click({30, 30}, [&] { minimap->draw(f.context); });
    CHECK_FALSE(f.context.canvases.at(f.classes).viewport().scroll == before);
}

TEST_CASE("a file without our layout gets fitting diagrams, and what is missing is reported") {
    AppContext context;
    context.diagramTypes = createDiagramTypes();
    test::Headless ui;
    for (const char* name : {"class", "usecase", "state", "activity", "sequence"}) {
        CAPTURE(name);
        ui.frame([&] {
            CHECK(importDocument(context, std::string(KUML_FIXTURES_DIR) + "/xmi/" + name + ".xmi"));
        });
        CHECK(context.stack.isModified());
        CHECK_FALSE(context.stack.canUndo());
        CHECK(context.project.find(context.selection.diagram));
        for (const std::string& line : context.report.lines)
            CHECK(line.find("xmi.") != 0); // translated

        // Every element that can be a node or a line is on some diagram.
        std::set<ElementId> shown;
        for (const auto& [id, diagram] : context.project.diagrams()) {
            for (const auto& [view, node] : diagram.nodes)
                shown.insert(node.element);
            for (const auto& [view, edge] : diagram.edges)
                shown.insert(edge.element);
        }
        using K = ElementKind;
        constexpr K kShown[] = {K::Class,      K::Interface,   K::UseCase,  K::State,   K::Transition,
                                K::Action,     K::ControlFlow, K::ObjectFlow, K::ActivityPartition,
                                K::Lifeline,   K::Message,     K::CombinedFragment, K::Include, K::Extend};
        for (const auto& [id, element] : context.project.elements())
        {
            const bool visible = std::ranges::find(kShown, element.kind) != std::end(kShown);
            if (visible) {
                CAPTURE(kindName(element.kind));
                CAPTURE(element.name);
                CHECK(shown.contains(id));
            }
            }
    }
}

TEST_CASE("diagrams of another file come into the open project") {
    AppContext context;
    context.diagramTypes = createDiagramTypes();
    test::Headless ui;
    const TemporaryFolder folder;
    setProject(context, makeSampleProject());
    ui.frame([&] { // places that the diagram types have computed
        const Project sample = context.project;
        Transaction tx(context.project);
        for (const auto& [id, diagram] : sample.diagrams())
            context.diagramTypes.find(diagram.kind)->normalize(tx, id);
        tx.commit(context.stack, "test");
    });
    const Project source = context.project;
    std::filesystem::path file = folder.path / u8"bolt-ű.kuml";
    bool whole = false;
    SUBCASE("a project") { REQUIRE(saveDocument(context, file)); }
    SUBCASE("an XMI file") {
        file = folder.path / u8"bolt-ű.xmi";
        REQUIRE(exportDocument(context, file));
    }
    SUBCASE("an XMI file without diagrams") {
        file = std::string(KUML_FIXTURES_DIR) + "/xmi/class.xmi";
        whole = true;
    }

    setProject(context, makeSampleProject(), folder.path / "mine.kuml");
    const Project before = context.project;
    ui.frame([&] { REQUIRE(readForInsertion(context, file)); });
    REQUIRE(context.insertion);
    CHECK(context.project == before); // nothing happens before the answer
    CHECK_FALSE(context.stack.isModified());
    CHECK_FALSE(context.insertion->chosen.empty());
    ui.frame([&] { insertChosen(context); });
    CHECK_FALSE(context.insertion);
    CHECK(context.projectFile == folder.path / "mine.kuml");
    CHECK(context.stack.isModified());
    CHECK(context.project.find(context.selection.diagram));
    CHECK_FALSE(before.find(context.selection.diagram));

    if (!whole) {
        REQUIRE(context.project.diagrams().size() == before.diagrams().size() + source.diagrams().size());
        auto copy = context.project.diagrams().upper_bound(before.diagrams().rbegin()->first);
        for (const auto& [id, diagram] : source.diagrams()) { // everything is where it was
            std::vector<std::pair<std::string, Vec2>> was, is;
            for (const auto& [view, node] : diagram.nodes)
                was.emplace_back(source.get(node.element).name, node.bounds.pos);
            for (const auto& [view, node] : copy->second.nodes)
                is.emplace_back(context.project.get(node.element).name, node.bounds.pos);
            CHECK(was == is);
            ++copy;
        }
    }
    const Project inserted = context.project;
    ui.frame([&] { // the places are final
        Transaction tx(context.project);
        for (const auto& [id, diagram] : inserted.diagrams())
            if (!before.find(id))
                context.diagramTypes.find(diagram.kind)->normalize(tx, id);
        CHECK(context.project == inserted);
    });
    context.stack.undo(context.project);
    CHECK(context.project == before);
}

TEST_CASE("a broken file brings nothing") {
    Fixture f;
    const TemporaryFolder folder;
    std::ofstream(folder.path / "broken.kuml") << "{ no";
    CHECK_FALSE(readForInsertion(f.context, folder.path / "broken.kuml"));
    CHECK_FALSE(f.context.insertion);
    CHECK_FALSE(f.context.error.empty());
}

TEST_CASE("a package is created in the nearest package") {
    Fixture f;
    const Project before = f.context.project;
    createPackage(f.context, f.named("Customer"));
    const ElementId first = f.context.selection.element;
    CHECK(f.context.project.get(first).kind == ElementKind::Package);
    CHECK(f.context.project.get(first).name == "Package");
    CHECK(f.context.project.get(first).owner == f.context.project.get(f.named("Customer")).owner);
    createPackage(f.context, first);
    CHECK(f.context.project.get(f.context.selection.element).owner == first);
    f.run(Command::Undo);
    f.run(Command::Undo);
    CHECK(f.context.project == before);
}

TEST_CASE("unsaved changes are written to a file of their own") {
    Fixture f;
    const TemporaryFolder folder;
    const auto unnamed = folder.path / "prefs";
    const auto project = folder.path / u8"bolt-ű.kuml";
    const auto saved = folder.path / u8"bolt-ű.autosave.kuml";
    const auto change = [&] { createPackage(f.context, {}); };
    double now = 10;
    Autosave autosave;
    const auto wait = [&] { autosave.update(f.context, now += Autosave::kInterval + 1); };

    SUBCASE("next to the project, until it is saved") {
        REQUIRE(saveDocument(f.context, project));
        autosave.setFolder(unnamed);
        autosave.update(f.context, now);
        wait();
        CHECK_FALSE(std::filesystem::exists(saved)); // nothing to save
        change();
        autosave.update(f.context, now + 60);
        CHECK_FALSE(std::filesystem::exists(saved)); // not yet
        wait();
        REQUIRE(std::filesystem::exists(saved));
        CHECK(f.context.stack.isModified());
        const Project latest = f.context.project;

        // The program ends here. The next one finds the file.
        Autosave next;
        next.setFolder(unnamed);
        REQUIRE(openDocument(f.context, project));
        CHECK_FALSE(f.context.project == latest);
        const auto offer = next.offerFor(project);
        REQUIRE(offer);
        SUBCASE("restored") {
            REQUIRE(next.restore(f.context, *offer));
            CHECK(f.context.project == latest);
            CHECK(f.context.projectFile == project);
            CHECK(f.context.stack.isModified());
            CHECK(std::filesystem::exists(saved)); // still not in the project file
            next.forget();
        }
        SUBCASE("given up") { next.discard(*offer); }
        CHECK_FALSE(std::filesystem::exists(saved));
        CHECK_FALSE(next.offerFor(project));
    }
    SUBCASE("an older one is not offered") {
        REQUIRE(saveDocument(f.context, saved));
        REQUIRE(saveDocument(f.context, project));
        std::filesystem::last_write_time(saved, std::filesystem::last_write_time(project) - std::chrono::hours(1));
        autosave.setFolder(unnamed);
        CHECK_FALSE(autosave.offerFor(project));
    }
    SUBCASE("a project without a name") {
        autosave.setFolder(unnamed);
        CHECK_FALSE(autosave.offerUntitled());
        autosave.update(f.context, now);
        change();
        wait();
        const auto offer = autosave.offerUntitled();
        REQUIRE(offer);
        CHECK(offer->project.empty());
        Autosave other; // a second program uses another file
        other.setFolder(unnamed);
        other.update(f.context, now);
        other.update(f.context, now + Autosave::kInterval + 1);
        autosave.forget();
        CHECK(autosave.offerUntitled());
        other.forget();
        CHECK_FALSE(autosave.offerUntitled());
    }
    SUBCASE("without a folder nothing is written") {
        REQUIRE(saveDocument(f.context, project));
        change();
        autosave.update(f.context, now);
        wait();
        CHECK_FALSE(std::filesystem::exists(saved));
    }
    SUBCASE("a failure is told once") {
        std::ofstream(unnamed) << "a file, not a folder";
        autosave.setFolder(unnamed);
        autosave.update(f.context, now);
        change();
        wait();
        CHECK_FALSE(f.context.error.empty());
        f.context.error.clear();
        wait();
        CHECK(f.context.error.empty());
    }
}
