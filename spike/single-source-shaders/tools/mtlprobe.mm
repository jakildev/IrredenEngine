// mtlprobe: compile one top-level .metal file the way the engine's Metal loader does
// (textual #include "x" resolved against the including file, each path once), and report
// what the runtime contract needs to see.
//
//   mtlprobe <file.metal> [--runs N] [--entry <fn>]... [--dump <out.metal>]
//
// Prints the newLibrary wall time of each run (each run's source carries a distinct unused
// constant so no source-keyed cache can answer it), the library's function names, and for
// each --entry the reflected binding table (compute) or stage-input attributes (raster).
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

static std::string readFile(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        fprintf(stderr, "mtlprobe: cannot read %s\n", path.c_str());
        exit(2);
    }
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static std::string resolve(const std::string &filepath, std::unordered_set<std::string> &visited) {
    const std::string canonical = std::filesystem::weakly_canonical(filepath).string();
    if (visited.count(canonical) != 0) return {};
    visited.insert(canonical);
    const std::string source = readFile(filepath);
    const std::filesystem::path baseDir = std::filesystem::path(filepath).parent_path();
    std::string out;
    std::istringstream lines(source);
    std::string line;
    while (std::getline(lines, line)) {
        size_t c = line.find_first_not_of(" \t");
        bool handled = false;
        if (c != std::string::npos && line.compare(c, 8, "#include") == 0) {
            size_t q = line.find_first_not_of(" \t", c + 8);
            if (q != std::string::npos && line[q] == '"') {
                size_t e = line.find('"', q + 1);
                if (e != std::string::npos) {
                    const std::string name = line.substr(q + 1, e - q - 1);
                    out += "// === begin include: " + name + " ===\n";
                    out += resolve((baseDir / name).string(), visited);
                    out += "// === end include: " + name + " ===\n";
                    handled = true;
                }
            }
        }
        if (!handled) {
            out += line;
            out += '\n';
        }
    }
    return out;
}

