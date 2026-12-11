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

#include <cstddef>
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
        if (first + strike < fonts.residentStrikes_.size()) {
            fonts.residentStrikes_[first + strike] = 0;
        }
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

constexpr std::size_t kScreenTextMinInstances = 1024;
constexpr std::size_t kScreenTextMinRuns = 128;

// Empties `queue` at a frame boundary and reserves twice the largest demand
// any frame has made, so the next frame drops nothing unless it more than
// doubles every earlier one.
inline void resetScreenQueue(IRComponents::C_ScreenTextQueue &queue) {
    if (queue.demandInstances_ > queue.instances_.size() ||
        queue.demandRuns_ > queue.runBounds_.size()) {
        IRE_LOG_WARN(
            "Screen text frame dropped {} of {} glyph/cover instances and merged {} of {} runs; "
            "reserving for them from the next frame",
            queue.demandInstances_ - queue.instances_.size(),
            queue.demandInstances_,
            queue.demandRuns_ - queue.runBounds_.size(),
            queue.demandRuns_
        );
    }
    queue.peakInstances_ = IRMath::max(queue.peakInstances_, queue.demandInstances_);
    queue.peakRuns_ = IRMath::max(queue.peakRuns_, queue.demandRuns_);
    queue.demandInstances_ = 0;
    queue.demandRuns_ = 0;
    queue.instances_.clear();
    queue.runBounds_.clear();
    queue.instances_.reserve(IRMath::max(kScreenTextMinInstances, queue.peakInstances_ * 2));
    queue.runBounds_.reserve(IRMath::max(kScreenTextMinRuns, queue.peakRuns_ * 2));
}

namespace detail {

// Appends within the reserved capacity only; an instance past it is dropped
// and counted.
inline void appendInstance(
    IRComponents::C_ScreenTextQueue &queue, const IRComponents::ScreenTextInstance &instance
) {
    ++queue.demandInstances_;
    if (queue.instances_.size() < queue.instances_.capacity()) {
        queue.instances_.push_back(instance);
    }
}

// A run past the reserved capacity widens the last bounds instead, so a later
// cover still finds every run it overlaps.
inline void appendRunBounds(IRComponents::C_ScreenTextQueue &queue, const GuiRect &bounds) {
    ++queue.demandRuns_;
    if (queue.runBounds_.size() < queue.runBounds_.capacity()) {
        queue.runBounds_.push_back(bounds);
    } else if (!queue.runBounds_.empty()) {
        queue.runBounds_.back() = boundingBox(queue.runBounds_.back(), bounds);
    }
}

// Uploads every drawable glyph of `strike` once, so queueing its text never
// inserts into the atlas. `replaceFont` makes the strike non-resident again.
inline void makeStrikeResident(
    IRComponents::C_FontLibrary &fonts, const IRRender::FontStrike &strike, std::uint32_t strikeId
) {
    if (strikeId < fonts.residentStrikes_.size() && fonts.residentStrikes_[strikeId] != 0) {
        return;
    }
    for (const IRRender::FontGlyph &glyph : strike.glyphs_) {
        if (glyph.width_ > 0 && glyph.height_ > 0) {
            fonts.atlas_.insert(
                {strikeId, glyph.codepoint_},
                glyph.width_,
                glyph.height_,
                strike.bitmap(glyph)
            );
        }
    }
    if (strikeId >= fonts.residentStrikes_.size()) {
        fonts.residentStrikes_.resize(strikeId + 1, 0);
    }
    fonts.residentStrikes_[strikeId] = 1;
}

// The strike `font` has at exactly `sizePx` and `weight`, and its atlas key id
// (strikes numbered from 1 across every family in load order).
inline const IRRender::FontStrike *findStrike(
    const IRComponents::C_FontLibrary &fonts,
    IRRender::FontId font,
    int sizePx,
    IRRender::FontWeight weight,
    std::uint32_t &strikeId
) {
    if (font == IRRender::kInvalidFontId || font > fonts.families_.size()) {
        return nullptr;
    }
    strikeId = firstStrikeId(fonts, font);
    for (const IRRender::FontStrike &candidate : fonts.families_[font - 1].strikes_) {
        if (candidate.pixelSize_ == sizePx && candidate.weight_ == weight) {
            return &candidate;
        }
        ++strikeId;
    }
    return nullptr;
}

} // namespace detail

