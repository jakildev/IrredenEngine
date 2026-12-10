// glsl2msl: route (c) of the single-source shader spike. One engine GLSL stage in, MSL out,
// through glslang (GLSL -> SPIR-V, OpenGL client semantics) and SPIRV-Cross (SPIR-V -> MSL).
//
//   glsl2msl --stage comp|vert|frag --in <file.glsl> --entry <metal function name>
//            [--out <file.metal>] [--define NAME[=VALUE]]... [--msl MAJOR.MINOR]
//            [--image UNIT=TEXTURE]...        Metal texture index of a GLSL image unit
//            [--atomic UNIT=BUFFER]...        Metal buffer index of an image unit's atomic store
//            [--sampler UNIT=FILTER,ADDRESS]. constexpr sampler for a GLSL sampler unit
//            [--flip-y]                       negate clip-space y in a vertex stage
//            [--spv <file.spv>]
//
// OpenGL keeps four binding namespaces (uniform block, storage block, sampler unit, image
// unit); Metal keeps two tables (buffers, textures). SPIRV-Cross keys its remap table on
// (stage, set, binding) alone, so every resource is first given a private binding number and
// then mapped: a block to the Metal buffer of the same number, a sampler unit to the texture
// of the same number, an image unit to the texture of the same number unless --image says
// otherwise.
#include <SPIRV/GlslangToSpv.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <spirv_msl.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

[[noreturn]] void die(const std::string &message) {
    std::fprintf(stderr, "glsl2msl: %s\n", message.c_str());
    std::exit(2);
}

std::string readFile(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) die("cannot read " + path.string());
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// The engine's OpenGL include rule: a line that starts with #include "name" is replaced by
// that file, resolved against the including file's directory, each canonical path once.
std::string resolveIncludes(
    const std::filesystem::path &path, std::unordered_set<std::string> &visited, int &fileCount
) {
    ++fileCount;
    std::istringstream stream(readFile(path));
    std::ostringstream result;
    std::string line;
    while (std::getline(stream, line)) {
        const auto start = line.find_first_not_of(" \t");
        const std::string trimmed = start == std::string::npos ? std::string{} : line.substr(start);
        if (trimmed.rfind("#include \"", 0) == 0) {
            const auto closeQuote = trimmed.find('"', 10);
            if (closeQuote != std::string::npos) {
                const std::filesystem::path includePath =
                    path.parent_path() / trimmed.substr(10, closeQuote - 10);
                const std::string canonical = std::filesystem::weakly_canonical(includePath).string();
                if (visited.insert(canonical).second) {
                    result << resolveIncludes(includePath, visited, fileCount) << "\n";
                }
                continue;
            }
        }
        result << line << "\n";
    }
    return result.str();
}

struct SamplerSpec {
    bool linear_ = false;
    bool repeat_ = false;
};

struct Options {
    std::string stage_;
    std::string in_;
    std::string out_;
    std::string entry_;
    std::string spvOut_;
    std::string preamble_;
    int mslMajor_ = 3;
    int mslMinor_ = 0;
    bool flipY_ = false;
    std::map<uint32_t, uint32_t> imageTexture_;
    std::map<uint32_t, uint32_t> atomicBuffer_;
    std::map<uint32_t, SamplerSpec> samplers_;
};

std::pair<uint32_t, std::string> splitUnit(const std::string &arg) {
    const auto eq = arg.find('=');
    if (eq == std::string::npos) die("expected UNIT=VALUE, got " + arg);
    return {static_cast<uint32_t>(std::stoul(arg.substr(0, eq))), arg.substr(eq + 1)};
}

Options parse(int argc, char **argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const auto next = [&]() -> std::string {
            if (i + 1 >= argc) die("missing value for " + a);
            return argv[++i];
        };
        if (a == "--stage") o.stage_ = next();
        else if (a == "--in") o.in_ = next();
        else if (a == "--out") o.out_ = next();
        else if (a == "--entry") o.entry_ = next();
        else if (a == "--spv") o.spvOut_ = next();
        else if (a == "--flip-y") o.flipY_ = true;
        else if (a == "--define") {
            std::string d = next();
            const auto eq = d.find('=');
            o.preamble_ += "#define " + (eq == std::string::npos ? d + " 1" : d.substr(0, eq) + " " + d.substr(eq + 1)) + "\n";
        } else if (a == "--msl") {
            const std::string v = next();
            const auto dot = v.find('.');
            o.mslMajor_ = std::stoi(v.substr(0, dot));
            o.mslMinor_ = dot == std::string::npos ? 0 : std::stoi(v.substr(dot + 1));
        } else if (a == "--image") {
            const auto [unit, value] = splitUnit(next());
            o.imageTexture_[unit] = static_cast<uint32_t>(std::stoul(value));
        } else if (a == "--atomic") {
            const auto [unit, value] = splitUnit(next());
            o.atomicBuffer_[unit] = static_cast<uint32_t>(std::stoul(value));
        } else if (a == "--sampler") {
            const auto [unit, value] = splitUnit(next());
            SamplerSpec spec;
            spec.linear_ = value.find("linear") != std::string::npos;
            spec.repeat_ = value.find("repeat") != std::string::npos;
            o.samplers_[unit] = spec;
        } else die("unknown argument " + a);
    }
    if (o.stage_.empty() || o.in_.empty() || o.entry_.empty()) {
        die("--stage, --in and --entry are required");
    }
    return o;
}

} // namespace

