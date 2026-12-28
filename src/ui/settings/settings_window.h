#pragma once

#include "ui/app_context.h"

namespace kuml {

// Language, theme, accent colour and rules. Changes apply at once: it only
// edits context.settings, and the application reacts to that.
void drawSettingsWindow(AppContext& context, bool& open);

const char* severityName(Severity severity); // translated

} // namespace kuml
