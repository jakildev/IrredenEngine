#ifndef IR_PREFAB_TEXT_METRICS_H
#define IR_PREFAB_TEXT_METRICS_H

// The one way to measure text outside the text module: callers describe a run
// with a TextSpec and never multiply a glyph cell by a character count, so a
// font with its own advances can stand behind these functions unchanged.
// Every extent is in GUI texels. On the lattice path the line breaks are the
// ones the GUI text batch makes (IRPrefab::GuiText::expandTextToCommands); a
// spec `Text::resolve` (text.hpp) bound to a native strike is laid out in
// device pixels and reported as the whole texels that contain it.

#include <irreden/ir_math.hpp>
#include <irreden/render/trixel_font.hpp>
#include <irreden/render/font_data.hpp>
#include <irreden/render/native_text_layout.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace IRComponents {
struct C_ScreenTextQueue;
struct C_FontLibrary;
} // namespace IRComponents

namespace IRPrefab::Text {

// What `Text::resolve` binds a spec to for one frame. `queue_` and `fonts_`
// are set whenever native text is drawn this frame (so opaque fills can queue
// covers); `strike_` only when the spec itself draws natively.
struct NativeFace {
    struct Strike {
        IRRender::FontStrike *strike_ = nullptr;
        std::uint32_t strikeId_ = 0;
    };

    IRRender::FontStrike *strike_ = nullptr;
    std::uint32_t strikeId_ = 0;
    std::vector<Strike> chain_;
    // Device pixels per GUI texel.
    float texelPxX_ = 1.0f;
    float texelPxY_ = 1.0f;
    IRComponents::C_ScreenTextQueue *queue_ = nullptr;
    IRComponents::C_FontLibrary *fonts_ = nullptr;
};

struct TextSpec {
    IRRender::TextSize size_ = IRRender::TextSize::LARGE;
    // Whole-texel upscale of every glyph cell.
    int fontSize_ = 1;
    // A line breaks before it would pass this many texels; <= 0 never wraps.
    int wrapWidth_ = 0;
    IRRender::FontId font_ = IRRender::kInvalidFontId;
    int sizePx_ = 12;
    NativeFace native_{};
};

constexpr bool isNative(const TextSpec &spec) {
    return spec.native_.strike_ != nullptr;
}

struct TextExtent {
    IRMath::ivec2 size_ = IRMath::ivec2(0);
    int lineCount_ = 1;
};

namespace detail {

// Whole texels covering `px` device pixels at `texelPx` pixels per texel.
constexpr int texelsCovering(int px, float texelPx) {
    const float texels = static_cast<float>(px) / texelPx;
    const int whole = static_cast<int>(texels);
    return whole + (static_cast<float>(whole) < texels ? 1 : 0);
}

// The texel holding device-pixel offset `px`.
constexpr int texelContaining(int px, float texelPx) {
    return static_cast<int>(static_cast<float>(px) / texelPx);
}

constexpr int nativeWrapPx(const TextSpec &spec) {
    return spec.wrapWidth_ > 0
               ? static_cast<int>(static_cast<float>(spec.wrapWidth_) * spec.native_.texelPxX_)
               : 0;
}

constexpr int nativeLineHeightPx(const TextSpec &spec) {
    return spec.native_.strike_->ascent_ + spec.native_.strike_->descent_;
}

inline NativeTextLayout nativeLayout(std::string_view text, const TextSpec &spec) {
    return layoutNativeText(
        text,
        *spec.native_.strike_,
        nativeWrapPx(spec),
        [&](char32_t codepoint) {
            for (const NativeFace::Strike &entry : spec.native_.chain_) {
                if (IRRender::FontGlyph *glyph = entry.strike_->glyph(codepoint);
                    glyph != nullptr) {
                    return ResolvedNativeGlyph{entry.strike_, glyph, entry.strikeId_};
                }
            }
            if (spec.native_.chain_.empty()) {
                return ResolvedNativeGlyph{
                    spec.native_.strike_,
                    spec.native_.strike_->glyph(codepoint),
                    spec.native_.strikeId_
                };
            }
            const NativeFace::Strike &primary = spec.native_.chain_.front();
            return ResolvedNativeGlyph{
                primary.strike_,
                &primary.strike_->missingGlyph(),
                primary.strikeId_
            };
        },
        [](auto &&...) {}
    );
}

struct ScaledMetrics {
    int width_;
    int spacingX_;
    int spacingY_;
    int stepX_;
    int stepY_;
};

constexpr ScaledMetrics scaledMetrics(const TextSpec &spec) {
    const IRRender::GlyphMetrics metrics = IRRender::glyphMetrics(spec.size_);
    return {
        metrics.width_ * spec.fontSize_,
        metrics.spacingX_ * spec.fontSize_,
        metrics.spacingY_ * spec.fontSize_,
        metrics.stepX_ * spec.fontSize_,
        metrics.stepY_ * spec.fontSize_
    };
}

struct LayoutCursor {
    int x_ = 0;
    int widestLine_ = 0;
    int lineCount_ = 1;

