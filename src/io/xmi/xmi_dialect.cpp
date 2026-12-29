#include "io/xmi/xmi_dialect.h"

#include <algorithm>
#include <iterator>

namespace kuml::xmi {

namespace {

constexpr const char* kOwnSource = "KUmlDesigner";
constexpr const char* kModelioSource = "Objing";
constexpr const char* kAnnotationNode = "eAnnotations";
constexpr const char* kPrimitives[] = {"String", "Integer", "Boolean", "Real", "UnlimitedNatural"};

struct Frame {
    const char* xmiNamespace;
    const char* umlNamespace;
    const char* version;
    const char* primitiveLibrary;
    bool wrapped; // uml:Model inside xmi:XMI
};

Frame frameOf(XmiVariant variant) {
    if (variant == XmiVariant::EclipseUml2)
        return {"http://www.omg.org/spec/XMI/20131001", "http://www.eclipse.org/uml2/5.0.0/UML", "20131001",
                "pathmap://UML_LIBRARIES/UMLPrimitiveTypes.library.uml", false};
    return {"http://www.omg.org/spec/XMI/20110701", "http://www.omg.org/spec/UML/20110701", "20110701",
            "http://www.omg.org/spec/UML/20110701/PrimitiveTypes.xmi", true};
}

bool contains(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

} // namespace

pugi::xml_node XmiDialect::createModel(pugi::xml_document& document) const {
    const Frame frame = frameOf(variant_);
    pugi::xml_node declaration = document.append_child(pugi::node_declaration);
    declaration.append_attribute("version") = "1.0";
    declaration.append_attribute("encoding") = "UTF-8";

    pugi::xml_node root = document.append_child(frame.wrapped ? "xmi:XMI" : "uml:Model");
    root.append_attribute("xmi:version") = frame.version;
    root.append_attribute("xmlns:xmi") = frame.xmiNamespace;
    root.append_attribute("xmlns:uml") = frame.umlNamespace;
    if (!frame.wrapped)
        return root;
    root.append_child("xmi:Documentation").append_attribute("exporter") = "K-uml-Designer";
    return root.append_child("uml:Model");
}

std::string XmiDialect::primitiveHref(std::string_view name) const {
    return std::string(frameOf(variant_).primitiveLibrary) + '#' + std::string(name);
}

void XmiDialect::writeAnnotation(pugi::xml_node element, const std::string& id, const Annotation& data) const {
    pugi::xml_node node = element.prepend_child(kAnnotationNode);
    node.append_attribute("xmi:id") = id.c_str();
    node.append_attribute("source") = kOwnSource;
    for (const auto& [name, value] : data) {
        pugi::xml_node detail = node.append_child("details");
        detail.append_attribute("xmi:id") = (id + '_' + name).c_str();
        detail.append_attribute("key") = name.c_str();
        detail.append_attribute("value") = value.c_str();
    }
}

XmiDialect::Namespace XmiDialect::classify(std::string_view uri) {
    if (contains(uri, "omg.org/spec/XMI") || uri == "http://www.omg.org/XMI")
        return Namespace::Xmi;
    if (contains(uri, "omg.org/spec/UML/")) {
        for (const char* version : {"/2.1", "/2.2", "/2.3", "/2.4", "/20090901", "/20100901", "/20110701",
                                    "/20131001", "/20161101"})
            if (contains(uri, version))
                return Namespace::Uml;
        return Namespace::UnknownUml;
    }
    if (contains(uri, "eclipse.org/uml2/") && contains(uri, "/UML")) {
        for (const char* version : {"/2.", "/3.", "/4.", "/5."})
            if (contains(uri, version))
                return Namespace::Uml;
        return Namespace::UnknownUml;
    }
    return Namespace::Other;
}

std::optional<std::string> XmiDialect::primitiveFromHref(std::string_view href) {
    const std::size_t hash = href.rfind('#');
    if (hash == std::string_view::npos)
        return std::nullopt;
    const std::string_view library = href.substr(0, hash);
    // OMG: .../PrimitiveTypes.xmi, UML.xmi or uml.xml; Eclipse: UMLPrimitiveTypes.library.uml.
    // The Java, Ecore and XML type libraries have other meanings for equal names.
    const bool known = library.ends_with("/PrimitiveTypes.xmi") || library.ends_with("/UML.xmi") ||
                       library.ends_with("/uml.xml") || library.ends_with("/UMLPrimitiveTypes.library.uml");
    const std::string_view name = href.substr(hash + 1);
    if (!known || std::find(std::begin(kPrimitives), std::end(kPrimitives), name) == std::end(kPrimitives))
        return std::nullopt;
    return std::string(name);
}

std::optional<XmiDialect::Substitute> XmiDialect::substitute(std::string_view umlType) {
    if (umlType == "Component")
        return Substitute{"Class", "component"};
    if (umlType == "Usage")
        return Substitute{"Dependency", "use"};
    if (umlType == "Abstraction")
        return Substitute{"Dependency", "abstraction"};
    if (umlType == "Realization")
        return Substitute{"Dependency", "realize"};
    if (umlType == "ActionExecutionSpecification")
        return Substitute{"BehaviorExecutionSpecification", ""};
    if (umlType == "DataStoreNode")
        return Substitute{"CentralBufferNode", "datastore"};
    if (umlType == "ObjectNode")
        return Substitute{"CentralBufferNode", ""};
    return std::nullopt;
}

bool XmiDialect::isRedundantAttribute(std::string_view name) {
    // Opposite ends of references that we read from the other side.
    static constexpr std::string_view kNames[] = {
        "clientDependency", "supplierDependency", "incoming",  "outgoing",           "useCase",
        "includingCase",    "extension",          "container", "activity",           "interaction",
        "partition",        "stateMachine",       "state",     "enclosingOperand",   "enclosingInteraction",
    };
    return std::ranges::find(kNames, name) != std::end(kNames);
}

bool XmiDialect::isAnnotation(pugi::xml_node node) { return std::string_view(node.name()) == kAnnotationNode; }

XmiDialect::Annotations XmiDialect::readAnnotations(pugi::xml_node element) {
    Annotations result;
    for (const pugi::xml_node node : element.children(kAnnotationNode)) {
        const std::string source = node.attribute("source").value();
        if (source == kOwnSource) {
            for (const pugi::xml_node detail : node.children("details"))
                result.own.emplace(detail.attribute("key").value(), detail.attribute("value").value());
        } else if (source == kModelioSource) {
            // <contents xmi:type="uml:Property" name="key"><defaultValue value="..."/></contents>
            for (const pugi::xml_node entry : node.children("contents")) {
                const std::string name = entry.attribute("name").value();
                const std::string value = entry.child("defaultValue").attribute("value").value();
                if (name == "Stereotype") // "Profile:Name"
                    result.stereotype = value.substr(value.rfind(':') + 1);
                else if (name != "ID" && name != "EcoreId" && name != "UUId" && name != "isRoundTrip" &&
                         name != "exporterVersion" && !value.empty() && value != "false")
                    result.unknown.push_back(source + ':' + name);
            }
        } else {
            result.unknown.push_back(source);
        }
    }
    return result;
}

} // namespace kuml::xmi
