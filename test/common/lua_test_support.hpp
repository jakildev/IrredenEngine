#ifndef LUA_TEST_SUPPORT_H
#define LUA_TEST_SUPPORT_H

#include <gtest/gtest.h>

#include <irreden/script/lua_script.hpp>

#include <filesystem>
#include <random>
#include <string>
#include <string_view>
#include <system_error>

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

inline std::filesystem::path makeUniqueTempDirectory(std::string_view name) {
    namespace fs = std::filesystem;
    for (;;) {
        const fs::path directory = fs::path(testing::TempDir()) /
                                   (std::string(name) + "_" + std::to_string(std::random_device{}()));
        std::error_code error;
        if (fs::create_directory(directory, error)) {
            return fs::weakly_canonical(directory);
        }
        if (error && error != std::errc::file_exists) {
            throw fs::filesystem_error("Failed to create test fixture directory", directory, error);
        }
    }
}

} // namespace IRTest

#endif
