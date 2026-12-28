#include "io/kuml/kuml_file.h"

#include "core/model/fields.h"

#include <nlohmann/json.hpp>

#include <array>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

// Layout of a file: { format, version, root, elements: [...], diagrams: [...] }.
// Elements and diagrams are sorted by id. Only `children` stores the ownership.
// Fields with their default value are left out, so files stay short; therefore a
// changed default needs a new version, just like a renamed field.

namespace kuml {

namespace {

using Json = nlohmann::ordered_json; // keeps the order in which we write

constexpr std::uint64_t kVersion = 1;
// Every JSON tool can represent integers up to here exactly.
constexpr std::uint64_t kMaxId = std::uint64_t{1} << 53;

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error("Invalid .kuml file: " + message); }

// --- Enums by name -----------------------------------------------------------

template <class E> struct EnumNames;
#define KUML_ENUM_NAMES(Type, Last, ...)                                                          \
    template <> struct EnumNames<Type> {                                                          \
        static constexpr const char* values[] = {__VA_ARGS__};                                    \
        static_assert(std::size(values) == static_cast<std::size_t>(Type::Last) + 1);             \
    }
// In the order of the enumerators.
KUML_ENUM_NAMES(Visibility, Package, "public", "private", "protected", "package");
KUML_ENUM_NAMES(Aggregation, Composite, "none", "shared", "composite");
KUML_ENUM_NAMES(Navigability, NotNavigable, "unspecified", "navigable", "notNavigable");
KUML_ENUM_NAMES(ParameterDirection, Return, "in", "out", "inout", "return");
KUML_ENUM_NAMES(PseudostateKind, Terminate, "initial", "deepHistory", "shallowHistory", "join", "fork",
                "junction", "choice", "entryPoint", "exitPoint", "terminate");
KUML_ENUM_NAMES(TriggerKind, Any, "call", "signal", "change", "time", "any");
KUML_ENUM_NAMES(TransitionKind, Local, "external", "internal", "local");
KUML_ENUM_NAMES(MessageSort, Reply, "synchCall", "asynchCall", "asynchSignal", "createMessage",
                "deleteMessage", "reply");
KUML_ENUM_NAMES(InteractionOperator, Break, "alt", "opt", "loop", "par", "break");
KUML_ENUM_NAMES(DiagramKind, Sequence, "class", "useCase", "stateMachine", "activity", "sequence");
KUML_ENUM_NAMES(RouteStyle, Free, "orthogonal", "free");
KUML_ENUM_NAMES(LabelRole, Weight, "name", "guard", "sourceMultiplicity", "targetMultiplicity",
                "sourceRole", "targetRole", "stereotype", "weight");
#undef KUML_ENUM_NAMES

// --- Fields of the view types ------------------------------------------------

template <class V> void visitFields(MaybeConst<LabelView> auto& d, V&& visit) {
    visit("role", d.role);
    visit("anchorT", d.anchorT);
    visit("offset", d.offset);
}

template <class V> void visitFields(MaybeConst<NodeView> auto& d, V&& visit) {
    visit("id", d.id);
    visit("element", d.element);
    visit("parent", d.parent);
    visit("bounds", d.bounds);
    visit("autoSize", d.autoSize);
}

template <class V> void visitFields(MaybeConst<EdgeView> auto& d, V&& visit) {
    visit("id", d.id);
    visit("element", d.element);
    visit("source", d.source);
    visit("target", d.target);
    visit("style", d.style);
    visit("bends", d.bends);
    visit("labels", d.labels);
}

template <class V> void visitFields(MaybeConst<Diagram> auto& d, V&& visit) {
    visit("id", d.id);
    visit("kind", d.kind);
    visit("name", d.name);
    visit("context", d.context);
    visit("nodes", d.nodes);
    visit("edges", d.edges);
}

template <class T> struct IsId : std::false_type {};
template <class Tag> struct IsId<Id<Tag>> : std::true_type {};

// --- Writing -----------------------------------------------------------------

// The shortest decimal that gives the same float again: 0.95, not 0.949999988.
Json writeFloat(float value) {
    if (!std::isfinite(value))
        throw std::runtime_error("The project cannot be saved: a coordinate is not a finite number");
    if (value == std::trunc(value) && std::abs(value) < 1e6f)
        return static_cast<std::int64_t>(value);
    char buffer[32];
    const auto end = std::to_chars(buffer, buffer + sizeof buffer, value).ptr;
    double shortest = 0.0;
    std::from_chars(buffer, end, shortest);
    return static_cast<float>(shortest) == value ? shortest : static_cast<double>(value);
}

template <class T> Json writeFields(const T& value);

template <class Tag> Json write(const Id<Tag>& id) { return id.value; }
Json write(const std::string& text) { return text; }
Json write(const std::same_as<bool> auto& value) { return value; }
Json write(const std::same_as<float> auto& value) { return writeFloat(value); }
Json write(const Vec2& v) { return Json::array({writeFloat(v.x), writeFloat(v.y)}); }
Json write(const Rect& r) {
    return Json::array({writeFloat(r.pos.x), writeFloat(r.pos.y), writeFloat(r.size.x), writeFloat(r.size.y)});
}
Json write(const Trigger& t) { return writeFields(t); }
Json write(const LabelView& l) { return writeFields(l); }
Json write(const NodeView& n) { return writeFields(n); }
Json write(const EdgeView& e) { return writeFields(e); }

template <class E>
    requires std::is_enum_v<E>
Json write(const E& value) {
    return EnumNames<E>::values[static_cast<std::size_t>(value)];
}

Json write(const std::optional<Multiplicity>& m) { // empty ones are left out
    Json json = Json::object();
    json["lower"] = m->lower;
    json["upper"] = m->upper ? Json(*m->upper) : Json("*");
    return json;
}

template <class T> Json write(const std::vector<T>& list) {
    Json json = Json::array();
    for (const T& item : list)
        json.push_back(write(item));
    return json;
}

Json write(const std::array<ElementId, 2>& pair) { return Json::array({write(pair[0]), write(pair[1])}); }

template <class T> Json write(const std::map<ViewId, T>& views) {
    Json json = Json::array();
    for (const auto& [id, view] : views)
        json.push_back(write(view));
    return json;
}

template <class T> Json writeFields(const T& value) {
    std::vector<Json> defaults;
    const T blank{};
    visitFields(blank, [&](const char*, const auto& field) {
        using F = std::remove_cvref_t<decltype(field)>;
        if constexpr (std::same_as<F, std::optional<Multiplicity>>)
            defaults.emplace_back();
        else
            defaults.push_back(write(field));
    });
    Json json = Json::object();
    std::size_t i = 0;
    visitFields(value, [&](const char* name, const auto& field) {
        using F = std::remove_cvref_t<decltype(field)>;
        const Json& standard = defaults[i++];
        if constexpr (std::same_as<F, std::optional<Multiplicity>>) {
            if (field)
                json[name] = write(field);
        } else if (Json written = write(field); written != standard) {
            json[name] = std::move(written);
        }
    });
    return json;
}

Json writeElement(const Element& e) {
    Json json = Json::object();
    json["id"] = e.id.value;
    json["kind"] = kindName(e.kind);
    if (!e.name.empty())
        json["name"] = e.name;
    if (e.visibility != Visibility::Public)
        json["visibility"] = write(e.visibility);
    if (!e.stereotype.empty())
        json["stereotype"] = e.stereotype;
    if (!e.documentation.empty())
        json["documentation"] = e.documentation;
    if (!e.externalId.empty())
        json["externalId"] = e.externalId;
    if (Json data = std::visit([](const auto& d) { return writeFields(d); }, e.data); !data.empty())
        json["data"] = std::move(data);
    if (!e.children.empty())
        json["children"] = write(e.children);
    return json;
}

// Puts every object or list without inner structure on one line. That gives a
// readable file in which a small change touches few lines.
void format(const Json& json, std::string& out, std::size_t indent, bool oneItemPerLine = false) {
    const auto newLine = [&](std::size_t depth) {
        out += '\n';
        out.append(depth * 2, ' ');
    };
    if (!json.is_structured() || json.empty()) {
        out += json.dump();
        return;
    }
    bool flat = !oneItemPerLine;
    for (const Json& item : json)
        flat = flat && (!item.is_structured() || item.empty());
    const bool object = json.is_object();
    out += object ? '{' : '[';
    bool first = true;
    for (const auto& [key, item] : json.items()) {
        if (!first)
            out += flat ? ", " : ",";
        first = false;
        if (!flat)
            newLine(indent + 1);
        if (object)
            out += Json(key).dump() + ": ";
        // One child per line, so that two branches can both add one.
        format(item, out, indent + 1, object && key == "children");
    }
    if (!flat)
        newLine(indent);
    out += object ? '}' : ']';
}

// --- Reading -----------------------------------------------------------------

// `where` names the place for error messages, e.g. "element 12, field 'type'".
using Where = const std::string&;

template <class Tag> void read(const Json& json, Id<Tag>& id, Where where) {
    if (!json.is_number_unsigned() || json.get<std::uint64_t>() > kMaxId)
        fail(where + " must be an id (a whole number from 0 to 2^53)");
    id.value = json.get<std::uint64_t>();
}

void read(const Json& json, std::string& text, Where where) {
    if (!json.is_string())
        fail(where + " must be a text");
    text = json.get<std::string>();
}

void read(const Json& json, bool& value, Where where) {
    if (!json.is_boolean())
        fail(where + " must be true or false");
    value = json.get<bool>();
}

void read(const Json& json, float& value, Where where) {
    if (!json.is_number())
        fail(where + " must be a number");
    const double number = json.get<double>();
    if (!(std::abs(number) <= static_cast<double>(std::numeric_limits<float>::max())))
        fail(where + " is out of range");
    value = static_cast<float>(number);
}

void read(const Json& json, std::uint32_t& value, Where where) {
    if (!json.is_number_unsigned() || json.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max())
        fail(where + " must be a whole number from 0 to 4294967295");
    value = json.get<std::uint32_t>();
}

template <class E>
    requires std::is_enum_v<E>
void read(const Json& json, E& value, Where where) {
    std::string name;
    read(json, name, where);
    for (std::size_t i = 0; i < std::size(EnumNames<E>::values); ++i) {
        if (name == EnumNames<E>::values[i]) {
            value = static_cast<E>(i);
            return;
        }
    }
    fail(where + " has the unknown value '" + name + "'");
}

void expectArray(const Json& json, Where where) {
    if (!json.is_array())
        fail(where + " must be a list");
}

void expectArray(const Json& json, std::size_t size, Where where) {
    expectArray(json, where);
    if (json.size() != size)
        fail(where + " must have " + std::to_string(size) + " entries");
}

void read(const Json& json, Vec2& v, Where where) {
    expectArray(json, 2, where);
    read(json[0], v.x, where);
    read(json[1], v.y, where);
}

void read(const Json& json, Rect& r, Where where) {
    expectArray(json, 4, where);
    read(json[0], r.pos.x, where);
    read(json[1], r.pos.y, where);
    read(json[2], r.size.x, where);
    read(json[3], r.size.y, where);
}

void read(const Json& json, std::array<ElementId, 2>& pair, Where where) {
    expectArray(json, 2, where);
    read(json[0], pair[0], where);
    read(json[1], pair[1], where);
}

void read(const Json& json, std::optional<Multiplicity>& multiplicity, Where where);
template <class T> void read(const Json& json, std::vector<T>& list, Where where);
template <class T> void read(const Json& json, std::map<ViewId, T>& views, Where where);

// Reads the fields of one object and rejects those it does not know: dropping
// them silently would lose data with the next save.
class ObjectReader {
public:
    ObjectReader(const Json& json, std::string where) : json_(json), where_(std::move(where)) {
        if (!json.is_object())
            fail(where_ + " must be an object");
    }

