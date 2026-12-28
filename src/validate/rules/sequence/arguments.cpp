#include "validate/rules/sequence/arguments.h"

#include <algorithm>
#include <string_view>

namespace kuml {

namespace {

std::string trimmed(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos)
        return {};
    return std::string(text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1));
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

bool isIdentifier(const std::string& text) {
    return !text.empty() && !isDigit(text.front()) && std::all_of(text.begin(), text.end(), [](char c) {
        return isDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
               (static_cast<unsigned char>(c) & 0x80U) != 0; // letters outside of ASCII
    });
}

enum class Literal { None, Natural, Integer, Real, Boolean, String };

Literal literalOf(const std::string& text) {
    if (text == "true" || text == "false")
        return Literal::Boolean;
    if (text.size() >= 2 && text.front() == '"' && text.find('"', 1) == text.size() - 1)
        return Literal::String;
    const bool negative = !text.empty() && text.front() == '-';
    const std::string number = text.substr(negative || (!text.empty() && text.front() == '+') ? 1 : 0);
    const auto dots = std::count(number.begin(), number.end(), '.');
    if (number.empty() || dots > 1 || !isDigit(number.back()) ||
        !std::all_of(number.begin(), number.end(), [](char c) { return isDigit(c) || c == '.'; }))
        return Literal::None;
    return dots == 1 ? Literal::Real : negative ? Literal::Integer : Literal::Natural;
}

} // namespace

Argument parseArgument(const std::string& text) {
    const auto equals = text.find('=');
    if (equals != std::string::npos && (equals + 1 >= text.size() || text[equals + 1] != '=')) {
        std::string name = trimmed(std::string_view(text).substr(0, equals));
        if (isIdentifier(name))
            return {std::move(name), trimmed(std::string_view(text).substr(equals + 1))};
    }
    return {std::nullopt, trimmed(text)};
}

bool canHaveType(const Project& project, const std::string& value, ElementId typeId) {
    const Element* type = project.find(typeId);
    const Literal literal = literalOf(value);
    if (!type || literal == Literal::None)
        return true;
    switch (type->kind) {
    case ElementKind::PrimitiveType:
        if (type->name == "UnlimitedNatural")
            return literal == Literal::Natural;
        if (type->name == "Integer")
            return literal == Literal::Natural || literal == Literal::Integer;
        if (type->name == "Real")
            return literal == Literal::Natural || literal == Literal::Integer || literal == Literal::Real;
        if (type->name == "Boolean")
            return literal == Literal::Boolean;
        if (type->name == "String")
            return literal == Literal::String;
        return true;
    case ElementKind::Class: case ElementKind::Interface: case ElementKind::Enumeration:
    case ElementKind::Signal: case ElementKind::Actor:
        return false;
    default:
        return true; // a data type may be written in any way
    }
}

} // namespace kuml
