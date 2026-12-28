#pragma once

#include "core/geometry.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace kuml {

enum class FontStyle : std::uint8_t { Regular, Bold, Italic, BoldItalic };

// Size of one line of UTF-8 text in world units, independent of the zoom.
class ITextMeasurer {
public:
    virtual ~ITextMeasurer() = default;
    virtual Vec2 measure(std::string_view text, FontStyle style) const = 0;
};

// For tests: every character has the same size.
class FixedTextMeasurer : public ITextMeasurer {
public:
    Vec2 measure(std::string_view text, FontStyle) const override {
        std::size_t characters = 0;
        for (const char c : text)
            characters += (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; // skip UTF-8 continuation bytes
        return {static_cast<float>(characters) * 8.0f, 16.0f};
    }
};

} // namespace kuml
