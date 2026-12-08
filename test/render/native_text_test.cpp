#include <gtest/gtest.h>

#include <irreden/entity/entity_manager.hpp>
#include <irreden/render/text.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace {

class NativeTextTest : public testing::Test {
  protected:
    NativeTextTest() {
        m_fonts.atlas_ = IRRender::GlyphAtlas(64, false);
        auto family = IRRender::loadFontFamily(
            std::filesystem::path(IR_TEST_FONT_DATA_DIR) / "irreden_mono.irfont"
        );
        if (!family) {
            throw std::runtime_error(family.error());
        }
        m_fonts.families_.push_back(std::move(*family));
        m_queue = &IRPrefab::Text::screenQueue();
        m_queue->nativeEnabled_ = true;
        m_queue->canvasSize_ = {640, 720};
        m_queue->texelScreenPx_ = {4.0f, 2.0f};
    }

    bool queue(std::string_view text, int size = 12, IRMath::ivec2 pos = {10, 20}) {
        return IRPrefab::Text::detail::queueNative(
            *m_queue,
            m_fonts,
            text,
            pos,
            {.font_ = 1, .sizePx_ = size},
            IRMath::IRColors::kWhite
        );
    }

    IREntity::EntityManager m_entities;
    IRComponents::C_FontLibrary m_fonts;
    IRComponents::C_ScreenTextQueue *m_queue = nullptr;
};

TEST_F(NativeTextTest, DeviceStrikeKeepsUnitScaleAcrossContentScales) {
    ASSERT_TRUE(queue("Ag", 12));
    ASSERT_EQ(m_queue->instances_.size(), 2u);
    const auto first = m_queue->instances_[0];
    EXPECT_EQ(first.origin_, IRMath::ivec2(40, 40));
    EXPECT_EQ(first.size_, IRMath::ivec2(6, 12));
    EXPECT_EQ(first.scale_, 1u);
    ASSERT_TRUE(queue("Ag", 24));
    EXPECT_EQ(m_queue->instances_[2].size_, IRMath::ivec2(12, 24));
    EXPECT_EQ(m_queue->instances_[3].origin_.x, 52);
}

TEST_F(NativeTextTest, SnapFollowsFractionalTexelMultiply) {
    m_queue->texelScreenPx_ = {2.25f, 1.125f};
    m_queue->canvasOriginPx_ = {0.25f, -0.25f};
    ASSERT_TRUE(queue("A", 12, {3, 3}));
    EXPECT_EQ(m_queue->instances_[0].origin_, IRMath::ivec2(7, 3));
}

TEST_F(NativeTextTest, CoverPrunesUnrelatedRectsAndPreservesPainterOrder) {
    IRPrefab::Text::queueCover({{10, 20}, {10, 10}});
    EXPECT_TRUE(m_queue->instances_.empty());
    ASSERT_TRUE(queue("A"));
    IRPrefab::Text::queueCover({{100, 200}, {10, 10}});
    ASSERT_EQ(m_queue->instances_.size(), 1u);
    IRPrefab::Text::queueCover({{10, 20}, {10, 10}});
    ASSERT_TRUE(queue("B"));
    ASSERT_EQ(m_queue->instances_.size(), 3u);
    EXPECT_EQ(m_queue->instances_[1].kind_, IRComponents::ScreenTextKind::COVER);
    EXPECT_EQ(m_queue->instances_[2].kind_, IRComponents::ScreenTextKind::GLYPH);
}

TEST_F(NativeTextTest, DisabledRouteAndMissingStrikeLeaveTheQueueEmpty) {
    m_queue->nativeEnabled_ = false;
    EXPECT_FALSE(queue("A"));
    m_queue->nativeEnabled_ = true;
    EXPECT_FALSE(queue("A", 13));
    EXPECT_TRUE(m_queue->instances_.empty());
}

