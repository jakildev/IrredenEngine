#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/render/text.hpp>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

const std::filesystem::path kOutlineFontRoot = IR_TEST_OUTLINE_FONT_DIR;
const std::filesystem::path kBitmapFontRoot = IR_TEST_FONT_DATA_DIR;

class FontFallback : public testing::Test {
  protected:
    void SetUp() override {
        m_manifest = std::filesystem::temp_directory_path() / "irreden-font-fallback-test.irfont";
        std::ofstream stream(m_manifest);
        stream << "{\n"
               << "  \"version\": 1,\n"
               << "  \"family\": \"Fallback test\",\n"
               << "  \"outline\": \"" << (kOutlineFontRoot / "ProggyClean.ttf").string() << "\",\n"
               << "  \"fallback\": [\"" << (kBitmapFontRoot / "irreden_mono.irfont").string()
               << "\"]\n"
               << "}\n";
        stream.close();
        m_font = IRPrefab::Text::loadFont(m_manifest.string(), m_error);
    }

    void TearDown() override {
        std::error_code error;
        std::filesystem::remove(m_manifest, error);
    }

    IREntity::EntityManager m_entities;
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

} // namespace
