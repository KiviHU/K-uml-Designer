#pragma once

// Facts about UML and text shared by the reader and the writer.

#include "core/project.h"
#include "io/xmi/xmi_file.h"

#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace kuml::xmi {

// Elements nested deeper than this are skipped with a warning. It keeps the
// recursion bounded and is far beyond any real model.
inline constexpr int kMaxDepth = 256;

// The XML element in which `parent` contains `child` (UML 2.5.1 property
// names), or null if UML does not allow it. Task O extends this table.
const char* containmentRole(ElementKind parent, ElementKind child);

// The metaclass meant by a containment element that has no xmi:type.
const char* impliedType(std::string_view role);

// UML does not derive every element from NamedElement.
bool isNamed(ElementKind kind);

// UML stores these below one of their ends; our model may own them elsewhere.
bool isPlacedByEnd(ElementKind kind);
// Owners that such an element may have in our model.
bool canOwnRelationships(ElementKind kind);

// The primitive types that every new project has, in their usual order.
inline constexpr const char* kPredefined[] = {"String", "Integer", "Boolean", "Real", "UnlimitedNatural"};
inline constexpr const char* kPredefinedList = "String Integer Boolean Real UnlimitedNatural";

const char* toText(Visibility value);
const char* toText(Aggregation value);
const char* toText(Navigability value);
const char* toText(ParameterDirection value);
std::optional<Visibility> visibilityFrom(std::string_view text);
std::optional<Aggregation> aggregationFrom(std::string_view text);
std::optional<Navigability> navigabilityFrom(std::string_view text);
std::optional<ParameterDirection> directionFrom(std::string_view text);

// Replaces what XML 1.0 cannot contain: control characters and invalid UTF-8.
std::string cleanText(std::string_view text);

XmiMessage message(std::string_view key,
                   std::initializer_list<std::pair<std::string, std::string>> args = {});

} // namespace kuml::xmi
