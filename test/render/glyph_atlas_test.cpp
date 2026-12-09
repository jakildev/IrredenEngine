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

TEST(GlyphAtlas, EvictedStrikeIsReinsertedIntoItsOwnSlots) {
    IRRender::GlyphAtlas atlas(32);
    const auto kept = atlas.insert({1, U'A'}, 5, 5);
    const auto first = atlas.insert({2, U'A'}, 7, 8);
    const auto second = atlas.insert({2, U'B'}, 3, 4);
    for (int round = 0; round < 100; ++round) {
        atlas.evict(2);
        EXPECT_EQ(atlas.find({2, U'A'}), nullptr);
        ASSERT_NE(atlas.find({1, U'A'}), nullptr);
        const auto again = atlas.insert({2, U'A'}, 7, 8);
        const auto againSecond = atlas.insert({2, U'B'}, 3, 4);
        EXPECT_EQ(again.x_, first.x_);
        EXPECT_EQ(again.y_, first.y_);
        EXPECT_EQ(againSecond.x_, second.x_);
        EXPECT_EQ(againSecond.y_, second.y_);
        EXPECT_FALSE(overlaps(again, kept));
    }
    EXPECT_EQ(atlas.pageCount(), 1u);
}

TEST(GlyphAtlas, EvictedSlotHoldsOnlyGlyphsThatFit) {
    IRRender::GlyphAtlas atlas(32);
    const auto large = atlas.insert({1, U'A'}, 8, 8);
    atlas.evict(1);
    const auto wider = atlas.insert({1, U'B'}, 9, 8);
    EXPECT_FALSE(wider.x_ == large.x_ && wider.y_ == large.y_);
    const auto smaller = atlas.insert({1, U'C'}, 4, 6);
    EXPECT_EQ(smaller.x_, large.x_);
    EXPECT_EQ(smaller.y_, large.y_);
    EXPECT_EQ(smaller.width_, 4);
    EXPECT_EQ(smaller.height_, 6);
    atlas.evict(1);
    const auto refill = atlas.insert({1, U'D'}, 8, 8);
    EXPECT_FALSE(overlaps(refill, wider));
    EXPECT_TRUE(refill.x_ == large.x_ && refill.y_ == large.y_);
}

} // namespace