// Binds `spec` to this frame's screen text route. A font spec that can draw
// natively gets its strike and texel scale; one that cannot falls back to the
// lattice LARGE set, which is what `queue` would draw for it. Either way the
// spec carries the queue while native text is drawn, so an opaque fill made
// with it can queue a cover. Resolving a native spec makes its strike
// resident in the atlas. Resolve once per tick, not per entity.
inline TextSpec
resolve(TextSpec spec, IRComponents::C_ScreenTextQueue *queue, IRComponents::C_FontLibrary *fonts) {
    spec.native_ = {};
    if (queue != nullptr && fonts != nullptr && queue->nativeEnabled_) {
        spec.native_.queue_ = queue;
        spec.native_.fonts_ = fonts;
        spec.native_.texelPxX_ = queue->texelScreenPx_.x;
        spec.native_.texelPxY_ = queue->texelScreenPx_.y;
        spec.native_.strike_ = detail::findStrike(
            *fonts,
            spec.font_,
            spec.sizePx_,
            IRRender::FontWeight::REGULAR,
            spec.native_.strikeId_
        );
        if (spec.native_.strike_ != nullptr) {
            detail::makeStrikeResident(*fonts, *spec.native_.strike_, spec.native_.strikeId_);
        }
    }
    if (spec.font_ != IRRender::kInvalidFontId && !isNative(spec)) {
        spec.font_ = IRRender::kInvalidFontId;
        spec.size_ = IRRender::TextSize::LARGE;
    }
    return spec;
}

// Never creates the singletons: without a registered screen text route the
// spec resolves to the lattice.
inline TextSpec resolve(const TextSpec &spec) {
    return resolve(
        spec,
        IREntity::singletonOrNull<IRComponents::C_ScreenTextQueue>(),
        IREntity::singletonOrNull<IRComponents::C_FontLibrary>()
    );
}

