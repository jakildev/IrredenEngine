#include "metal_library.hpp"

#include <irreden/ir_args.hpp>
#include <irreden/render/metal/metal_runtime.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

std::string canonicalPath(const std::filesystem::path &path) {
    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, error);
    return error ? path.lexically_normal().string() : canonical.string();
}

std::vector<std::filesystem::path>
selectTopLevelPrograms(const std::filesystem::path &shaderDir, std::string &message) {
    std::error_code directoryError;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(shaderDir, directoryError), end;
         !directoryError && it != end;
         it.increment(directoryError)) {
        if (it->is_regular_file() && it->path().extension() == ".metal") {
            files.push_back(it->path());
        }
    }
    if (directoryError) {
        message = "cannot read shader directory '" + shaderDir.string() +
                  "': " + directoryError.message();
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

    std::vector<std::filesystem::path> programs;
    for (const std::filesystem::path &path : files) {
        if (!included.contains(canonicalPath(path))) {
            programs.push_back(path);
        }
    }
    std::ranges::sort(programs);
    return programs;
}

} // namespace

int main(int argc, char **argv) {
    IRArgs::Parser args(
        "Compile every top-level Metal shader program through the runtime loader.",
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
    const std::vector<std::filesystem::path> programs =
        selectTopLevelPrograms(shaderDir, selectionError);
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
    for (const std::filesystem::path &program : programs) {
        IRRender::detail::MetalLibraryCompileResult result =
            IRRender::detail::compileMetalLibrary(program);
        if (result.library_ == nullptr) {
            std::cout << "FAIL " << program.filename().string() << ": " << result.message_ << '\n';
            continue;
        }
        ++passed;
        std::cout << "OK " << program.filename().string() << '\n';
        result.library_->release();
    }
    std::cout << "Metal shader compile: " << passed << '/' << programs.size() << '\n';

    IRRender::setMetalBootstrapDevice(nullptr);
    device->release();
    pool->drain();
    return passed == programs.size() ? 0 : 1;
}
