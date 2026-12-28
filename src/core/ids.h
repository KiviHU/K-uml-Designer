#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace kuml {

// Ids of different kinds cannot be mixed up. 0 means "no reference".
template <class Tag>
struct Id {
    std::uint64_t value = 0;

    explicit operator bool() const { return value != 0; }
    friend auto operator<=>(const Id&, const Id&) = default;
};

using ElementId = Id<struct ElementTag>; // semantic model element
using ViewId = Id<struct ViewTag>;       // node or edge on a diagram
using DiagramId = Id<struct DiagramTag>;

} // namespace kuml

template <class Tag>
struct std::hash<kuml::Id<Tag>> {
    std::size_t operator()(const kuml::Id<Tag>& id) const noexcept {
        return std::hash<std::uint64_t>{}(id.value);
    }
};
