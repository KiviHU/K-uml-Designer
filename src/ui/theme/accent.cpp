#include "ui/theme/accent.h"

#include <algorithm>
#include <cmath>

namespace kuml {

namespace {

constexpr Color kBlack{0.0f, 0.0f, 0.0f, 1.0f};
constexpr Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};
constexpr float kReadable = 4.5f; // WCAG AA for normal text

float linear(float channel) {
    return channel <= 0.04045f ? channel / 12.92f : std::pow((channel + 0.055f) / 1.055f, 2.4f);
}

// As much accent as possible while the text stays readable.
Color tint(const Color& background, const Color& accent, const Color& text, float amount) {
    Color result = mix(background, accent, amount);
    while (amount > 0.0f && contrast(result, text) < kReadable) {
        amount -= 0.02f;
        result = mix(background, accent, std::max(amount, 0.0f));
    }
    return result;
}

} // namespace

float luminance(const Color& c) {
    return 0.2126f * linear(c.r) + 0.7152f * linear(c.g) + 0.0722f * linear(c.b);
}

float contrast(const Color& a, const Color& b) {
    const auto [dark, light] = std::minmax({luminance(a), luminance(b)});
    return (light + 0.05f) / (dark + 0.05f);
}

Color mix(const Color& a, const Color& b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1.0f};
}

Color textOn(const Color& background) {
    return contrast(background, kBlack) >= contrast(background, kWhite) ? kBlack : kWhite;
}

Color ensureContrast(const Color& color, const Color& background, float ratio) {
    const Color target = textOn(background);
    Color result = mix(color, target, 0.0f);
    for (float t = 0.05f; contrast(result, background) < ratio && t <= 1.0f; t += 0.05f)
        result = mix(color, target, t);
    return result;
}

AccentShades accentShades(const Color& accent, const Color& background, const Color& normalText) {
    AccentShades s;
    s.base = mix(accent, accent, 0.0f);
    s.text = textOn(s.base);
    // Moving away from the text colour can only improve the contrast. An almost
    // black or white accent has no room left there, but contrast to spare.
    const bool blackText = s.text == kBlack;
    Color target = blackText ? kWhite : kBlack;
    if (contrast(s.base, target) < 2.0f)
        target = s.text;
    s.hover = mix(s.base, target, 0.15f);
    s.active = mix(s.base, target, 0.30f);
    s.line = ensureContrast(s.base, background, 3.0f);

    s.selection = tint(background, s.line, normalText, 0.35f);
    s.selectionHover = tint(background, s.line, normalText, 0.22f);
    s.selectionActive = tint(background, s.line, normalText, 0.45f);
    return s;
}

} // namespace kuml
