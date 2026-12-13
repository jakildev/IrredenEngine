#include "metal_library.hpp"

#include <irreden/render/metal/metal_runtime.hpp>

#include <fstream>
#include <sstream>
#include <unordered_set>

namespace IRRender::detail {

namespace {

struct MetalSourceResult {
    std::string source_;
    std::string message_;
};

MetalSourceResult resolveMetalSource(
    const std::filesystem::path &filepath, std::unordered_set<std::string> &visited
) {
    std::error_code canonicalError;
    const std::filesystem::path canonical =
        std::filesystem::weakly_canonical(filepath, canonicalError);
    if (canonicalError) {
        return {{}, "cannot resolve '" + filepath.string() + "': " + canonicalError.message()};
    }
    if (!visited.insert(canonical.string()).second) {
        return {};
    }

    std::ifstream input(filepath);
    if (!input) {
        return {{}, "cannot read '" + filepath.string() + "'"};
    }

    std::string output;
    std::string line;
    while (std::getline(input, line)) {
        const auto includePath = metalShaderIncludePath(filepath, line);
        if (!includePath.has_value()) {
            output += line + '\n';
            continue;
        }

        MetalSourceResult included = resolveMetalSource(*includePath, visited);
        if (!included.message_.empty()) {
            return included;
        }
        output += included.source_;
    }
    if (input.bad()) {
        return {{}, "cannot read '" + filepath.string() + "'"};
    }
    return {std::move(output), {}};
}

} // namespace

std::optional<std::filesystem::path>
metalShaderIncludePath(const std::filesystem::path &includingFile, std::string_view line) {
    const std::size_t first = line.find_first_not_of(" \t");
    if (first == std::string_view::npos || !line.substr(first).starts_with("#include")) {
        return std::nullopt;
    }

    std::size_t cursor = first + std::string_view("#include").size();
    while (cursor < line.size() && (line[cursor] == ' ' || line[cursor] == '\t')) {
        ++cursor;
    }
    if (cursor >= line.size() || line[cursor] != '"') {
        return std::nullopt;
    }

    const std::size_t closeQuote = line.find('"', cursor + 1);
    if (closeQuote == std::string_view::npos) {
        return std::nullopt;
    }
    return includingFile.parent_path() /
           std::string(line.substr(cursor + 1, closeQuote - cursor - 1));
}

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

    std::unordered_set<std::string> visited;
    MetalSourceResult source = resolveMetalSource(filepath, visited);
    if (!source.message_.empty()) {
        return {nullptr, std::move(source.message_)};
    }

    NS::Error *error = nullptr;
    NS::String *nsSource = NS::String::string(source.source_.c_str(), NS::UTF8StringEncoding);
    MTL::Library *library = metalDevice()->newLibrary(nsSource, nullptr, &error);
    if (library != nullptr) {
        return {library, {}};
    }

    const char *description = error != nullptr && error->localizedDescription() != nullptr
                                  ? error->localizedDescription()->utf8String()
                                  : "<unknown Metal compiler error>";
    return {nullptr, description};
}

} // namespace IRRender::detail
