#pragma once

// The one place for every decision that depends on another tool. The facts
// about Modelio come from reading its importer and are not yet tested with a
// running Modelio; docs/xmi-modelio.md lists them with a check for each.

#include "io/xmi/xmi_file.h"

#include <pugixml.hpp>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kuml::xmi {

// Data of ours that has no place in UML, as key and value.
using Annotation = std::vector<std::pair<std::string, std::string>>;

// Keys of our annotation (source "KUmlDesigner").
namespace key {
inline constexpr const char* stereotype = "stereotype";
inline constexpr const char* name = "name";             // of elements that UML leaves unnamed
inline constexpr const char* visibility = "visibility"; // same
inline constexpr const char* navigability = "navigability";
inline constexpr const char* owner = "owner"; // xmi:id, if the model owner is not the UML owner
inline constexpr const char* index = "index"; // position below that owner
inline constexpr const char* role = "role";   // "documentation" on a comment
inline constexpr const char* primitives = "primitives"; // on the model: which predefined types exist
inline constexpr const char* layout = "layout";         // on the model: the diagrams
inline constexpr const char* ids = "ids";               // on the model: our element ids
inline constexpr const char* order = "order";           // on the model: the order below the root
inline constexpr const char* context = "context";       // of a behavior, if not its owner
inline constexpr const char* specifies = "specifies";   // a use case elaborated by a behavior
inline constexpr const char* operation = "operation";   // of an opaque action
inline constexpr const char* body = "body";             // of a call operation action
inline constexpr const char* parameter = "parameter";   // of an object node
inline constexpr const char* replyTo = "replyTo";       // of a message
inline constexpr const char* event = "event";           // on a trigger
inline constexpr const char* expression = "expression"; // on a trigger
} // namespace key

class XmiDialect {
public:
    explicit XmiDialect(XmiVariant variant) : variant_(variant) {}

    // --- Export ---------------------------------------------------------------

    // Creates the document frame and returns the empty uml:Model node.
    pugi::xml_node createModel(pugi::xml_document& document) const;
    // Address of a predefined primitive type in the library of the variant.
    std::string primitiveHref(std::string_view name) const;
    // How a classifier says that nothing may specialise it.
    const char* finalClassifierAttribute() const { return "isLeaf"; }
    // Adds our annotation as the first child of the element.
    void writeAnnotation(pugi::xml_node element, const std::string& id, const Annotation& data) const;

    // --- Import: every known dialect is accepted, whatever the variant ----------

    enum class Namespace { Other, Xmi, Uml, UnknownUml };
    static Namespace classify(std::string_view uri);

    // The predefined type behind an external address. Nothing is ever loaded.
    static std::optional<std::string> primitiveFromHref(std::string_view href);

    // Metaclasses that we read as a similar one: {our metaclass, stereotype to set}.
    struct Substitute {
        const char* umlType;
        const char* stereotype;
    };
    static std::optional<Substitute> substitute(std::string_view umlType);

    // Attributes that only repeat what is stated elsewhere in the file.
    static bool isRedundantAttribute(std::string_view name);

    struct Annotations {
        std::map<std::string, std::string> own; // ours
        std::string stereotype;                 // from Modelio's
        std::vector<std::string> unknown;       // names of what we cannot use
    };
    static Annotations readAnnotations(pugi::xml_node element);
    static bool isAnnotation(pugi::xml_node node);

private:
    XmiVariant variant_;
};

} // namespace kuml::xmi
