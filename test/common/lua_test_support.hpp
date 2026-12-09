#ifndef LUA_TEST_SUPPORT_H
#define LUA_TEST_SUPPORT_H

#include <gtest/gtest.h>

#include <irreden/script/lua_script.hpp>

#include <string>
#include <string_view>

namespace IRTest {

inline std::string scriptError(sol::state &lua, std::string_view source) {
    sol::protected_function_result result =
        lua.safe_script(std::string(source), sol::script_pass_on_error);
    EXPECT_FALSE(result.valid());
    if (result.valid()) {
        return {};
    }
    return sol::error(result).what();
}

} // namespace IRTest

#endif