namespace detail {

// A native run's placement in device pixels: the origin its glyph offsets are
// relative to, and the union of the glyph bitmaps it draws (empty for blanks).
struct NativePlacement {
    IRMath::ivec2 origin_ = IRMath::ivec2(0);
    GuiRect ink_{};
};

// The pen origin that aligns a run's `bounds` (device pixels relative to its
// pen origin) inside `box` GUI texels at `guiPosition` (0 on an axis is the
// canvas extent), centring in pixels.
inline IRMath::ivec2 nativeOrigin(
    const IRComponents::C_ScreenTextQueue &queue,
    const GuiRect &bounds,
    IRMath::ivec2 guiPosition,
    IRComponents::TextAlignH alignH,
    IRComponents::TextAlignV alignV,
    IRMath::ivec2 box
) {
    const IRMath::vec2 boxPx = IRMath::vec2(
                                   box.x > 0 ? box.x : queue.canvasSize_.x,
                                   box.y > 0 ? box.y : queue.canvasSize_.y
                               ) *
                               queue.texelScreenPx_;
    IRMath::vec2 offset(0.0f);
    if (alignH != IRComponents::TextAlignH::LEFT) {
        offset.x =
            (boxPx.x - bounds.size_.x) * (alignH == IRComponents::TextAlignH::CENTER ? 0.5f : 1.0f);
    }
    if (alignV != IRComponents::TextAlignV::TOP) {
        offset.y =
            (boxPx.y - bounds.size_.y) * (alignV == IRComponents::TextAlignV::CENTER ? 0.5f : 1.0f);
    }
    return IRMath::ivec2(
               IRMath::floor(
                   queue.canvasOriginPx_ + IRMath::vec2(guiPosition) * queue.texelScreenPx_ +
                   offset + IRMath::vec2(0.5f)
               )
           ) -
           bounds.pos_;
}

// The run `spec` (resolved native) draws, without queueing it.
inline NativePlacement placeNative(
    std::string_view text,
    IRMath::ivec2 guiPosition,
    const TextSpec &spec,
    IRComponents::TextAlignH alignH,
    IRComponents::TextAlignV alignV,
    IRMath::ivec2 box
) {
    const NativeTextLayout layout = nativeLayout(text, spec);
    NativePlacement placement{
        nativeOrigin(*spec.native_.queue_, layout.bounds_, guiPosition, alignH, alignV, box),
        layout.ink_
    };
    placement.ink_.pos_ += placement.origin_;
    return placement;
}

// The GUI texels holding device-pixel rect `pixels`.
inline GuiRect
containingTexels(const IRComponents::C_ScreenTextQueue &queue, const GuiRect &pixels) {
    if (isEmpty(pixels)) {
        return {};
    }
    const IRMath::vec2 lo =
        (IRMath::vec2(pixels.pos_) - queue.canvasOriginPx_) / queue.texelScreenPx_;
    const IRMath::vec2 hi =
        (IRMath::vec2(pixels.pos_ + pixels.size_) - queue.canvasOriginPx_) / queue.texelScreenPx_;
    const IRMath::ivec2 first = IRMath::ivec2(IRMath::floor(lo));
    return {first, IRMath::ivec2(IRMath::ceil(hi)) - first};
}

// Byte span drawn in `color_` instead of the run's colour.
struct ColorSpan {
    std::size_t begin_ = 0;
    std::size_t length_ = 0;
    IRMath::Color color_{};
};

// Queues the glyphs of a run whose `spec` resolved native; returns false (and
// queues nothing) for any other spec.
inline bool queueResolved(
    std::string_view text,
    IRMath::ivec2 guiPosition,
    const TextSpec &spec,
    IRMath::Color color,
    IRComponents::TextAlignH alignH = IRComponents::TextAlignH::LEFT,
    IRComponents::TextAlignV alignV = IRComponents::TextAlignV::TOP,
    IRMath::ivec2 box = IRMath::ivec2(0),
    ColorSpan highlight = {}
) {
    if (!isNative(spec)) {
        return false;
    }
    auto &queue = *spec.native_.queue_;
    auto &fonts = *spec.native_.fonts_;
    const auto &strike = *spec.native_.strike_;
    const std::size_t first = queue.instances_.size();
    const std::uint32_t packed = color.toPackedRGBA();
    const std::uint32_t highlightPacked = highlight.color_.toPackedRGBA();
    const GuiRect runBounds =
        layoutNativeText(
            text,
            strike,
            nativeWrapPx(spec),
            [&](const auto &glyph, auto pos, std::size_t byte) {
                if (glyph.width_ == 0 || glyph.height_ == 0) {
                    return;
                }
                const auto *region = fonts.atlas_.find({spec.native_.strikeId_, glyph.codepoint_});
                IR_ASSERT(region != nullptr, "resolve makes a native strike resident");
                if (region == nullptr) {
                    return;
                }
                const bool highlighted =
                    byte >= highlight.begin_ && byte < highlight.begin_ + highlight.length_;
                appendInstance(
                    queue,
                    {pos,
                     {glyph.width_, glyph.height_},
                     {region->x_, region->y_},
                     {region->width_, region->height_},
                     highlighted ? highlightPacked : packed,
                     IRComponents::ScreenTextKind::GLYPH,
                     1,
                     static_cast<std::uint32_t>(region->page_)}
                );
            }
        ).bounds_;
    const IRMath::ivec2 origin = nativeOrigin(queue, runBounds, guiPosition, alignH, alignV, box);
    GuiRect bounds{};
    for (std::size_t i = first; i < queue.instances_.size(); ++i) {
        auto &instance = queue.instances_[i];
        instance.origin_ += origin;
        bounds = boundingBox(bounds, {instance.origin_, instance.size_});
    }
    if (!isEmpty(bounds)) {
        appendRunBounds(queue, bounds);
    }
    return true;
}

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
    return queueResolved(
        text,
        guiPosition,
        resolve(spec, &queue, &fonts),
        color,
        alignH,
        alignV,
        box
    );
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
        detail::queueResolved(utf8, guiTexelPos, resolve(spec, &pending, &library()), color)) {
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

// Only opaque GUI fills may queue a cover; translucent fills would composite
// twice. A cover is queued only over an earlier run it overlaps.
inline void queueCover(IRComponents::C_ScreenTextQueue &pending, const GuiRect &rect) {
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
            detail::appendInstance(
                pending,
                {lo, hi - lo, {}, {}, 0, IRComponents::ScreenTextKind::COVER, 1, 0}
            );
            return;
        }
    }
}

inline void queueCover(const GuiRect &rect) {
    queueCover(screenQueue(), rect);
}

} // namespace IRPrefab::Text

#endif /* IR_PREFAB_TEXT_H */
