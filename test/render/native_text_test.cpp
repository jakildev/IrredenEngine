#include <gtest/gtest.h>

#include <irreden/entity/entity_manager.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/widget_text_layout.hpp>

#include "common/allocation_counter.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <type_traits>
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
        IRPrefab::Text::resetScreenQueue(*m_queue, &m_fonts);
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

    IRPrefab::Text::TextSpec resolved(int size = 12) {
        return IRPrefab::Text::resolve({.font_ = 1, .sizePx_ = size}, m_queue, &m_fonts);
    }

    IRRender::FontId outlineFont() {
        auto outline = IRRender::loadOutlineFont(
            std::filesystem::path(IR_TEST_OUTLINE_FONT_DIR) / "ProggyClean.ttf"
        );
        EXPECT_TRUE(outline.has_value()) << outline.error();
        if (!outline) {
            return IRRender::kInvalidFontId;
        }
        return IRPrefab::Text::detail::addFont(
            m_fonts,
            {.name_ = "Proggy Clean", .outline_ = std::move(*outline)}
        );
    }

    IRPrefab::Text::TextSpec resolvedOutline(int size) {
        return IRPrefab::Text::resolve(
            {.font_ = outlineFont(), .sizePx_ = size},
            m_queue,
            &m_fonts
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

TEST_F(NativeTextTest, EraseRemovesWhatTheRectHoldsAndCutsWhatItCrosses) {
    using IRComponents::ScreenTextInstance;
    ASSERT_TRUE(queue("AA"));
    ASSERT_EQ(m_queue->instances_.size(), 2u);
    const ScreenTextInstance first = m_queue->instances_[0];
    const ScreenTextInstance second = m_queue->instances_[1];
    ASSERT_EQ(first.origin_, IRMath::ivec2(40, 40));
    ASSERT_EQ(first.size_, IRMath::ivec2(6, 12));

    // Elsewhere: nothing moves.
    IRPrefab::Text::eraseUnder(*m_queue, {{100, 200}, {10, 10}});
    ASSERT_EQ(m_queue->instances_.size(), 2u);
    EXPECT_EQ(m_queue->instances_[0].origin_, first.origin_);

    // Texel column 10 is target pixels 40..43: the first glyph keeps its last two columns.
    IRPrefab::Text::eraseUnder(*m_queue, {{10, 20}, {1, 10}});
    ASSERT_EQ(m_queue->instances_.size(), 2u);
    const ScreenTextInstance cut = m_queue->instances_[0];
    EXPECT_EQ(cut.origin_, IRMath::ivec2(44, 40));
    EXPECT_EQ(cut.size_, IRMath::ivec2(2, 12));
    EXPECT_EQ(cut.atlasOrigin_, first.atlasOrigin_ + IRMath::ivec2(4, 0));
    EXPECT_EQ(cut.atlasSize_, IRMath::ivec2(2, 12));
    EXPECT_EQ(m_queue->instances_[1].origin_, second.origin_);
    EXPECT_EQ(m_queue->instances_[1].size_, second.size_);

    IRPrefab::Text::eraseUnder(*m_queue, {{0, 0}, {100, 100}});
    EXPECT_TRUE(m_queue->instances_.empty());
}

TEST_F(NativeTextTest, EraseCutsACoverPastTheRunItHides) {
    ASSERT_TRUE(queue("A"));
    const auto glyph = m_queue->instances_[0];
    IRPrefab::Text::queueCover(*m_queue, {{10, 20}, {20, 20}});
    ASSERT_EQ(m_queue->instances_.size(), 2u);

    // Target pixels x 80..87, y 60..63: inside the cover, clear of the glyph.
    const IRPrefab::GuiRect hole{{80, 60}, {8, 4}};
    IRPrefab::Text::eraseUnder(*m_queue, {{20, 30}, {2, 2}});
    ASSERT_EQ(m_queue->instances_.size(), 5u);
    EXPECT_EQ(m_queue->instances_[0].origin_, glyph.origin_);
    EXPECT_EQ(m_queue->instances_[0].size_, glyph.size_);
    int coveredPixels = 0;
    for (std::size_t index = 1; index < 5; ++index) {
        const auto &piece = m_queue->instances_[index];
        EXPECT_EQ(piece.kind_, IRComponents::ScreenTextKind::COVER) << index;
        EXPECT_FALSE(IRPrefab::intersects(hole, {piece.origin_, piece.size_})) << index;
        coveredPixels += piece.size_.x * piece.size_.y;
    }
    EXPECT_EQ(coveredPixels, 80 * 40 - 8 * 4);
}

TEST_F(NativeTextTest, AnErasedInstanceIsNotADroppedOne) {
    ASSERT_TRUE(queue("AA"));
    IRPrefab::Text::eraseUnder(*m_queue, {{0, 0}, {100, 100}});
    ASSERT_TRUE(m_queue->instances_.empty());
    EXPECT_EQ(m_queue->demandInstances_, 2u);
    EXPECT_EQ(m_queue->droppedInstances_, 0u);
}

TEST_F(NativeTextTest, EraseThroughTheMiddleLeavesFourPiecesInQueueOrder) {
    using Kind = IRComponents::ScreenTextKind;
    ASSERT_TRUE(queue("A", 24));
    IRPrefab::Text::queueCover(*m_queue, {{10, 20}, {3, 12}});
    ASSERT_TRUE(queue("A", 24));
    ASSERT_EQ(m_queue->instances_.size(), 3u);
    const auto glyph = m_queue->instances_[0];
    ASSERT_EQ(glyph.size_, IRMath::ivec2(12, 24));

    // Target pixels x 44..47, y 44..51: inside the glyph on every side.
    IRPrefab::Text::eraseUnder(*m_queue, {{11, 22}, {1, 4}});
    ASSERT_EQ(m_queue->instances_.size(), 12u);
    const Kind kinds[] = {Kind::GLYPH, Kind::COVER, Kind::GLYPH};
    const IRPrefab::GuiRect pieces[] = {
        {{40, 40}, {12, 4}},
        {{40, 52}, {12, 12}},
        {{40, 44}, {4, 8}},
        {{48, 44}, {4, 8}},
    };
    for (std::size_t index = 0; index < 12; ++index) {
        const auto &instance = m_queue->instances_[index];
        EXPECT_EQ(instance.kind_, kinds[index / 4]) << index;
        EXPECT_EQ(instance.origin_, pieces[index % 4].pos_) << index;
        EXPECT_EQ(instance.size_, pieces[index % 4].size_) << index;
        if (instance.kind_ == Kind::GLYPH) {
            EXPECT_EQ(instance.atlasOrigin_, glyph.atlasOrigin_ + instance.origin_ - glyph.origin_)
                << index;
            EXPECT_EQ(instance.atlasSize_, instance.size_) << index;
        }
    }
    EXPECT_EQ(m_queue->demandInstances_, 12u);
    EXPECT_EQ(m_queue->droppedInstances_, 0u);
}

TEST_F(NativeTextTest, EraseCutsAScaledGlyphOnItsOwnGrid) {
    const IRComponents::ScreenTextInstance
        scaled{{0, 0}, {12, 24}, {5, 7}, {6, 12}, 0, IRComponents::ScreenTextKind::GLYPH, 2, 0};
    IRComponents::ScreenTextInstance pieces[4];
    // Pixels 3..4 widen to the glyph's own 2..5.
    ASSERT_EQ(IRPrefab::Text::detail::cutInstance(scaled, {{3, 0}, {2, 24}}, pieces), 2);
    EXPECT_EQ(pieces[0].origin_, IRMath::ivec2(0, 0));
    EXPECT_EQ(pieces[0].size_, IRMath::ivec2(2, 24));
    EXPECT_EQ(pieces[0].atlasOrigin_, IRMath::ivec2(5, 7));
    EXPECT_EQ(pieces[0].atlasSize_, IRMath::ivec2(1, 12));
    EXPECT_EQ(pieces[1].origin_, IRMath::ivec2(6, 0));
    EXPECT_EQ(pieces[1].size_, IRMath::ivec2(6, 24));
    EXPECT_EQ(pieces[1].atlasOrigin_, IRMath::ivec2(8, 7));
    EXPECT_EQ(pieces[1].atlasSize_, IRMath::ivec2(3, 12));
    EXPECT_EQ(IRPrefab::Text::detail::cutInstance(scaled, {{-4, -4}, {40, 40}}, pieces), 0);
}

TEST_F(NativeTextTest, EraseWithNoRoomForThePiecesDropsWhatItCrosses) {
    ASSERT_TRUE(queue("A", 12, {300, 300}));
    const std::size_t capacity = m_queue->instances_.capacity();
    const auto *storage = m_queue->instances_.data();
    ASSERT_TRUE(queue(std::string(capacity, 'A')));
    ASSERT_EQ(m_queue->instances_.size(), capacity);
    const std::size_t demand = m_queue->demandInstances_;
    ASSERT_EQ(m_queue->droppedInstances_, 1u);

    // Target pixels y 42..43 cross every glyph of the long run and leave two pieces of each.
    IRPrefab::Text::eraseUnder(*m_queue, {{0, 21}, {static_cast<int>(capacity) * 2, 1}});
    ASSERT_EQ(m_queue->instances_.size(), 1u);
    EXPECT_EQ(m_queue->instances_[0].origin_, IRMath::ivec2(1200, 600));
    EXPECT_EQ(m_queue->instances_.data(), storage);
    EXPECT_EQ(m_queue->instances_.capacity(), capacity);
    EXPECT_GT(m_queue->demandInstances_, demand);
    EXPECT_EQ(m_queue->droppedInstances_, 1u + 2u * (capacity - 1u));
    IRPrefab::Text::resetScreenQueue(*m_queue, &m_fonts);
    EXPECT_EQ(m_queue->droppedInstances_, 0u);
}

TEST_F(NativeTextTest, HideUnderCoversForAnOpaqueFillAndErasesForAnyOther) {
    ASSERT_TRUE(queue("A"));
    IRPrefab::Text::hideUnder(*m_queue, {{10, 20}, {10, 10}}, 255);
    ASSERT_EQ(m_queue->instances_.size(), 2u);
    EXPECT_EQ(m_queue->instances_[1].kind_, IRComponents::ScreenTextKind::COVER);

    // The translucent fill takes the cover with the glyph: redrawn, it would composite twice.
    IRPrefab::Text::hideUnder(*m_queue, {{10, 20}, {10, 10}}, 220);
    EXPECT_TRUE(m_queue->instances_.empty());

    ASSERT_TRUE(queue("A"));
    m_queue->nativeEnabled_ = false;
    IRPrefab::Text::hideUnder(*m_queue, {{10, 20}, {10, 10}}, 220);
    EXPECT_EQ(m_queue->instances_.size(), 1u);
}

TEST_F(NativeTextTest, DisabledRouteAndMissingStrikeLeaveTheQueueEmpty) {
    m_queue->nativeEnabled_ = false;
    EXPECT_FALSE(queue("A"));
    m_queue->nativeEnabled_ = true;
    EXPECT_FALSE(queue("A", 10));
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
        const std::uint32_t strikeId = m_fonts.families_[preview - 1].strikes_[0].atlasId_;
        std::vector<std::array<int, 3>> occupied;
        for (const auto &glyph : edited.glyphs_) {
            if (const auto *region = m_fonts.atlas_.find({strikeId, glyph.codepoint_})) {
                occupied.push_back({region->x_, region->y_, static_cast<int>(region->page_)});
            }
        }
        std::sort(occupied.begin(), occupied.end());
        return occupied;
    };
    ASSERT_TRUE(queuePreview());
    ASSERT_EQ(m_queue->instances_.size(), 2u);
    const auto firstSlots = slots();
    ASSERT_FALSE(firstSlots.empty());
    const auto pages = m_fonts.atlas_.pageCount();
    const IRRender::FontGlyph *glyphA = edited.glyph(U'A');
    ASSERT_NE(glyphA, nullptr);

    for (int revision = 0; revision < 200; ++revision) {
        std::uint8_t &texel = edited.coverage_[glyphA->bitmapOffset_ + revision % 6];
        texel = texel == 0 ? 255 : 0;
        IRPrefab::Text::resetScreenQueue(*m_queue, &m_fonts);
        IRPrefab::Text::detail::replaceFont(
            m_fonts,
            preview,
            {.name_ = "preview", .strikes_ = {edited}}
        );
        EXPECT_EQ(
            m_fonts.atlas_.find({m_fonts.families_[preview - 1].strikes_[0].atlasId_, U'A'}),
            nullptr
        );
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

TEST_F(NativeTextTest, ReplaceRejectsQueuedDirectAndFallbackReferencesUntilFrameReset) {
    const IRRender::FontFamily replacement = m_fonts.families_[0];
    ASSERT_TRUE(queue("A"));
    EXPECT_THROW(IRPrefab::Text::detail::replaceFont(m_fonts, 1, replacement), std::runtime_error);

    IRPrefab::Text::resetScreenQueue(*m_queue, &m_fonts);
    const auto primaryStrike = std::find_if(
        m_fonts.families_[0].strikes_.begin(),
        m_fonts.families_[0].strikes_.end(),
        [](const auto &strike) { return strike.pixelSize_ == 12; }
    );
    ASSERT_NE(primaryStrike, m_fonts.families_[0].strikes_.end());
    IRRender::FontStrike primary = *primaryStrike;
    primary.glyphs_.erase(
        std::remove_if(
            primary.glyphs_.begin(),
            primary.glyphs_.end(),
            [](const auto &glyph) { return glyph.codepoint_ == U'\u2192'; }
        ),
        primary.glyphs_.end()
    );
    primary.glyphMap_.clear();
    for (std::size_t i = 0; i < primary.glyphs_.size(); ++i) {
        primary.glyphMap_.emplace(primary.glyphs_[i].codepoint_, i);
    }
    const IRRender::FontId primaryId = IRPrefab::Text::detail::addFont(
        m_fonts,
        {.name_ = "primary", .strikes_ = {std::move(primary)}, .fallbackFonts_ = {1}}
    );
    ASSERT_TRUE(
        IRPrefab::Text::detail::queueNative(
            *m_queue,
            m_fonts,
            "\xe2\x86\x92",
            {10, 20},
            {.font_ = primaryId, .sizePx_ = 12},
            IRMath::IRColors::kWhite
        )
    );
    EXPECT_THROW(IRPrefab::Text::detail::replaceFont(m_fonts, 1, replacement), std::runtime_error);

    IRPrefab::Text::resetScreenQueue(*m_queue, &m_fonts);
    EXPECT_NO_THROW(IRPrefab::Text::detail::replaceFont(m_fonts, 1, replacement));
}

// A prepared face keeps only its key: it resolves in the prepass, reads as
// nothing once the queue resets or its font is replaced, and resolves again
// against the replaced strikes at the next prepass.
TEST_F(NativeTextTest, APreparedFaceResolvesEachTickAndKeepsOnlyItsKey) {
    IRPrefab::Text::prepareFace(m_fonts, 1, 16);
    IRPrefab::Text::prepareFace(m_fonts, 1, 16);
    ASSERT_EQ(m_fonts.preparedFaces_.size(), 1u);
    const IRPrefab::Text::TextSpec route = IRPrefab::Text::resolve({}, m_queue, &m_fonts);
    EXPECT_EQ(IRPrefab::Text::preparedSpec(route, 1, 16), nullptr);

    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    const IRPrefab::Text::TextSpec *spec = IRPrefab::Text::preparedSpec(route, 1, 16);
    ASSERT_NE(spec, nullptr);
    EXPECT_TRUE(IRPrefab::Text::isNative(*spec));
    EXPECT_EQ(spec->font_, 1u);
    EXPECT_EQ(spec->sizePx_, 16);
    EXPECT_EQ(spec->native_.strike_->pixelSize_, 16);
    ASSERT_EQ(spec->native_.chain_.size(), 1u);
    EXPECT_EQ(spec->native_.chain_.front().strike_, spec->native_.strike_);
    EXPECT_EQ(spec->native_.queue_, m_queue);
    EXPECT_NE(m_fonts.atlas_.find({spec->native_.strikeId_, U'A'}), nullptr);
    EXPECT_EQ(IRPrefab::Text::preparedSpec(IRPrefab::Text::TextSpec{}, 1, 16), nullptr);

    // An unprepared face is no lookup hit; the lookup uploads nothing and
    // leaves the face table alone, only requesting the face for the prepass.
    const IRRender::FontStrike *unprepared =
        IRPrefab::Text::strike(m_fonts, 1, 24, IRRender::FontWeight::REGULAR);
    ASSERT_NE(unprepared, nullptr);
    const std::uint32_t unpreparedId = unprepared->atlasId_;
    EXPECT_EQ(IRPrefab::Text::preparedSpec(route, 1, 24), nullptr);
    EXPECT_EQ(IRPrefab::Text::preparedSpec(route, 1, 24), nullptr);
    EXPECT_EQ(m_fonts.atlas_.find({unpreparedId, U'A'}), nullptr);
    EXPECT_EQ(m_fonts.preparedFaces_.size(), 1u);
    EXPECT_EQ(m_fonts.faceRequestCount_, 1u);
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    EXPECT_EQ(m_fonts.faceRequestCount_, 0u);
    EXPECT_EQ(m_fonts.preparedFaces_.size(), 2u);
    EXPECT_NE(m_fonts.atlas_.find({unpreparedId, U'A'}), nullptr);
    const IRPrefab::Text::TextSpec *pending = IRPrefab::Text::preparedSpec(route, 1, 24);
    ASSERT_NE(pending, nullptr);
    EXPECT_EQ(pending->native_.strikeId_, unpreparedId);

    // A size below every strike of the font is prepared but never draws natively.
    IRPrefab::Text::prepareFace(m_fonts, 1, 10);
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    EXPECT_EQ(IRPrefab::Text::preparedSpec(route, 1, 10), nullptr);

    IRPrefab::Text::resetScreenQueue(*m_queue, &m_fonts);
    EXPECT_EQ(IRPrefab::Text::preparedSpec(route, 1, 16), nullptr);
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    EXPECT_NE(IRPrefab::Text::preparedSpec(route, 1, 16), nullptr);

    IRRender::FontFamily same = m_fonts.families_[0];
    IRPrefab::Text::detail::replaceFont(m_fonts, 1, std::move(same));
    EXPECT_EQ(IRPrefab::Text::preparedSpec(route, 1, 16), nullptr);
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    const IRPrefab::Text::TextSpec *rebound = IRPrefab::Text::preparedSpec(route, 1, 16);
    ASSERT_NE(rebound, nullptr);
    const IRRender::FontStrike *reboundStrike = rebound->native_.strike_;
    const auto &strikes = m_fonts.families_[0].strikes_;
    EXPECT_TRUE(std::any_of(strikes.begin(), strikes.end(), [&](const auto &strike) {
        return &strike == reboundStrike;
    }));
    EXPECT_EQ(reboundStrike->pixelSize_, 16);
    EXPECT_NE(m_fonts.atlas_.find({rebound->native_.strikeId_, U'A'}), nullptr);
}

// A prepared face resolves its font's fallback chain, and replacing a fallback
// font is seen by the faces that reach it through a fallback.
TEST_F(NativeTextTest, APreparedFaceCarriesItsFallbackChainAcrossAFallbackReplace) {
    const IRRender::FontStrike *base =
        IRPrefab::Text::strike(m_fonts, 1, 12, IRRender::FontWeight::REGULAR);
    ASSERT_NE(base, nullptr);
    const IRRender::FontId primary = IRPrefab::Text::detail::addFont(
        m_fonts,
        {.name_ = "primary", .strikes_ = {*base}, .fallbackFonts_ = {1}}
    );
    IRPrefab::Text::prepareFace(m_fonts, primary, 12);
    const IRPrefab::Text::TextSpec route = IRPrefab::Text::resolve({}, m_queue, &m_fonts);
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    const IRPrefab::Text::TextSpec *spec = IRPrefab::Text::preparedSpec(route, primary, 12);
    ASSERT_NE(spec, nullptr);
    ASSERT_EQ(spec->native_.chain_.size(), 2u);
    EXPECT_EQ(spec->native_.chain_[0].strike_, &m_fonts.families_[primary - 1].strikes_[0]);
    EXPECT_EQ(spec->native_.chain_[1].strike_, base);

    IRRender::FontFamily same = m_fonts.families_[0];
    IRPrefab::Text::detail::replaceFont(m_fonts, 1, std::move(same));
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    const IRRender::FontStrike *replaced =
        IRPrefab::Text::strike(m_fonts, 1, 12, IRRender::FontWeight::REGULAR);
    spec = IRPrefab::Text::preparedSpec(route, primary, 12);
    ASSERT_NE(spec, nullptr);
    ASSERT_EQ(spec->native_.chain_.size(), 2u);
    EXPECT_EQ(spec->native_.chain_[1].strike_, replaced);
    EXPECT_NE(m_fonts.atlas_.find({spec->native_.chain_[1].strikeId_, U'A'}), nullptr);
}

// A widget whose own font is an outline family with an Irreden Mono fallback,
// under a theme drawn in another font, queues each glyph from the region of
// the strike that supplied it: Proggy Clean for ASCII, Irreden Mono's 16 px
// strike for U+2192.
TEST_F(NativeTextTest, AWidgetOutlineFontQueuesEachGlyphFromItsSupplyingStrike) {
    auto outline = IRRender::loadOutlineFont(
        std::filesystem::path(IR_TEST_OUTLINE_FONT_DIR) / "ProggyClean.ttf"
    );
    ASSERT_TRUE(outline.has_value()) << outline.error();
    const IRRender::FontId proggy = IRPrefab::Text::detail::addFont(
        m_fonts,
        {.name_ = "Proggy Clean", .fallbackFonts_ = {1}, .outline_ = std::move(*outline)}
    );
    IRComponents::C_WidgetLabel label;
    label.text_ = "A\xe2\x86\x92";
    label.font_ = {proggy, 19};
    IRPrefab::Text::prepareFace(m_fonts, proggy, 19);

    const IRPrefab::Text::TextSpec themeText =
        IRPrefab::Text::resolve({.font_ = 1, .sizePx_ = 12}, m_queue, &m_fonts);
    ASSERT_TRUE(IRPrefab::Text::isNative(themeText));
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);

    const IRPrefab::WidgetText::TextRun run =
        IRPrefab::WidgetText::label(label, IRMath::ivec2(10, 20), themeText);
    ASSERT_TRUE(IRPrefab::Text::isNative(*run.spec_));
    EXPECT_EQ(run.spec_->font_, proggy);
    EXPECT_EQ(run.spec_->sizePx_, 19);
    std::vector<IRRender::GlyphDrawCommand> lattice;
    IRPrefab::WidgetText::queue(lattice, run, m_queue->canvasSize_, IRMath::IRColors::kWhite);
    EXPECT_TRUE(lattice.empty());
    ASSERT_EQ(m_queue->instances_.size(), 2u);

    const IRRender::FontStrike *proggyStrike =
        IRPrefab::Text::strike(m_fonts, proggy, 19, IRRender::FontWeight::REGULAR);
    const IRRender::FontStrike *mono16 =
        IRPrefab::Text::strike(m_fonts, 1, 16, IRRender::FontWeight::REGULAR);
    const IRRender::FontStrike *theme12 =
        IRPrefab::Text::strike(m_fonts, 1, 12, IRRender::FontWeight::REGULAR);
    ASSERT_NE(proggyStrike, nullptr);
    ASSERT_NE(mono16, nullptr);
    ASSERT_NE(theme12, nullptr);
    EXPECT_NE(proggyStrike->outline_, nullptr);
    EXPECT_EQ(mono16->outline_, nullptr);

    const auto expectRegion = [&](const IRComponents::ScreenTextInstance &instance,
                                  std::uint32_t strikeId,
                                  char32_t codepoint) {
        const IRRender::GlyphAtlasRegion *region = m_fonts.atlas_.find({strikeId, codepoint});
        ASSERT_NE(region, nullptr);
        EXPECT_EQ(instance.atlasOrigin_, IRMath::ivec2(region->x_, region->y_));
        EXPECT_EQ(instance.atlasSize_, IRMath::ivec2(region->width_, region->height_));
        EXPECT_EQ(instance.page_, static_cast<std::uint32_t>(region->page_));
    };
    expectRegion(m_queue->instances_[0], proggyStrike->atlasId_, U'A');
    expectRegion(m_queue->instances_[1], mono16->atlasId_, U'→');

    const IRRender::GlyphAtlasRegion *themeA = m_fonts.atlas_.find({theme12->atlasId_, U'A'});
    ASSERT_NE(themeA, nullptr);
    EXPECT_FALSE(
        m_queue->instances_[0].atlasOrigin_ == IRMath::ivec2(themeA->x_, themeA->y_) &&
        m_queue->instances_[0].page_ == static_cast<std::uint32_t>(themeA->page_)
    );
}

// The per-entity lookup allocates nothing, hit or miss, and a steady prepass
// reuses the table's nodes and chain capacity.
TEST_F(NativeTextTest, APreparedLookupAndASteadyPrepassAllocateNothing) {
    const IRRender::FontStrike *base =
        IRPrefab::Text::strike(m_fonts, 1, 12, IRRender::FontWeight::REGULAR);
    ASSERT_NE(base, nullptr);
    const IRRender::FontId primary = IRPrefab::Text::detail::addFont(
        m_fonts,
        {.name_ = "primary", .strikes_ = {*base}, .fallbackFonts_ = {1}}
    );
    IRPrefab::Text::prepareFace(m_fonts, primary, 12);
    const IRPrefab::Text::TextSpec route = IRPrefab::Text::resolve({}, m_queue, &m_fonts);
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    ASSERT_NE(IRPrefab::Text::preparedSpec(route, primary, 12), nullptr);

    const IRTest::AllocationCounter counter;
    std::size_t hits = 0;
    for (int i = 0; i < 1000; ++i) {
        if (const IRPrefab::Text::TextSpec *spec =
                IRPrefab::Text::preparedSpec(route, primary, 12)) {
            hits += spec->native_.chain_.size();
        }
        EXPECT_EQ(IRPrefab::Text::preparedSpec(route, primary, 40), nullptr);
    }
    EXPECT_EQ(counter.allocations(), 0u);
    EXPECT_EQ(hits, 2000u);

    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    ASSERT_EQ(m_fonts.resolvedFaces_.size(), 2u);
    // A new frame, so the prepass rebinds the whole table.
    ++m_fonts.queueSerial_;
    const IRTest::AllocationCounter steady;
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    EXPECT_EQ(steady.allocations(), 0u);
    EXPECT_NE(IRPrefab::Text::preparedSpec(route, primary, 40), nullptr);
}

// The real widget layout path borrows a prepared fallback-chain face, and the
// theme's own chain, rather than copying either: laying out a custom-font
// label, or taking a widget spec from a native theme, allocates nothing.
TEST_F(NativeTextTest, WidgetLayoutBorrowsItsFallbackChainSpec) {
    const IRRender::FontStrike *base =
        IRPrefab::Text::strike(m_fonts, 1, 12, IRRender::FontWeight::REGULAR);
    ASSERT_NE(base, nullptr);
    const IRRender::FontId primary = IRPrefab::Text::detail::addFont(
        m_fonts,
        {.name_ = "primary", .strikes_ = {*base}, .fallbackFonts_ = {1}}
    );
    IRComponents::C_WidgetLabel label;
    label.text_ = "label";
    label.font_ = {primary, 12};
    IRPrefab::Text::prepareFace(m_fonts, primary, 12);
    const IRPrefab::Text::TextSpec themeText =
        IRPrefab::Text::resolve({.font_ = 1, .sizePx_ = 16}, m_queue, &m_fonts);
    const IRPrefab::Text::TextSpec chainTheme =
        IRPrefab::Text::resolve({.font_ = primary, .sizePx_ = 12}, m_queue, &m_fonts);
    ASSERT_TRUE(IRPrefab::Text::isNative(themeText));
    ASSERT_EQ(chainTheme.native_.chain_.size(), 2u);
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    const IRPrefab::Text::TextSpec *face = IRPrefab::Text::preparedSpec(themeText, primary, 12);
    ASSERT_NE(face, nullptr);
    ASSERT_EQ(face->native_.chain_.size(), 2u);

    const IRTest::AllocationCounter counter;
    std::size_t borrowed = 0;
    for (int i = 0; i < 1000; ++i) {
        const IRPrefab::WidgetText::TextRun run =
            IRPrefab::WidgetText::label(label, IRMath::ivec2(10, 20), themeText);
        borrowed += run.spec_ == face ? 1 : 0;
        borrowed +=
            &IRPrefab::Widget::detail::widgetTextSpec(chainTheme, IRRender::TextSize::LARGE) ==
                    &chainTheme
                ? 1
                : 0;
    }
    EXPECT_EQ(counter.allocations(), 0u);
    EXPECT_EQ(borrowed, 2000u);
}

// Every widget system's `beginTick` runs the prepass, but within one frame
// only the first binds the whole table; later ones bind only faces prepared
// since, and the next frame binds it all again.
TEST_F(NativeTextTest, RepeatedPrepassesInOneFrameBindTheTableOnce) {
    IRPrefab::Text::prepareFace(m_fonts, 1, 16);
    const IRPrefab::Text::TextSpec route = IRPrefab::Text::resolve({}, m_queue, &m_fonts);
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    // A rebind rewrites the route fields `bindNative` sets; mark one to see it.
    IRPrefab::Text::TextSpec &bound =
        m_fonts.resolvedFaces_.at(IRPrefab::Text::detail::faceKey(1, 16));
    bound.native_.texelPxX_ = -1.0f;
    for (int system = 0; system < 8; ++system) {
        IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    }
    EXPECT_EQ(bound.native_.texelPxX_, -1.0f);

    // A face a lookup requested mid-frame, or a builder prepared, binds at the
    // frame's next prepass without rebinding the rest.
    EXPECT_EQ(IRPrefab::Text::preparedSpec(route, 1, 24), nullptr);
    IRPrefab::Text::prepareFace(m_fonts, 1, 12);
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    const IRPrefab::Text::TextSpec *requested = IRPrefab::Text::preparedSpec(route, 1, 24);
    const IRPrefab::Text::TextSpec *built = IRPrefab::Text::preparedSpec(route, 1, 12);
    ASSERT_NE(requested, nullptr);
    ASSERT_NE(built, nullptr);
    EXPECT_EQ(requested->native_.strike_->pixelSize_, 24);
    EXPECT_EQ(built->native_.strike_->pixelSize_, 12);
    EXPECT_EQ(bound.native_.texelPxX_, -1.0f);

    IRPrefab::Text::resetScreenQueue(*m_queue, &m_fonts);
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    EXPECT_EQ(bound.native_.texelPxX_, m_queue->texelScreenPx_.x);
}

// The per-entity lookup of faces nothing prepared, at any number of sizes,
// neither grows nor rehashes the face tables, uploads nothing, and notes at
// most `kMaxFaceRequests` faces for the prepass.
TEST_F(NativeTextTest, AnUnpreparedLookupNeverGrowsTheFaceTable) {
    IRPrefab::Text::prepareFace(m_fonts, 1, 16);
    const IRPrefab::Text::TextSpec route = IRPrefab::Text::resolve({}, m_queue, &m_fonts);
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    const std::size_t faces = m_fonts.preparedFaces_.size();
    const std::size_t buckets = m_fonts.preparedFaces_.bucket_count();
    const std::size_t resolvedBuckets = m_fonts.resolvedFaces_.bucket_count();
    const std::size_t atlasPages = m_fonts.atlas_.pageCount();
    const IRRender::FontStrike *unprepared =
        IRPrefab::Text::strike(m_fonts, 1, 24, IRRender::FontWeight::REGULAR);
    ASSERT_NE(unprepared, nullptr);
    const std::uint32_t unpreparedId = unprepared->atlasId_;

    for (int sizePx = 1; sizePx <= 1000; ++sizePx) {
        if (sizePx != 16) {
            EXPECT_EQ(IRPrefab::Text::preparedSpec(route, 1, sizePx), nullptr);
        }
    }
    EXPECT_EQ(m_fonts.preparedFaces_.size(), faces);
    EXPECT_EQ(m_fonts.preparedFaces_.bucket_count(), buckets);
    EXPECT_EQ(m_fonts.resolvedFaces_.size(), faces);
    EXPECT_EQ(m_fonts.resolvedFaces_.bucket_count(), resolvedBuckets);
    EXPECT_EQ(m_fonts.atlas_.pageCount(), atlasPages);
    EXPECT_EQ(m_fonts.atlas_.find({unpreparedId, U'A'}), nullptr);
    EXPECT_EQ(m_fonts.faceRequestCount_, IRComponents::kMaxFaceRequests);

    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);
    EXPECT_EQ(m_fonts.preparedFaces_.size(), faces + IRComponents::kMaxFaceRequests);
    EXPECT_EQ(m_fonts.faceRequestCount_, 0u);
}

TEST_F(NativeTextTest, ReplaceRejectsUnknownFontAndChangedStrikeCount) {
    IRRender::FontFamily single{.name_ = "one", .strikes_ = {m_fonts.families_[0].strikes_[0]}};
    EXPECT_THROW(IRPrefab::Text::detail::replaceFont(m_fonts, 2, single), std::runtime_error);
    EXPECT_THROW(IRPrefab::Text::detail::replaceFont(m_fonts, 1, single), std::runtime_error);
    EXPECT_EQ(m_fonts.families_[0].strikes_.size(), 8u);
}

TEST_F(NativeTextTest, ResolvedSpecMeasuresInContainingTexels) {
    const IRPrefab::Text::TextSpec spec = resolved();
    ASSERT_TRUE(IRPrefab::Text::isNative(spec));
    // The 12 px strike advances 6 px per glyph; a texel here is 4x2 px.
    EXPECT_EQ(IRPrefab::Text::measure("Ag", spec).size_, IRMath::ivec2(3, 6));
    EXPECT_EQ(IRPrefab::Text::measure("Ag\nA", spec).lineCount_, 2);
    EXPECT_EQ(IRPrefab::Text::lineHeight(spec), 6);
    EXPECT_EQ(IRPrefab::Text::blockHeight(3, spec), 18);
    EXPECT_EQ(IRPrefab::Text::advance(spec), 2);
    EXPECT_EQ(IRPrefab::Text::caretOffset("Ag", 0, spec), 0);
    EXPECT_EQ(IRPrefab::Text::caretOffset("Ag", 1, spec), 1);
    EXPECT_EQ(IRPrefab::Text::caretOffset("Ag", 2, spec), 3);
}

TEST_F(NativeTextTest, MeasureContainsGlyphBitmapsThatOverhangTheirAdvance) {
    // One glyph whose bitmap reaches 2 px left of the pen, 3 px past its
    // advance, 2 px above the ascent and 2 px below the descent.
    IRRender::FontStrike strike;
    strike.pixelSize_ = 10;
    strike.ascent_ = 8;
    strike.descent_ = 2;
    strike.glyphs_.push_back({U'W', 9, 14, -2, 10, 4, 0});
    strike.glyphMap_.emplace(U'W', 0);
    IRPrefab::Text::TextSpec spec{.font_ = 1, .sizePx_ = 10};
    spec.native_.strike_ = &strike;
    spec.native_.texelPxX_ = 4.0f;
    spec.native_.texelPxY_ = 2.0f;
    spec.native_.queue_ = m_queue;

    // "WW": ink spans x -2..11 and y -2..12 around a 8x10 advance box.
    const IRPrefab::Text::TextExtent extent = IRPrefab::Text::measure("WW", spec);
    EXPECT_EQ(extent.size_, IRMath::ivec2(4, 7));
    EXPECT_EQ(extent.lineCount_, 1);

    const IRMath::ivec2 pos{10, 20};
    const IRPrefab::GuiRect drawn = IRPrefab::Text::detail::containingTexels(
        *m_queue,
        IRPrefab::Text::detail::placeNative(
            "WW",
            pos,
            spec,
            IRComponents::TextAlignH::LEFT,
            IRComponents::TextAlignV::TOP,
            {}
        )
            .ink_
    );
    EXPECT_EQ(drawn.pos_, pos);
    EXPECT_EQ(drawn.size_, extent.size_);
    // The pen sits 2 px right of the run's left edge, so the caret does too.
    EXPECT_EQ(IRPrefab::Text::caretOffset("WW", 0, spec), 0);
    EXPECT_EQ(IRPrefab::Text::caretOffset("WW", 1, spec), 1);
    EXPECT_EQ(IRPrefab::Text::caretOffset("WW", 2, spec), 2);
}

TEST_F(NativeTextTest, EmptyAndNewlineOnlyRunsKeepTheirLineBoxes) {
    const IRPrefab::Text::TextSpec spec = resolved();
    ASSERT_TRUE(IRPrefab::Text::isNative(spec));
    const IRPrefab::Text::TextExtent empty = IRPrefab::Text::measure({}, spec);
    EXPECT_EQ(empty.size_, IRMath::ivec2(0, IRPrefab::Text::lineHeight(spec)));
    EXPECT_EQ(empty.lineCount_, 1);
    const IRPrefab::Text::TextExtent newline = IRPrefab::Text::measure("\n", spec);
    EXPECT_EQ(newline.size_, IRMath::ivec2(0, IRPrefab::Text::blockHeight(2, spec)));
    EXPECT_EQ(newline.lineCount_, 2);
}

TEST_F(NativeTextTest, EditCaretsAreOneNativeLineTall) {
    const IRPrefab::Widget::WidgetTheme theme;
    const int lineHeight = IRPrefab::Text::lineHeight(resolved());
    ASSERT_GT(lineHeight, 0);

    IRComponents::C_Widget field{IRComponents::WidgetKind::NUMBER_FIELD, {100, 22}};
    IRComponents::C_WidgetNumberField number;
    number.editing_ = true;
    const IRPrefab::GuiRect numberCaret =
        IRPrefab::WidgetText::numberFieldCursor(field, number, {10, 10}, theme, resolved());
    EXPECT_EQ(numberCaret.size_.y, lineHeight);

    IRComponents::C_Widget input{IRComponents::WidgetKind::TEXT_INPUT, {100, 22}};
    IRComponents::C_WidgetTextInput text;
    const IRPrefab::Text::TextSpec themeText = resolved();
    const auto viewport =
        IRPrefab::WidgetText::textInputViewport(input, text, {10, 10}, theme, themeText);
    EXPECT_EQ(viewport.cursor_.size_.y, lineHeight);
}

TEST_F(NativeTextTest, PanelTitleUsesItsOwnPreparedFontAndHeight) {
    const auto bold =
        IRRender::loadBdf(std::filesystem::path(IR_TEST_FONT_DATA_DIR) / "irreden_mono_10x16b.bdf");
    ASSERT_TRUE(bold.has_value()) << bold.error();
    const IRRender::FontId boldFont = IRPrefab::Text::detail::addFont(
        m_fonts,
        {.name_ = "Irreden Mono Bold", .strikes_ = {*bold}}
    );
    IRPrefab::Text::prepareFace(m_fonts, boldFont, 16);
    const IRPrefab::Text::TextSpec themeText =
        IRPrefab::Text::resolve({.font_ = 1, .sizePx_ = 12}, m_queue, &m_fonts);
    ASSERT_TRUE(IRPrefab::Text::isNative(themeText));
    IRPrefab::Text::resolvePreparedFaces(m_queue, m_fonts);

    const IRPrefab::Widget::WidgetTheme theme;
    const IRComponents::C_Widget widget{IRComponents::WidgetKind::PANEL, {120, 80}};
    IRComponents::C_WidgetPanel panel{"TITLE", true, {boldFont, 16}};
    const IRComponents::C_WidgetPanel plain{"TITLE", true, {}};
    const IRPrefab::WidgetText::TextRun run =
        IRPrefab::WidgetText::panelTitle(widget, panel, {0, 0}, theme, themeText);
    const IRPrefab::WidgetText::TextRun plainRun =
        IRPrefab::WidgetText::panelTitle(widget, plain, {0, 0}, theme, themeText);

    ASSERT_TRUE(IRPrefab::Text::isNative(*run.spec_));
    EXPECT_EQ(run.spec_->font_, boldFont);
    EXPECT_EQ(run.spec_->native_.strike_, &m_fonts.families_[boldFont - 1].strikes_[0]);
    const int barHeight = IRPrefab::WidgetText::panelTitleBarHeight(panel, theme, themeText);
    EXPECT_EQ(barHeight, IRPrefab::Text::lineHeight(*run.spec_) + theme.padding_ * 2);
    EXPECT_GT(barHeight, IRPrefab::WidgetText::panelTitleBarHeight(plain, theme, themeText));
    EXPECT_EQ(plainRun.spec_, &themeText);

    std::vector<IRRender::GlyphDrawCommand> lattice;
    IRPrefab::WidgetText::queue(lattice, run, m_queue->canvasSize_, IRMath::IRColors::kWhite);
    EXPECT_TRUE(lattice.empty());
    ASSERT_EQ(m_queue->instances_.size(), panel.title_.size());
    const IRRender::FontStrike &strike = m_fonts.families_[boldFont - 1].strikes_[0];
    for (std::size_t i = 0; i < panel.title_.size(); ++i) {
        const auto *region =
            m_fonts.atlas_.find({strike.atlasId_, static_cast<char32_t>(panel.title_[i])});
        ASSERT_NE(region, nullptr);
        EXPECT_EQ(m_queue->instances_[i].atlasOrigin_, IRMath::ivec2(region->x_, region->y_));
        EXPECT_EQ(m_queue->instances_[i].page_, static_cast<std::uint32_t>(region->page_));
    }

    const IRPrefab::Text::TextSpec &latticeCustom = *IRPrefab::WidgetText::panelTitle(
                                                         widget,
                                                         panel,
                                                         {0, 0},
                                                         theme,
                                                         IRPrefab::WidgetText::latticeThemeText()
    )
                                                         .spec_;
    const IRPrefab::Text::TextSpec &latticePlain = *IRPrefab::WidgetText::panelTitle(
                                                        widget,
                                                        plain,
                                                        {0, 0},
                                                        theme,
                                                        IRPrefab::WidgetText::latticeThemeText()
    )
                                                        .spec_;
    EXPECT_FALSE(IRPrefab::Text::isNative(latticeCustom));
    EXPECT_EQ(latticeCustom.size_, IRRender::TextSize::LARGE);
    EXPECT_EQ(
        IRPrefab::WidgetText::panelTitleBarHeight(panel, theme),
        IRPrefab::WidgetText::panelTitleBarHeight(plain, theme)
    );
    EXPECT_EQ(latticeCustom.size_, latticePlain.size_);
}

// Every layout helper whose result borrows its spec rejects a temporary one:
// each concept below holds for a spec the caller keeps alive and fails for a
// prvalue, which would leave the returned run or spec pointing at a dead object.
using IRPrefab::Text::TextSpec;

struct LayoutArgs {
    IRMath::ivec2 pos_;
    IRComponents::C_Widget widget_;
    IRComponents::C_WidgetButton button_;
    IRComponents::C_WidgetCheckbox checkbox_;
    IRComponents::C_WidgetRadio radio_;
    IRComponents::C_WidgetSlider slider_;
    IRPrefab::WidgetText::SliderValueText sliderValue_;
    IRComponents::C_WidgetPanel panel_;
    IRComponents::C_WidgetNumberField numberField_;
    IRComponents::C_WidgetTextInput textInput_;
    IRComponents::C_WidgetList list_;
    IRComponents::C_WidgetDropdown dropdown_;
    IRComponents::C_WidgetDropdown::StripLayout stripLayout_;
    IRComponents::C_WidgetLabel label_;
    IRComponents::WidgetFont font_;
    IRPrefab::Widget::WidgetTheme theme_;
};

template <typename Spec>
concept CenteredTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::centered("", a.pos_, a.pos_, static_cast<Spec &&>(spec));
};
template <typename Spec>
concept LeftCenteredTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::leftCentered("", a.pos_, 0, static_cast<Spec &&>(spec));
};
template <typename Spec>
concept WidgetSpecBySizeTakes = requires(Spec &&spec) {
    IRPrefab::WidgetText::widgetSpec(static_cast<Spec &&>(spec), IRRender::TextSize::LARGE);
};
template <typename Spec>
concept WidgetSpecByDataTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::widgetSpec(static_cast<Spec &&>(spec), a.label_);
};
template <typename Spec>
concept WidgetTextSpecBySizeTakes = requires(Spec &&spec) {
    IRPrefab::Widget::detail::widgetTextSpec(static_cast<Spec &&>(spec), IRRender::TextSize::LARGE);
};
template <typename Spec>
concept WidgetTextSpecByFontTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::Widget::detail::widgetTextSpec(
        static_cast<Spec &&>(spec),
        IRRender::TextSize::LARGE,
        a.font_
    );
};
template <typename Spec>
concept ButtonCaptionTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::buttonCaption(a.widget_, a.button_, a.pos_, static_cast<Spec &&>(spec));
};
template <typename Spec>
concept CheckboxCaptionTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::checkboxCaption(
        a.widget_,
        a.checkbox_,
        a.pos_,
        a.theme_,
        static_cast<Spec &&>(spec)
    );
};
template <typename Spec>
concept RadioCaptionTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::radioCaption(
        a.widget_,
        a.radio_,
        a.pos_,
        a.theme_,
        static_cast<Spec &&>(spec)
    );
};
template <typename Spec>
concept SliderLabelTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::sliderLabel(a.slider_, a.pos_, static_cast<Spec &&>(spec));
};
template <typename Spec>
concept SliderValueTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::sliderValue(
        a.widget_,
        a.slider_,
        a.pos_,
        a.sliderValue_,
        static_cast<Spec &&>(spec)
    );
};
template <typename Spec>
concept PanelTitleTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::panelTitle(
        a.widget_,
        a.panel_,
        a.pos_,
        a.theme_,
        static_cast<Spec &&>(spec)
    );
};
template <typename Spec>
concept NumberFieldTextTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::numberFieldText(
        a.widget_,
        a.numberField_,
        a.pos_,
        a.theme_,
        "",
        static_cast<Spec &&>(spec)
    );
};
template <typename Spec>
concept TextInputViewportTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::textInputViewport(
        a.widget_,
        a.textInput_,
        a.pos_,
        a.theme_,
        static_cast<Spec &&>(spec)
    );
};
template <typename Spec>
concept TextInputTextTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::textInputText(
        a.widget_,
        a.textInput_,
        a.pos_,
        a.theme_,
        static_cast<Spec &&>(spec)
    );
};
template <typename Spec>
concept ListRowTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::listRow(a.list_, a.pos_, a.theme_, 0, 0, static_cast<Spec &&>(spec));
};
template <typename Spec>
concept DropdownHeaderTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::dropdownHeader(
        a.widget_,
        a.dropdown_,
        a.pos_,
        a.theme_,
        static_cast<Spec &&>(spec)
    );
};
template <typename Spec>
concept DropdownStripRowTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::dropdownStripRow(
        a.dropdown_,
        a.pos_,
        a.stripLayout_,
        a.theme_,
        0,
        static_cast<Spec &&>(spec)
    );
};
template <typename Spec>
concept LabelTakes = requires(Spec &&spec, const LayoutArgs &a) {
    IRPrefab::WidgetText::label(a.label_, a.pos_, static_cast<Spec &&>(spec));
};

