#include <irreden/ir_profile.hpp>

#include <irreden/render/ir_gl_api.hpp>
#include <irreden/render/opengl/opengl_shader.hpp>
#include <irreden/render/opengl/opengl_types.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/shader_sources.hpp>
#include <irreden/render/startup.hpp>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <utility>

namespace IRRender {

namespace detail {

namespace {
std::string requireSource(ShaderSources::Result result) {
    if (!result) {
        IRE_LOG_FATAL("{}", result.error());
        IR_ASSERT(false, "Shader source loading failed.");
        return {};
    }
    return std::move(*result);
}
} // namespace

std::string resolveShaderIncludes(
    const std::string &source,
    const std::filesystem::path &baseDir,
    const std::filesystem::path &sourceFilepath
) {
    return requireSource(ShaderSources{}.expand(source, baseDir, sourceFilepath));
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
            const std::string source =
                detail::requireSource(sources.load(path, detail::ShaderDialect::GLSL));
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
