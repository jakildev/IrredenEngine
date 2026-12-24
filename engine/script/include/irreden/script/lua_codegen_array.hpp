#ifndef LUA_CODEGEN_ARRAY_H
#define LUA_CODEGEN_ARRAY_H

// PURPOSE: Bounds-guarded element access for the inline array fields of
//   codegen'd components. `ir_lua_codegen` emits calls to these for an element
//   index it cannot prove in range at build time.
// GOTCHAS: An index outside the array asserts, and with asserts compiled out
//   the access is skipped.

#include <irreden/ir_profile.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace IRScript {

template <typename T, std::size_t Count>
[[nodiscard]] bool isElementIndex(const std::array<T, Count> &, std::int32_t index) {
    return index >= 0 && static_cast<std::size_t>(index) < Count;
}

/// The element at @p index, or @p fallback when it is outside the array.
template <typename T, std::size_t Count>
[[nodiscard]] T elementOr(
    const std::array<T, Count> &elements, std::int32_t index, std::type_identity_t<T> fallback
) {
    IR_ASSERT(
        isElementIndex(elements, index),
        "getElem: element {} is outside 0..{}",
        index,
        Count - 1
    );
    return isElementIndex(elements, index) ? elements[index] : fallback;
}

/// Writes the element at @p index; does nothing when it is outside the array.
template <typename T, std::size_t Count>
void setElement(std::array<T, Count> &elements, std::int32_t index, std::type_identity_t<T> value) {
    IR_ASSERT(
        isElementIndex(elements, index),
        "setElem: element {} is outside 0..{}",
        index,
        Count - 1
    );
    if (isElementIndex(elements, index)) {
        elements[index] = value;
    }
}

} // namespace IRScript

#endif /* LUA_CODEGEN_ARRAY_H */
