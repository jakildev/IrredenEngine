#ifndef IR_PREFAB_TEXT_SIZE_STEPS_H
#define IR_PREFAB_TEXT_SIZE_STEPS_H

// The style sizes a font draws without replicating a strike, and a step
// through them.
//
// A bitmap family draws `sizePx` at text scale N from the strike S and whole
// factor k with `S * k <= sizePx * N` that maximize the product, so only a
// size whose `sizePx * N` is itself a strike is drawn at factor 1. Every
// other size is a smaller strike, replicated when k is above 1.

#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>

#include <irreden/render/components/component_font_library.hpp>
#include <irreden/render/font_data.hpp>

#include <algorithm>
#include <span>
#include <vector>

namespace IRPrefab::Text {

// The style sizes whose run at `textScale` is exactly one of
// `strikePixelSizes` device pixels: every `strikePx / textScale` that is
// whole, ascending, without repeats.
inline std::vector<int> strikeSizes(std::span<const int> strikePixelSizes, int textScale) {
    IR_ASSERT(textScale > 0, "strikeSizes needs a text scale above zero");
    std::vector<int> sizes;
    if (textScale <= 0) {
        return sizes;
    }
    for (const int strikePx : strikePixelSizes) {
        if (strikePx > 0 && strikePx % textScale == 0) {
            sizes.push_back(strikePx / textScale);
        }
    }
    std::sort(sizes.begin(), sizes.end());
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    return sizes;
}

// The entry of ascending `sizes` next above `sizePx` (`direction` above 0) or
// next below it (`direction` below 0). `sizePx` itself when no entry lies
// that way or `direction` is 0, so a size at or past an end of the list stays.
constexpr int stepSize(std::span<const int> sizes, int sizePx, int direction) {
    if (direction > 0) {
        for (const int size : sizes) {
            if (size > sizePx) {
                return size;
            }
        }
    } else if (direction < 0) {
        for (auto size = sizes.rbegin(); size != sizes.rend(); ++size) {
            if (*size < sizePx) {
                return *size;
            }
        }
    }
    return sizePx;
}

namespace detail {

// Calls `visit(sizePx)` with the style size of each regular strike of `font`
// (the weight native text draws) whose pixel size `textScale` divides, in the
// family's strike order. Nothing for an unregistered font, a family with an
// outline source, or a text scale below 1.
template <typename Visit>
void forEachStrikeSize(
    const IRComponents::C_FontLibrary &fonts, IRRender::FontId font, int textScale, Visit &&visit
) {
    if (textScale <= 0 || font == IRRender::kInvalidFontId || font > fonts.families_.size()) {
        return;
    }
    const IRRender::FontFamily &family = fonts.families_[font - 1];
    if (family.outline_ != nullptr) {
        return;
    }
    for (const IRRender::FontStrike &strike : family.strikes_) {
        if (strike.weight_ == IRRender::FontWeight::REGULAR && strike.pixelSize_ > 0 &&
            strike.pixelSize_ % textScale == 0) {
            visit(strike.pixelSize_ / textScale);
        }
    }
}

} // namespace detail

// The style sizes `font` draws at factor 1 from one of its own regular
// strikes when the text scale is `textScale`, ascending. Empty for an
// unregistered font and for a family with an outline source, which rasterizes
// every size and so has no list to keep to.
inline std::vector<int>
strikeSizes(const IRComponents::C_FontLibrary &fonts, IRRender::FontId font, int textScale) {
    IR_ASSERT(textScale > 0, "strikeSizes needs a text scale above zero");
    std::vector<int> sizes;
    detail::forEachStrikeSize(fonts, font, textScale, [&sizes](int size) {
        sizes.push_back(size);
    });
    std::sort(sizes.begin(), sizes.end());
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    return sizes;
}

// The `strikeSizes` entry of `font` at `textScale` next above `sizePx`, or 0
// when none is. Walks the list from 0 without building it.
inline int strikeSizeAbove(
    const IRComponents::C_FontLibrary &fonts, IRRender::FontId font, int textScale, int sizePx
) {
    int above = 0;
    detail::forEachStrikeSize(fonts, font, textScale, [&above, sizePx](int size) {
        if (size > sizePx && (above == 0 || size < above)) {
            above = size;
        }
    });
    return above;
}

// The `strikeSizes` entry of `font` at `textScale` nearest `sizePx`, the
// smaller of two equally near. `sizePx` itself when the font lists none: an
// unregistered font, a family with an outline source, or a text scale that
// divides none of its strikes. Allocates nothing, so a system may ask once a
// tick.
inline int nearestStrikeSize(
    const IRComponents::C_FontLibrary &fonts, IRRender::FontId font, int textScale, int sizePx
) {
    int nearest = sizePx;
    int nearestDistance = -1;
    detail::forEachStrikeSize(fonts, font, textScale, [&](int size) {
        const int distance = IRMath::abs(size - sizePx);
        if (nearestDistance < 0 || distance < nearestDistance ||
            (distance == nearestDistance && size < nearest)) {
            nearest = size;
            nearestDistance = distance;
        }
    });
    return nearest;
}

// `sizePx` moved one step in `direction` for `font` at `textScale`: through
// `strikeSizes` for a bitmap family, by one pixel for a family with an outline
// source: never below 1, and never above the largest size whose run at
// `textScale` the rasterizer draws (`kMaxOutlineStrikePixelSize` device
// pixels). `sizePx` itself for an unregistered font.
inline int stepSize(
    const IRComponents::C_FontLibrary &fonts,
    IRRender::FontId font,
    int textScale,
    int sizePx,
    int direction
) {
    if (font == IRRender::kInvalidFontId || font > fonts.families_.size()) {
        return sizePx;
    }
    if (fonts.families_[font - 1].outline_ != nullptr) {
        const int largest = IRRender::kMaxOutlineStrikePixelSize / IRMath::max(textScale, 1);
        if (direction > 0) {
            return sizePx >= 0 && sizePx < largest ? sizePx + 1 : sizePx;
        }
        return direction < 0 && sizePx > 1 ? sizePx - 1 : sizePx;
    }
    return stepSize(strikeSizes(fonts, font, textScale), sizePx, direction);
}

} // namespace IRPrefab::Text

#endif /* IR_PREFAB_TEXT_SIZE_STEPS_H */
