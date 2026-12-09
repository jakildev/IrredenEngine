#ifndef IR_PREFAB_TEXT_H
#define IR_PREFAB_TEXT_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_profile.hpp>

#include <irreden/render/components/component_font_library.hpp>
#include <irreden/render/components/component_screen_text_queue.hpp>
#include <irreden/render/components/component_text_style.hpp>
#include <irreden/render/gui_canvas.hpp>
#include <irreden/render/gui_text_batch.hpp>
#include <irreden/render/native_text_layout.hpp>
#include <irreden/render/text_metrics.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace IRPrefab::Text {

inline IRComponents::C_FontLibrary &library() {
    return IREntity::singleton<IRComponents::C_FontLibrary>();
}

namespace detail {

// Atlas strike ids number every registered strike in family order from 1, so
// a family's strikes take the ids after all earlier families' strikes.
inline std::uint32_t
firstStrikeId(const IRComponents::C_FontLibrary &fonts, IRRender::FontId font) {
    std::uint32_t strikeId = 1;
    for (std::size_t family = 0; family + 1 < font; ++family) {
        strikeId += static_cast<std::uint32_t>(fonts.families_[family].strikes_.size());
    }
    return strikeId;
}

inline void replaceFont(
    IRComponents::C_FontLibrary &fonts, IRRender::FontId font, IRRender::FontFamily family
) {
    IR_ASSERT(
        font != IRRender::kInvalidFontId && font <= fonts.families_.size(),
        "replaceFont needs a registered font"
    );
    IRRender::FontFamily &current = fonts.families_[font - 1];
    IR_ASSERT(
        family.strikes_.size() == current.strikes_.size(),
        "A replaced font keeps its strike count, which later fonts' strike ids depend on"
    );
    const std::uint32_t first = firstStrikeId(fonts, font);
    for (std::uint32_t strike = 0; strike < current.strikes_.size(); ++strike) {
        fonts.atlas_.evict(first + strike);
    }
    current = std::move(family);
}

} // namespace detail

// Registers an in-memory family under no path and returns its new id.
inline IRRender::FontId addFont(IRRender::FontFamily family) {
    auto &fontLibrary = library();
    fontLibrary.families_.push_back(std::move(family));
    return static_cast<IRRender::FontId>(fontLibrary.families_.size());
}

// Swaps the glyphs of a registered font in place, keeping its id, and
// releases its atlas regions so the next queue uploads the new pixels into
// reclaimed space. `family` has as many strikes as the font it replaces.
// Call before any text in `font` is queued this frame.
inline void replaceFont(IRRender::FontId font, IRRender::FontFamily family) {
    detail::replaceFont(library(), font, std::move(family));
}

inline IRRender::FontId loadFont(std::string_view path, std::string &error) {
    error.clear();
    auto &fontLibrary = library();
    const std::string pathString(path);
    if (const auto found = fontLibrary.paths_.find(pathString); found != fontLibrary.paths_.end()) {
        return found->second;
    }

    const std::filesystem::path fontPath(pathString);
    IRRender::FontFamily family;
    if (fontPath.extension() == ".bdf") {
        auto strike = IRRender::loadBdf(fontPath);
        if (!strike) {
            error = strike.error();
            return IRRender::kInvalidFontId;
        }
        family.name_ = fontPath.stem().string();
        family.strikes_.push_back(std::move(*strike));
    } else if (fontPath.extension() == ".irfont") {
        auto loaded = IRRender::loadFontFamily(fontPath);
        if (!loaded) {
            error = loaded.error();
            return IRRender::kInvalidFontId;
        }
        family = std::move(*loaded);
    } else {
        error = "unsupported font file extension: " + fontPath.extension().string();
        return IRRender::kInvalidFontId;
    }

    const IRRender::FontId id = addFont(std::move(family));
    fontLibrary.paths_.emplace(pathString, id);
    return id;
}