static_assert(CenteredTakes<const TextSpec &> && !CenteredTakes<TextSpec>);
static_assert(LeftCenteredTakes<const TextSpec &> && !LeftCenteredTakes<TextSpec>);
static_assert(WidgetSpecBySizeTakes<const TextSpec &> && !WidgetSpecBySizeTakes<TextSpec>);
static_assert(WidgetSpecByDataTakes<const TextSpec &> && !WidgetSpecByDataTakes<TextSpec>);
static_assert(WidgetTextSpecBySizeTakes<const TextSpec &> && !WidgetTextSpecBySizeTakes<TextSpec>);
static_assert(WidgetTextSpecByFontTakes<const TextSpec &> && !WidgetTextSpecByFontTakes<TextSpec>);
static_assert(ButtonCaptionTakes<const TextSpec &> && !ButtonCaptionTakes<TextSpec>);
static_assert(CheckboxCaptionTakes<const TextSpec &> && !CheckboxCaptionTakes<TextSpec>);
static_assert(RadioCaptionTakes<const TextSpec &> && !RadioCaptionTakes<TextSpec>);
static_assert(SliderLabelTakes<const TextSpec &> && !SliderLabelTakes<TextSpec>);
static_assert(SliderValueTakes<const TextSpec &> && !SliderValueTakes<TextSpec>);
static_assert(PanelTitleTakes<const TextSpec &> && !PanelTitleTakes<TextSpec>);
static_assert(NumberFieldTextTakes<const TextSpec &> && !NumberFieldTextTakes<TextSpec>);
static_assert(TextInputViewportTakes<const TextSpec &> && !TextInputViewportTakes<TextSpec>);
static_assert(TextInputTextTakes<const TextSpec &> && !TextInputTextTakes<TextSpec>);
static_assert(ListRowTakes<const TextSpec &> && !ListRowTakes<TextSpec>);
static_assert(DropdownHeaderTakes<const TextSpec &> && !DropdownHeaderTakes<TextSpec>);
static_assert(DropdownStripRowTakes<const TextSpec &> && !DropdownStripRowTakes<TextSpec>);
static_assert(LabelTakes<const TextSpec &> && !LabelTakes<TextSpec>);
static_assert(!std::is_constructible_v<IRPrefab::WidgetText::BorrowedSpec, const TextSpec>);

