#ifndef METAL_LIBRARY_H
#define METAL_LIBRARY_H

#include <irreden/render/metal/metal_types.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace IRRender::detail {

struct MetalLibraryCompileResult {
    MTL::Library *library_ = nullptr;
    std::string message_;
};

std::optional<std::filesystem::path>
metalShaderIncludePath(const std::filesystem::path &includingFile, std::string_view line);

// Subdirectory of the Metal shader directory holding the build's generated
// programs (engine/render/src/shaders/generated_metal.json). Staging replaces
// it whole, so a file in it is always a current manifest program.
inline constexpr std::string_view kGeneratedMetalShaderDirectory = "generated";

// The file to compile for the program whose hand-written path is
// `handWrittenPath`: its generated sibling when the build staged one, else the
// path itself. The pipeline loader and IRMetalShaderCompile both resolve
// through this, so they cannot disagree on which text a program is.
std::filesystem::path preferredMetalShaderPath(const std::filesystem::path &handWrittenPath);

MetalLibraryCompileResult compileMetalLibrary(const std::filesystem::path &filepath);

} // namespace IRRender::detail

#endif /* METAL_LIBRARY_H */
