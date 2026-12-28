#include "core/model/fields.h"

#include <doctest/doctest.h>

#include <cstddef>

using namespace kuml;

#ifndef _MSC_VER
namespace {

// Converts to anything, so that T{Any{}, Any{}} compiles for every aggregate
// with at least two fields.
struct Any {
    template <class T> operator T() const;
};

template <class T, class... Fields>
constexpr std::size_t countFields() {
    if constexpr (requires { T{Fields{}..., Any{}}; })
        return countFields<T, Fields..., Any>();
    else
        return sizeof...(Fields);
}

template <class T>
std::size_t countVisited() {
    std::size_t count = 0;
    T value{};
    visitFields(value, [&](const char*, auto&) { ++count; });
    return count;
}

template <class... T>
void checkAll(std::variant<T...>) {
    CHECK(((countFields<T>() == countVisited<T>()) && ...));
}

} // namespace

// only tried with GCC; one compiler is enough to find a missing field
TEST_CASE("fields.h lists every field of every payload") {
    checkAll(ElementData{});
    CHECK(countFields<Trigger>() == countVisited<Trigger>());
    static_assert(countFields<PropertyData>() == 11);
}
#endif

TEST_CASE("references are visited without the empty ones") {
    Element element;
    TransitionData data;
    data.target = ElementId{7};
    data.triggers = {{TriggerKind::Call, ElementId{8}, {}}, {TriggerKind::Any, {}, {}}};
    element.data = data;
    std::vector<std::pair<std::string, std::uint64_t>> found;
    visitReferences(element, [&](const char* name, ElementId id) { found.emplace_back(name, id.value); });
    CHECK(found == std::vector<std::pair<std::string, std::uint64_t>>{{"target", 7}, {"triggers", 8}});
}
