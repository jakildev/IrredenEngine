#include <irreden/render/shader_sources.hpp>

#include <fstream>
#include <unordered_set>
#include <utility>

namespace IRRender::detail {
namespace {

std::optional<std::filesystem::path>
includePath(const std::filesystem::path &dir, std::string_view line, ShaderDialect dialect) {
    const auto first = line.find_first_not_of(" \t");
    constexpr std::string_view prefix = "#include";
    if (first == line.npos || !line.substr(first).starts_with(prefix)) {
        return std::nullopt;
    }
    line.remove_prefix(first + prefix.size());
    // The Metal loader accepts tabs, several spaces or no space after the directive.
    if (dialect == ShaderDialect::METAL) {
        const auto quote = line.find_first_not_of(" \t");
        if (quote == line.npos) {
            return std::nullopt;
        }
        line.remove_prefix(quote);
    } else if (line.starts_with(' ')) {
        line.remove_prefix(1);
    } else {
        return std::nullopt;
    }
    const auto end = line.find('"', 1);
    if (!line.starts_with('"') || end == line.npos) {
        return std::nullopt;
    }
    return dir / line.substr(1, end - 1);
}

} // namespace

std::optional<std::filesystem::path>
metalShaderIncludePath(const std::filesystem::path &includingFile, std::string_view line) {
    return includePath(includingFile.parent_path(), line, ShaderDialect::METAL);
}

std::expected<std::filesystem::path, std::string> ShaderSources::canonicalPath(const Path &path) {
    if (auto it = m_paths.find(path); it != m_paths.end()) {
        return it->second;
    }
    std::error_code error;
    auto canonical = std::filesystem::weakly_canonical(path, error);
    if (error) {
        return std::unexpected("cannot resolve '" + path.string() + "': " + error.message());
    }
    m_paths.emplace(path, canonical);
    return canonical;
}

std::expected<std::string_view, std::string> ShaderSources::read(const Path &canonical) {
    if (auto it = m_sources.find(canonical); it != m_sources.end()) {
        return it->second;
    }
    // Keep text-mode line endings on Windows so the driver's cache key stays stable.
    std::ifstream input(canonical);
    std::string contents;
    std::string line;
    while (std::getline(input, line)) {
        contents.append(line);
        contents += '\n';
    }
    if (!input.is_open() || input.bad()) {
        return std::unexpected("cannot read '" + canonical.string() + "'");
    }
    return m_sources.emplace(canonical, std::move(contents)).first->second;
}

ShaderSources::Result ShaderSources::load(const Path &file, ShaderDialect dialect) {
    auto canonical = canonicalPath(file);
    if (!canonical) {
        return std::unexpected(canonical.error());
    }
    auto source = read(*canonical);
    if (!source) {
        return std::unexpected(source.error());
    }
    return expand(*source, file.parent_path(), file, dialect);
}

ShaderSources::Result ShaderSources::expand(
    std::string_view source, const Path &baseDir, const Path &sourceFilepath, ShaderDialect dialect
) {
    std::unordered_set<Path> visited;
    if (!sourceFilepath.empty()) {
        auto path = canonicalPath(sourceFilepath);
        if (!path) {
            return std::unexpected(path.error());
        }
        visited.insert(std::move(*path));
    }
    std::string result;
    const auto append = [&](auto &self,
                            std::string_view text,
                            const Path &dir) -> std::expected<void, std::string> {
        while (!text.empty()) {
            const auto end = text.find('\n');
            const auto line = text.substr(0, end);
            text.remove_prefix(end == text.npos ? text.size() : end + 1);
            const auto path = includePath(dir, line, dialect);
            if (!path) {
                result.append(line);
                result += '\n';
                continue;
            }
            auto canonical = canonicalPath(*path);
            if (!canonical) {
                return std::unexpected(canonical.error());
            }
            if (!visited.insert(*canonical).second) {
                continue;
            }
            auto file = read(*canonical);
            if (!file) {
                return std::unexpected(file.error());
            }
            auto nested = self(self, *file, path->parent_path());
            if (!nested) {
                return nested;
            }
            if (dialect == ShaderDialect::GLSL) {
                result += '\n';
            }
        }
        return {};
    };
    if (auto status = append(append, source, baseDir); !status) {
        return std::unexpected(status.error());
    }
    return result;
}

} // namespace IRRender::detail