inline IRRender::FontId loadFont(std::string_view path) {
    std::string error;
    const IRRender::FontId id = loadFont(path, error);
    if (id == IRRender::kInvalidFontId) {
        IRE_LOG_WARN("IRPrefab::Text::loadFont: {}", error);
    }
    return id;
}

inline IRRender::FontId builtinFont() {
    auto &fontLibrary = library();
    if (fontLibrary.builtinFont_ == IRRender::kInvalidFontId) {
        fontLibrary.builtinFont_ = loadFont("data/fonts/irreden_mono/irreden_mono.irfont");
    }
    return fontLibrary.builtinFont_;
}

inline const IRRender::FontStrike *
strike(IRRender::FontId font, int pixelSize, IRRender::FontWeight weight) {
    auto &fontLibrary = library();
    if (font == IRRender::kInvalidFontId || font > fontLibrary.families_.size()) {
        return nullptr;
    }
    for (const IRRender::FontStrike &candidate : fontLibrary.families_[font - 1].strikes_) {
        if (candidate.pixelSize_ == pixelSize && candidate.weight_ == weight) {
            return &candidate;
        }
    }
    return nullptr;
}

inline IRComponents::C_ScreenTextQueue &screenQueue() {
    return IREntity::singleton<IRComponents::C_ScreenTextQueue>();
}

namespace detail {

inline bool queueNative(
    IRComponents::C_ScreenTextQueue &queue,
    IRComponents::C_FontLibrary &fonts,
    std::string_view text,
    IRMath::ivec2 guiPosition,
    const TextSpec &spec,
    IRMath::Color color,
    IRComponents::TextAlignH alignH = IRComponents::TextAlignH::LEFT,
    IRComponents::TextAlignV alignV = IRComponents::TextAlignV::TOP,
    IRMath::ivec2 box = IRMath::ivec2(0)
) {
    if (!queue.nativeEnabled_ || spec.font_ == IRRender::kInvalidFontId ||
        spec.font_ > fonts.families_.size()) {
        return false;
    }
    std::uint32_t strikeId = firstStrikeId(fonts, spec.font_);
    const IRRender::FontStrike *selected = nullptr;
    for (const auto &candidate : fonts.families_[spec.font_ - 1].strikes_) {
        if (candidate.pixelSize_ == spec.sizePx_ &&
            candidate.weight_ == IRRender::FontWeight::REGULAR) {
            selected = &candidate;
            break;
        }
        ++strikeId;
    }
    if (selected == nullptr) {
        return false;
    }
    const auto &strike = *selected;
    const int wrap = spec.wrapWidth_ < 0 ? queue.canvasSize_.x - guiPosition.x : spec.wrapWidth_;
    const int wrapPx = static_cast<int>(IRMath::floor(wrap * queue.texelScreenPx_.x));
    const std::size_t first = queue.instances_.size();
    const auto required = first + text.size();
    if (required > queue.instances_.capacity()) {
        queue.instances_.reserve(IRMath::max(required, queue.instances_.capacity() * 2));
    }
    const IRMath::ivec2 extent =
        layoutNativeText(text, strike, wrapPx, [&](const auto &glyph, auto pos) {
            if (glyph.width_ == 0 || glyph.height_ == 0) {
                return;
            }
            const IRRender::GlyphAtlasKey key{strikeId, glyph.codepoint_};
            const auto *region = fonts.atlas_.find(key);
            if (region == nullptr) {
                region =
                    &fonts.atlas_.insert(key, glyph.width_, glyph.height_, strike.bitmap(glyph));
            }
            queue.instances_.push_back(
                {pos,
                 {glyph.width_, glyph.height_},
                 {region->x_, region->y_},
                 {region->width_, region->height_},
                 color.toPackedRGBA(),
                 IRComponents::ScreenTextKind::GLYPH,
                 1,
                 static_cast<std::uint32_t>(region->page_)}
            );
        });
    const IRMath::vec2 boxPx = IRMath::vec2(
                                   box.x > 0 ? box.x : queue.canvasSize_.x,
                                   box.y > 0 ? box.y : queue.canvasSize_.y
                               ) *
                               queue.texelScreenPx_;
    IRMath::vec2 offset(0.0f);
    if (alignH != IRComponents::TextAlignH::LEFT) {
        offset.x =
            (boxPx.x - extent.x) * (alignH == IRComponents::TextAlignH::CENTER ? 0.5f : 1.0f);
    }
    if (alignV != IRComponents::TextAlignV::TOP) {
        offset.y =
            (boxPx.y - extent.y) * (alignV == IRComponents::TextAlignV::CENTER ? 0.5f : 1.0f);
    }
    const IRMath::ivec2 origin = IRMath::ivec2(
        IRMath::floor(
            queue.canvasOriginPx_ + IRMath::vec2(guiPosition) * queue.texelScreenPx_ + offset +
            IRMath::vec2(0.5f)
        )
    );
    GuiRect bounds{};
    for (std::size_t i = first; i < queue.instances_.size(); ++i) {
        auto &instance = queue.instances_[i];
        instance.origin_ += origin;
        bounds = boundingBox(bounds, {instance.origin_, instance.size_});
    }
    if (!isEmpty(bounds)) {
        queue.runBounds_.push_back(bounds);
    }
    return true;
}

inline void warnFallback(bool &warned) {
    if (!warned) {
        IRE_LOG_WARN(
            "Native text unavailable: using lattice LARGE (requires SCREEN_TEXT, screen GUI "
            "composite and an exact font strike)"
        );
        warned = true;
    }
}

} // namespace detail

