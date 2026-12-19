#include "metal_library.hpp"

#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/render/startup.hpp>

#include <chrono>
#include <cstdio>
#include <utility>

namespace IRRender::detail {

std::filesystem::path preferredMetalShaderPath(const std::filesystem::path &handWrittenPath) {
    const std::filesystem::path generated =
        handWrittenPath.parent_path() / kGeneratedMetalShaderDirectory / handWrittenPath.filename();
    std::error_code error;
    return std::filesystem::is_regular_file(generated, error) ? generated : handWrittenPath;
}

MetalLibraryCompileResult compileMetalLibrary(const std::filesystem::path &filepath) {
    if (metalDevice() == nullptr) {
        return {nullptr, "no Metal device"};
    }

    // Asset staging that copies the shader source tree alone leaves a generated
    // program with no Metal source at either location.
    std::error_code existsError;
    if (!std::filesystem::exists(filepath, existsError)) {
        return {
            nullptr,
            "no Metal source at '" + filepath.string() + "' or in '" +
                (filepath.parent_path() / kGeneratedMetalShaderDirectory).string() +
                "/', where irreden_bundle_assets stages the programs generated_metal.json names"
        };
    }

    auto *startup = Startup::active();
    if (startup) {
        startup->shader(filepath.string());
    }
    ShaderSources localSources;
    auto &sources = startup ? startup->shaderSources() : localSources;
    using Clock = std::chrono::steady_clock;
    const bool timing = startup && startup->timing();
    const auto started = timing ? Clock::now() : Clock::time_point{};
    auto source = sources.load(filepath, ShaderDialect::METAL);
    if (!source) {
        return {nullptr, std::move(source.error())};
    }
    const auto prepared = timing ? Clock::now() : Clock::time_point{};

    NS::Error *error = nullptr;
    NS::String *nsSource = NS::String::string(source->c_str(), NS::UTF8StringEncoding);
    MTL::Library *library = metalDevice()->newLibrary(nsSource, nullptr, &error);
    if (timing) {
        using Milliseconds = std::chrono::duration<double, std::milli>;
        std::fprintf(
            stderr,
            "SHADER %s %.3f %.3f\n",
            filepath.c_str(),
            Milliseconds(prepared - started).count(),
            Milliseconds(Clock::now() - started).count()
        );
    }
    if (library != nullptr) {
        return {library, {}};
    }

    const char *description = error != nullptr && error->localizedDescription() != nullptr
                                  ? error->localizedDescription()->utf8String()
                                  : "<unknown Metal compiler error>";
    return {nullptr, description};
}

} // namespace IRRender::detail
