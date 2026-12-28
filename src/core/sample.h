#pragma once

#include "core/project.h"

namespace kuml {

// A small order-handling model with one diagram of each kind, linked to each
// other. Used by tests and by the application's --sample option.
Project makeSampleProject();

} // namespace kuml
