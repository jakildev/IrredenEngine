#ifndef TEST_SHADER_SOURCE_H
#define TEST_SHADER_SOURCE_H

#include <gtest/gtest.h>

#include "test_paths.hpp"
#include <irreden/utility/file_utils.hpp>

#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace IRTest {

// Shader source for source-level assertions. A file that cannot be opened is a
// test failure naming the path, never an empty string a negative `find()` could
// pass against, and never an abort that takes the whole test binary down.
inline std::string readShaderFile(const std::filesystem::path &path) {
    const std::optional<std::string> contents = IRUtility::readFile(path);
    if (!contents) {
        ADD_FAILURE() << "cannot open shader source " << path.string();
        return {};
    }
    return *contents;
}

// `relative` is resolved under IR_TEST_RENDER_SHADER_DIR (the render shader
// directory, with the Metal twins under `metal/`).
inline std::string readRenderShader(const std::string &relative) {
    return readShaderFile(std::filesystem::path{IR_TEST_RENDER_SHADER_DIR} / relative);
}

// The shader with every `#include "…"` expanded once, as both backends'
// loaders do.
inline std::string
resolveShaderIncludes(const std::filesystem::path &path, std::set<std::string> &visited) {
    const std::string canonical = std::filesystem::weakly_canonical(path).string();
    if (!visited.insert(canonical).second) {
        return {};
    }
    std::istringstream lines(readShaderFile(path));
    std::ostringstream out;
    const std::regex include(R"re(^\s*#include\s+"([^"]+)")re");
    std::string line;
    std::smatch match;
    while (std::getline(lines, line)) {
        if (std::regex_search(line, match, include)) {
            out << resolveShaderIncludes(path.parent_path() / match[1].str(), visited) << "\n";
        } else {
            out << line << "\n";
        }
    }
    return out.str();
}

inline std::string resolveShaderIncludes(const std::filesystem::path &path) {
    std::set<std::string> visited;
    return resolveShaderIncludes(path, visited);
}

// Every needle must appear in every twin (relative to IR_TEST_RENDER_SHADER_DIR);
// each miss is its own failure naming the twin and the needle.
template <typename Needles>
void expectTwinsContain(const std::vector<std::string> &twins, const Needles &needles) {
    for (const std::string &twin : twins) {
        const std::string source = readRenderShader(twin);
        for (const std::string &needle : needles) {
            EXPECT_NE(source.find(needle), std::string::npos)
                << twin << " lacks `" << needle << "`";
        }
    }
}

} // namespace IRTest

#endif /* TEST_SHADER_SOURCE_H */