int main(int argc, char **argv) {
    const Options options = parse(argc, argv);

    EShLanguage language;
    spv::ExecutionModel model;
    if (options.stage_ == "comp") {
        language = EShLangCompute;
        model = spv::ExecutionModelGLCompute;
    } else if (options.stage_ == "vert") {
        language = EShLangVertex;
        model = spv::ExecutionModelVertex;
    } else if (options.stage_ == "frag") {
        language = EShLangFragment;
        model = spv::ExecutionModelFragment;
    } else die("unknown stage " + options.stage_);

    std::unordered_set<std::string> visited;
    int fileCount = 0;
    const std::string source = resolveIncludes(options.in_, visited, fileCount);

    glslang::InitializeProcess();
    std::vector<uint32_t> spirv;
    {
        glslang::TShader shader(language);
        const char *text = source.c_str();
        const char *name = options.in_.c_str();
        shader.setStringsWithLengthsAndNames(&text, nullptr, &name, 1);
        shader.setPreamble(options.preamble_.c_str());
        shader.setEnvInput(glslang::EShSourceGlsl, language, glslang::EShClientOpenGL, 450);
        shader.setEnvClient(glslang::EShClientOpenGL, glslang::EShTargetOpenGL_450);
        shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
        shader.setAutoMapLocations(true);
        shader.setAutoMapBindings(true);
        const EShMessages messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgDefault);
        if (!shader.parse(GetDefaultResources(), 450, false, messages)) {
            std::fprintf(stderr, "glsl2msl: glslang rejected %s\n%s\n%s\n", options.in_.c_str(),
                         shader.getInfoLog(), shader.getInfoDebugLog());
            return 1;
        }
        if (shader.getInfoLog()[0] != '\0') {
            std::fprintf(stderr, "glslang: %s\n", shader.getInfoLog());
        }
        glslang::TProgram program;
        program.addShader(&shader);
        if (!program.link(messages) || !program.mapIO()) {
            std::fprintf(stderr, "glsl2msl: glslang link failed for %s\n%s\n", options.in_.c_str(),
                         program.getInfoLog());
            return 1;
        }
        glslang::SpvOptions spvOptions;
        spvOptions.disableOptimizer = true;
        glslang::GlslangToSpv(*program.getIntermediate(language), spirv, &spvOptions);
    }
    glslang::FinalizeProcess();

    if (!options.spvOut_.empty()) {
        std::ofstream out(options.spvOut_, std::ios::binary);
        out.write(reinterpret_cast<const char *>(spirv.data()),
                  static_cast<std::streamsize>(spirv.size() * sizeof(uint32_t)));
    }

    std::string msl;
    std::ostringstream report;
    try {
        spirv_cross::CompilerMSL compiler(spirv);
        spirv_cross::CompilerMSL::Options mslOptions;
        mslOptions.platform = spirv_cross::CompilerMSL::Options::macOS;
        mslOptions.set_msl_version(static_cast<uint32_t>(options.mslMajor_),
                                   static_cast<uint32_t>(options.mslMinor_));
        compiler.set_msl_options(mslOptions);
        spirv_cross::CompilerGLSL::Options common = compiler.get_common_options();
        common.vertex.flip_vert_y = options.flipY_;
        compiler.set_common_options(common);

        compiler.rename_entry_point("main", options.entry_, model);

        uint32_t nextPrivateBinding = 0;
        const auto map = [&](spirv_cross::ID id, uint32_t buffer, uint32_t texture, uint32_t sampler) {
            const uint32_t privateBinding = nextPrivateBinding++;
            compiler.set_decoration(id, spv::DecorationDescriptorSet, 0);
            compiler.set_decoration(id, spv::DecorationBinding, privateBinding);
            spirv_cross::MSLResourceBinding binding;
            binding.stage = model;
            binding.desc_set = 0;
            binding.binding = privateBinding;
            binding.count = 1;
            binding.msl_buffer = buffer;
            binding.msl_texture = texture;
            binding.msl_sampler = sampler;
            compiler.add_msl_resource_binding(binding);
            return privateBinding;
        };

        const spirv_cross::ShaderResources resources = compiler.get_shader_resources();
        for (const auto &r : resources.uniform_buffers) {
            const uint32_t unit = compiler.get_decoration(r.id, spv::DecorationBinding);
            map(r.id, unit, 0, 0);
            report << "//   uniform block " << r.name << ": binding " << unit << " -> buffer " << unit << "\n";
        }
        for (const auto &r : resources.storage_buffers) {
            const uint32_t unit = compiler.get_decoration(r.id, spv::DecorationBinding);
            map(r.id, unit, 0, 0);
            report << "//   storage block " << r.name << ": binding " << unit << " -> buffer " << unit << "\n";
        }
        for (const auto &r : resources.sampled_images) {
            const uint32_t unit = compiler.get_decoration(r.id, spv::DecorationBinding);
            const uint32_t privateBinding = map(r.id, 0, unit, unit);
            report << "//   sampler " << r.name << ": unit " << unit << " -> texture " << unit;
            const auto spec = options.samplers_.find(unit);
            if (spec != options.samplers_.end()) {
                spirv_cross::MSLConstexprSampler sampler;
                const auto filter = spec->second.linear_ ? spirv_cross::MSL_SAMPLER_FILTER_LINEAR
                                                          : spirv_cross::MSL_SAMPLER_FILTER_NEAREST;
                const auto address = spec->second.repeat_ ? spirv_cross::MSL_SAMPLER_ADDRESS_REPEAT
                                                           : spirv_cross::MSL_SAMPLER_ADDRESS_CLAMP_TO_EDGE;
                sampler.min_filter = filter;
                sampler.mag_filter = filter;
                sampler.s_address = address;
                sampler.t_address = address;
                sampler.r_address = address;
                compiler.remap_constexpr_sampler_by_binding(0, privateBinding, sampler);
                report << ", constexpr sampler " << (spec->second.linear_ ? "linear" : "nearest") << "/"
                       << (spec->second.repeat_ ? "repeat" : "clamp_to_edge");
            } else {
                report << ", sampler state " << unit;
            }
            report << "\n";
        }
        for (const auto &r : resources.storage_images) {
            const uint32_t unit = compiler.get_decoration(r.id, spv::DecorationBinding);
            const auto remapped = options.imageTexture_.find(unit);
            const uint32_t texture = remapped == options.imageTexture_.end() ? unit : remapped->second;
            const auto atomic = options.atomicBuffer_.find(unit);
            const uint32_t buffer = atomic == options.atomicBuffer_.end() ? 0 : atomic->second;
            map(r.id, buffer, texture, 0);
            report << "//   image " << r.name << ": unit " << unit << " -> texture " << texture;
            if (atomic != options.atomicBuffer_.end()) report << ", atomic store buffer " << buffer;
            report << "\n";
        }

        msl = compiler.compile();
        // SPIRV-Cross declares the image-atomic row alignment as a function constant, and a
        // function that carries one cannot build a pipeline state without being specialized
        // first. The engine's loader calls newFunction(name) unspecialized, so the constant is
        // folded to its default here.
        {
            const std::string declaration = "constant uint spvLinearTextureAlignmentOverride [[function_constant(";
            const auto at = msl.find(declaration);
            if (at != std::string::npos) {
                msl.erase(at, msl.find('\n', at) - at + 1);
                const std::string guarded =
                    "is_function_constant_defined(spvLinearTextureAlignmentOverride) ? spvLinearTextureAlignmentOverride : ";
                const auto use = msl.find(guarded);
                if (use == std::string::npos) throw spirv_cross::CompilerError("alignment constant use not found");
                msl.erase(use, guarded.size());
                report << "//   image-atomic row alignment folded to its default (no function constant)\n";
            }
        }
        if (compiler.needs_buffer_size_buffer()) {
            report << "//   NEEDS a buffer-size buffer at index " << mslOptions.buffer_size_buffer_index << "\n";
        }
        if (compiler.needs_swizzle_buffer()) {
            report << "//   NEEDS a swizzle buffer at index " << mslOptions.swizzle_buffer_index << "\n";
        }
    } catch (const spirv_cross::CompilerError &error) {
        std::fprintf(stderr, "glsl2msl: SPIRV-Cross rejected %s: %s\n", options.in_.c_str(), error.what());
        return 1;
    }

    std::ostringstream header;
    header << "// GENERATED by spike/single-source-shaders/route_c/glsl2msl from "
           << std::filesystem::path(options.in_).filename().string() << " (" << fileCount
           << " GLSL files). Do not edit.\n"
           << "// stage " << options.stage_ << ", entry " << options.entry_ << ", MSL " << options.mslMajor_
           << "." << options.mslMinor_ << "\n"
           << report.str();
    const std::string output = header.str() + msl;
    if (options.out_.empty()) {
        std::fputs(output.c_str(), stdout);
    } else {
        std::ofstream(options.out_) << output;
    }
    std::fputs(report.str().c_str(), stderr);
    return 0;
}
