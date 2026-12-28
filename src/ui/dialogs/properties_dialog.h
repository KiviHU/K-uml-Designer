#pragma once

#include "ui/app_context.h"

namespace kuml {

// The detailed editor opened by a double click. Implemented by task L; call it
// once per frame, it opens when context.openProperties is set.
void drawPropertiesDialog(AppContext& context);

} // namespace kuml
