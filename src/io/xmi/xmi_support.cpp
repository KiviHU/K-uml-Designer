#include "io/xmi/xmi_support.h"

#include <iterator>

namespace kuml::xmi {

namespace {

constexpr const char* kVisibilities[] = {"public", "private", "protected", "package"};
constexpr const char* kAggregations[] = {"none", "shared", "composite"};
constexpr const char* kNavigabilities[] = {"unspecified", "navigable", "notNavigable"};
constexpr const char* kDirections[] = {"in", "out", "inout", "return"};

template <class Enum, std::size_t N>
std::optional<Enum> find(const char* const (&names)[N], std::string_view text) {
    for (std::size_t i = 0; i < N; ++i)
        if (text == names[i])
            return static_cast<Enum>(i);
    return std::nullopt;
}

// Length of the valid UTF-8 character at the start of text, or 0.
std::size_t characterLength(std::string_view text) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    const unsigned first = byte(0);
    if (first < 0x80)
        return first >= 0x20 || first == '\t' || first == '\n' || first == '\r' ? 1 : 0;
    const std::size_t length = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : 2;
    if (first < 0xC2 || first > 0xF4 || text.size() < length)
        return 0;
    unsigned code = first & (0x7Fu >> length);
    for (std::size_t i = 1; i < length; ++i) {
        if ((byte(i) & 0xC0) != 0x80)
            return 0;
        code = (code << 6) | (byte(i) & 0x3Fu);
    }
    const bool overlong = (length == 3 && code < 0x800) || (length == 4 && code < 0x10000);
    const bool surrogate = code >= 0xD800 && code <= 0xDFFF;
    return overlong || surrogate || code > 0x10FFFF || code == 0xFFFE || code == 0xFFFF ? 0 : length;
}

} // namespace

const char* containmentRole(ElementKind parent, ElementKind child) {
    using K = ElementKind;
    if (child == K::Comment)
        return "ownedComment";
    switch (child) {
    case K::Package:
        return parent == K::Package ? "packagedElement" : nullptr;
    case K::Class: case K::Interface: case K::DataType: case K::PrimitiveType: case K::Enumeration:
    case K::Signal: case K::Association:
        if (parent == K::Package)
            return "packagedElement";
        return parent == K::Class || parent == K::Interface ? "nestedClassifier" : nullptr;
    case K::Dependency:
        return parent == K::Package ? "packagedElement" : nullptr;
    case K::Property:
        if (parent == K::Association)
            return "ownedEnd";
        [[fallthrough]];
    case K::Operation:
        if (parent == K::Signal && child == K::Operation)
            return nullptr;
        if (parent == K::Class || parent == K::Interface || parent == K::DataType ||
            parent == K::PrimitiveType || parent == K::Enumeration || parent == K::Signal)
            return child == K::Property ? "ownedAttribute" : "ownedOperation";
        return nullptr;
    case K::Parameter:
        return parent == K::Operation ? "ownedParameter" : nullptr;
    case K::EnumerationLiteral:
        return parent == K::Enumeration ? "ownedLiteral" : nullptr;
    case K::Generalization:
        return isClassifier(parent) ? "generalization" : nullptr;
    case K::InterfaceRealization:
        return parent == K::Class ? "interfaceRealization" : nullptr;
    default:
        return nullptr;
    }
}

const char* impliedType(std::string_view role) {
    static constexpr std::pair<std::string_view, const char*> kTypes[] = {
        {"ownedAttribute", "Property"},         {"ownedEnd", "Property"},
        {"ownedOperation", "Operation"},        {"ownedParameter", "Parameter"},
        {"ownedLiteral", "EnumerationLiteral"}, {"ownedComment", "Comment"},
        {"generalization", "Generalization"},   {"interfaceRealization", "InterfaceRealization"},
        {"nestedPackage", "Package"},
    };
    for (const auto& [name, type] : kTypes)
        if (name == role)
            return type;
    return nullptr;
}

bool isNamed(ElementKind kind) { return kind != ElementKind::Comment && kind != ElementKind::Generalization; }

bool isPlacedByEnd(ElementKind kind) {
    return kind == ElementKind::Generalization || kind == ElementKind::InterfaceRealization ||
           kind == ElementKind::Dependency;
}

bool canOwnRelationships(ElementKind kind) { return kind == ElementKind::Package || isClassifier(kind); }

const char* toText(Visibility value) { return kVisibilities[static_cast<std::size_t>(value)]; }
const char* toText(Aggregation value) { return kAggregations[static_cast<std::size_t>(value)]; }
const char* toText(Navigability value) { return kNavigabilities[static_cast<std::size_t>(value)]; }
const char* toText(ParameterDirection value) { return kDirections[static_cast<std::size_t>(value)]; }

std::optional<Visibility> visibilityFrom(std::string_view text) { return find<Visibility>(kVisibilities, text); }
std::optional<Aggregation> aggregationFrom(std::string_view text) { return find<Aggregation>(kAggregations, text); }
std::optional<Navigability> navigabilityFrom(std::string_view text) {
    return find<Navigability>(kNavigabilities, text);
}
std::optional<ParameterDirection> directionFrom(std::string_view text) {
    return find<ParameterDirection>(kDirections, text);
}

std::string cleanText(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    while (!text.empty()) {
        const std::size_t length = characterLength(text);
        if (length == 0)
            result += "\xEF\xBF\xBD"; // U+FFFD
        else
            result += text.substr(0, length);
        text.remove_prefix(length == 0 ? 1 : length);
    }
    return result;
}

XmiMessage message(std::string_view key, std::initializer_list<std::pair<std::string, std::string>> args) {
    return {"xmi." + std::string(key), args};
}

} // namespace kuml::xmi
