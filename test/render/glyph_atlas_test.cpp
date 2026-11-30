#include <gtest/gtest.h>

#include <irreden/render/glyph_atlas.hpp>

#include <vector>

namespace {

bool overlaps(const IRRender::GlyphAtlasRegion &a, const IRRender::GlyphAtlasRegion &b) {
    if (a.page_ != b.page_) {
        return false;
    }
    return a.x_ < b.x_ + b.width_ && b.x_ < a.x_ + a.width_ && a.y_ < b.y_ + b.height_ &&
           b.y_ < a.y_ + a.height_;
}

TEST(GlyphAtlas, InsertedRegionsNeverOverlap) {
    IRRender::GlyphAtlas atlas;
    std::vector<IRRender::GlyphAtlasRegion> regions;
    regions.reserve(2000);
    for (std::uint32_t index = 0; index < 2000; ++index) {
        regions.push_back(atlas.insert(
            {index / 128, static_cast<char32_t>(index)},
            3 + static_cast<int>(index % 17),
            4 + static_cast<int>((index * 7) % 19)
        ));
    }
    for (std::size_t first = 0; first < regions.size(); ++first) {
        for (std::size_t second = first + 1; second < regions.size(); ++second) {
            EXPECT_FALSE(overlaps(regions[first], regions[second]));
        }
    }
}

TEST(GlyphAtlas, FullPageAddsPage) {
    IRRender::GlyphAtlas atlas(32);
    for (std::uint32_t index = 0; index < 10; ++index) {
        atlas.insert({0, static_cast<char32_t>(index)}, 9, 9);
    }
    EXPECT_EQ(atlas.pageCount(), 2u);
}

TEST(GlyphAtlas, ExistingKeyIsWriteOnce) {
    IRRender::GlyphAtlas atlas(32);
    const auto first = atlas.insert({2, U'A'}, 7, 8);
    const auto second = atlas.insert({2, U'A'}, 2, 2);
    EXPECT_EQ(first.page_, second.page_);
    EXPECT_EQ(first.x_, second.x_);
    EXPECT_EQ(first.y_, second.y_);
    EXPECT_EQ(second.width_, 7);
    EXPECT_EQ(second.height_, 8);
}

} // namespace