TEST_F(NativeTextTest, QueueStorageNeverGrowsWhileAFrameIsQueued) {
    IRPrefab::Text::resetScreenQueue(*m_queue, &m_fonts);
    const auto *instances = m_queue->instances_.data();
    const auto *runs = m_queue->runBounds_.data();
    const std::size_t instanceCapacity = m_queue->instances_.capacity();
    const std::size_t runCapacity = m_queue->runBounds_.capacity();
    EXPECT_GE(instanceCapacity, IRPrefab::Text::kScreenTextMinInstances);
    EXPECT_GE(runCapacity, IRPrefab::Text::kScreenTextMinRuns);
    const auto storageUnchanged = [&] {
        EXPECT_EQ(m_queue->instances_.data(), instances);
        EXPECT_EQ(m_queue->runBounds_.data(), runs);
        EXPECT_EQ(m_queue->instances_.capacity(), instanceCapacity);
        EXPECT_EQ(m_queue->runBounds_.capacity(), runCapacity);
    };
    for (int run = 0; run < 8; ++run) {
        ASSERT_TRUE(queue("Widget caption", 12, {10, 20 + run * 8}));
    }
    IRPrefab::Text::queueCover(*m_queue, {{10, 20}, {40, 8}});
    storageUnchanged();

    // Past the high-water mark: the excess is dropped and counted, never grown into.
    for (std::size_t run = 0; run < runCapacity; ++run) {
        ASSERT_TRUE(queue("x", 12, {600, 700}));
    }
    const std::string longRun(instanceCapacity * 3 / 2, 'A');
    ASSERT_TRUE(queue(longRun));
    storageUnchanged();
    EXPECT_EQ(m_queue->instances_.size(), instanceCapacity);
    EXPECT_GT(m_queue->demandInstances_, instanceCapacity);
    EXPECT_EQ(m_queue->runBounds_.size(), runCapacity);
    EXPECT_GT(m_queue->demandRuns_, runCapacity);

    // A run merged past the run reserve still draws a cover over it.
    m_queue->instances_.pop_back();
    const std::size_t beforeCover = m_queue->instances_.size();
    IRPrefab::Text::queueCover(*m_queue, {{600, 700}, {4, 4}});
    ASSERT_EQ(m_queue->instances_.size(), beforeCover + 1);
    EXPECT_EQ(m_queue->instances_.back().kind_, IRComponents::ScreenTextKind::COVER);

    // The next frame boundary reserves the recorded demand, so the same frame fits.
    const std::size_t demand = m_queue->demandInstances_;
    IRPrefab::Text::resetScreenQueue(*m_queue, &m_fonts);
    EXPECT_GE(m_queue->instances_.capacity(), demand);
    const auto *grown = m_queue->instances_.data();
    ASSERT_TRUE(queue(longRun));
    EXPECT_EQ(m_queue->instances_.data(), grown);
    EXPECT_EQ(m_queue->instances_.size(), longRun.size());
}

