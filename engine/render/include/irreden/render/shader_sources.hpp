#ifndef SHADER_SOURCES_H
#define SHADER_SOURCES_H

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace IRRender::detail {

enum class ShaderDialect { GLSL, METAL };

std::optional<std::filesystem::path>
metalShaderIncludePath(const std::filesystem::path &includingFile, std::string_view line);

// Raw text is shared across startup. Each expansion owns its own include order
// and cycle guard, including when a Metal program includes a shared GLSL file.
class ShaderSources {
  public:
    using Result = std::expected<std::string, std::string>;
    Result load(const std::filesystem::path &file, ShaderDialect dialect);
    Result expand(
        std::string_view source,
        const std::filesystem::path &baseDir,
        const std::filesystem::path &sourceFilepath = {},
        ShaderDialect dialect = ShaderDialect::GLSL
    );

  private:
    using Path = std::filesystem::path;
    std::expected<Path, std::string> canonicalPath(const Path &path);
    std::expected<std::string_view, std::string> read(const Path &canonical);
    std::unordered_map<Path, Path> m_paths;
    std::unordered_map<Path, std::string> m_sources;
};

} // namespace IRRender::detail

#endif /* SHADER_SOURCES_H */