// Queue after TEXT_TO_TRIXEL clears the GUI canvas and before SCREEN_TEXT.
inline void
queue(std::string_view utf8, IRMath::ivec2 guiTexelPos, const TextSpec &spec, IRMath::Color color) {
    auto &pending = screenQueue();
    if (spec.font_ != IRRender::kInvalidFontId &&
        detail::queueNative(pending, library(), utf8, guiTexelPos, spec, color)) {
        return;
    }
    if (spec.font_ != IRRender::kInvalidFontId) {
        detail::warnFallback(pending.warnedFallback_);
    }
    const auto &canvas =
        IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(IRRender::getCanvas("gui"));
    GuiText::queueGuiText(
        pending.latticeCommands_,
        utf8,
        guiTexelPos,
        canvas.size_,
        color,
        spec.fontSize_,
        IRComponents::TextAlignH::LEFT,
        IRComponents::TextAlignV::TOP,
        0,
        0,
        spec.wrapWidth_,
        spec.font_ != IRRender::kInvalidFontId ? IRRender::TextSize::LARGE : spec.size_
    );
    GuiText::dispatchGuiText(pending.latticeCommands_);
}

// Only opaque GUI fills may queue a cover; translucent fills would composite twice.
inline void queueCover(const GuiRect &rect) {
    auto &pending = screenQueue();
    if (!pending.nativeEnabled_ || isEmpty(rect)) {
        return;
    }
    const IRMath::ivec2 lo = IRMath::ivec2(
        IRMath::floor(pending.canvasOriginPx_ + IRMath::vec2(rect.pos_) * pending.texelScreenPx_)
    );
    const IRMath::ivec2 hi = IRMath::ivec2(
        IRMath::ceil(
            pending.canvasOriginPx_ + IRMath::vec2(rect.pos_ + rect.size_) * pending.texelScreenPx_
        )
    );
    const GuiRect pixels{lo, hi - lo};
    for (const GuiRect &run : pending.runBounds_) {
        if (intersects(pixels, run)) {
            pending.instances_.push_back(
                {lo, hi - lo, {}, {}, 0, IRComponents::ScreenTextKind::COVER, 1, 0}
            );
            return;
        }
    }
}

} // namespace IRPrefab::Text

#endif /* IR_PREFAB_TEXT_H */
