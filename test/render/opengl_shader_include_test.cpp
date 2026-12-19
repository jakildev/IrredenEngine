#include <gtest/gtest.h>

#include <irreden/render/shader_sources.hpp>
#if defined(IR_GRAPHICS_OPENGL)
#include <irreden/render/opengl/opengl_shader.hpp>
#endif

#include <filesystem>
#include <fstream>
#include <string>

// Both include dialects are pure filesystem operations, even on a host
// without the corresponding graphics backend.
namespace {

using IRRender::detail::ShaderDialect;
using IRRender::detail::ShaderSources;

class GlslIncludeResolver : public ::testing::Test {
  protected:
    void SetUp() override {
        // Per-test directory: gtest_discover_tests registers each test with
        // CTest individually, so a shared fixture dir would race under
        // `ctest -j`.
        m_dir = std::filesystem::temp_directory_path() /
                (std::string{"ir_glsl_include_resolver_test_"} +
                 ::testing::UnitTest::GetInstance()->current_test_info()->name());
        std::filesystem::remove_all(m_dir);
        std::filesystem::create_directories(m_dir);
    }

    void TearDown() override {
        std::filesystem::remove_all(m_dir);
    }

    // Writes `contents` to `relativePath` under the fixture dir, creating any
    // intermediate directories so nested-include cases can use subdirs.
    void writeShader(const std::string &relativePath, const std::string &contents) {
        const std::filesystem::path path = m_dir / relativePath;
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file(path);
        file << contents;
    }

    std::string resolve(const std::string &source) {
#if defined(IR_GRAPHICS_OPENGL)
        return IRRender::detail::resolveShaderIncludes(source, m_dir);
#else
        return ShaderSources{}.expand(source, m_dir).value();
#endif
    }

    // Resolves a source read from a real file, passing its path so the visited
    // set is seeded with the top-level file — the shape the shader pipeline
    // uses, where the caller holds `ShaderStage::getFilepath()`.
    std::string resolveFile(const std::string &relativePath) {
        const std::filesystem::path path = m_dir / relativePath;
        return ShaderSources{}.load(path, ShaderDialect::GLSL).value();
    }

    static int countOccurrences(const std::string &haystack, const std::string &needle) {
        int count = 0;
        for (std::size_t at = haystack.find(needle); at != std::string::npos;
             at = haystack.find(needle, at + needle.size())) {
            ++count;
        }
        return count;
    }