TEST_F(NativeTextTest, ResolveMakesTheStrikeResidentBeforeAnythingIsQueued) {
    const IRPrefab::Text::TextSpec spec = resolved();
    ASSERT_TRUE(IRPrefab::Text::isNative(spec));
    const IRRender::FontStrike &strike = *spec.native_.strike_;
    std::string every;
    for (const IRRender::FontGlyph &glyph : strike.glyphs_) {
        if (glyph.width_ > 0 && glyph.height_ > 0) {
            EXPECT_NE(m_fonts.atlas_.find({spec.native_.strikeId_, glyph.codepoint_}), nullptr);
            if (glyph.codepoint_ < 0x80) {
                every.push_back(static_cast<char>(glyph.codepoint_));
            }
        }
    }
    ASSERT_FALSE(every.empty());
    const std::size_t pages = m_fonts.atlas_.pageCount();
    ASSERT_TRUE(
        IRPrefab::Text::detail::queueResolved(every, {0, 0}, spec, IRMath::IRColors::kWhite)
    );
    EXPECT_EQ(m_queue->instances_.size(), every.size());
    EXPECT_EQ(m_fonts.atlas_.pageCount(), pages);
}

TEST_F(NativeTextTest, OutlineMeasureThenQueueUploadsRasterizedGlyphs) {
    const IRPrefab::Text::TextSpec spec = resolvedOutline(13);
    ASSERT_TRUE(IRPrefab::Text::isNative(spec));
    EXPECT_GT(IRPrefab::Text::caretOffset("Hello", 5, spec), 0);

    ASSERT_TRUE(
        IRPrefab::Text::detail::queueResolved("Hello", {0, 0}, spec, IRMath::IRColors::kWhite)
    );
    EXPECT_EQ(m_queue->instances_.size(), 5u);
}

