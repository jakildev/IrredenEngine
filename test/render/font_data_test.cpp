#include <gtest/gtest.h>

#include "test_paths.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/render/font_data.hpp>
#include <irreden/render/text.hpp>

#include <array>
#include <filesystem>
#include <string>

namespace {

const std::filesystem::path kFontRoot = IR_TEST_FONT_DATA_DIR;
const std::filesystem::path kMalformedRoot = IR_TEST_MALFORMED_BDF_DIR;

TEST(FontData, LoadsBuiltinFamily) {
    const auto family = IRRender::loadFontFamily(kFontRoot / "irreden_mono.irfont");
    ASSERT_TRUE(family.has_value()) << family.error();
    ASSERT_EQ(family->strikes_.size(), 8u);
    for (const IRRender::FontStrike &strike : family->strikes_) {
        EXPECT_EQ(strike.glyphs_.size(), 106u);
    }

    const IRRender::FontStrike &strike = family->strikes_[1];
    const IRRender::FontGlyph *glyph = strike.glyph(U'A');
    ASSERT_NE(glyph, nullptr);
    const std::array<std::uint8_t, 72> expected{
        0,   0, 0, 0, 0,   0, 0,   255, 255, 255, 0,   0, 255, 0, 0, 0, 255, 0,
        255, 0, 0, 0, 255, 0, 255, 255, 255, 255, 255, 0, 255, 0, 0, 0, 255, 0,
        255, 0, 0, 0, 255, 0, 255, 0,   0,   0,   255, 0, 255, 0, 0, 0, 255, 0,
        0,   0, 0, 0, 0,   0, 0,   0,   0,   0,   0,   0, 0,   0, 0, 0, 0,   0,
    };
    const auto bitmap = strike.bitmap(*glyph);
    EXPECT_EQ(bitmap.size(), expected.size());
    EXPECT_TRUE(std::equal(bitmap.begin(), bitmap.end(), expected.begin(), expected.end()));
}

class FontDataPrefabTest : public testing::Test {
  protected:
    IREntity::EntityManager m_entityManager;
};

TEST_F(FontDataPrefabTest, LoadsAndResolvesStrikeThroughPrefabApi) {
    const std::string path = (kFontRoot / "irreden_mono.irfont").string();
    std::string error;
    const IRRender::FontId font = IRPrefab::Text::loadFont(path, error);
    ASSERT_NE(font, IRRender::kInvalidFontId) << error;
    EXPECT_EQ(IRPrefab::Text::loadFont(path, error), font);

    const IRRender::FontStrike *regular =
        IRPrefab::Text::strike(font, 12, IRRender::FontWeight::REGULAR);
    ASSERT_NE(regular, nullptr);
    EXPECT_EQ(regular->glyphs_.size(), 106u);
    EXPECT_EQ(IRPrefab::Text::strike(font, 12, IRRender::FontWeight::BOLD), nullptr);
}

TEST_F(FontDataPrefabTest, AddFontRegistersEachFamilyUnderANewId) {
    const auto strike = IRRender::loadBdf(kFontRoot / "irreden_mono_6x12.bdf");
    ASSERT_TRUE(strike.has_value()) << strike.error();
    IRRender::FontFamily family{.name_ = "edited", .strikes_ = {*strike}};

    const IRRender::FontId first = IRPrefab::Text::addFont(family);
    const IRRender::FontId second = IRPrefab::Text::addFont(family);
    ASSERT_NE(first, IRRender::kInvalidFontId);
    EXPECT_NE(second, first);

    const IRRender::FontStrike *resolved =
        IRPrefab::Text::strike(second, 12, IRRender::FontWeight::REGULAR);
    ASSERT_NE(resolved, nullptr);
    EXPECT_EQ(resolved->glyphs_.size(), strike->glyphs_.size());
}

void expectMalformed(const char *name) {
    const auto result = IRRender::loadBdf(kMalformedRoot / name);
    EXPECT_FALSE(result.has_value());
    if (!result) {
        EXPECT_FALSE(result.error().empty());
    }
}

TEST(FontData, MalformedTruncatedBitmap) {
    expectMalformed("truncated_bitmap.bdf");
}

TEST(FontData, MalformedNegativeBbx) {
    expectMalformed("negative_bbx.bdf");
}

TEST(FontData, MalformedGlyphCountOverCap) {
    expectMalformed("glyph_count_over_cap.bdf");
}

TEST(FontData, MalformedNonHexBitmap) {
    expectMalformed("non_hex_bitmap.bdf");
}

TEST(FontData, MalformedMissingEndFont) {
    expectMalformed("missing_endfont.bdf");
}

} // namespace
