#ifndef NATIVE_TEXT_LAYOUT_H
#define NATIVE_TEXT_LAYOUT_H

#include <irreden/ir_math.hpp>
#include <irreden/render/font_data.hpp>
#include <irreden/render/utf8.hpp>

#include <cstddef>
#include <string_view>

namespace IRPrefab::Text::detail {

struct NativeTextLayout {
    // Widest line's advance by the line count's line height.
    IRMath::ivec2 extent_ = IRMath::ivec2(0);
    // Where the next glyph would be drawn.
    IRMath::ivec2 pen_ = IRMath::ivec2(0);
};

// The glyph a codepoint draws with: its own, else '?', else none.
inline const IRRender::FontGlyph *
nativeGlyph(const IRRender::FontStrike &strike, char32_t codepoint) {
    const auto *glyph = strike.glyph(codepoint);
    return glyph != nullptr ? glyph : strike.glyph(U'?');
}

// Callback coordinates are device pixels relative to the run's top-left;
// `byteIndex` is the glyph's first byte in `text`.
template <typename Emit>
NativeTextLayout
layoutNativeText(std::string_view text, const IRRender::FontStrike &strike, int wrapPx, Emit emit) {
    IRMath::ivec2 pen(0);
    int widest = 0;
    const int lineHeight = strike.ascent_ + strike.descent_;
    for (std::size_t index = 0; index < text.size();) {
        const std::size_t byteIndex = index;
        const char32_t codepoint = IRRender::decodeUtf8(text, index);
        if (codepoint == U'\n') {
            widest = IRMath::max(widest, pen.x);
            pen.x = 0;
            pen.y += lineHeight;
            continue;
        }
        const auto *glyph = nativeGlyph(strike, codepoint);
        if (glyph == nullptr) {
            continue;
        }
        if (wrapPx > 0 && pen.x > 0 && pen.x + glyph->advance_ > wrapPx) {
            widest = IRMath::max(widest, pen.x);
            pen.x = 0;
            pen.y += lineHeight;
        }
        emit(
            *glyph,
            pen + IRMath::ivec2(glyph->bearingX_, strike.ascent_ - glyph->bearingY_),
            byteIndex
        );
        pen.x += glyph->advance_;
    }
    return {{IRMath::max(widest, pen.x), pen.y + lineHeight}, pen};
}

// Device-pixel offset from its line's start at which the glyph at
// `byteIndex` is drawn; `byteIndex == text.size()` is the caret after the run.
inline int nativeCaretPx(
    std::string_view text, std::size_t byteIndex, const IRRender::FontStrike &strike, int wrapPx
) {
    const std::size_t stop = IRMath::min(byteIndex, text.size());
    const IRMath::ivec2 pen =
        layoutNativeText(text.substr(0, stop), strike, wrapPx, [](auto &&...) {}).pen_;
    if (wrapPx > 0 && pen.x > 0 && stop < text.size() && text[stop] != '\n') {
        std::size_t next = stop;
        const auto *glyph = nativeGlyph(strike, IRRender::decodeUtf8(text, next));
        if (glyph != nullptr && pen.x + glyph->advance_ > wrapPx) {
            return 0;
        }
    }
    return pen.x;
}

// The advance a fixed-width field is sized by: a digit's, else the em's half.
inline int nativeCellAdvancePx(const IRRender::FontStrike &strike) {
    const auto *glyph = nativeGlyph(strike, U'0');
    return glyph != nullptr ? glyph->advance_ : IRMath::max(1, strike.pixelSize_ / 2);
}

} // namespace IRPrefab::Text::detail

#endif /* NATIVE_TEXT_LAYOUT_H */
