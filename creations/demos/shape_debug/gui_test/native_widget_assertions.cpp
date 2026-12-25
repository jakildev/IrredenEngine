#include "gui_shot_assertions.hpp"
#include "pointer_pick_fixtures.hpp"
#include "screen_probe.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/widgets.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace IRShapeDebug {
namespace {

using IRPrefab::GuiTest::Assertion;
using IRPrefab::GuiTest::predicate;

struct TextScaleContext {
    ShapeDebugState &state_;
    // The setting the shot drove.
    int scale_;
};

// The texels a covered label's run spans under the resolved theme spec.
IRPrefab::GuiRect nativeLabelRect(EntityId label, const IRPrefab::Text::TextSpec &themeText) {
    const auto &data = IREntity::getComponent<IRComponents::C_WidgetLabel>(label);
    const ivec2 pos = IREntity::getComponent<C_GuiPosition>(label).pos_;
    const IRPrefab::WidgetText::TextRun run = IRPrefab::WidgetText::label(data, pos, themeText);
    return {pos, IRPrefab::Text::measure(run.text_, *run.spec_).size_};
}

int coveredLabelInk(const ShapeDebugState &state, const IRPrefab::Text::TextSpec &themeText) {
    int ink = 0;
    for (const EntityId label : state.nativeWidgets_.coveredLabels_) {
        ink += countScreenPixels(
            state.screenProbe_,
            nativeLabelRect(label, themeText),
            kNativeCoveredLabelColor
        );
    }
    return ink;
}

// The closed shot: the theme resolves native, text is drawn through the screen
// pass, and the covered labels show their ink. Latches both for later shots.
bool nativeDropdownClosedPredicate(const void *context, std::string &actual) {
    ShapeDebugState &state = static_cast<const LatchContext *>(context)->state_;
    const IRPrefab::Text::TextSpec themeText =
        IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    const auto &queue = IRPrefab::Text::screenQueue();
    state.nativeWidgets_.shownInstances_ = queue.drawnInstances_;
    state.nativeWidgets_.closedLabelInk_ =
        state.screenProbe_.valid_ ? coveredLabelInk(state, themeText) : 0;
    actual = std::string(IRPrefab::Text::isNative(themeText) ? "native" : "lattice") +
             " drawn=" + std::to_string(queue.drawnInstances_) +
             " label_ink=" + std::to_string(state.nativeWidgets_.closedLabelInk_) +
             (state.screenProbe_.valid_ ? "" : " no-readback");
    return IRPrefab::Text::isNative(themeText) && queue.drawnInstances_ > 0 &&
           state.nativeWidgets_.closedLabelInk_ > 0;
}

// The open strip covers the labels: none of their ink survives, and the strip's
// fill shows where they were.
bool nativeDropdownCoverPredicate(const void *context, std::string &actual) {
    const auto &state = *static_cast<const ShapeDebugState *>(context);
    const auto &dropdown =
        IREntity::getComponent<IRComponents::C_WidgetDropdown>(state.nativeWidgets_.dropdown_);
    const auto &theme = IRPrefab::Widget::defaultTheme();
    const IRPrefab::Text::TextSpec themeText = IRPrefab::Widget::detail::resolveThemeText(theme);
    if (!state.screenProbe_.valid_) {
        actual = "no-readback";
        return false;
    }
    const int ink = coveredLabelInk(state, themeText);
    int fill = 0;
    for (const EntityId label : state.nativeWidgets_.coveredLabels_) {
        const IRPrefab::GuiRect rect = nativeLabelRect(label, themeText);
        fill += countScreenPixels(state.screenProbe_, rect, theme.backgroundIdle_) +
                countScreenPixels(state.screenProbe_, rect, theme.listRowSelected_);
    }
    actual = std::string("open=") + (dropdown.isOpen_ ? "1" : "0") +
             " closed_ink=" + std::to_string(state.nativeWidgets_.closedLabelInk_) +
             " open_ink=" + std::to_string(ink) + " strip_fill=" + std::to_string(fill);
    return dropdown.isOpen_ && state.nativeWidgets_.closedLabelInk_ > 0 && ink == 0 && fill > 0;
}

// Hiding a labelled widget removes exactly its glyphs from the screen pass.
bool nativeHiddenWidgetPredicate(const void *context, std::string &actual) {
    const auto &state = *static_cast<const ShapeDebugState *>(context);
    const IRPrefab::Text::TextSpec themeText =
        IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    std::size_t inked = 0;
    if (IRPrefab::Text::isNative(themeText)) {
        for (const char c : std::string_view(kNativeHiddenLabelText)) {
            const auto *glyph = IRPrefab::Text::detail::resolveNativeGlyph(
                                    themeText.native_,
                                    static_cast<char32_t>(c)
            )
                                    .glyph_;
            inked += glyph != nullptr && glyph->width_ > 0 && glyph->height_ > 0 ? 1 : 0;
        }
    }
    const auto &dropdown =
        IREntity::getComponent<IRComponents::C_WidgetDropdown>(state.nativeWidgets_.dropdown_);
    const std::size_t drawn = IRPrefab::Text::screenQueue().drawnInstances_;
    const bool hidden = !IRPrefab::Widget::isVisible(state.nativeWidgets_.hiddenLabel_);
    actual = std::string("hidden=") + (hidden ? "1" : "0") +
             " open=" + (dropdown.isOpen_ ? "1" : "0") +
             " shown=" + std::to_string(state.nativeWidgets_.shownInstances_) +
             " drawn=" + std::to_string(drawn) + " label_glyphs=" + std::to_string(inked);
    return hidden && !dropdown.isOpen_ && inked > 0 &&
           state.nativeWidgets_.shownInstances_ == drawn + inked;
}

// The caret after N typed characters sits at the texel holding the sum of
// their advances, each at the factor its strike is drawn at.
bool nativeCaretOffsetPredicate(const void *context, std::string &actual) {
    const auto &state = *static_cast<const ShapeDebugState *>(context);
    const EntityId id = state.nativeWidgets_.textInput_;
    const auto &theme = IRPrefab::Widget::defaultTheme();
    const IRPrefab::Text::TextSpec themeText = IRPrefab::Widget::detail::resolveThemeText(theme);
    const auto &input = IREntity::getComponent<IRComponents::C_WidgetTextInput>(id);
    if (!IRPrefab::Text::isNative(themeText)) {
        actual = "lattice";
        return false;
    }
    const auto viewport = IRPrefab::WidgetText::textInputViewport(
        IREntity::getComponent<C_Widget>(id),
        input,
        IREntity::getComponent<C_GuiPosition>(id).pos_,
        theme,
        themeText
    );
    int advancePx = 0;
    for (const char c : input.text_) {
        const IRPrefab::Text::detail::ResolvedNativeGlyph resolved =
            IRPrefab::Text::detail::resolveNativeGlyph(themeText.native_, static_cast<char32_t>(c));
        advancePx += resolved.glyph_ != nullptr ? resolved.glyph_->advance_ * resolved.factor_ : 0;
    }
    const int expected = static_cast<int>(
        IRMath::floor(static_cast<float>(advancePx) / themeText.native_.texelPxX_)
    );
    const int offset = viewport.cursor_.pos_.x - viewport.text_.pos_.x;
    actual = "text=" + input.text_ + " advance_px=" + std::to_string(advancePx) +
             " expected=" + std::to_string(expected) + " caret=" + std::to_string(offset);
    return input.text_.size() == NativeWidgetFixture::kTypedCharacters && advancePx > 0 &&
           offset > 0 && offset == expected;
}

// The theme's line height at the frame's text scale.
bool nativeTextScalePredicate(const void *context, std::string &actual) {
    const auto &[state, scale] = *static_cast<const TextScaleContext *>(context);
    const IRPrefab::Text::TextSpec themeText =
        IRPrefab::Widget::detail::resolveThemeText(IRPrefab::Widget::defaultTheme());
    if (!IRPrefab::Text::isNative(themeText)) {
        actual = "lattice";
        return false;
    }
    const int latched = IRPrefab::Text::screenQueue().textScale_;
    const int linePx = IRPrefab::Text::detail::nativeLineHeightPx(themeText);
    const int line = IRPrefab::Text::lineHeight(themeText);
    auto &fixture = state.nativeWidgets_;
    if (scale == 1) {
        fixture.lineHeightPxAtOne_ = linePx;
        fixture.lineHeightAtOne_ = line;
    }
    actual = "scale=" + std::to_string(latched) +
             " strike_px=" + std::to_string(themeText.native_.strike_->pixelSize_) +
             " factor=" + std::to_string(themeText.native_.factor_) +
             " line_px=" + std::to_string(linePx) + " line=" + std::to_string(line) +
             " line_px_at_1=" + std::to_string(fixture.lineHeightPxAtOne_) +
             " line_at_1=" + std::to_string(fixture.lineHeightAtOne_);
    return latched == scale && fixture.lineHeightPxAtOne_ > 0 &&
           linePx == scale * fixture.lineHeightPxAtOne_ && line == scale * fixture.lineHeightAtOne_;
}

} // namespace

