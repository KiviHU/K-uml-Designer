#pragma once

#include "canvas/painter.h"

namespace kuml {

// WCAG 2.1 relative luminance, and contrast ratio from 1 to 21.
float luminance(const Color& color);
float contrast(const Color& a, const Color& b);

// a at t = 0, b at t = 1; opaque.
Color mix(const Color& a, const Color& b, float t);

// Black or white, whichever is easier to read on the background. The contrast
// is at least 4.5 on every colour.
Color textOn(const Color& background);

// The colour itself, or the closest lighter or darker one that stands out from
// the background with the given contrast.
Color ensureContrast(const Color& color, const Color& background, float ratio);

// Everything the interface derives from the accent colour.
struct AccentShades {
    Color base, hover, active; // filled areas, such as the default button
    Color text;                // on all three
    Color line;                // thin marks directly on the background
    // Background tints for rows and buttons; the normal text stays readable on them.
    Color selection, selectionHover, selectionActive;
};
AccentShades accentShades(const Color& accent, const Color& background, const Color& normalText);

} // namespace kuml
