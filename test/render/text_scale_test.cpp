// Text scale: a style's pixel size times the frame's whole text scale is the
// device size its run is drawn at. A bitmap family is drawn from the strike S
// and whole factor k with `S * k <= target` that maximize the product, then S;
// an outline family rasterizes at the target. Every font in a fallback chain
// is selected at the same target, and each glyph is drawn at its strike's
// factor.

#include <gtest/gtest.h>

#include <irreden/entity/entity_manager.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_scale_setting.hpp>

#include <algorithm>
#include <filesystem>
#include <stdexcept>

namespace {

const std::filesystem::path kBitmapFontRoot = IR_TEST_FONT_DATA_DIR;
const std::filesystem::path kOutlineFontRoot = IR_TEST_OUTLINE_FONT_DIR;

class TextScale : public testing::Test {
  protected:
    TextScale() {
        m_fonts.atlas_ = IRRender::GlyphAtlas(64, false);
        auto family = IRRender::loadFontFamily(kBitmapFontRoot / "irreden_mono.irfont");
        if (!family) {
            throw std::runtime_error(family.error());
        }
        m_mono = IRPrefab::Text::detail::addFont(m_fonts, std::move(*family));
        m_queue = &IRPrefab::Text::screenQueue();
        m_queue->nativeEnabled_ = true;
        m_queue->canvasSize_ = {640, 720};
        m_queue->texelScreenPx_ = {2.0f, 1.0f};
        IRPrefab::Text::resetScreenQueue(*m_queue, &m_fonts);
    }

    IRPrefab::Text::NativeFace::Strike select(int sizePx, int scale) {
        return IRPrefab::Text::detail::selectStrike(
            m_fonts,
            m_mono,
            sizePx * scale,
            IRRender::FontWeight::REGULAR
        );
    }

    IRPrefab::Text::TextSpec resolved(IRRender::FontId font, int sizePx, int scale) {
        m_queue->textScale_ = scale;
        return IRPrefab::Text::resolve({.font_ = font, .sizePx_ = sizePx}, m_queue, &m_fonts);
    }

    // `ProggyClean.ttf` as the outline primary, Irreden Mono as its fallback.
    IRRender::FontId outlineWithMonoFallback() {
        auto outline = IRRender::loadOutlineFont(kOutlineFontRoot / "ProggyClean.ttf");
        EXPECT_TRUE(outline.has_value()) << outline.error();
        if (!outline) {
            return IRRender::kInvalidFontId;
        }
        IRRender::FontFamily family{.name_ = "Proggy Clean", .outline_ = std::move(*outline)};
        family.fallbackFonts_.push_back(m_mono);
        return IRPrefab::Text::detail::addFont(m_fonts, std::move(family));
    }

