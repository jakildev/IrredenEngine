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

MetalLibraryCompileResult compileMetalLibrary(const std::filesystem::path &filepath);

} // namespace IRRender::detail

#endif /* METAL_LIBRARY_H */
