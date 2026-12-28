#include "io/xmi/xmi_codec.h"

#include <array>

namespace kuml::xmi {

namespace {

// Every group of codecs. Task O adds the behaviour elements here.
std::array<std::span<const Codec>, 1> allCodecs() { return {structureCodecs()}; }

} // namespace

const Codec* codecFor(ElementKind kind) {
    for (const std::span<const Codec> group : allCodecs())
        for (const Codec& codec : group)
            if (codec.kind == kind)
                return &codec;
    return nullptr;
}

const Codec* codecFor(std::string_view umlType) {
    for (const std::span<const Codec> group : allCodecs())
        for (const Codec& codec : group)
            if (codec.umlType == umlType)
                return &codec;
    return nullptr;
}

} // namespace kuml::xmi
