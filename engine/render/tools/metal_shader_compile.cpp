#include "metal_library.hpp"

#include <irreden/ir_args.hpp>
#include <irreden/render/metal/metal_runtime.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace {

std::string canonicalPath(const std::filesystem::path &path) {
    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, error);
    return error ? path.lexically_normal().string() : canonical.string();
}

std::vector<std::filesystem::path>
listMetalFiles(const std::filesystem::path &directory, std::string &message) {
    std::error_code directoryError;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(directory, directoryError), end;
         !directoryError && it != end;
         it.increment(directoryError)) {
        if (it->is_regular_file() && it->path().extension() == ".metal") {
            files.push_back(it->path());
        }
    }
    if (directoryError) {
        message = "cannot read shader directory '" + directory.string() +
                  "': " + directoryError.message();
        return {};
    }
    return files;
}

struct Program {
    // Path relative to the shader directory; a generated program's starts with
    // the generated directory, which is how the output marks it.
    std::string label_;
    std::filesystem::path path_;
};

bool isBodyFragment(const std::filesystem::path &path) {
    const std::string stem = path.stem().string();
    constexpr std::string_view suffix = "_body";
    return stem.size() >= suffix.size() &&
           stem.compare(stem.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Every program the engine can load from `shaderDir`: the hand-written files
// no other file includes, joined with the generated directory's files. A name
// present in both is one program, compiled from the path the loader prefers,
// so a stale hand-written copy left in a build directory is never counted.
std::vector<Program> selectPrograms(const std::filesystem::path &shaderDir, std::string &message) {
    const std::vector<std::filesystem::path> files = listMetalFiles(shaderDir, message);
    if (!message.empty()) {
        return {};
    }

    std::unordered_set<std::string> included;
    for (const std::filesystem::path &path : files) {
        std::ifstream input(path);
        if (!input) {
            message = "cannot read '" + path.string() + "'";
            return {};
        }
        std::string line;
        while (std::getline(input, line)) {
            const auto includePath = IRRender::detail::metalShaderIncludePath(path, line);
            if (includePath.has_value()) {
                included.insert(canonicalPath(*includePath));
            }
        }
        if (input.bad()) {
            message = "cannot read '" + path.string() + "'";
            return {};
        }
    }

    std::set<std::string> names;
    for (const std::filesystem::path &path : files) {
        // A *_body.metal file is an include fragment by contract even when
        // its last hand-written wrapper has migrated to generated MSL.
        if (!isBodyFragment(path) && !included.contains(canonicalPath(path))) {
            names.insert(path.filename().string());
        }
    }
    const std::filesystem::path generatedDir =
        shaderDir / IRRender::detail::kGeneratedMetalShaderDirectory;
    if (std::filesystem::is_directory(generatedDir)) {
        for (const std::filesystem::path &path : listMetalFiles(generatedDir, message)) {
            names.insert(path.filename().string());
        }
        if (!message.empty()) {
            return {};
        }
    }

    std::vector<Program> programs;
    for (const std::string &name : names) {
        const std::filesystem::path handWritten = shaderDir / name;
        std::filesystem::path preferred = IRRender::detail::preferredMetalShaderPath(handWritten);
        programs.push_back(
            {preferred.lexically_relative(shaderDir).generic_string(), std::move(preferred)}
        );
    }
    return programs;
}

} // namespace

int main(int argc, char **argv) {
    IRArgs::Parser args(
        "Compile every Metal shader program, hand-written or generated, through the runtime "
        "loader.",
        IRArgs::Common::NONE
    );
    args.string("--shader-dir", "Metal shader directory", "shaders/metal");
    args.parse(argc, argv);

    auto *pool = NS::AutoreleasePool::alloc()->init();
    MTL::Device *device = MTL::CreateSystemDefaultDevice();
    if (device == nullptr) {
        std::cerr << "Metal shader compile: no Metal device\n";
        pool->drain();
        return 1;
    }
    IRRender::setMetalBootstrapDevice(device);

    const std::filesystem::path shaderDir(args.getString("--shader-dir"));
    std::string selectionError;
    const std::vector<Program> programs = selectPrograms(shaderDir, selectionError);
    if (!selectionError.empty()) {
        std::cerr << "Metal shader compile: " << selectionError << '\n';
        IRRender::setMetalBootstrapDevice(nullptr);
        device->release();
        pool->drain();
        return 1;
    }
    if (programs.empty()) {
        std::cerr << "Metal shader compile: no top-level programs found in " << shaderDir.string()
                  << '\n';
        IRRender::setMetalBootstrapDevice(nullptr);
        device->release();
        pool->drain();
        return 1;
    }

    std::size_t passed = 0;
    for (const Program &program : programs) {
        IRRender::detail::MetalLibraryCompileResult result =
            IRRender::detail::compileMetalLibrary(program.path_);
        if (result.library_ == nullptr) {
            std::cout << "FAIL " << program.label_ << ": " << result.message_ << '\n';
            continue;
        }
        ++passed;
        std::cout << "OK " << program.label_ << '\n';
        result.library_->release();
    }
    std::cout << "Metal shader compile: " << passed << '/' << programs.size() << '\n';

    IRRender::setMetalBootstrapDevice(nullptr);
    device->release();
    pool->drain();
    return passed == programs.size() ? 0 : 1;
}