    const Json* find(const char* name) {
        const auto it = json_.find(name);
        if (it == json_.end())
            return nullptr;
        known_.insert(name);
        return &*it;
    }
    const Json& require(const char* name) {
        const Json* json = find(name);
        if (!json)
            fail(where_ + " has no field '" + name + "'");
        return *json;
    }
    template <class T> void optional(const char* name, T& value) {
        if (const Json* json = find(name))
            read(*json, value, field(name));
    }
    template <class T> void required(const char* name, T& value) { read(require(name), value, field(name)); }

    std::string field(const char* name) const { return where_ + ", field '" + name + "'"; }

    void finish() const {
        for (const auto& [key, value] : json_.items())
            if (!known_.contains(key))
                fail(where_ + " has the unknown field '" + key + "'");
    }

private:
    const Json& json_;
    std::string where_;
    std::set<std::string> known_;
};

void read(const Json& json, std::optional<Multiplicity>& multiplicity, Where where) {
    ObjectReader reader(json, where);
    Multiplicity m;
    reader.required("lower", m.lower);
    if (const Json& upper = reader.require("upper"); upper == "*")
        m.upper.reset();
    else
        read(upper, m.upper.emplace(), reader.field("upper"));
    reader.finish();
    multiplicity = m;
}

template <class T> void readFields(const Json& json, T& value, Where where);

template <class T>
    requires std::same_as<T, Trigger> || std::same_as<T, LabelView> || std::same_as<T, NodeView> ||
             std::same_as<T, EdgeView>
void read(const Json& json, T& value, Where where) {
    readFields(json, value, where);
}

template <class T> void read(const Json& json, std::vector<T>& list, Where where) {
    expectArray(json, where);
    for (const Json& item : json)
        read(item, list.emplace_back(), where);
}

template <class T> void read(const Json& json, std::map<ViewId, T>& views, Where where) {
    expectArray(json, where);
    for (const Json& item : json) {
        T view;
        read(item, view, where);
        const ViewId id = view.id;
        if (!id)
            fail(where + " has an entry without an id");
        if (!views.emplace(id, std::move(view)).second)
            fail(where + " contains the id " + std::to_string(id.value) + " twice");
    }
}

template <class T> void readFields(const Json& json, T& value, Where where) {
    ObjectReader reader(json, where);
    visitFields(value, [&](const char* name, auto& field) { reader.optional(name, field); });
    reader.finish();
}

Element readElement(const Json& json) {
    Element element;
    ObjectReader anonymous(json, "an element");
    anonymous.required("id", element.id);

    const std::string where = "element " + std::to_string(element.id.value);
    ObjectReader reader(json, where);
    reader.find("id");
    std::string kind;
    reader.required("kind", kind);
    if (const auto known = kindFromName(kind))
        element.kind = *known;
    else
        fail(where + " has the unknown kind '" + kind + "'");
    reader.optional("name", element.name);
    reader.optional("visibility", element.visibility);
    reader.optional("stereotype", element.stereotype);
    reader.optional("documentation", element.documentation);
    reader.optional("externalId", element.externalId);
    reader.optional("children", element.children);
    element.data = defaultData(element.kind);
    if (const Json* data = reader.find("data"))
        std::visit([&](auto& d) { readFields(*data, d, where); }, element.data);
    reader.finish();
    return element;
}

// Derives the owners from the lists of children.
void linkOwners(std::map<ElementId, Element>& elements) {
    for (const auto& [id, element] : elements) {
        for (const ElementId child : element.children) {
            const std::string pair =
                "element " + std::to_string(id.value) + " has the child " + std::to_string(child.value);
            const auto it = elements.find(child);
            if (it == elements.end())
                fail(pair + ", which does not exist");
            if (it->second.owner)
                fail(pair + ", which already belongs to element " + std::to_string(it->second.owner.value));
            it->second.owner = id;
        }
    }
}

// Other modules walk up from a node to its enclosing nodes.
void checkNesting(const Diagram& diagram) {
    std::set<ViewId> safe;
    for (const auto& [id, node] : diagram.nodes) {
        std::set<ViewId> path;
        for (auto it = diagram.nodes.find(id); it != diagram.nodes.end() && !safe.contains(it->first);
             it = diagram.nodes.find(it->second.parent))
            if (!path.insert(it->first).second)
                fail("diagram " + std::to_string(diagram.id.value) + ": node " +
                     std::to_string(it->first.value) + " is nested in itself");
        safe.merge(path);
    }
}

Project readProject(const Json& json) {
    ObjectReader reader(json, "the file");
    const Json* format = reader.find("format");
    if (!format || *format != "kuml")
        fail("this is not a K-uml Designer project");
    const Json& version = reader.require("version");
    if (!version.is_number_integer())
        fail("the version must be a whole number");
    // As unsigned: the library would compare huge numbers as negative ones.
    if (version.is_number_unsigned() && version.get<std::uint64_t>() > kVersion)
        throw std::runtime_error("This file was saved by a newer version of the program (file format " +
                                 version.dump() + ", supported up to " + std::to_string(kVersion) + ")");
    if (version != kVersion)
        fail("unknown version " + version.dump());

    ElementId root;
    reader.required("root", root);
    std::map<ElementId, Element> elements;
    const Json& elementList = reader.require("elements");
    expectArray(elementList, reader.field("elements"));
    for (const Json& item : elementList) {
        Element element = readElement(item);
        const ElementId id = element.id;
        if (!elements.emplace(id, std::move(element)).second)
            fail("element " + std::to_string(id.value) + " is defined twice");
    }
    std::map<DiagramId, Diagram> diagrams;
    const Json& diagramList = reader.require("diagrams");
    expectArray(diagramList, reader.field("diagrams"));
    for (const Json& item : diagramList) {
        Diagram diagram;
        readFields(item, diagram, "a diagram");
        checkNesting(diagram);
        const DiagramId id = diagram.id;
        if (!diagrams.emplace(id, std::move(diagram)).second)
            fail("diagram " + std::to_string(id.value) + " is defined twice");
    }
    reader.finish();

    linkOwners(elements);
    if (const auto it = elements.find(root); it == elements.end() || it->second.kind != ElementKind::Package)
        fail("the root must be an existing package");
    return Project::assemble(root, std::move(elements), std::move(diagrams));
}

// For messages. path.string() can throw on Windows.
std::string display(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

} // namespace

// --- Interface ---------------------------------------------------------------

std::string toKuml(const Project& project) {
    try {
        Json json = Json::object();
        json["format"] = "kuml";
        json["version"] = kVersion;
        json["root"] = project.root().value;
        Json& elements = json["elements"] = Json::array();
        for (const auto& [id, element] : project.elements())
            elements.push_back(writeElement(element));
        Json& diagrams = json["diagrams"] = Json::array();
        for (const auto& [id, diagram] : project.diagrams())
            diagrams.push_back(writeFields(diagram));
        std::string text;
        format(json, text, 0);
        text += '\n';
        return text;
    } catch (const Json::exception& e) { // a text that is not valid UTF-8
        throw std::runtime_error(std::string("The project cannot be saved: ") + e.what());
    }
}

Project fromKuml(const std::string& text) {
    try {
        return readProject(Json::parse(text));
    } catch (const Json::exception& e) {
        fail(e.what());
    } catch (const std::invalid_argument& e) { // from Project::assemble
        fail(e.what());
    }
}

void saveKuml(const Project& project, const std::filesystem::path& path) {
    namespace fs = std::filesystem;
    const std::string text = toKuml(project); // before any file is touched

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

Project loadKuml(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot open " + display(path));
    std::string text;
    char buffer[65536];
    while (file.read(buffer, sizeof buffer) || file.gcount() > 0)
        text.append(buffer, static_cast<std::size_t>(file.gcount()));
    if (file.bad())
        throw std::runtime_error("Cannot read " + display(path));
    return fromKuml(text);
}

} // namespace kuml