TEST_F(NativeTextTest, OutlineQueueUploadsGlyphRasterizedByDifferentMeasuredRun) {
    const IRPrefab::Text::TextSpec spec = resolvedOutline(13);
    ASSERT_TRUE(IRPrefab::Text::isNative(spec));
    EXPECT_GT(IRPrefab::Text::measure("A", spec).size_.x, 0);

    ASSERT_TRUE(
        IRPrefab::Text::detail::queueResolved("BA", {0, 0}, spec, IRMath::IRColors::kWhite)
    );
    EXPECT_EQ(m_queue->instances_.size(), 2u);
}

TEST_F(NativeTextTest, OutlineStrikeAddressSurvivesResolvingAnotherSize) {
    const IRRender::FontId font = outlineFont();
    const IRPrefab::Text::TextSpec first =
        IRPrefab::Text::resolve({.font_ = font, .sizePx_ = 13}, m_queue, &m_fonts);
    ASSERT_TRUE(IRPrefab::Text::isNative(first));
    IRRender::FontStrike *const firstStrike = first.native_.strike_;

    const IRPrefab::Text::TextSpec second =
        IRPrefab::Text::resolve({.font_ = font, .sizePx_ = 16}, m_queue, &m_fonts);
    ASSERT_TRUE(IRPrefab::Text::isNative(second));
    EXPECT_EQ(first.native_.strike_, firstStrike);

    ASSERT_TRUE(
        IRPrefab::Text::detail::queueResolved("A", {0, 0}, first, IRMath::IRColors::kWhite)
    );
    EXPECT_EQ(m_queue->instances_.size(), 1u);
}

