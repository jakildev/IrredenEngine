// ir_glsl_to_msl: one engine GLSL stage in, the Metal source of that stage out, through
// glslang (GLSL -> SPIR-V, OpenGL client semantics) and SPIRV-Cross (SPIR-V -> MSL). The
// build runs it for every program in engine/render/src/shaders/generated_metal.json; nothing
// launches it by hand, and its output is never edited or committed.
//
// The stage is the file's prefix (c_ compute, v_ vertex, f_ fragment) and the Metal entry
// point is the file's stem, the name the Metal pipeline loader looks up.
//
// OpenGL keeps four binding namespaces (uniform block, storage block, sampler unit, image
// unit); Metal keeps two tables (buffers, textures). SPIRV-Cross keys its remap table on
// (stage, set, binding) alone, so every resource is first given a private binding number and
// then mapped: a block to the Metal buffer of the same number, a sampler unit to the texture
// of the same number, an image unit to the texture of the same number unless --image says
// otherwise.
#include <irreden/ir_args.hpp>

#include <SPIRV/GlslangToSpv.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <spirv_msl.hpp>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

// The loader calls newFunction on a library compiled with no language-version option, and
// MSL 3.1's native texture atomics would change what the image-atomic scratch contract binds.
constexpr std::uint32_t kMslMajor = 3;
constexpr std::uint32_t kMslMinor = 0;

[[noreturn]] void die(const std::string &message) {
    std::cerr << "ir_glsl_to_msl: " << message << '\n';
    std::exit(1);
}

std::string readFile(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        die("cannot read " + path.string());
    }
    std::stringstream contents;
    contents << in.rdbuf();
    return contents.str();
}

