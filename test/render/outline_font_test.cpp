#include <gtest/gtest.h>

#include <irreden/render/font_data.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <numeric>

namespace {

const std::filesystem::path kOutlineFontRoot = IR_TEST_OUTLINE_FONT_DIR;

TEST(OutlineFont, RasterizesStrike) {
    auto outline = IRRender::loadOutlineFont(kOutlineFontRoot / "ProggyClean.ttf");
    ASSERT_TRUE(outline.has_value()) << outline.error();
    auto strike = IRRender::rasterizeOutlineStrike(*outline, 16);
    ASSERT_TRUE(strike.has_value()) << strike.error();

    const IRRender::FontGlyph *glyph = strike->glyph(U'A');
    ASSERT_NE(glyph, nullptr);
    EXPECT_GT(glyph->advance_, 0);
    const auto bitmap = strike->bitmap(*glyph);
    EXPECT_GT(std::accumulate(bitmap.begin(), bitmap.end(), std::uint64_t{0}), 0u);
}

TEST(OutlineFont, AbsentCodepointSkipsTheOutline) {
    auto outline = IRRender::loadOutlineFont(kOutlineFontRoot / "ProggyClean.ttf");
    ASSERT_TRUE(outline.has_value()) << outline.error();
    auto control = IRRender::rasterizeOutlineStrike(*outline, 16);
    ASSERT_TRUE(control.has_value()) << control.error();
    ASSERT_NE(control->glyph(U'A'), nullptr);

    auto seeded = IRRender::rasterizeOutlineStrike(*outline, 16);
    ASSERT_TRUE(seeded.has_value()) << seeded.error();
    seeded->absentCodepoints_.insert(U'A');
    EXPECT_EQ(seeded->glyph(U'A'), nullptr);
    EXPECT_EQ(seeded->glyphMap_.count(U'A'), 0u);
}

TEST(OutlineFont, TruncatedFileFails) {
    const auto outline = IRRender::loadOutlineFont(kOutlineFontRoot / "truncated.ttf");
    ASSERT_FALSE(outline.has_value());
    EXPECT_FALSE(outline.error().empty());
}

} // namespace