TEST_F(NativeTextTest, QueueingAGlyphMissingFromTheAtlasAsserts) {
    const IRPrefab::Text::TextSpec spec = resolved();
    m_fonts.atlas_.evict(spec.native_.strikeId_);
    EXPECT_THROW(
        IRPrefab::Text::detail::queueResolved("A", {0, 0}, spec, IRMath::IRColors::kWhite),
        std::runtime_error
    );
}

TEST_F(NativeTextTest, UnresolvableSpecFallsBackToTheLatticeLargeSet) {
    IRPrefab::Text::TextSpec spec = resolved(10);
    EXPECT_FALSE(IRPrefab::Text::isNative(spec));
    EXPECT_EQ(spec.font_, IRRender::kInvalidFontId);
    EXPECT_EQ(spec.size_, IRRender::TextSize::LARGE);
    EXPECT_EQ(spec.native_.queue_, m_queue);
    m_queue->nativeEnabled_ = false;
    spec = resolved();
    EXPECT_FALSE(IRPrefab::Text::isNative(spec));
    EXPECT_EQ(spec.native_.queue_, nullptr);
}

TEST_F(NativeTextTest, AlignmentCentresInDevicePixels) {
    ASSERT_TRUE(
        IRPrefab::Text::detail::queueResolved(
            "A",
            {10, 20},
            resolved(),
            IRMath::IRColors::kWhite,
            IRComponents::TextAlignH::CENTER,
            IRComponents::TextAlignV::CENTER,
            {10, 10}
        )
    );
    // Box 40x20 px at (40, 40); the 6x12 run is centred to (57, 44).
    EXPECT_EQ(m_queue->instances_[0].origin_, IRMath::ivec2(57, 44));
}

