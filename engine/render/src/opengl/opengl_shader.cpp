#include <irreden/ir_profile.hpp>
#include <irreden/ir_utility.hpp>

#include <irreden/render/ir_gl_api.hpp>
#include <irreden/render/opengl/opengl_shader.hpp>
#include <irreden/render/opengl/opengl_types.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/startup.hpp>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <unordered_set>

namespace IRRender {

namespace detail {

const std::filesystem::path &ShaderSources::canonicalPath(const std::filesystem::path &path) {
    auto [entry, inserted] = m_paths.try_emplace(path);
    if (inserted) {
        entry->second = std::filesystem::weakly_canonical(path);
    }
    return entry->second;
}

const std::string &ShaderSources::read(const std::filesystem::path &path) {
    auto [entry, inserted] = m_sources.try_emplace(canonicalPath(path));
    if (inserted) {
        entry->second = IRUtility::readFileAsString(path.string());
    }
    return entry->second;
}

std::string ShaderSources::expand(
    const std::string &source,
    const std::filesystem::path &baseDir,
    const std::filesystem::path &sourceFilepath
) {
    std::unordered_set<std::filesystem::path> visited;
    if (!sourceFilepath.empty()) {
        visited.insert(canonicalPath(sourceFilepath));
    }
    std::string result;
    const auto append =
        [&](auto &self, std::string_view text, const std::filesystem::path &dir) -> void {
        constexpr std::string_view prefix = "#include \"";
        while (!text.empty()) {
            const auto end = text.find('\n');
            const auto line = text.substr(0, end);
            text.remove_prefix(end == text.npos ? text.size() : end + 1);
            const auto first = line.find_first_not_of(" \t");
            if (first != line.npos && line.substr(first).starts_with(prefix)) {
                const auto start = first + prefix.size();
                const auto close = line.find('"', start);
                if (close != line.npos) {
                    const auto path = dir / line.substr(start, close - start);
                    if (visited.insert(canonicalPath(path)).second) {
                        self(self, read(path), path.parent_path());
                        result += '\n';
                    }
                    continue;
                }
            }
            result.append(line);
            result += '\n';
        }
    };
    append(append, source, baseDir);
    return result;
}

std::string resolveShaderIncludes(
    const std::string &source,
    const std::filesystem::path &baseDir,
    const std::filesystem::path &sourceFilepath
) {
    return ShaderSources{}.expand(source, baseDir, sourceFilepath);
}

} // namespace detail

class OpenGLShaderPipelineImpl final : public ShaderPipelineImpl {
  public:
    explicit OpenGLShaderPipelineImpl(const std::vector<ShaderStage> &stages)
        : m_handle(ENG_API->glCreateProgram()) {
        auto *startup = detail::Startup::active();
        if (startup && !stages.empty()) {
            startup->shader(stages.back().getFilepath());
        }
        detail::ShaderSources localSources;
        auto &sources = startup ? startup->shaderSources() : localSources;
        using Clock = std::chrono::steady_clock;
        const bool timing = startup && startup->timing();
        const auto started = timing ? Clock::now() : Clock::time_point{};
        Clock::duration sourceTime{};
        std::vector<GLuint> compiledStages;
        compiledStages.reserve(stages.size());

        for (const ShaderStage &stage : stages) {
            const GLuint shader = ENG_API->glCreateShader(toGLShaderType(stage.getType()));
            const auto start = timing ? Clock::now() : Clock::time_point{};
            const std::filesystem::path path = stage.getFilepath();
            const std::string source = sources.expand(sources.read(path), path.parent_path(), path);
            if (timing) {
                sourceTime += Clock::now() - start;
            }
            const char *sourcePtr = source.c_str();
            ENG_API->glShaderSource(shader, 1, &sourcePtr, nullptr);
            ENG_API->glCompileShader(shader);

            int success = 0;
            ENG_API->glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
            if (!success) {
                GLint infoLogLength = 0;
                ENG_API->glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &infoLogLength);
                std::vector<GLchar> infoLog(infoLogLength);
                ENG_API->glGetShaderInfoLog(shader, infoLogLength, nullptr, infoLog.data());
                IRE_LOG_FATAL("{}", infoLog.data());
                IR_ASSERT(false, "Shader stage compilation failed.");
            }

            compiledStages.push_back(shader);
            ENG_API->glAttachShader(m_handle, shader);
        }

        ENG_API->glLinkProgram(m_handle);

        int success = 0;
        ENG_API->glGetProgramiv(m_handle, GL_LINK_STATUS, &success);
        if (!success) {
            GLint infoLogLength = 0;
            ENG_API->glGetProgramiv(m_handle, GL_INFO_LOG_LENGTH, &infoLogLength);
            std::vector<GLchar> infoLog(infoLogLength);
            ENG_API->glGetProgramInfoLog(m_handle, infoLogLength, nullptr, infoLog.data());
            IRE_LOG_FATAL("{}", infoLog.data());
            IR_ASSERT(false, "Shader program linking failed.");
        }

        if (timing && !stages.empty()) {
            using Milliseconds = std::chrono::duration<double, std::milli>;
            std::fprintf(
                stderr,
                "SHADER %s %.3f %.3f\n",
                stages.back().getFilepath().c_str(),
                Milliseconds(sourceTime).count(),
                Milliseconds(Clock::now() - started).count()
            );
        }
        for (GLuint shader : compiledStages) {
            ENG_API->glDetachShader(m_handle, shader);
            ENG_API->glDeleteShader(shader);
        }
    }

    ~OpenGLShaderPipelineImpl() override {
        ENG_API->glDeleteProgram(m_handle);
    }

    void use() override {
        ENG_API->glUseProgram(m_handle);
    }

    std::uint32_t getHandle() const override {
        return m_handle;
    }

  private:
    GLuint m_handle = 0;
};

std::unique_ptr<ShaderPipelineImpl>
createShaderPipelineImpl(const std::vector<ShaderStage> &stages) {
    return std::make_unique<OpenGLShaderPipelineImpl>(stages);
}

} // namespace IRRender
