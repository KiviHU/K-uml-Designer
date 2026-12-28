#pragma once

#include "core/command/transaction.h"

namespace kuml::sequence {

// Sets the operation or signal of a message, or none, and passes it on to the
// replies: they always name the operation they answer (17.4.4.1).
void setSignature(Transaction& tx, ElementId message, ElementId signature);

} // namespace kuml::sequence