    void breakLine() {
        widestLine_ = IRMath::max(widestLine_, x_);
        x_ = 0;
        ++lineCount_;
    }
};

// Advance of the word that starts at byte `first`, up to the next space or newline.
inline int wordAdvance(std::string_view text, std::size_t first, int stepX) {
    int width = 0;
    for (std::size_t i = first; i < text.size() && text[i] != ' ' && text[i] != '\n'; ++i) {
        width += stepX;
    }
    return width;
}

// Whether a drawn glyph `c` starts a new line because its cell would cross the wrap.
inline bool
glyphWrapsBefore(const LayoutCursor &cursor, char c, const ScaledMetrics &metrics, int wrap) {
    return wrap > 0 && c != ' ' && c != '\n' && cursor.x_ + metrics.width_ > wrap;
}

// Moves `cursor` past byte `i`. A space that would push the next word over
// the wrap ends the line and is not drawn.
inline void advancePast(
    LayoutCursor &cursor,
    std::string_view text,
    std::size_t i,
    const ScaledMetrics &metrics,
    int wrap
) {
    const char c = text[i];
    if (c == '\n') {
        cursor.breakLine();
        return;
    }
    if (wrap > 0 && c == ' ' &&
        cursor.x_ + metrics.stepX_ + wordAdvance(text, i + 1, metrics.stepX_) > wrap) {
        cursor.breakLine();
        return;
    }
    if (glyphWrapsBefore(cursor, c, metrics, wrap)) {
        cursor.breakLine();
    }
    cursor.x_ += metrics.stepX_;
}

} // namespace detail

// Inked extent of `text`: the widest line without its trailing glyph gap, by
// the line count's glyph block. Empty text is one line tall and zero wide.
// A native run is the whole texels holding its advance box and every glyph
// bitmap it draws, so a box this size at the run's position contains it.
inline TextExtent measure(std::string_view text, const TextSpec &spec) {
    if (isNative(spec)) {
        const detail::NativeTextLayout layout = detail::nativeLayout(text, spec);
        return {
            IRMath::ivec2(
                detail::texelsCovering(layout.bounds_.size_.x, spec.native_.texelPxX_),
                detail::texelsCovering(layout.bounds_.size_.y, spec.native_.texelPxY_)
            ),
            layout.extent_.y / detail::nativeLineHeightPx(spec)
        };
    }
    const detail::ScaledMetrics metrics = detail::scaledMetrics(spec);
    detail::LayoutCursor cursor;
    for (std::size_t i = 0; i < text.size(); ++i) {
        detail::advancePast(cursor, text, i, metrics, spec.wrapWidth_);
    }
    const int widest = IRMath::max(cursor.widestLine_, cursor.x_);
    return {
        IRMath::ivec2(
            widest > 0 ? widest - metrics.spacingX_ : 0,
            cursor.lineCount_ * metrics.stepY_ - metrics.spacingY_
        ),
        cursor.lineCount_
    };
}

// Horizontal offset from the start of its line at which the glyph at
// `byteIndex` is drawn; `byteIndex == text.size()` is the caret after the run.
inline int caretOffset(std::string_view text, std::size_t byteIndex, const TextSpec &spec) {
    if (isNative(spec)) {
        // A bitmap overhanging the pen's left puts the pen right of the run's position.
        return detail::texelContaining(
            detail::nativeCaretPx(
                text,
                byteIndex,
                *spec.native_.strike_,
                detail::nativeWrapPx(spec),
                [&](char32_t codepoint) {
                    for (const NativeFace::Strike &entry : spec.native_.chain_) {
                        if (IRRender::FontGlyph *glyph = entry.strike_->glyph(codepoint);
                            glyph != nullptr) {
                            return detail::ResolvedNativeGlyph{
                                entry.strike_,
                                glyph,
                                entry.strikeId_
                            };
                        }
                    }
                    if (spec.native_.chain_.empty()) {
                        return detail::ResolvedNativeGlyph{
                            spec.native_.strike_,
                            spec.native_.strike_->glyph(codepoint),
                            spec.native_.strikeId_
                        };
                    }
                    const NativeFace::Strike &primary = spec.native_.chain_.front();
                    return detail::ResolvedNativeGlyph{
                        primary.strike_,
                        &primary.strike_->missingGlyph(),
                        primary.strikeId_
                    };
                }
            ) - detail::nativeLayout(text, spec).bounds_.pos_.x,
            spec.native_.texelPxX_
        );
    }
    const detail::ScaledMetrics metrics = detail::scaledMetrics(spec);
    const std::size_t stop = IRMath::min(byteIndex, text.size());
    detail::LayoutCursor cursor;
    for (std::size_t i = 0; i < stop; ++i) {
        detail::advancePast(cursor, text, i, metrics, spec.wrapWidth_);
    }
    if (stop < text.size() &&
        detail::glyphWrapsBefore(cursor, text[stop], metrics, spec.wrapWidth_)) {
        return 0;
    }
    return cursor.x_;
}

// Distance between the tops of consecutive lines.
constexpr int lineHeight(const TextSpec &spec) {
    if (isNative(spec)) {
        return detail::texelsCovering(detail::nativeLineHeightPx(spec), spec.native_.texelPxY_);
    }
    return detail::scaledMetrics(spec).stepY_;
}

// Height of a block of `lineCount` lines, the same as measuring that many lines.
constexpr int blockHeight(int lineCount, const TextSpec &spec) {
    if (isNative(spec)) {
        return detail::texelsCovering(
            lineCount * detail::nativeLineHeightPx(spec),
            spec.native_.texelPxY_
        );
    }
    const detail::ScaledMetrics metrics = detail::scaledMetrics(spec);
    return lineCount * metrics.stepY_ - metrics.spacingY_;
}

// Advance of one character, for a field sized by a character count.
constexpr int advance(const TextSpec &spec) {
    if (isNative(spec)) {
        return detail::texelsCovering(
            detail::nativeCellAdvancePx(*spec.native_.strike_),
            spec.native_.texelPxX_
        );
    }
    return detail::scaledMetrics(spec).stepX_;
}

} // namespace IRPrefab::Text

#endif /* IR_PREFAB_TEXT_METRICS_H */
