#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/render/text.hpp>

#include "common/allocation_counter.hpp"

#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace {

const std::filesystem::path kOutlineFontRoot = IR_TEST_OUTLINE_FONT_DIR;
const std::filesystem::path kBitmapFontRoot = IR_TEST_FONT_DATA_DIR;

class FontFallback : public testing::Test {
  protected:
    void SetUp() override {
        // ctest runs each case in its own process, in parallel, and the temp directory is shared
        // across worktrees — a fixed path would let sibling cases overwrite or delete each other's
        // manifests.
        m_directory = std::filesystem::temp_directory_path() /
                      (std::string("irreden-font-fallback-") +
                       testing::UnitTest::GetInstance()->current_test_info()->name() + "-" +
                       std::to_string(std::random_device{}()));
        std::filesystem::create_directories(m_directory);
        m_manifest = m_directory / "manifest.irfont";
        std::ofstream stream(m_manifest);
        stream << "{\n"
               << "  \"version\": 1,\n"
               << "  \"family\": \"Fallback test\",\n"
               << "  \"outline\": \"" << (kOutlineFontRoot / "ProggyClean.ttf").generic_string()
               << "\",\n"
               << "  \"fallback\": [\""
               << (kBitmapFontRoot / "irreden_mono.irfont").generic_string() << "\"]\n"
               << "}\n";
        stream.close();
        m_font = IRPrefab::Text::loadFont(m_manifest.string(), m_error);
    }

    void TearDown() override {
        std::error_code error;
        std::filesystem::remove_all(m_directory, error);
    }

    IREntity::EntityManager m_entities;
    std::filesystem::path m_directory;
    std::filesystem::path m_manifest;
    std::string m_error;
    IRRender::FontId m_font = IRRender::kInvalidFontId;
};

TEST_F(FontFallback, ResolvesFromFallback) {
    ASSERT_NE(m_font, IRRender::kInvalidFontId) << m_error;
    auto resolved = IRPrefab::Text::detail::resolveGlyph(
        IRPrefab::Text::library(),
        m_font,
        19,
        IRRender::FontWeight::REGULAR,
        U'\u2192'
    );
    ASSERT_NE(resolved.glyph_, nullptr);
    EXPECT_EQ(resolved.glyph_->codepoint_, U'\u2192');
    EXPECT_EQ(resolved.strike_->outline_, nullptr);
    EXPECT_EQ(resolved.strike_->pixelSize_, 16);
}

TEST_F(FontFallback, OutlineMissIsProbedOncePerStrike) {
    ASSERT_NE(m_font, IRRender::kInvalidFontId) << m_error;
    auto &fonts = IRPrefab::Text::library();
    IRPrefab::Text::NativeFace face;
    IRPrefab::Text::detail::appendFallbackChain(
        fonts,
        m_font,
        19,
        IRRender::FontWeight::REGULAR,
        face.chain_
    );
    ASSERT_EQ(face.chain_.size(), 2u);
    IRRender::FontStrike &primary = *face.chain_.front().strike_;
    ASSERT_NE(primary.outline_, nullptr);
    EXPECT_TRUE(primary.absentCodepoints_.empty());

    const auto first = IRPrefab::Text::detail::resolveGlyph(face, U'\u2192');
    ASSERT_NE(first.glyph_, nullptr);
    EXPECT_EQ(first.glyph_->codepoint_, U'\u2192');
    EXPECT_EQ(first.strike_->outline_, nullptr);
    EXPECT_EQ(primary.absentCodepoints_.size(), 1u);
    EXPECT_TRUE(primary.absentCodepoints_.contains(U'\u2192'));

    int fromFallback = 0;
    {
        IRTest::AllocationCounter counter;
        for (int i = 0; i < 1000; ++i) {
            const auto resolved = IRPrefab::Text::detail::resolveGlyph(face, U'\u2192');
            fromFallback += resolved.glyph_ == first.glyph_ && resolved.strike_ == first.strike_;
        }
        EXPECT_EQ(counter.allocations(), 0u);
    }
    EXPECT_EQ(fromFallback, 1000);
    EXPECT_EQ(primary.absentCodepoints_.size(), 1u);
    EXPECT_EQ(primary.glyphMap_.count(U'\u2192'), 0u);
}

TEST_F(FontFallback, MissingEverywhereIsBox) {
    ASSERT_NE(m_font, IRRender::kInvalidFontId) << m_error;
    auto resolved = IRPrefab::Text::detail::resolveGlyph(
        IRPrefab::Text::library(),
        m_font,
        16,
        IRRender::FontWeight::REGULAR,
        U'\U0010FFFF'
    );
    ASSERT_NE(resolved.glyph_, nullptr);
    EXPECT_EQ(resolved.glyph_, &resolved.strike_->missingGlyph());
    EXPECT_GT(resolved.glyph_->width_, 0);
    EXPECT_GT(resolved.glyph_->advance_, 0);
}

TEST_F(FontFallback, RejectsFallbackCycle) {
    const std::filesystem::path cycleFallback = m_directory / "cycle.irfont";
    {
        std::ofstream stream(m_manifest);
        stream << "{\n"
               << "  \"version\": 1,\n"
               << "  \"family\": \"Cycle first\",\n"
               << "  \"outline\": \"" << (kOutlineFontRoot / "ProggyClean.ttf").generic_string()
               << "\",\n"
               << "  \"fallback\": [\"" << cycleFallback.filename().string() << "\"]\n"
               << "}\n";
    }
    {
        std::ofstream stream(cycleFallback);
        stream << "{\n"
               << "  \"version\": 1,\n"
               << "  \"family\": \"Cycle second\",\n"
               << "  \"outline\": \"" << (kOutlineFontRoot / "ProggyClean.ttf").generic_string()
               << "\",\n"
               << "  \"fallback\": [\"" << m_manifest.filename().string() << "\"]\n"
               << "}\n";
    }

    IRComponents::C_FontLibrary fonts;
    std::string error;
    std::vector<std::filesystem::path> loading;
    EXPECT_EQ(
        IRPrefab::Text::detail::loadFontInternal(fonts, m_manifest, loading, error),
        IRRender::kInvalidFontId
    );
    EXPECT_NE(error.find("font fallback cycle includes"), std::string::npos);
}

TEST_F(FontFallback, RejectsMissingFallbackManifest) {
    std::ofstream stream(m_manifest);
    stream << "{\n"
           << "  \"version\": 1,\n"
           << "  \"family\": \"Missing fallback\",\n"
           << "  \"outline\": \"" << (kOutlineFontRoot / "ProggyClean.ttf").generic_string()
           << "\",\n"
           << "  \"fallback\": [\"missing-fallback.irfont\"]\n"
           << "}\n";
    stream.close();

    IRComponents::C_FontLibrary fonts;
    std::string error;
    std::vector<std::filesystem::path> loading;
    EXPECT_EQ(
        IRPrefab::Text::detail::loadFontInternal(fonts, m_manifest, loading, error),
        IRRender::kInvalidFontId
    );
    EXPECT_NE(error.find("missing-fallback.irfont"), std::string::npos);
}

} // namespace
