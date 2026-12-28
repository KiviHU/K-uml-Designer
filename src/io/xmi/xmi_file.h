#pragma once

// XMI exchange with other tools, mainly Modelio. Implemented by tasks D and O.
// Every tool-specific decision belongs to XmiDialect (PLAN.md 6.2).

#include "core/project.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace kuml {

enum class XmiVariant : std::uint8_t { OmgUml241, EclipseUml2 };

struct XmiExportOptions {
    XmiVariant variant = XmiVariant::OmgUml241;
    bool includeLayout = true; // our own annotation; other tools ignore it
};

// One finding, as an i18n key plus arguments: a skipped element, a lost link.
struct XmiMessage {
    std::string messageKey;
    std::vector<std::pair<std::string, std::string>> args;
};

struct XmiExportResult {
    std::string text;
    std::vector<XmiMessage> warnings;
};

struct XmiImportResult {
    Project project;
    bool hasLayout = false; // false: run the automatic layout
    std::vector<XmiMessage> warnings;
};

XmiExportResult exportXmi(const Project& project, const XmiExportOptions& options);
XmiImportResult importXmi(const std::string& text); // throws std::runtime_error

} // namespace kuml
