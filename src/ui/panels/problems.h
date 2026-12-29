#pragma once

// The quick fixes of the Problems panel. A diagnostic may be older than the
// model, so both functions check the rule again and only run a fresh fix.

#include "ui/app_context.h"

#include <cstddef>
#include <string>

namespace kuml {

// Applies the quick fix of one problem as one undo step. Returns false, and
// changes nothing, if the problem is gone or has changed since the check.
// Needs an ImGui context, because the diagrams are measured again.
bool applyFix(AppContext& context, const Diagnostic& problem);

// Fixes every fixable problem of a rule, checking again after each fix, as one
// undo step. Returns the number of fixes that were run.
std::size_t applyFixes(AppContext& context, const std::string& ruleId);

} // namespace kuml