static const char *argTypeName(MTLBindingType t) {
    switch (t) {
        case MTLBindingTypeBuffer: return "buffer";
        case MTLBindingTypeThreadgroupMemory: return "threadgroup-memory";
        case MTLBindingTypeTexture: return "texture";
        case MTLBindingTypeSampler: return "sampler";
        default: return "other";
    }
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc == 2 && std::string(argv[1]) == "--defaults") {
            // What newLibrary(source, nil) compiles with on this host: the default compile
            // options, and the language version and fast-math macro the compiler itself sees.
            id<MTLDevice> device = MTLCreateSystemDefaultDevice();
            MTLCompileOptions *defaults = [MTLCompileOptions new];
            printf("device: %s\n", device.name.UTF8String);
            printf("MTLCompileOptions defaults: languageVersion 0x%lx (%lu.%lu), mathMode %ld, "
                   "mathFloatingPointFunctions %ld, preserveInvariance %d\n",
                   (unsigned long)defaults.languageVersion, (unsigned long)(defaults.languageVersion >> 16),
                   (unsigned long)(defaults.languageVersion & 0xffff), (long)defaults.mathMode,
                   (long)defaults.mathFloatingPointFunctions, (int)defaults.preserveInvariance);
            for (int version = 100; version <= 600; version += 10) {
                std::string probe = "#if __METAL_VERSION__ != " + std::to_string(version) +
                                    "\n#error no\n#endif\n#include <metal_stdlib>\n";
                NSError *e = nil;
                if ([device newLibraryWithSource:[NSString stringWithUTF8String:probe.c_str()] options:nil error:&e] != nil) {
                    printf("nil options: __METAL_VERSION__ == %d\n", version);
                }
            }
            NSError *e = nil;
            bool fast = [device newLibraryWithSource:@"#ifndef __FAST_MATH__\n#error no\n#endif\n#include <metal_stdlib>\n"
                                             options:nil error:&e] != nil;
            printf("nil options: __FAST_MATH__ %s\n", fast ? "defined" : "not defined");
            return 0;
        }
        if (argc < 2) {
            fprintf(stderr, "usage: mtlprobe <file.metal> [--runs N] [--entry fn]... [--dump out]\n");
            return 2;
        }
        std::string file = argv[1];
        int runs = 1;
        std::vector<std::string> entries;
        std::string dump;
        for (int i = 2; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "--runs" && i + 1 < argc) runs = atoi(argv[++i]);
            else if (a == "--entry" && i + 1 < argc) entries.push_back(argv[++i]);
            else if (a == "--dump" && i + 1 < argc) dump = argv[++i];
            else { fprintf(stderr, "mtlprobe: unknown arg %s\n", a.c_str()); return 2; }
        }
        std::unordered_set<std::string> visited;
        const std::string source = resolve(file, visited);
        if (!dump.empty()) {
            std::ofstream(dump) << source;
        }
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (device == nil) { fprintf(stderr, "mtlprobe: no Metal device\n"); return 3; }
        printf("device: %s\n", device.name.UTF8String);
        printf("source: %s (%zu bytes resolved, %zu files)\n", file.c_str(), source.size(), visited.size());

        // One throwaway compile so the first timed run does not pay for starting the
        // compiler service.
        {
            NSError *e = nil;
            (void)[device newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\n"
                                               @"kernel void spike_warm(uint3 g [[thread_position_in_grid]]) {}\n"
                                       options:nil error:&e];
        }

        id<MTLLibrary> library = nil;
        std::vector<double> ms;
        for (int r = 0; r < runs; ++r) {
            std::string salted = source + "\nconstant int kSpikeProbeSalt_" + std::to_string(getpid()) + "_" +
                                 std::to_string(r) + " = " + std::to_string(r) + ";\n";
            NSString *ns = [NSString stringWithUTF8String:salted.c_str()];
            NSError *error = nil;
            const auto t0 = std::chrono::steady_clock::now();
            id<MTLLibrary> lib = [device newLibraryWithSource:ns options:nil error:&error];
            const auto t1 = std::chrono::steady_clock::now();
            if (lib == nil) {
                printf("COMPILE FAILED\n%s\n", error.localizedDescription.UTF8String);
                return 1;
            }
            if (error != nil) {
                printf("warnings:\n%s\n", error.localizedDescription.UTF8String);
            }
            ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
            library = lib;
        }
        std::vector<double> sorted = ms;
        std::sort(sorted.begin(), sorted.end());
        printf("newLibrary ms:");
        for (double v : ms) printf(" %.1f", v);
        printf("  median %.1f min %.1f max %.1f\n", sorted[sorted.size() / 2], sorted.front(), sorted.back());
        printf("functions:");
        for (NSString *n in library.functionNames) printf(" %s", n.UTF8String);
        printf("\n");

        for (const std::string &entry : entries) {
            id<MTLFunction> fn = [library newFunctionWithName:[NSString stringWithUTF8String:entry.c_str()]];
            if (fn == nil) { printf("entry %s: NOT FOUND\n", entry.c_str()); return 1; }
            if (fn.functionType == MTLFunctionTypeKernel) {
                MTLComputePipelineReflection *refl = nil;
                NSError *error = nil;
                const auto t0 = std::chrono::steady_clock::now();
                id<MTLComputePipelineState> state =
                    [device newComputePipelineStateWithFunction:fn
                                                        options:MTLPipelineOptionBindingInfo | MTLPipelineOptionBufferTypeInfo
                                                     reflection:&refl error:&error];
                const auto t1 = std::chrono::steady_clock::now();
                if (state == nil) {
                    printf("entry %s: PIPELINE FAILED %s\n", entry.c_str(), error.localizedDescription.UTF8String);
                    return 1;
                }
                printf("entry %s: kernel, pipeline %.1f ms, maxThreads %lu\n", entry.c_str(),
                       std::chrono::duration<double, std::milli>(t1 - t0).count(),
                       (unsigned long)state.maxTotalThreadsPerThreadgroup);
                std::vector<std::string> rows;
                for (id<MTLBinding> b in refl.bindings) {
                    char buf[256];
                    snprintf(buf, sizeof buf, "  %-8s %3lu  %-10s %s%s", argTypeName(b.type), (unsigned long)b.index,
                             b.access == MTLBindingAccessReadOnly ? "read" : b.access == MTLBindingAccessWriteOnly ? "write" : "readwrite",
                             b.name.UTF8String, b.used ? "" : "  (unused)");
                    rows.push_back(buf);
                }
                std::sort(rows.begin(), rows.end());
                for (const auto &r : rows) printf("%s\n", r.c_str());
            } else {
                printf("entry %s: %s\n", entry.c_str(), fn.functionType == MTLFunctionTypeVertex ? "vertex" : "fragment");
                for (MTLAttribute *a in fn.stageInputAttributes) {
                    printf("  stage_in attribute %lu %s type %lu active %d\n", (unsigned long)a.attributeIndex,
                           a.name.UTF8String, (unsigned long)a.attributeType, (int)a.active);
                }
            }
        }
    }
    return 0;
}
