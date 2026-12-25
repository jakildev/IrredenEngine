#ifndef LUA_CODEGEN_MATH_H
#define LUA_CODEGEN_MATH_H

// PURPOSE: Lua arithmetic that no C++ operator matches. `ir_lua_codegen` emits
//   calls to these in the tick bodies that use such an operator.

#include <cstdint>

namespace IRScript {

/// Lua's `dividend % Divisor`: the remainder of a floored division, which has
/// the sign of @p Divisor.
template <std::int32_t Divisor>
[[nodiscard]] constexpr std::int32_t floorRemainder(std::int32_t dividend) {
    static_assert(Divisor != 0, "Lua's remainder by zero is NaN");
    // Widened because the int32 minimum % -1 overflows.
    const std::int64_t remainder = static_cast<std::int64_t>(dividend) % Divisor;
    const bool signsDiffer = remainder != 0 && (remainder < 0) != (Divisor < 0);
    return static_cast<std::int32_t>(signsDiffer ? remainder + Divisor : remainder);
}

} // namespace IRScript

#endif /* LUA_CODEGEN_MATH_H */