TEST_F(NativeTextTest, Utf8AndNewlineProduceOneInstancePerGlyph) {
    ASSERT_TRUE(queue("A\n\xe2\x86\x92"));
    ASSERT_EQ(m_queue->instances_.size(), 2u);
    EXPECT_EQ(m_queue->instances_[1].origin_.y - m_queue->instances_[0].origin_.y, 12);
    const auto pages = m_fonts.atlas_.pageCount();
    m_queue->instances_.clear();
    ASSERT_TRUE(queue("A\n\xe2\x86\x92"));
    EXPECT_EQ(m_fonts.atlas_.pageCount(), pages);
}

TEST_F(NativeTextTest, ReplacedFontKeepsItsIdAndAtlasFootprint) {
    const auto &builtin = m_fonts.families_[0].strikes_;
    const auto base = std::find_if(builtin.begin(), builtin.end(), [](const auto &strike) {
        return strike.pixelSize_ == 12 && strike.weight_ == IRRender::FontWeight::REGULAR;
    });
    ASSERT_NE(base, builtin.end());
    IRRender::FontStrike edited = *base;
    m_fonts.families_.push_back({.name_ = "preview", .strikes_ = {edited}});
    const IRRender::FontId preview = static_cast<IRRender::FontId>(m_fonts.families_.size());
    const IRPrefab::Text::TextSpec spec{.font_ = preview, .sizePx_ = 12};
    const auto queuePreview = [&] {
        m_queue->instances_.clear();
        return IRPrefab::Text::detail::queueNative(
            *m_queue,
            m_fonts,
            "AB",
            {10, 20},
            spec,
            IRMath::IRColors::kWhite
        );
    };
    const auto slots = [&] {
        std::vector<std::array<int, 3>> occupied;
        for (const auto &instance : m_queue->instances_) {
            occupied.push_back(
                {instance.atlasOrigin_.x, instance.atlasOrigin_.y, static_cast<int>(instance.page_)}
            );
        }
        std::sort(occupied.begin(), occupied.end());
        return occupied;
    };
    ASSERT_TRUE(queuePreview());
    ASSERT_EQ(m_queue->instances_.size(), 2u);
    const auto firstSlots = slots();
    const auto pages = m_fonts.atlas_.pageCount();
    const std::uint32_t strikeId = IRPrefab::Text::detail::firstStrikeId(m_fonts, preview);
    const IRRender::FontGlyph *glyphA = edited.glyph(U'A');
    ASSERT_NE(glyphA, nullptr);

    for (int revision = 0; revision < 200; ++revision) {
        std::uint8_t &texel = edited.coverage_[glyphA->bitmapOffset_ + revision % 6];
        texel = texel == 0 ? 255 : 0;
        IRPrefab::Text::detail::replaceFont(
            m_fonts,
            preview,
            {.name_ = "preview", .strikes_ = {edited}}
        );
        EXPECT_EQ(m_fonts.atlas_.find({strikeId, U'A'}), nullptr);
        ASSERT_TRUE(queuePreview());
        EXPECT_EQ(slots(), firstSlots);
    }
    EXPECT_EQ(m_fonts.families_.size(), 2u);
    EXPECT_EQ(m_fonts.atlas_.pageCount(), pages);
    const IRRender::FontStrike &shown = m_fonts.families_[preview - 1].strikes_[0];
    const auto shownA = shown.bitmap(*shown.glyph(U'A'));
    const auto editedA = edited.bitmap(*glyphA);
    EXPECT_TRUE(std::equal(shownA.begin(), shownA.end(), editedA.begin(), editedA.end()));
}

TEST_F(NativeTextTest, ReplaceRejectsUnknownFontAndChangedStrikeCount) {
    IRRender::FontFamily single{.name_ = "one", .strikes_ = {m_fonts.families_[0].strikes_[0]}};
    EXPECT_THROW(IRPrefab::Text::detail::replaceFont(m_fonts, 2, single), std::runtime_error);
    EXPECT_THROW(IRPrefab::Text::detail::replaceFont(m_fonts, 1, single), std::runtime_error);
    EXPECT_EQ(m_fonts.families_[0].strikes_.size(), 8u);
}

} // namespace
