#ifndef NATIVE_TEXT_LAYOUT_H
#define NATIVE_TEXT_LAYOUT_H

#include <irreden/ir_math.hpp>
#include <irreden/render/font_data.hpp>
#include <irreden/render/utf8.hpp>

#include <string_view>

namespace IRPrefab::Text::detail {

// Callback coordinates are device pixels relative to the run's top-left.
template <typename Emit>
IRMath::ivec2
layoutNativeText(std::string_view text, const IRRender::FontStrike &strike, int wrapPx, Emit emit) {
    IRMath::ivec2 pen(0);
    int widest = 0;
    const int lineHeight = strike.ascent_ + strike.descent_;
    for (std::size_t index = 0; index < text.size();) {
        const char32_t codepoint = IRRender::decodeUtf8(text, index);
        if (codepoint == U'\n') {
            widest = IRMath::max(widest, pen.x);
            pen.x = 0;
            pen.y += lineHeight;
            continue;
        }
        const auto *glyph = strike.glyph(codepoint);
        if (glyph == nullptr) {
            glyph = strike.glyph(U'?');
        }
        if (glyph == nullptr) {
            continue;
        }
        if (wrapPx > 0 && pen.x > 0 && pen.x + glyph->advance_ > wrapPx) {
            widest = IRMath::max(widest, pen.x);
            pen.x = 0;
            pen.y += lineHeight;
        }
        emit(*glyph, pen + IRMath::ivec2(glyph->bearingX_, strike.ascent_ - glyph->bearingY_));
        pen.x += glyph->advance_;
    }
    return {IRMath::max(widest, pen.x), pen.y + lineHeight};
}

} // namespace IRPrefab::Text::detail

#endif /* NATIVE_TEXT_LAYOUT_H */