    std::filesystem::path m_dir;
};

TEST_F(GlslIncludeResolver, SharedSourcesKeepIncludeOrderAndCyclesLocalToEachStage) {
    writeShader("a.glsl", "A\n#include \"b.glsl\"\n");
    writeShader("b.glsl", "B\n#include \"a.glsl\"\n");
    ShaderSources sources;
    const auto a = m_dir / "a.glsl";
    const auto b = m_dir / "b.glsl";
    EXPECT_EQ(sources.load(a, ShaderDialect::GLSL), "A\nB\n\n");
    EXPECT_EQ(sources.load(b, ShaderDialect::GLSL), "B\nA\n\n");
}

TEST_F(GlslIncludeResolver, SourceSnapshotIsLimitedToOneStartup) {
    ShaderSources sources;
    writeShader("shared.glsl", "original");
    EXPECT_EQ(sources.expand("#include \"shared.glsl\"", m_dir), "original\n\n");
    writeShader("shared.glsl", "updated");
    EXPECT_EQ(sources.expand("#include \"./shared.glsl\"", m_dir), "original\n\n");
    EXPECT_EQ(resolve("#include \"shared.glsl\""), "updated\n\n");
}

TEST_F(GlslIncludeResolver, MetalKeepsSystemIncludesAndExpandsSharedFragmentsOncePerLibrary) {
    writeShader("common.glsl", "shared\n#include \"./metal/a.metal\"\n");
    writeShader("metal/a.metal", "#include <metal_stdlib>\n#include\t\"../common.glsl\"\nA");
    writeShader("b.metal", "#include\"common.glsl\"\n#include \"./common.glsl\"\nB\n");
    ShaderSources sources;
    EXPECT_EQ(
        sources.load(m_dir / "metal/a.metal", ShaderDialect::METAL),
        "#include <metal_stdlib>\nshared\nA\n"
    );
    writeShader("common.glsl", "updated\n");
    EXPECT_EQ(
        sources.load(m_dir / "b.metal", ShaderDialect::METAL),
        "shared\n#include <metal_stdlib>\nA\nB\n"
    );
    EXPECT_EQ(ShaderSources{}.load(m_dir / "b.metal", ShaderDialect::METAL), "updated\nB\n");
}

TEST_F(GlslIncludeResolver, MissingMetalIncludeNamesTheFileAndCanBeRetried) {
    writeShader("root.metal", "#include \"missing.metal\"\n");
    ShaderSources sources;
    auto result = sources.load(m_dir / "root.metal", ShaderDialect::METAL);
    ASSERT_FALSE(result);
    EXPECT_NE(result.error().find("missing.metal"), std::string::npos);
    writeShader("missing.metal", "restored");
    EXPECT_EQ(sources.load(m_dir / "root.metal", ShaderDialect::METAL), "restored\n");
}

// Baseline: a source with no directives is passed through unchanged.
TEST_F(GlslIncludeResolver, PassesNonDirectiveLinesThrough) {
    const std::string resolved = resolve("#version 450 core\nvoid main() {}\n");
    EXPECT_EQ(resolved, "#version 450 core\nvoid main() {}\n");
}

// A fragment may self-include its prerequisites: the nested directive is
// expanded, not emitted verbatim. An unexpanded `#include` reaching the driver
// is a GLSL syntax error.
TEST_F(GlslIncludeResolver, ExpandsIncludeNestedInsideAnIncludedFile) {
    writeShader("prerequisite.glsl", "int prerequisiteSymbol = 1;\n");
    writeShader("fragment.glsl", "#include \"prerequisite.glsl\"\nint fragmentSymbol = 2;\n");

    const std::string resolved = resolve("#include \"fragment.glsl\"\n");

    EXPECT_EQ(countOccurrences(resolved, "int prerequisiteSymbol = 1;"), 1);
    EXPECT_EQ(countOccurrences(resolved, "int fragmentSymbol = 2;"), 1);
    EXPECT_EQ(countOccurrences(resolved, "#include"), 0) << "nested directive left unexpanded";
}

// A nested include resolves against the directory of the file that pulled it
// in, not the top-level shader dir — the resolver recurses with
// `includePath.parent_path()` as the new base.
TEST_F(GlslIncludeResolver, ResolvesNestedIncludeRelativeToItsIncluder) {
    writeShader("sub/sibling.glsl", "int siblingSymbol = 1;\n");
    writeShader("sub/entry.glsl", "#include \"sibling.glsl\"\nint entrySymbol = 2;\n");

    const std::string resolved = resolve("#include \"sub/entry.glsl\"\n");

    EXPECT_EQ(countOccurrences(resolved, "int siblingSymbol = 1;"), 1);
    EXPECT_EQ(countOccurrences(resolved, "int entrySymbol = 2;"), 1);
    EXPECT_EQ(countOccurrences(resolved, "#include"), 0);
}

// The visited set spans the whole resolve, not one branch: a header reached
// from two different branches is pasted once. GLSL has no `#pragma once`, so a
// second paste would be a redefinition error at compile time.
TEST_F(GlslIncludeResolver, PastesSharedPrerequisiteOnlyOnce) {
    writeShader("shared.glsl", "int sharedSymbol = 1;\n");
    writeShader("branch_a.glsl", "#include \"shared.glsl\"\nint branchASymbol = 2;\n");
    writeShader("branch_b.glsl", "#include \"shared.glsl\"\nint branchBSymbol = 3;\n");

    const std::string resolved =
        resolve("#include \"branch_a.glsl\"\n#include \"branch_b.glsl\"\n");

    EXPECT_EQ(countOccurrences(resolved, "int sharedSymbol = 1;"), 1)
        << "shared prerequisite pasted twice — a GLSL redefinition error";
    EXPECT_EQ(countOccurrences(resolved, "int branchASymbol = 2;"), 1);
    EXPECT_EQ(countOccurrences(resolved, "int branchBSymbol = 3;"), 1);
}

// The same visited check is the cycle guard: a mutually-recursive pair
// terminates, and each body still lands exactly once. Without it this recurses
// until the stack is exhausted.
TEST_F(GlslIncludeResolver, TerminatesOnCyclicIncludeWithoutDuplicating) {
    writeShader("cycle_a.glsl", "int cycleASymbol = 1;\n#include \"cycle_b.glsl\"\n");
    writeShader("cycle_b.glsl", "int cycleBSymbol = 2;\n#include \"cycle_a.glsl\"\n");

    const std::string resolved = resolve("#include \"cycle_a.glsl\"\n");

    EXPECT_EQ(countOccurrences(resolved, "int cycleASymbol = 1;"), 1);
    EXPECT_EQ(countOccurrences(resolved, "int cycleBSymbol = 2;"), 1);
    EXPECT_EQ(countOccurrences(resolved, "#include"), 0);
}

// A cycle the TOP-LEVEL source participates in. The sibling cycle tests
// (`TerminatesOnCyclicIncludeWithoutDuplicating`, `TerminatesOnSelfInclude`)
// reach their cycle through *included* files only, so the top-level body is
// never a re-entry candidate there; here it is. Seeding the visited set with
// the source's own path drops the re-entry — without the seed the top-level
// body is pasted a second time, a GLSL redefinition error. Metal's twin gets
// this for free by taking a filepath rather than a source string.
TEST_F(GlslIncludeResolver, TerminatesOnCycleThroughTheTopLevelSource) {
    writeShader("top.glsl", "int topSymbol = 1;\n#include \"leaf.glsl\"\n");
    writeShader("leaf.glsl", "int leafSymbol = 2;\n#include \"top.glsl\"\n");

    const std::string resolved = resolveFile("top.glsl");

    EXPECT_EQ(countOccurrences(resolved, "int topSymbol = 1;"), 1)
        << "top-level body pasted twice — a GLSL redefinition error";
    EXPECT_EQ(countOccurrences(resolved, "int leafSymbol = 2;"), 1);
    EXPECT_EQ(countOccurrences(resolved, "#include"), 0);
}

// Degenerate cycle: a file that includes itself. Same guard, one paste.
TEST_F(GlslIncludeResolver, TerminatesOnSelfInclude) {
    writeShader("self.glsl", "int selfSymbol = 1;\n#include \"self.glsl\"\n");

    const std::string resolved = resolve("#include \"self.glsl\"\n");

    EXPECT_EQ(countOccurrences(resolved, "int selfSymbol = 1;"), 1);
    EXPECT_EQ(countOccurrences(resolved, "#include"), 0);
}

// Indented directives are recognized (the resolver trims leading whitespace
// before matching), and a repeat of an already-pasted include contributes
// nothing rather than re-pasting.
TEST_F(GlslIncludeResolver, RecognizesIndentedDirectiveAndSkipsRepeats) {
    writeShader("once.glsl", "int onceSymbol = 1;\n");

    const std::string resolved = resolve("    #include \"once.glsl\"\n#include \"once.glsl\"\n");

    EXPECT_EQ(countOccurrences(resolved, "int onceSymbol = 1;"), 1);
    EXPECT_EQ(countOccurrences(resolved, "#include"), 0);
}

// A wrapper that includes A then B, where B also self-includes A, resolves
// byte-identically to the same wrapper against a B that does not
// self-include A. This is what makes it safe for a shared fragment to
// self-include its own prerequisite — every existing wrapper already
// includes that prerequisite first, so the canonical path is already in the
// visited set when the fragment's own self-include is reached, and the
// redundant directive is dropped as a no-op.
TEST_F(GlslIncludeResolver, SelfIncludedPrerequisiteIsANoOpWhenWrapperAlreadyIncludesIt) {
    writeShader("prerequisite.glsl", "int prerequisiteSymbol = 1;\n");
    writeShader("fragment_without_self_include.glsl", "int fragmentSymbol = 2;\n");
    writeShader(
        "fragment_with_self_include.glsl",
        "#include \"prerequisite.glsl\"\nint fragmentSymbol = 2;\n"
    );

    const std::string withoutSelfInclude = resolve(
        "#include \"prerequisite.glsl\"\n#include \"fragment_without_self_include.glsl\"\n"
    );
    const std::string withSelfInclude =
        resolve("#include \"prerequisite.glsl\"\n#include \"fragment_with_self_include.glsl\"\n");

    EXPECT_EQ(withSelfInclude, withoutSelfInclude);
    EXPECT_EQ(countOccurrences(withSelfInclude, "int prerequisiteSymbol = 1;"), 1);
}

} // namespace
