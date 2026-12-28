#pragma once

// Reads what toUmlText() writes: 7.5.4 for multiplicities, 9.4.4 for
// parameters, 9.5.4 for properties and 9.6.4 for operations. The parser knows
// nothing about the project; types stay names until they are applied.

#include "core/command/transaction.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kuml {

enum class UmlTextError : std::uint8_t {
    NameExpected, TypeExpected, DefaultExpected,
    MultiplicityExpected, // not of the form 1, 0..1, *, 1..* or 2..5
    LowerBoundUnlimited,  // *..5
    BoundsReversed,       // 5..2
    NumberTooLarge,
    ClosingExpected,     // detail: the missing character
    UnexpectedText,      // detail: the character
    UnknownModifier,     // detail: the text between the braces
    UnsupportedModifier, // detail: valid UML that the model cannot store
};

struct UmlTextProblem {
    UmlTextError error = UmlTextError::NameExpected;
    std::size_t position = 0; // byte offset into the text
    std::string detail;
};

template <class T>
struct UmlTextResult {
    std::optional<T> value; // empty: see problem
    UmlTextProblem problem;
    explicit operator bool() const { return value.has_value(); }
};

struct ParsedProperty {
    std::optional<Visibility> visibility; // empty: not written
    bool isDerived = false;
    std::string name;
    std::string type; // may be qualified; empty: not written
    std::optional<Multiplicity> multiplicity;
    std::string defaultValue;
    bool isReadOnly = false;
    bool isOrdered = false;
    bool isUnique = true;
    friend bool operator==(const ParsedProperty&, const ParsedProperty&) = default;
};

struct ParsedParameter {
    ParameterDirection direction = ParameterDirection::In;
    std::string name;
    std::string type;
    std::optional<Multiplicity> multiplicity;
    std::string defaultValue;
    friend bool operator==(const ParsedParameter&, const ParsedParameter&) = default;
};

struct ParsedOperation {
    std::optional<Visibility> visibility;
    std::string name;
    std::vector<ParsedParameter> parameters; // without the result
    std::string returnType;
    std::optional<Multiplicity> returnMultiplicity;
    bool isQuery = false;
    friend bool operator==(const ParsedOperation&, const ParsedOperation&) = default;
};

// Any input is allowed, also bytes that are not valid UTF-8.
UmlTextResult<Multiplicity> parseMultiplicity(std::string_view text);
UmlTextResult<ParsedProperty> parseProperty(std::string_view text);
UmlTextResult<ParsedParameter> parseParameter(std::string_view text);
// The parentheses may be missing if there are no parameters.
UmlTextResult<ParsedOperation> parseOperation(std::string_view text);

// The arguments of a message: splits at commas outside brackets and quotes.
std::vector<std::string> splitArguments(std::string_view text);

// --- Types -------------------------------------------------------------------

// What attributes and parameters can have as type.
bool isTypeKind(ElementKind kind);
// The types with this simple or qualified name.
std::vector<ElementId> typesNamed(const Project& project, std::string_view name);

// A type name that does not stand for exactly one classifier.
struct OpenType {
    std::string name;
    std::vector<ElementId> candidates; // empty: unknown
};
using TypeAnswers = std::map<std::string, ElementId>;

// `element` is the one the text will be applied to. A type whose name did not
// change is never open, even if several classifiers have that name.
std::vector<OpenType> openTypes(const Project& project, ElementId element, const ParsedProperty& parsed);
std::vector<OpenType> openTypes(const Project& project, ElementId element, const ParsedParameter& parsed);
std::vector<OpenType> openTypes(const Project& project, ElementId element, const ParsedOperation& parsed);

// Writes the parsed data into an element of the matching kind. What the text
// does not show, such as isStatic or the documentation, stays. Parameters keep
// their identity if their name or, after a rename, their position is the same.
// Open types without an answer become "no type".
void applyUmlText(Transaction& tx, ElementId element, const ParsedProperty& parsed, const TypeAnswers& answers = {});
void applyUmlText(Transaction& tx, ElementId element, const ParsedParameter& parsed, const TypeAnswers& answers = {});
void applyUmlText(Transaction& tx, ElementId element, const ParsedOperation& parsed, const TypeAnswers& answers = {});

// The Parameter that holds the result of an operation, or empty.
ElementId returnParameter(const Project& project, ElementId operation);

} // namespace kuml