// The engine's OpenGL include rule: a line that starts with #include "name" is replaced by
// that file, resolved against the including file's directory, each canonical path once.
// `files` collects every file read, in first-read order.
std::string resolveIncludes(
    const std::filesystem::path &path,
    std::unordered_set<std::string> &visited,
    std::vector<std::string> &files
) {
    files.push_back(std::filesystem::weakly_canonical(path).string());
    std::istringstream stream(readFile(path));
    std::ostringstream result;
    std::string line;
    constexpr std::string_view kDirective = "#include \"";
    while (std::getline(stream, line)) {
        const auto start = line.find_first_not_of(" \t");
        const std::string trimmed = start == std::string::npos ? std::string{} : line.substr(start);
        if (trimmed.starts_with(kDirective)) {
            const auto closeQuote = trimmed.find('"', kDirective.size());
            if (closeQuote != std::string::npos) {
                const std::filesystem::path includePath =
                    path.parent_path() /
                    trimmed.substr(kDirective.size(), closeQuote - kDirective.size());
                const std::string canonical =
                    std::filesystem::weakly_canonical(includePath).string();
                if (visited.insert(canonical).second) {
                    result << resolveIncludes(includePath, visited, files) << "\n";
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
    std::filesystem::path in_;
    std::string out_;
    std::string depfile_;
    std::string entry_;
    std::string preamble_;
    bool flipY_ = false;
    std::map<std::uint32_t, std::uint32_t> imageTexture_;
    std::map<std::uint32_t, std::uint32_t> atomicBuffer_;
    std::map<std::uint32_t, SamplerSpec> samplers_;
};

std::vector<std::string> splitList(const std::string &list) {
    std::vector<std::string> items;
    std::istringstream stream(list);
    std::string item;
    while (std::getline(stream, item, ',')) {
        if (!item.empty()) {
            items.push_back(item);
        }
    }
    return items;
}

std::uint32_t parseIndex(const std::string &text, const std::string &argument) {
    std::size_t consumed = 0;
    unsigned long value = 0;
    try {
        value = std::stoul(text, &consumed);
    } catch (const std::exception &) {
        consumed = 0;
    }
    if (text.empty() || consumed != text.size()) {
        die("expected a non-negative integer in " + argument + ", got '" + text + "'");
    }
    return static_cast<std::uint32_t>(value);
}

std::pair<std::uint32_t, std::string>
splitUnit(const std::string &item, const std::string &argument) {
    const auto equals = item.find('=');
    if (equals == std::string::npos) {
        die("expected UNIT=VALUE in " + argument + ", got '" + item + "'");
    }
    return {parseIndex(item.substr(0, equals), argument), item.substr(equals + 1)};
}

SamplerSpec parseSampler(const std::string &value) {
    const auto colon = value.find(':');
    const std::string filter = value.substr(0, colon);
    const std::string address =
        colon == std::string::npos ? std::string{} : value.substr(colon + 1);
    if ((filter != "nearest" && filter != "linear") ||
        (address != "clamp" && address != "repeat")) {
        die("expected nearest|linear:clamp|repeat in --sampler, got '" + value + "'");
    }
    return {filter == "linear", address == "repeat"};
}

Options parse(int argc, char **argv) {
    IRArgs::Parser args(
        "ir_glsl_to_msl: translate one engine GLSL stage to Metal source.",
        IRArgs::Common::NONE
    );
    args.string("--out", "Metal file to write (stdout when empty)", "");
    args.string("--depfile", "Make-format dependency file listing every GLSL file read", "");
    args.string("--define", "Comma-separated NAME[=VALUE] preprocessor definitions", "");
    args.string("--image", "Comma-separated UNIT=TEXTURE: the Metal texture of an image unit", "");
    args.string(
        "--atomic",
        "Comma-separated UNIT=BUFFER: the Metal buffer of an image unit's atomic store",
        ""
    );
    args.string(
        "--sampler",
        "Comma-separated UNIT=FILTER:ADDRESS (nearest|linear, clamp|repeat): a constexpr sampler",
        ""
    );
    args.flag("--flip-y", "Negate clip-space y in a vertex stage");
    args.positional("glsl", "GLSL stage file (c_*.glsl, v_*.glsl or f_*.glsl)");
    args.parse(argc, argv);

    Options options;
    options.in_ = args.getPositional("glsl");
    options.out_ = args.getString("--out");
    options.depfile_ = args.getString("--depfile");
    options.entry_ = options.in_.stem().string();
    options.flipY_ = args.getFlag("--flip-y");
    for (const std::string &define : splitList(args.getString("--define"))) {
        const auto equals = define.find('=');
        options.preamble_ += "#define " +
                             (equals == std::string::npos
                                  ? define + " 1"
                                  : define.substr(0, equals) + " " + define.substr(equals + 1)) +
                             "\n";
    }
    for (const std::string &item : splitList(args.getString("--image"))) {
        const auto [unit, value] = splitUnit(item, "--image");
        options.imageTexture_[unit] = parseIndex(value, "--image");
    }
    for (const std::string &item : splitList(args.getString("--atomic"))) {
        const auto [unit, value] = splitUnit(item, "--atomic");
        options.atomicBuffer_[unit] = parseIndex(value, "--atomic");
    }
    for (const std::string &item : splitList(args.getString("--sampler"))) {
        const auto [unit, value] = splitUnit(item, "--sampler");
        options.samplers_[unit] = parseSampler(value);
    }
    return options;
}

struct Stage {
    const char *name_;
    EShLanguage language_;
    spv::ExecutionModel model_;
};

Stage stageForEntry(const std::string &entry) {
    if (entry.starts_with("c_")) {
        return {"compute", EShLangCompute, spv::ExecutionModelGLCompute};
    }
    if (entry.starts_with("v_")) {
        return {"vertex", EShLangVertex, spv::ExecutionModelVertex};
    }
    if (entry.starts_with("f_")) {
        return {"fragment", EShLangFragment, spv::ExecutionModelFragment};
    }
    die("no stage for " + entry + ".glsl: expected a c_, v_ or f_ prefix");
}

std::vector<std::uint32_t>
compileToSpirv(const Options &options, const Stage &stage, const std::string &source) {
    std::vector<std::uint32_t> spirv;
    const std::string inputName = options.in_.string();
    glslang::InitializeProcess();
    {
        glslang::TShader shader(stage.language_);
        const char *text = source.c_str();
        const char *name = inputName.c_str();
        shader.setStringsWithLengthsAndNames(&text, nullptr, &name, 1);
        shader.setPreamble(options.preamble_.c_str());
        shader.setEnvInput(glslang::EShSourceGlsl, stage.language_, glslang::EShClientOpenGL, 450);
        shader.setEnvClient(glslang::EShClientOpenGL, glslang::EShTargetOpenGL_450);
        shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
        shader.setAutoMapLocations(true);
        shader.setAutoMapBindings(true);
        const EShMessages messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgDefault);
        if (!shader.parse(GetDefaultResources(), 450, false, messages)) {
            die("glslang rejected " + inputName + "\n" + shader.getInfoLog() + "\n" +
                shader.getInfoDebugLog());
        }
        if (shader.getInfoLog()[0] != '\0') {
            std::cerr << "glslang: " << shader.getInfoLog() << '\n';
        }
        glslang::TProgram program;
        program.addShader(&shader);
        if (!program.link(messages) || !program.mapIO()) {
            die("glslang link failed for " + inputName + "\n" + program.getInfoLog());
        }
        // The SPIR-V handed to SPIRV-Cross is glslang's unoptimized output.
        glslang::SpvOptions spvOptions;
        spvOptions.disableOptimizer = true;
        glslang::GlslangToSpv(*program.getIntermediate(stage.language_), spirv, &spvOptions);
    }
    glslang::FinalizeProcess();
    return spirv;
}

struct MslResult {
    std::string msl_;
    // One "//   ..." line per resource mapping, written under the file header.
    std::string report_;
};

// SPIRV-Cross declares the image-atomic row alignment as a function constant, and a function
// that carries one cannot build a pipeline state without being specialized first. The engine's
// loader calls newFunction(name) unspecialized, so the constant is folded to its default.
bool foldImageAtomicAlignmentConstant(std::string &msl) {
    const std::string declaration =
        "constant uint spvLinearTextureAlignmentOverride [[function_constant(";
    const auto at = msl.find(declaration);
    if (at == std::string::npos) {
        return false;
    }
    msl.erase(at, msl.find('\n', at) - at + 1);
    const std::string guarded = "is_function_constant_defined(spvLinearTextureAlignmentOverride) ? "
                                "spvLinearTextureAlignmentOverride : ";
    const auto use = msl.find(guarded);
    if (use == std::string::npos) {
        throw spirv_cross::CompilerError("alignment constant use not found");
    }
    msl.erase(use, guarded.size());
    return true;
}

MslResult translateToMsl(
    const Options &options, const Stage &stage, const std::vector<std::uint32_t> &spirv
) {
    std::ostringstream report;
    spirv_cross::CompilerMSL compiler(spirv);
    spirv_cross::CompilerMSL::Options mslOptions;
    mslOptions.platform = spirv_cross::CompilerMSL::Options::macOS;
    mslOptions.set_msl_version(kMslMajor, kMslMinor);
    compiler.set_msl_options(mslOptions);
    spirv_cross::CompilerGLSL::Options common = compiler.get_common_options();
    common.vertex.flip_vert_y = options.flipY_;
    compiler.set_common_options(common);

    compiler.rename_entry_point("main", options.entry_, stage.model_);

    std::uint32_t nextPrivateBinding = 0;
    const auto map = [&](spirv_cross::ID id,
                         std::uint32_t buffer,
                         std::uint32_t texture,
                         std::uint32_t sampler) {
        const std::uint32_t privateBinding = nextPrivateBinding++;
        compiler.set_decoration(id, spv::DecorationDescriptorSet, 0);
        compiler.set_decoration(id, spv::DecorationBinding, privateBinding);
        spirv_cross::MSLResourceBinding binding;
        binding.stage = stage.model_;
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
    for (const auto &resource : resources.uniform_buffers) {
        const std::uint32_t unit = compiler.get_decoration(resource.id, spv::DecorationBinding);
        map(resource.id, unit, 0, 0);
        report << "//   uniform block " << resource.name << ": binding " << unit << " -> buffer "
               << unit << "\n";
    }
    for (const auto &resource : resources.storage_buffers) {
        const std::uint32_t unit = compiler.get_decoration(resource.id, spv::DecorationBinding);
        map(resource.id, unit, 0, 0);
        report << "//   storage block " << resource.name << ": binding " << unit << " -> buffer "
               << unit << "\n";
    }
    for (const auto &resource : resources.sampled_images) {
        const std::uint32_t unit = compiler.get_decoration(resource.id, spv::DecorationBinding);
        const std::uint32_t privateBinding = map(resource.id, 0, unit, unit);
        report << "//   sampler " << resource.name << ": unit " << unit << " -> texture " << unit;
        const auto spec = options.samplers_.find(unit);
        if (spec != options.samplers_.end()) {
            spirv_cross::MSLConstexprSampler sampler;
            const auto filter = spec->second.linear_ ? spirv_cross::MSL_SAMPLER_FILTER_LINEAR
                                                     : spirv_cross::MSL_SAMPLER_FILTER_NEAREST;
            const auto address = spec->second.repeat_
                                     ? spirv_cross::MSL_SAMPLER_ADDRESS_REPEAT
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
    for (const auto &resource : resources.storage_images) {
        const std::uint32_t unit = compiler.get_decoration(resource.id, spv::DecorationBinding);
        const auto remapped = options.imageTexture_.find(unit);
        const std::uint32_t texture =
            remapped == options.imageTexture_.end() ? unit : remapped->second;
        const auto atomic = options.atomicBuffer_.find(unit);
        const std::uint32_t buffer = atomic == options.atomicBuffer_.end() ? 0 : atomic->second;
        map(resource.id, buffer, texture, 0);
        report << "//   image " << resource.name << ": unit " << unit << " -> texture " << texture;
        if (atomic != options.atomicBuffer_.end()) {
            report << ", atomic store buffer " << buffer;
        }
        report << "\n";
    }

    std::string msl = compiler.compile();
    if (foldImageAtomicAlignmentConstant(msl)) {
        report << "//   image-atomic row alignment folded to its default (no function constant)\n";
    }
    // Both are buffers SPIRV-Cross would have the engine bind on its behalf. The engine binds
    // neither, and Metal buffer indices 0-30 are occupied, so the kernel would read whatever
    // is bound there.
    if (compiler.needs_buffer_size_buffer()) {
        die(options.entry_ + " needs a buffer-size buffer at Metal buffer index " +
            std::to_string(mslOptions.buffer_size_buffer_index) +
            ", which the engine does not bind (an unsized array's length() is the usual cause)");
    }
    if (compiler.needs_swizzle_buffer()) {
        die(options.entry_ + " needs a swizzle buffer at Metal buffer index " +
            std::to_string(mslOptions.swizzle_buffer_index) + ", which the engine does not bind");
    }
    return {std::move(msl), report.str()};
}

// Make reads a depfile path literally except for spaces and a few escapes.
std::string depfileEscape(const std::string &path) {
    std::string escaped;
    for (const char c : path) {
        if (c == ' ' || c == '#' || c == '\\') {
            escaped += '\\';
        }
        if (c == '$') {
            escaped += '$';
        }
        escaped += c;
    }
    return escaped;
}

void writeFile(const std::string &path, const std::string &contents) {
    std::ofstream out(path, std::ios::binary);
    out << contents;
    out.close();
    if (!out) {
        die("cannot write " + path);
    }
}

} // namespace

int main(int argc, char **argv) {
    const Options options = parse(argc, argv);
    const Stage stage = stageForEntry(options.entry_);

    std::unordered_set<std::string> visited;
    std::vector<std::string> files;
    const std::string source = resolveIncludes(options.in_, visited, files);
    const std::vector<std::uint32_t> spirv = compileToSpirv(options, stage, source);

    MslResult result;
    try {
        result = translateToMsl(options, stage, spirv);
    } catch (const spirv_cross::CompilerError &error) {
        die("SPIRV-Cross rejected " + options.in_.string() + ": " + error.what());
    }

    std::ostringstream header;
    header << "// Generated by ir_glsl_to_msl from " << options.in_.filename().string() << " ("
           << files.size() << " GLSL file" << (files.size() == 1 ? "" : "s")
           << "). Do not edit; change the GLSL.\n"
           << "// " << stage.name_ << " stage, entry " << options.entry_ << ", MSL " << kMslMajor
           << "." << kMslMinor << "\n"
           << result.report_;
    const std::string output = header.str() + result.msl_;
    if (options.out_.empty()) {
        std::cout << output;
    } else {
        writeFile(options.out_, output);
    }
    if (!options.depfile_.empty()) {
        if (options.out_.empty()) {
            die("--depfile needs --out");
        }
        std::string rule = depfileEscape(options.out_) + ":";
        for (const std::string &file : files) {
            rule += " \\\n  " + depfileEscape(file);
        }
        writeFile(options.depfile_, rule + "\n");
    }
    return 0;
}
