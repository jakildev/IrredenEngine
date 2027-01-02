#ifndef IR_TEST_LUA_CODEGEN_RUN_H
#define IR_TEST_LUA_CODEGEN_RUN_H

// PURPOSE: Runs the build-time Lua codegen tool on an inline source in a
//   scratch directory, for tests that assert on its diagnostics or output.

#include "test_paths.hpp"

#include "common/scoped_temp_dir.hpp"

#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

// MSVC names the POSIX pipe-spawn helpers with a leading underscore.
#ifdef _WIN32
#define ir_popen _popen
#define ir_pclose _pclose
#else
#define ir_popen popen
#define ir_pclose pclose
#endif

namespace IRTest {

struct CodegenRunResult {
    int status_;
    std::string output_;
    std::filesystem::path outputPath_;
    std::unique_ptr<ScopedTempDir> dir_;
};

/// Writes @p source to `<stem>.lua` and runs the tool on it with `--out
/// <stem>.hpp`. The directory lives as long as the result.
inline CodegenRunResult runCodegenSource(const std::string &stem, const std::string &source) {
    auto dir = std::make_unique<ScopedTempDir>("lua-codegen");
    const std::filesystem::path sourcePath = dir->write(stem + ".lua", source);
    const std::filesystem::path outputPath = *dir / (stem + ".hpp");
    const std::string command = std::string{IR_LUA_CODEGEN_BINARY} + " --out " +
                                outputPath.string() + " " + sourcePath.string() + " 2>&1";
    FILE *pipe = ir_popen(command.c_str(), "r");
    if (pipe == nullptr) {
        return {-1, "failed to spawn ir_lua_codegen", outputPath, std::move(dir)};
    }
    std::string output;
    char buffer[256];
    while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        output += buffer;
    }
    const int status = ir_pclose(pipe);
    return {status, output, outputPath, std::move(dir)};
}

} // namespace IRTest

#endif /* IR_TEST_LUA_CODEGEN_RUN_H */
