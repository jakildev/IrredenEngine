#ifndef NATIVE_TEXT_LAYOUT_H
#define NATIVE_TEXT_LAYOUT_H

#include <irreden/ir_math.hpp>
#include <irreden/render/font_data.hpp>
#include <irreden/render/gui_rect.hpp>
#include <irreden/render/utf8.hpp>

#include <cstddef>
#include <string_view>

namespace IRPrefab::Text::detail {

struct NativeTextLayout {
    // Widest line's advance by the line count's line height.
    IRMath::ivec2 extent_ = IRMath::ivec2(0);
    // Where the next glyph would be drawn.
    IRMath::ivec2 pen_ = IRMath::ivec2(0);
    // Relative to the pen origin: the union of the glyph bitmaps drawn, and
    // that united with the extent box (a bitmap may overhang it on any side).
    GuiRect ink_{};
    GuiRect bounds_{};
};

// `factor_` is the whole number every device-pixel measure of the glyph is
// multiplied by: its bitmap, bearings and advance.
struct ResolvedNativeGlyph {
    IRRender::FontStrike *strike_ = nullptr;
    IRRender::FontGlyph *glyph_ = nullptr;
    std::uint32_t strikeId_ = 0;
    int factor_ = 1;
};

// The glyph a codepoint draws with: its own, else '?', else none.
inline const IRRender::FontGlyph *
nativeGlyph(const IRRender::FontStrike &strike, char32_t codepoint) {
    const auto *glyph = strike.glyph(codepoint);
    return glyph != nullptr ? glyph : strike.glyph(U'?');
}

// Callback coordinates are device pixels relative to the run's top-left;
// `byteIndex` is the glyph's first byte in `text`. The line metrics are
// `strike`'s times `factor`; each glyph is drawn at its own resolved factor on
// that baseline.
template <typename Resolve, typename Emit>
NativeTextLayout layoutNativeText(
    std::string_view text,
    const IRRender::FontStrike &strike,
    int factor,
    int wrapPx,
    Resolve resolve,
    Emit emit
) {
    IRMath::ivec2 pen(0);
    int widest = 0;
    GuiRect ink{};
    const int ascent = strike.ascent_ * factor;
    const int lineHeight = (strike.ascent_ + strike.descent_) * factor;
    for (std::size_t index = 0; index < text.size();) {
        const std::size_t byteIndex = index;
        const char32_t codepoint = IRRender::decodeUtf8(text, index);
        if (codepoint == U'\n') {
            widest = IRMath::max(widest, pen.x);
            pen.x = 0;
            pen.y += lineHeight;
            continue;
        }
        const ResolvedNativeGlyph resolved = resolve(codepoint);
        const auto *glyph = resolved.glyph_;
        if (glyph == nullptr || resolved.strike_ == nullptr) {
            continue;
        }
        const int k = resolved.factor_;
        const int advance = glyph->advance_ * k;
        if (wrapPx > 0 && pen.x > 0 && pen.x + advance > wrapPx) {
            widest = IRMath::max(widest, pen.x);
            pen.x = 0;
            pen.y += lineHeight;
        }
        const IRMath::ivec2 glyphPos =
            pen + IRMath::ivec2(glyph->bearingX_ * k, ascent - glyph->bearingY_ * k);
        ink = boundingBox(ink, {glyphPos, IRMath::ivec2(glyph->width_, glyph->height_) * k});
        emit(resolved, glyphPos, byteIndex);
        pen.x += advance;
    }
    const IRMath::ivec2 extent(IRMath::max(widest, pen.x), pen.y + lineHeight);
    // Not `boundingBox`: it drops a zero-width extent, and an empty run is
    // still one line tall.
    GuiRect bounds{IRMath::ivec2(0), extent};
    if (!isEmpty(ink)) {
        const IRMath::ivec2 lo = IRMath::min(bounds.pos_, ink.pos_);
        bounds = {lo, IRMath::max(extent, ink.pos_ + ink.size_) - lo};
    }
    return {extent, pen, ink, bounds};
}

template <typename Emit>
NativeTextLayout
layoutNativeText(std::string_view text, IRRender::FontStrike &strike, int wrapPx, Emit emit) {
    return layoutNativeText(
        text,
        strike,
        1,
        wrapPx,
        [&](char32_t codepoint) {
            return ResolvedNativeGlyph{&strike, strike.glyph(codepoint), strike.atlasId_};
        },
        [&](const ResolvedNativeGlyph &resolved, auto pos, std::size_t byteIndex) {
            emit(*resolved.glyph_, pos, byteIndex);
        }
    );
}

// Device-pixel offset from its line's start at which the glyph at
// `byteIndex` is drawn; `byteIndex == text.size()` is the caret after the run.
template <typename Resolve>
inline int nativeCaretPx(
    std::string_view text,
    std::size_t byteIndex,
    const IRRender::FontStrike &strike,
    int factor,
    int wrapPx,
    Resolve resolve
) {
    const std::size_t stop = IRMath::min(byteIndex, text.size());
    const IRMath::ivec2 pen =
        layoutNativeText(text.substr(0, stop), strike, factor, wrapPx, resolve, [](auto &&...) {
        }).pen_;
    if (wrapPx > 0 && pen.x > 0 && stop < text.size() && text[stop] != '\n') {
        std::size_t next = stop;
        const ResolvedNativeGlyph resolved = resolve(IRRender::decodeUtf8(text, next));
        if (resolved.glyph_ != nullptr &&
            pen.x + resolved.glyph_->advance_ * resolved.factor_ > wrapPx) {
            return 0;
        }
    }
    return pen.x;
}

// The advance a fixed-width field is sized by: a digit's, else the em's half,
// times `factor`.
inline int nativeCellAdvancePx(const IRRender::FontStrike &strike, int factor) {
    const auto *glyph = nativeGlyph(strike, U'0');
    return (glyph != nullptr ? glyph->advance_ : IRMath::max(1, strike.pixelSize_ / 2)) * factor;
}

} // namespace IRPrefab::Text::detail

#endif /* NATIVE_TEXT_LAYOUT_H */
