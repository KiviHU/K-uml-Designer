#include "core/command/transaction.h"
#include "core/model/fields.h"
#include "core/sample.h"
#include "io/kuml/kuml_file.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>

using namespace kuml;
namespace fs = std::filesystem;

namespace {

struct TemporaryFolder {
    fs::path path = fs::temp_directory_path() / ("kuml-test-" + std::to_string(std::random_device{}()));
    TemporaryFolder() { fs::create_directories(path); }
    ~TemporaryFolder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

std::string fileText(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// Gives every field a value that differs from its default.
void fill(auto& data, ElementId target) {
    visitFields(data, [&](const char*, auto& field) {
        using F = std::remove_cvref_t<decltype(field)>;
        if constexpr (std::same_as<F, ElementId>)
            field = target;
        else if constexpr (std::same_as<F, std::vector<ElementId>>)
            field = {target, ElementId{999999}}; // dangling references are kept
        else if constexpr (std::same_as<F, std::array<ElementId, 2>>)
            field = {ElementId{}, target};
        else if constexpr (std::same_as<F, std::string>)
            field = "\"Árvíztűrő\"\n\\ «ß» \t{x}";
        else if constexpr (std::same_as<F, std::vector<std::string>>)
            field = {"a", "", "b"};
        else if constexpr (std::same_as<F, bool>)
            field = !field;
        else if constexpr (std::same_as<F, std::optional<Multiplicity>>)
            field = Multiplicity{2, std::nullopt};
        else if constexpr (std::same_as<F, std::vector<Trigger>>)
            field = {{TriggerKind::Time, {}, "5 s"}, {TriggerKind::Signal, target, {}}, {}};
        else
            field = static_cast<F>(static_cast<int>(field) + 1); // enums
    });
}

Project makeFullProject() {
    Project project = Project::create();
    CommandStack stack;
    Transaction tx(project);
    for (int i = 0; i <= static_cast<int>(ElementKind::InteractionUse); ++i) {
        Element& e = tx.create(static_cast<ElementKind>(i), project.root(), "e" + std::to_string(i));
        e.visibility = static_cast<Visibility>(i % 4);
        e.stereotype = "stereotype";
        e.documentation = "line 1\nline 2";
        e.externalId = "_id";
        std::visit([&](auto& data) { fill(data, project.root()); }, e.data);
    }
    for (int i = 0; i < 5; ++i) {
        const DiagramId d = tx.createDiagram(static_cast<DiagramKind>(i), project.root(), "diagram").id;
        tx.edit(d).leftToRight = i % 2 == 1;
        const ViewId outer = tx.addNode(d, project.root(), {{-0.1f, 1e-7f}, {16777216.0f, 3.4e38f}}).id;
        NodeView& inner = tx.addNode(d, project.root(), {{0.95f, 1.0f / 3.0f}, {100.0f, 0.5f}}, outer);
        inner.autoSize = false;
        EdgeView& edge = tx.addEdge(d, project.root(), outer, inner.id);
        edge.style = RouteStyle::Free;
        edge.bends = {{1.5f, -2.0f}, {}};
        for (int role = 0; role <= static_cast<int>(LabelRole::Weight); ++role)
            edge.labels.push_back({static_cast<LabelRole>(role), 0.1f * static_cast<float>(role), {-3.0f, 7.25f}});
    }
    tx.commit(stack, "test");
    return project;
}

std::string replaced(std::string text, const std::string& from, const std::string& to) {
    const auto at = text.find(from);
    REQUIRE(at != std::string::npos);
    return text.replace(at, from.size(), to);
}

std::string errorOf(const std::string& text) {
    try {
        fromKuml(text);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return "no error";
}

// A valid file whose parts the tests replace.
const std::string kSmall = R"({"format": "kuml", "version": 1, "root": 1,
  "elements": [
    {"id": 1, "kind": "Package", "name": "Model", "children": [2, 3]},
    {"id": 2, "kind": "Class", "name": "A", "data": {"isAbstract": true}},
    {"id": 3, "kind": "Property", "data": {"type": 2, "multiplicity": {"lower": 0, "upper": "*"}}}
  ],
  "diagrams": [
    {"id": 4, "name": "D", "context": 1, "nodes": [{"id": 5, "element": 2, "bounds": [1, 2, 3, 4]}]}
  ]})";

} // namespace

TEST_CASE("the sample project survives a round trip") {
    const Project sample = makeSampleProject();
    const std::string text = toKuml(sample);
    const Project loaded = fromKuml(text);
    CHECK(loaded == sample);
    CHECK(toKuml(loaded) == text);
    CHECK(toKuml(makeSampleProject()) == text); // deterministic
}

TEST_CASE("every field of every kind survives a round trip") {
    const Project full = makeFullProject();
    const Project loaded = fromKuml(toKuml(full));
    CHECK(loaded.elements() == full.elements());
    CHECK(loaded.diagrams() == full.diagrams());
    CHECK(loaded == full);
}

TEST_CASE("new ids do not collide with loaded ones") {
    Project loaded = fromKuml(kSmall);
    Transaction tx(loaded);
    CHECK(tx.create(ElementKind::Class, loaded.root()).id == ElementId{6});
}

TEST_CASE("files are readable and change locally") {
    Project project = makeSampleProject();
    const std::string before = toKuml(project);
    CHECK(before.find("\"kind\": \"InterfaceRealization\"") == std::string::npos);
    CHECK(before.find("\"sort\"") == std::string::npos); // synchCall is the default
    CHECK(before.find("\"anchorT\": 0.95,") != std::string::npos);
    CHECK(before.find("\"bounds\": [60, 60, 160, 80]") != std::string::npos);
    CHECK(before.back() == '\n');

    CommandStack stack;
    {
        Transaction tx(project);
        for (const auto& [id, element] : project.elements())
            if (element.name == "Customer") {
                tx.edit(id).name = "Client";
                break;
            }
        tx.commit(stack, "edit.rename");
    }
    const auto lines = [](const std::string& text) {
        std::vector<std::string> result(1);
        for (const char c : text) {
            if (c == '\n')
                result.emplace_back();
            else
                result.back() += c;
        }
        return result;
    };
    const auto a = lines(before), b = lines(toKuml(project));
    REQUIRE(a.size() == b.size());
    int changed = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
        changed += a[i] != b[i];
    CHECK(changed == 1);
}

TEST_CASE("malformed files are refused with a clear message") {
    REQUIRE(errorOf(kSmall) == "no error");
    const auto error = [](const char* from, const char* to) { return errorOf(replaced(kSmall, from, to)); };
    const auto has = [](const std::string& message, const char* part) {
        CAPTURE(message);
        CAPTURE(part);
        CHECK(message.find(part) != std::string::npos);
    };
    SUBCASE("not JSON") {
        for (const char* text : {"", " ", "{", "null", "[]", "5", "\"kuml\"", "<xmi/>", "{\"format\": \"kuml\"}"})
            CHECK(errorOf(text) != "no error");
        CHECK(errorOf(kSmall.substr(0, kSmall.size() / 2)) != "no error");
        CHECK(errorOf(std::string("\0\xff\xfe", 3)) != "no error");
        CHECK(errorOf(replaced(kSmall, "Model", "\xff")) != "no error");
        CHECK(errorOf(std::string(200000, '[')) != "no error");
        CHECK(errorOf(std::string(200000, '[') + std::string(200000, ']')) != "no error");
    }
    SUBCASE("format and version") {
        has(error("\"format\": \"kuml\"", "\"format\": \"other\""), "not a K-uml Designer project");
        has(error("\"version\": 1", "\"version\": 2"), "newer version");
        has(error("\"version\": 1", "\"version\": 18446744073709551615"), "newer version");
        has(error("\"version\": 1", "\"version\": 0"), "unknown version");
        has(error("\"version\": 1", "\"version\": -1"), "unknown version");
        has(error("\"version\": 1", "\"version\": \"1\""), "whole number");
        has(error("\"version\": 1,", ""), "no field 'version'");
    }
    SUBCASE("wrong types") {
        has(error("\"name\": \"A\"", "\"name\": 5"), "element 2, field 'name' must be a text");
        has(error("\"isAbstract\": true", "\"isAbstract\": 1"), "must be true or false");
        has(error("\"type\": 2", "\"type\": \"2\""), "must be an id");
        has(error("\"type\": 2", "\"type\": -2"), "must be an id");
        has(error("\"type\": 2", "\"type\": 2.5"), "must be an id");
        has(error("\"type\": 2", "\"type\": 18446744073709551615"), "must be an id");
        has(error("\"id\": 2", "\"id\": null"), "must be an id");
        has(error("\"id\": 2, ", ""), "no field 'id'");
        has(error("[2, 3]", "2"), "must be a list");
        has(error("{\"isAbstract\": true}", "[]"), "must be an object");
        has(error("[1, 2, 3, 4]", "[1, 2, 3]"), "4 entries");
        has(error("[1, 2, 3, 4]", "[1, 2, 3, null]"), "must be a number");
        has(error("[1, 2, 3, 4]", "[1, 2, 3, 1e300]"), "out of range");
        CHECK(error("[1, 2, 3, 4]", "[1, 2, 3, 1e999]") != "no error");
        has(error("\"lower\": 0", "\"lower\": -1"), "whole number");
        has(error("\"lower\": 0", "\"lower\": 4294967296"), "whole number");
        has(error("\"upper\": \"*\"", "\"upper\": \"many\""), "whole number");
        has(error(", \"upper\": \"*\"", ""), "no field 'upper'");
        has(error("{\"id\": 2,", "7, {\"id\": 2,"), "must be an object");
    }
    SUBCASE("unknown names") {
        has(error("\"Class\"", "\"Klass\""), "element 2 has the unknown kind 'Klass'");
        has(error("\"name\": \"A\"", "\"visibility\": \"secret\""), "unknown value 'secret'");
        has(error("\"isAbstract\"", "\"isAbstrakt\""), "unknown field 'isAbstrakt'");
        has(error("\"root\": 1", "\"root\": 1, \"extra\": 1"), "unknown field 'extra'");
        has(error("\"type\": 2", "\"isAbstract\": true"), "unknown field"); // belongs to another kind
    }
    SUBCASE("ownership") {
        has(error("[2, 3]", "[2, 3, 9]"), "does not exist");
        has(error("[2, 3]", "[2, 3, 2]"), "already belongs to element 1");
        has(error("[2, 3]", "[2]"), "not reachable");
        has(error("[2, 3]", "[1, 2, 3]"), "root");
        has(error("\"name\": \"A\"", "\"children\": [1]"), "root");
        has(error("\"name\": \"A\"", "\"children\": [2]"), "already belongs");
        has(error("\"root\": 1", "\"root\": 2"), "root must be an existing package");
        has(error("\"root\": 1", "\"root\": 9"), "root must be an existing package");
        has(error("\"id\": 3", "\"id\": 2"), "defined twice");
        CHECK(error("\"id\": 2", "\"id\": 0") != "no error");
        // An island that owns itself.
        has(errorOf(replaced(replaced(kSmall, "[2, 3]", "[]"), "\"name\": \"A\"", "\"children\": [3]")), "not reachable");
    }
    SUBCASE("diagrams") {
        has(error("\"id\": 5,", ""), "without an id");
        has(error("\"element\": 2", "\"element\": 2, \"parent\": 5"), "nested in itself");
        has(error("\"nodes\": [", "\"nodes\": [{\"id\": 5}, "), "twice");
        CHECK(error("\"id\": 4, ", "") != "no error");
    }
}

TEST_CASE("dangling references are loaded, the rules report them") {
    const Project project = fromKuml(replaced(kSmall, "\"type\": 2", "\"type\": 77"));
    CHECK(project.get(ElementId{3}).as<PropertyData>().type == ElementId{77});
    CHECK(fromKuml(toKuml(project)) == project);
}

TEST_CASE("randomly damaged files never crash") {
    const std::string text = toKuml(makeSampleProject());
    std::mt19937 random(7);
    const std::string alphabet = "{}[],:\"0123456789-.eE truefalsn\\\xc3";
    int accepted = 0;
    for (int round = 0; round < 1500; ++round) {
        std::string damaged = text;
        for (std::size_t n = 1 + random() % 3; n > 0; --n) {
            const std::size_t at = random() % damaged.size();
            switch (random() % 3) {
            case 0: damaged[at] = alphabet[random() % alphabet.size()]; break;
            case 1: damaged.erase(at, 1 + random() % 20); break;
            case 2: damaged.insert(at, damaged.substr(random() % damaged.size(), random() % 40)); break;
            }
        }
        try {
            const Project project = fromKuml(damaged);
            CHECK(fromKuml(toKuml(project)) == project);
            ++accepted;
        } catch (const std::runtime_error&) { // any other exception fails the test
        }
    }
    CHECK(accepted > 0); // e.g. a changed letter in a name
}

TEST_CASE("projects that cannot be stored are refused when saving") {
    Project project = makeSampleProject();
    Transaction tx(project);
    SUBCASE("infinite") {
        tx.edit(project.diagrams().begin()->first).nodes.begin()->second.bounds.pos.x =
            std::numeric_limits<float>::infinity();
    }
    SUBCASE("invalid text") { tx.edit(project.root()).name = "\xff"; }
    CHECK_THROWS_AS(toKuml(project), std::runtime_error);

    const TemporaryFolder folder;
    const fs::path file = folder.path / "old.kuml";
    saveKuml(makeSampleProject(), file);
    CHECK_THROWS_AS(saveKuml(project, file), std::runtime_error);
    CHECK(loadKuml(file) == makeSampleProject()); // the old version is intact
}

TEST_CASE("saving and loading files") {
    const TemporaryFolder folder;
    const Project sample = makeSampleProject();
    const fs::path file = folder.path / fs::path(u8"Rendelés űrlap.kuml");

    saveKuml(Project::create(), file);
    saveKuml(sample, file); // overwrites
    CHECK(loadKuml(file) == sample);
    CHECK(fileText(file) == toKuml(sample));
    CHECK(std::distance(fs::directory_iterator(folder.path), fs::directory_iterator{}) == 1); // no leftovers

    CHECK_THROWS_AS(loadKuml(folder.path / "missing.kuml"), std::runtime_error);
    CHECK_THROWS_AS(loadKuml(folder.path), std::runtime_error);
    CHECK_THROWS_AS(saveKuml(sample, folder.path / "missing" / "a.kuml"), std::runtime_error);
    fs::create_directories(folder.path / "folder.kuml" / "x");
    CHECK_THROWS_AS(saveKuml(sample, folder.path / "folder.kuml"), std::runtime_error);
    CHECK_FALSE(fs::exists(folder.path / "folder.kuml.tmp"));

#ifndef _WIN32
    fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
    fs::create_symlink(file, folder.path / "link.kuml");
    saveKuml(Project::create(), folder.path / "link.kuml");
    CHECK(fs::is_symlink(folder.path / "link.kuml"));
    CHECK(loadKuml(file) == Project::create());
    CHECK(fs::status(file).permissions() == (fs::perms::owner_read | fs::perms::owner_write));
#endif
}
