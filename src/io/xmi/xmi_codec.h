#pragma once

// How one metaclass is written and read. The writer and the reader take care
// of everything common: containment, ids, names, visibility, stereotypes,
// documentation, forward references and the report of what was left over.
//
// To support more metaclasses (task O): add a file with their codecs, add it to
// allCodecs(), and extend containmentRole() and impliedType() in xmi_support.

#include "core/project.h"
#include "io/xmi/xmi_dialect.h"

#include <pugixml.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kuml::xmi {

using KindFilter = bool (*)(ElementKind);

// What a codec may use while it writes an element.
class Output {
public:
    virtual ~Output() = default;
    virtual const Project& project() const = 0;
    virtual const XmiDialect& dialect() const = 0;

    virtual void text(pugi::xml_node node, const char* name, std::string_view value) = 0;
    void flag(pugi::xml_node node, const char* name, bool value, bool usual = false) {
        if (value != usual)
            text(node, name, value ? "true" : "false");
    }
    // References to other elements; one that cannot be written is reported.
    virtual void references(pugi::xml_node node, const char* feature, std::span<const ElementId> targets) = 0;
    void reference(pugi::xml_node node, const char* feature, ElementId target) {
        if (target)
            references(node, feature, std::span(&target, 1));
    }
    // A contained ValueSpecification such as lowerValue or guard.
    virtual pugi::xml_node value(pugi::xml_node node, const char* feature, const char* umlType,
                                 std::string_view value) = 0;
    // The xmi:id of another element; empty, and reported, if it is not written.
    virtual std::string idOf(ElementId target, const char* property) = 0;
    // A new xmi:id for something that is not an element of our model.
    virtual std::string partId(const std::string& part) = 0;
    // A new element next to the model, such as an event.
    virtual pugi::xml_node packaged(const char* umlType, const std::string& id) = 0;
    // The partitions of an activity that list this node.
    virtual std::vector<ElementId> partitionsOf(ElementId node) = 0;
    // Remembers something about this element that UML cannot express.
    virtual void annotate(const char* key, std::string value) = 0;
    virtual void warn(XmiMessage finding) = 0;
};

// One XML element being read. It remembers what was asked for; the rest is
// reported to the user as not imported.
class Input {
public:
    virtual ~Input() = default;
    virtual pugi::xml_node node() const = 0;

    // A simple property, stored as an attribute or as child elements.
    virtual std::optional<std::string> text(const char* name) = 0;
    virtual bool flag(const char* name, bool usual = false) = 0;
    // Resolved references of an allowed kind; others are reported and left out.
    virtual std::vector<ElementId> references(const char* feature, KindFilter allowed) = 0;
    // The same if the model has room for one only; more are reported.
    virtual ElementId reference(const char* feature, KindFilter allowed) = 0;
    // The text of a contained ValueSpecification.
    virtual std::optional<std::string> value(const char* feature) = 0;
    virtual std::optional<std::string> annotation(const char* key) const = 0;

    // For parts of an element that are XML elements of their own. What is
    // consumed is not reported as left over.
    virtual void consume(pugi::xml_node part) = 0;
    virtual void use(std::string_view name) = 0;
    virtual std::string typeOf(pugi::xml_node part) const = 0;
    // The text of a ValueSpecification; it is consumed.
    virtual std::optional<std::string> valueOf(pugi::xml_node part) = 0;
    // The xmi:id of an element anywhere in the file that stands alone, empty if there is none.
    virtual pugi::xml_node nodeWithId(const std::string& id) const = 0;
    // The id that a part refers to in an attribute or a child element.
    virtual std::string linkOf(pugi::xml_node part, const char* feature) const = 0;
    virtual ElementId referenceById(const std::string& id, const char* feature, KindFilter allowed) = 0;
    virtual std::string clean(std::string_view text) = 0;
    virtual void report(pugi::xml_node part) = 0; // as not imported

    // Any element of the model, for codecs that complete another element.
    virtual Element& element(ElementId id) = 0;
    virtual std::optional<std::string> annotationOf(ElementId id, const char* key) const = 0;
    virtual void warn(XmiMessage finding) = 0;
    virtual void invalid(const char* property, std::string_view value) = 0;
};

struct Codec {
    ElementKind kind;
    const char* umlType; // without the namespace prefix
    void (*write)(Output&, const Element&, pugi::xml_node);
    void (*read)(Input&, Element&);
    // Optional: runs after every element has been read.
    void (*complete)(Input&, Element&) = nullptr;
};

std::span<const Codec> structureCodecs(); // packages, classifiers, features, relationships
std::span<const Codec> behaviorCodecs();  // use cases, state machines, activities, interactions

const Codec* codecFor(ElementKind kind);
const Codec* codecFor(std::string_view umlType);

} // namespace kuml::xmi
