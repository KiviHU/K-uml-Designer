#pragma once

// Arguments of messages are text (17.4.4.1). Only what is certain is judged.

#include "core/project.h"

#include <optional>
#include <string>

namespace kuml {

struct Argument {
    std::optional<std::string> name; // "quantity = 1"
    std::string value;
};
Argument parseArgument(const std::string& text);

// False only for a literal that cannot have this type, such as "abc" for an
// Integer. Expressions, names, wildcards and unknown types always fit.
bool canHaveType(const Project& project, const std::string& value, ElementId type);

} // namespace kuml