TEST_F(NativeTextTest, HighlightRecoloursItsByteSpanOnly) {
    const IRMath::Color match{240, 200, 120, 255};
    ASSERT_TRUE(
        IRPrefab::Text::detail::queueResolved(
            "AB",
            {10, 20},
            resolved(),
            IRMath::IRColors::kWhite,
            IRComponents::TextAlignH::LEFT,
            IRComponents::TextAlignV::TOP,
            {},
            {1, 1, match}
        )
    );
    ASSERT_EQ(m_queue->instances_.size(), 2u);
    EXPECT_EQ(m_queue->instances_[0].color_, IRMath::IRColors::kWhite.toPackedRGBA());
    EXPECT_EQ(m_queue->instances_[1].color_, match.toPackedRGBA());
}

TEST_F(NativeTextTest, TextInputCaretSitsInTheTexelHoldingTheAdvanceSum) {
    IRComponents::C_Widget widget{IRComponents::WidgetKind::TEXT_INPUT, {100, 22}};
    IRComponents::C_WidgetTextInput input;
    input.text_ = "abc";
    input.cursorPos_ = 3;
    const IRPrefab::Widget::WidgetTheme theme;
    const IRPrefab::Text::TextSpec themeText = resolved();
    const auto viewport =
        IRPrefab::WidgetText::textInputViewport(widget, input, {10, 10}, theme, themeText);
    // Three 6 px advances end at 18 px, inside texel 4 of a 4 px texel.
    EXPECT_EQ(viewport.cursor_.pos_.x - viewport.text_.pos_.x, 4);
    EXPECT_TRUE(IRPrefab::Text::isNative(*viewport.text_.spec_));
    // A label run carries the resolved spec; the default theme stays lattice.
    IRComponents::C_WidgetLabel label;
    label.text_ = "abc";
    EXPECT_TRUE(
        IRPrefab::Text::isNative(*IRPrefab::WidgetText::label(label, {0, 0}, themeText).spec_)
    );
    EXPECT_FALSE(IRPrefab::Text::isNative(*IRPrefab::WidgetText::label(label, {0, 0}).spec_));
}

} // namespace