    IREntity::EntityManager m_entities;
    IRComponents::C_FontLibrary m_fonts;
    IRComponents::C_ScreenTextQueue *m_queue = nullptr;
    IRRender::FontId m_mono = IRRender::kInvalidFontId;
};

TEST_F(TextScale, StrikeSelectionTableForIrredenMono) {
    struct Row {
        int sizePx_;
        int scale_;
        int strikePx_;
        int factor_;
    };
    constexpr Row kTable[] = {
        {12, 1, 12, 1},
        {12, 2, 24, 1},
        {12, 3, 36, 1},
        {16, 2, 16, 2},
        {11, 2, 11, 2},
        {24, 3, 36, 2},
        {19, 1, 16, 1},
    };
    for (const Row &row : kTable) {
        const auto selected = select(row.sizePx_, row.scale_);
        ASSERT_NE(selected.strike_, nullptr) << row.sizePx_ << " px at scale " << row.scale_;
        EXPECT_EQ(selected.strike_->pixelSize_, row.strikePx_)
            << row.sizePx_ << " px at scale " << row.scale_;
        EXPECT_EQ(selected.factor_, row.factor_) << row.sizePx_ << " px at scale " << row.scale_;
        EXPECT_EQ(selected.strike_->weight_, IRRender::FontWeight::REGULAR);
        EXPECT_NE(selected.strikeId_, 0u);
    }
}

TEST_F(TextScale, NoStrikeBelowTheTargetSelectsNothing) {
    EXPECT_EQ(select(10, 1).strike_, nullptr);
    EXPECT_FALSE(IRPrefab::Text::isNative(resolved(m_mono, 10, 1)));
    EXPECT_TRUE(IRPrefab::Text::isNative(resolved(m_mono, 10, 2)));
}

TEST_F(TextScale, ScaleFollowsTheDisplayUnlessTheSettingPinsIt) {
    using IRPrefab::Text::resolveTextScale;
    EXPECT_EQ(resolveTextScale(0, 1.0f), 1);
    EXPECT_EQ(resolveTextScale(0, 2.0f), 2);
    EXPECT_EQ(resolveTextScale(0, 1.5f), 2);
    EXPECT_EQ(resolveTextScale(0, 1.25f), 1);
    EXPECT_EQ(resolveTextScale(0, 0.0f), 1);
    EXPECT_EQ(resolveTextScale(3, 2.0f), 3);
    EXPECT_EQ(resolveTextScale(1, 2.0f), 1);
}

TEST_F(TextScale, SettingsRowReadsAndPinsTheTextScale) {
    IRPrefab::Text::registerTextScaleSetting();
    IRPrefab::Text::registerTextScaleSetting();
    const auto &settings = IRPrefab::Settings::registry().settings_;
    const auto row = std::find_if(settings.begin(), settings.end(), [](const auto &entry) {
        return entry.name_ == IRPrefab::Text::kTextScaleSettingName;
    });
    ASSERT_NE(row, settings.end());
    EXPECT_EQ(
        std::count_if(
            settings.begin(),
            settings.end(),
            [](const auto &entry) { return entry.name_ == IRPrefab::Text::kTextScaleSettingName; }
        ),
        1
    );
    EXPECT_EQ(row->description_, "Size of interface text. Auto follows the display.");
    EXPECT_EQ(row->get_(), 0.0f);
    row->set_(3.0f);
    EXPECT_EQ(IRPrefab::Text::textScaleSetting(), 3);
    EXPECT_EQ(row->get_(), 3.0f);
    row->set_(0.0f);
    EXPECT_EQ(IRPrefab::Text::textScaleSetting(), 0);
}

TEST_F(TextScale, ResolvedSpecCarriesTheFactorIntoMetrics) {
    const IRPrefab::Text::TextSpec unit = resolved(m_mono, 16, 1);
    const IRPrefab::Text::TextSpec doubled = resolved(m_mono, 16, 2);
    ASSERT_TRUE(IRPrefab::Text::isNative(unit));
    ASSERT_TRUE(IRPrefab::Text::isNative(doubled));
    EXPECT_EQ(doubled.native_.strike_, unit.native_.strike_);
    EXPECT_EQ(unit.native_.factor_, 1);
    EXPECT_EQ(doubled.native_.factor_, 2);
    EXPECT_EQ(IRPrefab::Text::lineHeight(doubled), 2 * IRPrefab::Text::lineHeight(unit));
    EXPECT_EQ(IRPrefab::Text::advance(doubled), 2 * IRPrefab::Text::advance(unit));
    EXPECT_EQ(
        IRPrefab::Text::caretOffset("abc", 3, doubled),
        2 * IRPrefab::Text::caretOffset("abc", 3, unit)
    );
    EXPECT_EQ(
        IRPrefab::Text::measure("Agjp", doubled).size_,
        2 * IRPrefab::Text::measure("Agjp", unit).size_
    );
    EXPECT_EQ(IRPrefab::Text::blockHeight(3, doubled), 2 * IRPrefab::Text::blockHeight(3, unit));
}

TEST_F(TextScale, QueuedGlyphsReplicateTheStrikeByItsFactor) {
    const IRPrefab::Text::TextSpec spec = resolved(m_mono, 16, 2);
    ASSERT_TRUE(
        IRPrefab::Text::detail::queueResolved("AB", {10, 20}, spec, IRMath::IRColors::kWhite)
    );
    ASSERT_EQ(m_queue->instances_.size(), 2u);
    const auto *a = spec.native_.strike_->glyph(U'A');
    ASSERT_NE(a, nullptr);
    const auto &first = m_queue->instances_[0];
    const auto &second = m_queue->instances_[1];
    EXPECT_EQ(first.size_, IRMath::ivec2(a->width_, a->height_) * 2);
    EXPECT_EQ(first.atlasSize_, IRMath::ivec2(a->width_, a->height_));
    EXPECT_EQ(first.scale_, 2u);
    const auto *b = spec.native_.strike_->glyph(U'B');
    ASSERT_NE(b, nullptr);
    EXPECT_EQ(
        (second.origin_.x - b->bearingX_ * 2) - (first.origin_.x - a->bearingX_ * 2),
        a->advance_ * 2
    );
}

TEST_F(TextScale, FallbackChainSelectsEveryFontAtTheDeviceSize) {
    const IRRender::FontId font = outlineWithMonoFallback();
    ASSERT_NE(font, IRRender::kInvalidFontId);

    const auto arrowAtTwo = IRPrefab::Text::detail::resolveGlyph(
        m_fonts,
        font,
        32,
        IRRender::FontWeight::REGULAR,
        U'→'
    );
    ASSERT_NE(arrowAtTwo.glyph_, nullptr);
    EXPECT_EQ(arrowAtTwo.glyph_->codepoint_, U'→');
    EXPECT_EQ(arrowAtTwo.strike_->outline_, nullptr);
    EXPECT_EQ(arrowAtTwo.strike_->pixelSize_, 16);
    EXPECT_EQ(arrowAtTwo.factor_, 2);

    const auto letterAtTwo = IRPrefab::Text::detail::resolveGlyph(
        m_fonts,
        font,
        32,
        IRRender::FontWeight::REGULAR,
        U'A'
    );
    ASSERT_NE(letterAtTwo.glyph_, nullptr);
    EXPECT_NE(letterAtTwo.strike_->outline_, nullptr);
    EXPECT_EQ(letterAtTwo.strike_->pixelSize_, 32);
    EXPECT_EQ(letterAtTwo.factor_, 1);

    const auto arrowAtOne = IRPrefab::Text::detail::resolveGlyph(
        m_fonts,
        font,
        16,
        IRRender::FontWeight::REGULAR,
        U'→'
    );
    ASSERT_NE(arrowAtOne.glyph_, nullptr);
    EXPECT_EQ(arrowAtOne.strike_->pixelSize_, 16);
    EXPECT_EQ(arrowAtOne.factor_, 1);
}

TEST_F(TextScale, FallbackGlyphsQueueAtTheirOwnFactor) {
    const IRRender::FontId font = outlineWithMonoFallback();
    ASSERT_NE(font, IRRender::kInvalidFontId);
    const IRPrefab::Text::TextSpec spec = resolved(font, 16, 2);
    ASSERT_TRUE(IRPrefab::Text::isNative(spec));
    ASSERT_EQ(spec.native_.chain_.size(), 2u);
    EXPECT_EQ(spec.native_.factor_, 1);
    EXPECT_EQ(spec.native_.chain_[1].factor_, 2);

    ASSERT_TRUE(
        IRPrefab::Text::detail::queueResolved(
            "\xe2\x86\x92"
            "A",
            {10, 20},
            spec,
            IRMath::IRColors::kWhite
        )
    );
    ASSERT_EQ(m_queue->instances_.size(), 2u);
    const auto arrow = IRPrefab::Text::detail::resolveNativeGlyph(spec.native_, U'→');
    const auto letter = IRPrefab::Text::detail::resolveNativeGlyph(spec.native_, U'A');
    ASSERT_NE(arrow.glyph_, nullptr);
    ASSERT_NE(letter.glyph_, nullptr);
    const auto &arrowInstance = m_queue->instances_[0];
    const auto &letterInstance = m_queue->instances_[1];
    EXPECT_EQ(arrowInstance.size_, IRMath::ivec2(arrow.glyph_->width_, arrow.glyph_->height_) * 2);
    EXPECT_EQ(letterInstance.size_, IRMath::ivec2(letter.glyph_->width_, letter.glyph_->height_));
    EXPECT_EQ(
        (letterInstance.origin_.x - letter.glyph_->bearingX_) -
            (arrowInstance.origin_.x - arrow.glyph_->bearingX_ * 2),
        arrow.glyph_->advance_ * 2
    );
}

} // namespace