std::span<const ShotAssertions, kNativeWidgetShotCount>
nativeWidgetShotAssertions(ShapeDebugState &state) {
    static const LatchContext latch{state};
    static const TextScaleContext scaleOne{state, kTextScaleOne};
    static const TextScaleContext scaleTwo{state, kTextScaleTwo};
    static const Assertion dropdownClosed[] = {
        predicate(&nativeDropdownClosedPredicate, &latch, "native_text_drawn"),
    };
    static const Assertion dropdownOpen[] = {
        predicate(&nativeDropdownCoverPredicate, &state, "native_dropdown_cover"),
    };
    static const Assertion hidden[] = {
        predicate(&nativeHiddenWidgetPredicate, &state, "native_hidden_widget"),
    };
    static const Assertion caret[] = {
        predicate(&nativeCaretOffsetPredicate, &state, "native_caret_offset"),
    };
    static const Assertion textScaleOne[] = {
        predicate(&nativeTextScalePredicate, &scaleOne, "text_scale_one"),
    };
    static const Assertion textScaleTwo[] = {
        predicate(&nativeTextScalePredicate, &scaleTwo, "text_scale_two_doubles_line_height"),
    };
    static const ShotAssertions rows[] = {
        shotAssertions(dropdownClosed, true),
        shotAssertions(dropdownOpen, true),
        shotAssertions(hidden),
        shotAssertions(caret),
        shotAssertions(textScaleOne),
        shotAssertions(textScaleTwo),
    };
    return rows;
}

} // namespace IRShapeDebug
