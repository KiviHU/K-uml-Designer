// Class model elements: UML 2.5.1 clauses 7, 9, 10, 11 and 12.

#include "io/xmi/xmi_codec.h"
#include "io/xmi/xmi_support.h"

#include <algorithm>
#include <charconv>

namespace kuml::xmi {

namespace {

using K = ElementKind;

bool anyKind(ElementKind) { return true; }
bool isProperty(ElementKind kind) { return kind == K::Property; }
bool isAssociation(ElementKind kind) { return kind == K::Association; }
bool isInterface(ElementKind kind) { return kind == K::Interface; }

void writeNothing(Output&, const Element&, pugi::xml_node) {}
void readNothing(Input&, Element&) {}

// --- Classifiers -------------------------------------------------------------

void writeClassifier(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<ClassifierData>();
    out.flag(node, "isAbstract", data.isAbstract);
    out.flag(node, out.dialect().finalClassifierAttribute(), data.isLeaf);
}

void readClassifier(Input& in, Element& element) {
    auto& data = element.as<ClassifierData>();
    data.isAbstract = in.flag("isAbstract");
    const bool leaf = in.flag("isLeaf");
    data.isLeaf = in.flag("isFinalSpecialization") || leaf;
}

// A foreign file may say on the class only which behavior is its own.
void completeClassifier(Input& in, Element& element) {
    for (const ElementId id : in.references("classifierBehavior", isBehavior)) {
        Element& behavior = in.element(id);
        if (behavior.owner != element.id && !in.annotationOf(id, key::context))
            behavior.as<BehaviorData>().context = element.id;
    }
}

// --- Comment -----------------------------------------------------------------

void writeComment(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<CommentData>();
    out.references(node, "annotatedElement", data.annotatedElements);
    if (!data.body.empty())
        out.text(node, "body", data.body);
}

void readComment(Input& in, Element& element) {
    auto& data = element.as<CommentData>();
    data.annotatedElements = in.references("annotatedElement", anyKind);
    data.body = in.text("body").value_or("");
}

// --- Multiplicity and typed elements -------------------------------------------

void writeMultiplicity(Output& out, const std::optional<Multiplicity>& multiplicity, pugi::xml_node node) {
    if (!multiplicity)
        return;
    out.value(node, "lowerValue", "LiteralInteger", std::to_string(multiplicity->lower));
    out.value(node, "upperValue", "LiteralUnlimitedNatural",
              multiplicity->upper ? std::to_string(*multiplicity->upper) : "*");
}

// The contained value, or the plain attribute that older files have.
std::optional<std::string> bound(Input& in, const char* feature, const char* attribute) {
    const std::optional<std::string> old = in.text(attribute);
    const std::optional<std::string> value = in.value(feature);
    return value ? value : old;
}

std::optional<std::uint32_t> parseBound(const std::string& text) {
    std::uint32_t number = 0;
    const char* end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, number);
    return error == std::errc{} && stop == end ? std::optional(number) : std::nullopt;
}

std::optional<Multiplicity> readMultiplicity(Input& in) {
    const std::optional<std::string> lower = bound(in, "lowerValue", "lower");
    const std::optional<std::string> upper = bound(in, "upperValue", "upper");
    if (!lower && !upper)
        return std::nullopt;
    Multiplicity result;
    if (lower) {
        const std::optional<std::uint32_t> number = parseBound(*lower);
        if (!number) {
            in.invalid("lowerValue", *lower);
            return std::nullopt;
        }
        result.lower = *number;
    }
    if (upper) {
        if (*upper == "*" || *upper == "-1") {
            result.upper.reset();
        } else {
            result.upper = parseBound(*upper);
            if (!result.upper) {
                in.invalid("upperValue", *upper);
                return std::nullopt;
            }
        }
    }
    return result;
}

void writeDefault(Output& out, const std::string& value, pugi::xml_node node) {
    if (!value.empty())
        out.value(node, "defaultValue", "LiteralString", value);
}

std::string readDefault(Input& in) {
    const std::optional<std::string> old = in.text("default");
    const std::optional<std::string> value = in.value("defaultValue");
    return value ? *value : old.value_or("");
}

template <class Enum>
void readEnum(Input& in, const char* name, std::optional<Enum> (*parse)(std::string_view), Enum& target) {
    if (const std::optional<std::string> text = in.text(name)) {
        if (const std::optional<Enum> value = parse(*text))
            target = *value;
        else
            in.invalid(name, *text);
    }
}

// --- Association and its ends --------------------------------------------------

bool isMemberEnd(const Project& project, const Element& property) {
    const Element* association = project.find(property.as<PropertyData>().association);
    const auto* data = association ? association->tryAs<AssociationData>() : nullptr;
    return data && std::ranges::find(data->memberEnds, property.id) != data->memberEnds.end();
}

void writeProperty(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<PropertyData>();
    out.flag(node, "isStatic", data.isStatic);
    out.flag(node, "isReadOnly", data.isReadOnly);
    out.flag(node, "isDerived", data.isDerived);
    out.flag(node, "isOrdered", data.isOrdered);
    out.flag(node, "isUnique", data.isUnique, true);
    if (data.aggregation != Aggregation::None)
        out.text(node, "aggregation", toText(data.aggregation));
    out.reference(node, "type", data.type);
    out.reference(node, "association", data.association);
    writeMultiplicity(out, data.multiplicity, node);
    writeDefault(out, data.defaultValue, node);

    // UML knows only "navigable or not" (11.5.3.1), stored by who owns the end.
    const bool navigable = isMemberEnd(out.project(), element) &&
                           (element.owner != data.association || data.navigability == Navigability::Navigable);
    const Navigability stored = navigable ? Navigability::Navigable : Navigability::Unspecified;
    if (data.navigability != stored)
        out.annotate(key::navigability, toText(data.navigability));
}

void readProperty(Input& in, Element& element) {
    auto& data = element.as<PropertyData>();
    data.isStatic = in.flag("isStatic");
    data.isReadOnly = in.flag("isReadOnly");
    data.isDerived = in.flag("isDerived");
    data.isOrdered = in.flag("isOrdered");
    data.isUnique = in.flag("isUnique", true);
    readEnum(in, "aggregation", aggregationFrom, data.aggregation);
    data.type = in.reference("type", isClassifier);
    data.association = in.reference("association", isAssociation);
    data.multiplicity = readMultiplicity(in);
    data.defaultValue = readDefault(in);
    if (const auto navigability = in.annotation(key::navigability))
        data.navigability = navigabilityFrom(*navigability).value_or(Navigability::Unspecified);
}

void writeAssociation(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<AssociationData>();
    out.flag(node, "isDerived", data.isDerived);
    std::vector<ElementId> ends;
    std::vector<ElementId> navigable;
    for (const ElementId id : data.memberEnds) {
        if (!id)
            continue;
        ends.push_back(id);
        const Element* end = out.project().find(id);
        const auto* property = end ? end->tryAs<PropertyData>() : nullptr;
        if (property && end->owner == element.id && property->navigability == Navigability::Navigable)
            navigable.push_back(id);
    }
    if (ends.size() < data.memberEnds.size())
        out.warn(message("export.association_ends", {{"name", element.name}}));
    out.references(node, "memberEnd", ends);
    out.references(node, "navigableOwnedEnd", navigable);
}

void readAssociation(Input& in, Element& element) { element.as<AssociationData>().isDerived = in.flag("isDerived"); }

void completeAssociation(Input& in, Element& element) {
    auto& data = element.as<AssociationData>();
    std::vector<ElementId> ends = in.references("memberEnd", isProperty);
    const std::vector<ElementId> navigable = in.references("navigableOwnedEnd", isProperty);
    if (ends.empty()) // some tools list only the ends that the association owns
        for (const ElementId child : element.children)
            if (in.element(child).kind == K::Property)
                ends.push_back(child);
    if (ends.size() != data.memberEnds.size())
        in.warn(message("import.association_ends",
                        {{"name", element.name}, {"count", std::to_string(ends.size())}}));

    for (std::size_t i = 0; i < std::min(ends.size(), data.memberEnds.size()); ++i) {
        Element& end = in.element(ends[i]);
        auto& property = end.as<PropertyData>();
        data.memberEnds[i] = end.id;
        property.association = element.id;
        if (!in.annotationOf(end.id, key::navigability) &&
            (end.owner != element.id || std::ranges::find(navigable, end.id) != navigable.end()))
            property.navigability = Navigability::Navigable;
    }
}

// --- Operation -----------------------------------------------------------------

void writeOperation(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<OperationData>();
    out.flag(node, "isStatic", data.isStatic);
    out.flag(node, "isAbstract", data.isAbstract);
    out.flag(node, "isQuery", data.isQuery);
    out.flag(node, "isLeaf", data.isLeaf);
}

void readOperation(Input& in, Element& element) {
    auto& data = element.as<OperationData>();
    data.isStatic = in.flag("isStatic");
    data.isAbstract = in.flag("isAbstract");
    data.isQuery = in.flag("isQuery");
    data.isLeaf = in.flag("isLeaf");
}

void writeParameter(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<ParameterData>();
    if (data.direction != ParameterDirection::In)
        out.text(node, "direction", toText(data.direction));
    out.reference(node, "type", data.type);
    writeMultiplicity(out, data.multiplicity, node);
    writeDefault(out, data.defaultValue, node);
}

void readParameter(Input& in, Element& element) {
    auto& data = element.as<ParameterData>();
    readEnum(in, "direction", directionFrom, data.direction);
    data.type = in.reference("type", isClassifier);
    data.multiplicity = readMultiplicity(in);
    data.defaultValue = readDefault(in);
}

// --- Relationships ---------------------------------------------------------------

void reportOpenEnd(Input& in, const Element& element) {
    const auto& data = element.as<RelationshipData>();
    if (!data.source || !data.target)
        in.warn(message("import.open_relationship",
                        {{"kind", kindName(element.kind)}, {"name", in.element(element.owner).name}}));
}

void writeGeneralization(Output& out, const Element& element, pugi::xml_node node) {
    out.reference(node, "general", element.as<RelationshipData>().target);
}

void readGeneralization(Input& in, Element& element) {
    auto& data = element.as<RelationshipData>();
    data.source = element.owner;
    const ElementId specific = in.reference("specific", isClassifier); // redundant
    if (specific && specific != element.owner)
        in.invalid("specific", in.element(specific).name);
    data.target = in.reference("general", isClassifier);
    reportOpenEnd(in, element);
}

void writeRealization(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<RelationshipData>();
    out.reference(node, "client", data.source);
    out.reference(node, "supplier", data.target);
    out.reference(node, "contract", data.target);
}

void readRealization(Input& in, Element& element) {
    auto& data = element.as<RelationshipData>();
    data.source = element.owner;
    for (const char* repeated : {"client", "implementingClassifier"}) {
        const ElementId client = in.reference(repeated, anyKind);
        if (client && client != element.owner)
            in.invalid(repeated, in.element(client).name);
    }
    const ElementId supplier = in.reference("supplier", isInterface);
    const ElementId contract = in.reference("contract", isInterface);
    data.target = contract ? contract : supplier;
    if (contract && supplier && contract != supplier)
        in.invalid("supplier", in.element(supplier).name);
    reportOpenEnd(in, element);
}

void writeDependency(Output& out, const Element& element, pugi::xml_node node) {
    const auto& data = element.as<RelationshipData>();
    out.reference(node, "client", data.source);
    out.reference(node, "supplier", data.target);
}

void readDependency(Input& in, Element& element) {
    auto& data = element.as<RelationshipData>();
    data.source = in.reference("client", anyKind);
    data.target = in.reference("supplier", anyKind);
    reportOpenEnd(in, element);
}

constexpr Codec kCodecs[] = {
    {K::Package, "Package", writeNothing, readNothing},
    {K::Class, "Class", writeClassifier, readClassifier, completeClassifier},
    {K::Interface, "Interface", writeClassifier, readClassifier, completeClassifier},
    {K::DataType, "DataType", writeClassifier, readClassifier},
    {K::PrimitiveType, "PrimitiveType", writeClassifier, readClassifier},
    {K::Enumeration, "Enumeration", writeClassifier, readClassifier},
    {K::Signal, "Signal", writeClassifier, readClassifier},
    {K::Comment, "Comment", writeComment, readComment},
    {K::Property, "Property", writeProperty, readProperty},
    {K::Operation, "Operation", writeOperation, readOperation},
    {K::Parameter, "Parameter", writeParameter, readParameter},
    {K::EnumerationLiteral, "EnumerationLiteral", writeNothing, readNothing},
    {K::Association, "Association", writeAssociation, readAssociation, completeAssociation},
    {K::Generalization, "Generalization", writeGeneralization, readGeneralization},
    {K::InterfaceRealization, "InterfaceRealization", writeRealization, readRealization},
    {K::Dependency, "Dependency", writeDependency, readDependency},
};

} // namespace

std::span<const Codec> structureCodecs() { return kCodecs; }

} // namespace kuml::xmi
