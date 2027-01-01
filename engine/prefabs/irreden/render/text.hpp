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

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace IRPrefab::Text {

inline IRComponents::C_FontLibrary &library() {
    return IREntity::singleton<IRComponents::C_FontLibrary>();
}

namespace detail {

// Prepared faces read as unresolved until the next `resolvePreparedFaces`,
// which binds them all again: a face prepared under this id, or a font that
// names it as a fallback, resolves differently now.
inline IRRender::FontId addFont(IRComponents::C_FontLibrary &fonts, IRRender::FontFamily family) {
    for (auto &strike : family.strikes_) {
        strike.atlasId_ = fonts.nextStrikeId_++;
    }
    fonts.families_.push_back(std::move(family));
    fonts.resolvedSerial_ = 0;
    return static_cast<IRRender::FontId>(fonts.families_.size());
}

inline std::uint64_t faceKey(IRRender::FontId font, int sizePx) {
    return (static_cast<std::uint64_t>(font) << 32) | static_cast<std::uint32_t>(sizePx);
}

inline const IRComponents::PreparedFace *
findPreparedFace(const IRComponents::C_FontLibrary &fonts, IRRender::FontId font, int sizePx) {
    const auto found = fonts.preparedFaces_.find(faceKey(font, sizePx));
    return found == fonts.preparedFaces_.end() ? nullptr : &found->second;
}

// Notes an unprepared face for the next `resolvePreparedFaces`. Writes one
// slot of a fixed array at most: no allocation, no growth, no upload.
inline void requestFace(IRComponents::C_FontLibrary &fonts, IRRender::FontId font, int sizePx) {
    for (std::size_t i = 0; i < fonts.faceRequestCount_; ++i) {
        const IRComponents::FaceRequest &request = fonts.faceRequests_[i];
        if (request.font_ == font && request.sizePx_ == sizePx) {
            return;
        }
    }
    if (fonts.faceRequestCount_ < fonts.faceRequests_.size()) {
        fonts.faceRequests_[fonts.faceRequestCount_++] = {font, sizePx};
    }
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
        current.outline_ == nullptr && family.outline_ == nullptr,
        "replaceFont supports bitmap font families only"
    );
    IR_ASSERT(
        family.strikes_.size() == current.strikes_.size(),
        "A replaced font keeps its strike count and atlas slots"
    );
    for (std::size_t strike = 0; strike < current.strikes_.size(); ++strike) {
        IR_ASSERT(
            current.strikes_[strike].queuedSerial_ != fonts.queueSerial_,
            "A replaced font has no strike referenced by text queued in the current frame"
        );
        const std::uint32_t atlasId = current.strikes_[strike].atlasId_;
        fonts.atlas_.evict(atlasId);
        if (atlasId < fonts.residentStrikes_.size()) {
            fonts.residentStrikes_[atlasId] = 0;
            fonts.residentGlyphCounts_[atlasId] = 0;
        }
        family.strikes_[strike].atlasId_ = atlasId;
    }
    current = std::move(family);
    fonts.resolvedSerial_ = 0;
}

inline std::filesystem::path normalizedFontPath(const std::filesystem::path &path) {
    return std::filesystem::absolute(path).lexically_normal();
}

inline IRRender::FontId loadFontInternal(
    IRComponents::C_FontLibrary &fontLibrary,
    const std::filesystem::path &requestedPath,
    std::vector<std::filesystem::path> &loading,
    std::string &error
) {
    const std::filesystem::path fontPath = normalizedFontPath(requestedPath);
    const std::string pathString = fontPath.string();
    if (const auto found = fontLibrary.paths_.find(pathString); found != fontLibrary.paths_.end()) {
        return found->second;
    }
    for (const auto &active : loading) {
        if (active == fontPath) {
            error = "font fallback cycle includes " + pathString;
            return IRRender::kInvalidFontId;
        }
    }
    loading.push_back(fontPath);

    IRRender::FontFamily family;
    if (fontPath.extension() == ".bdf") {
        auto strike = IRRender::loadBdf(fontPath);
        if (!strike) {
            error = strike.error();
            loading.pop_back();
            return IRRender::kInvalidFontId;
        }
        family.name_ = fontPath.stem().string();
        family.strikes_.push_back(std::move(*strike));
    } else if (fontPath.extension() == ".ttf" || fontPath.extension() == ".otf") {
        auto outline = IRRender::loadOutlineFont(fontPath);
        if (!outline) {
            error = outline.error();
            loading.pop_back();
            return IRRender::kInvalidFontId;
        }
        family.name_ = fontPath.stem().string();
        family.outline_ = std::move(*outline);
    } else if (fontPath.extension() == ".irfont") {
        auto loaded = IRRender::loadFontFamily(fontPath);
        if (!loaded) {
            error = loaded.error();
            loading.pop_back();
            return IRRender::kInvalidFontId;
        }
        family = std::move(*loaded);
    } else {
        error = "unsupported font file extension: " + fontPath.extension().string();
        loading.pop_back();
        return IRRender::kInvalidFontId;
    }

    for (const std::string &fallback : family.fallback_) {
        const IRRender::FontId fallbackId =
            loadFontInternal(fontLibrary, fontPath.parent_path() / fallback, loading, error);
        if (fallbackId == IRRender::kInvalidFontId) {
            loading.pop_back();
            return IRRender::kInvalidFontId;
        }
        family.fallbackFonts_.push_back(fallbackId);
    }

    const IRRender::FontId id = addFont(fontLibrary, std::move(family));
    fontLibrary.paths_.emplace(pathString, id);
    loading.pop_back();
    return id;
}

} // namespace detail

// Registers an in-memory family under no path and returns its new id.
inline IRRender::FontId addFont(IRRender::FontFamily family) {
    return detail::addFont(library(), std::move(family));
}

// Swaps a bitmap font family in place, keeping its id and atlas slots. The
// replacement lists its strikes in the same order as the font it replaces.
// It releases the atlas regions so the next queue uploads the new pixels into
// reclaimed space.
// Call only while no queued text samples any replaced strike, directly or
// through a fallback, and no caller retains a pointer or resolved spec from it.
// Prepared faces read as unresolved until the next `resolvePreparedFaces`.
inline void replaceFont(IRRender::FontId font, IRRender::FontFamily family) {
    detail::replaceFont(library(), font, std::move(family));
}

inline IRRender::FontId loadFont(std::string_view path, std::string &error) {
    error.clear();
    std::vector<std::filesystem::path> loading;
    return detail::loadFontInternal(library(), std::filesystem::path(path), loading, error);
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

inline IRRender::FontStrike *strike(
    IRComponents::C_FontLibrary &fontLibrary,
    IRRender::FontId font,
    int pixelSize,
    IRRender::FontWeight weight
) {
    if (font == IRRender::kInvalidFontId || font > fontLibrary.families_.size()) {
        return nullptr;
    }
    auto &family = fontLibrary.families_[font - 1];
    for (IRRender::FontStrike &candidate : family.strikes_) {
        if (candidate.pixelSize_ == pixelSize && candidate.weight_ == weight) {
            if (candidate.atlasId_ == 0) {
                candidate.atlasId_ = fontLibrary.nextStrikeId_++;
            }
            return &candidate;
        }
    }
    if (family.outline_ != nullptr) {
        auto rasterized = IRRender::rasterizeOutlineStrike(family.outline_, pixelSize, weight);
        if (rasterized) {
            rasterized->atlasId_ = fontLibrary.nextStrikeId_++;
            family.strikes_.push_back(std::move(*rasterized));
            return &family.strikes_.back();
        }
    }
    return nullptr;
}

inline IRRender::FontStrike *
strike(IRRender::FontId font, int pixelSize, IRRender::FontWeight weight) {
    return strike(library(), font, pixelSize, weight);
}

inline IRComponents::C_ScreenTextQueue &screenQueue() {
    return IREntity::singleton<IRComponents::C_ScreenTextQueue>();
}

constexpr std::size_t kScreenTextMinInstances = 1024;
constexpr std::size_t kScreenTextMinRuns = 128;

// Empties `queue` at a frame boundary and reserves twice the largest demand
// any frame has made, so the next frame drops nothing unless it more than
// doubles every earlier one.
inline void resetScreenQueue(
    IRComponents::C_ScreenTextQueue &queue, IRComponents::C_FontLibrary *fonts = nullptr
) {
    if (fonts != nullptr) {
        ++fonts->queueSerial_;
    }
    if (queue.droppedInstances_ > 0 || queue.demandRuns_ > queue.runBounds_.size()) {
        IRE_LOG_WARN(
            "Screen text frame dropped {} of {} glyph/cover instances and merged {} of {} runs; "
            "reserving for them from the next frame",
            queue.droppedInstances_,
            queue.demandInstances_,
            queue.demandRuns_ - queue.runBounds_.size(),
            queue.demandRuns_
        );
    }
    queue.peakInstances_ = IRMath::max(queue.peakInstances_, queue.demandInstances_);
    queue.peakRuns_ = IRMath::max(queue.peakRuns_, queue.demandRuns_);
    queue.demandInstances_ = 0;
    queue.demandRuns_ = 0;
    queue.droppedInstances_ = 0;
    queue.coverBounds_ = {};
    queue.instances_.clear();
    queue.runBounds_.clear();
    queue.instances_.reserve(IRMath::max(kScreenTextMinInstances, queue.peakInstances_ * 2));
    queue.runBounds_.reserve(IRMath::max(kScreenTextMinRuns, queue.peakRuns_ * 2));
}

// The text scale a frame draws at: `setting` when above 0, else the display's
// content scale rounded to a whole number, at least 1.
constexpr int resolveTextScale(int setting, float contentScale) {
    return setting > 0 ? setting : IRMath::max(1, IRMath::roundHalfUp(contentScale));
}

// The user's text scale, 0 to follow the display (the `gui_text_scale` config
// key). Takes effect at the next frame boundary.
inline void setTextScale(int scale) {
    IR_ASSERT(scale >= 0, "setTextScale needs 0 (follow the display) or a positive scale");
    library().textScaleSetting_ = IRMath::max(0, scale);
}

inline int textScaleSetting() {
    const auto *fonts = IREntity::singletonOrNull<IRComponents::C_FontLibrary>();
    return fonts == nullptr ? 0 : fonts->textScaleSetting_;
}

// Framebuffer pixels per window point; 1 with no window.
inline float displayContentScale() {
    if (IRRender::g_renderManager == nullptr) {
        return 1.0f;
    }
    const IRMath::vec2 scale = IRRender::windowPointsToFramebufferPx(IRMath::vec2(1.0f));
    return IRMath::max(scale.x, scale.y);
}

// The whole scale native text draws at on a route: `setting` when above 0,
// else the display's, on screen; 1 through the main framebuffer.
inline int routeTextScale(bool onScreen, int setting) {
    return onScreen ? resolveTextScale(setting, displayContentScale()) : 1;
}

// The text scale the GUI's native text draws at as things stand: a style's
// `sizePx` run is `sizePx * textScale()` device pixels. It follows the text
// scale setting, the display the window is on and the GUI's composite route,
// so read it where it is used rather than keep it. The route is the one
// registered now: before the render pipeline is registered it reads 1.
inline int textScale() {
    return routeTextScale(IRPrefab::GuiCanvas::compositesOnScreen(), textScaleSetting());
}

// Latches this frame's native text route, text scale and texel geometry at the
// frame boundary, before any text is queued (TEXT_TO_TRIXEL's `beginTick`).
// The GUI canvas's composite picks the route. On screen, SCREEN_TEXT draws in
// device pixels at the text scale. Through the main framebuffer of
// `framebufferPx` pixels, SCREEN_TEXT_TO_FRAMEBUFFER draws in its pixels at
// scale 1. Native text is off while the route's pass is not registered.
inline void latchRoute(
    IRComponents::C_ScreenTextQueue &queue,
    const IRComponents::C_FontLibrary *fonts,
    IRMath::ivec2 canvasSize,
    IRMath::vec2 framebufferPx
) {
    const bool onScreen = IRPrefab::GuiCanvas::compositesOnScreen();
    const IRMath::vec2 texels = IRMath::vec2(IRMath::max(canvasSize, IRMath::ivec2(1)));
    queue.canvasSize_ = canvasSize;
    queue.drawsToFramebuffer_ = !onScreen;
    queue.nativeEnabled_ =
        IRSystem::findSystem(
            onScreen ? IRSystem::SCREEN_TEXT : IRSystem::SCREEN_TEXT_TO_FRAMEBUFFER
        ) != IRSystem::kNullSystemId;
    queue.textScale_ = routeTextScale(onScreen, fonts == nullptr ? 0 : fonts->textScaleSetting_);
    if (!onScreen) {
        queue.canvasOriginPx_ = IRMath::vec2(0.0f);
        queue.texelScreenPx_ = framebufferPx / texels;
        return;
    }
    const bool window = IRRender::g_renderManager != nullptr;
    const IRMath::vec2 quadPixels =
        framebufferPx *
        (window ? IRMath::vec2(IRRender::getOutputScaleFactor()) : IRMath::vec2(1.0f));
    const IRMath::vec2 viewport = window ? IRMath::vec2(IRRender::getViewport()) : quadPixels;
    queue.canvasOriginPx_ = (viewport - quadPixels) * 0.5f;
    queue.texelScreenPx_ = quadPixels / texels;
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
    } else {
        ++queue.droppedInstances_;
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
    if (strikeId < fonts.residentStrikes_.size() && fonts.residentStrikes_[strikeId] != 0 &&
        fonts.residentGlyphCounts_[strikeId] == strike.glyphs_.size()) {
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
        fonts.residentGlyphCounts_.resize(strikeId + 1, 0);
    }
    fonts.residentStrikes_[strikeId] = 1;
    fonts.residentGlyphCounts_[strikeId] = strike.glyphs_.size();
}

// The strike a run at `targetPx` device pixels draws `font` from, and the whole
// factor it is drawn at. A family with an outline source uses its strike of
// exactly `targetPx` (listed, else rasterized) at factor 1. A bitmap-only
// family uses the strike S and factor k of `weight` with
// `S.pixelSize_ * k <= targetPx` that maximize the product, then S. Null when
// no strike fits.
inline NativeFace::Strike selectStrike(
    IRComponents::C_FontLibrary &fonts,
    IRRender::FontId font,
    int targetPx,
    IRRender::FontWeight weight
) {
    if (font == IRRender::kInvalidFontId || font > fonts.families_.size()) {
        return {};
    }
    IRRender::FontFamily &family = fonts.families_[font - 1];
    if (family.outline_ != nullptr) {
        IRRender::FontStrike *exact = strike(fonts, font, targetPx, weight);
        return exact == nullptr ? NativeFace::Strike{}
                                : NativeFace::Strike{exact, exact->atlasId_, 1};
    }
    IRRender::FontStrike *selected = nullptr;
    int selectedFactor = 0;
    for (IRRender::FontStrike &candidate : family.strikes_) {
        if (candidate.weight_ != weight || candidate.pixelSize_ <= 0 ||
            candidate.pixelSize_ > targetPx) {
            continue;
        }
        const int factor = targetPx / candidate.pixelSize_;
        const int product = candidate.pixelSize_ * factor;
        const int best = selected == nullptr ? 0 : selected->pixelSize_ * selectedFactor;
        if (product > best || (product == best && candidate.pixelSize_ > selected->pixelSize_)) {
            selected = &candidate;
            selectedFactor = factor;
        }
    }
    if (selected == nullptr) {
        return {};
    }
    if (selected->atlasId_ == 0) {
        selected->atlasId_ = fonts.nextStrikeId_++;
    }
    return {selected, selected->atlasId_, selectedFactor};
}

// `font`'s entry, then each fallback's in manifest order, every one selected
// at `targetPx`; a strike already in the chain is not added again.
inline void appendFallbackChain(
    IRComponents::C_FontLibrary &fonts,
    IRRender::FontId font,
    int targetPx,
    IRRender::FontWeight weight,
    std::vector<NativeFace::Strike> &chain
) {
    if (font == IRRender::kInvalidFontId || font > fonts.families_.size()) {
        return;
    }
    const NativeFace::Strike selected = selectStrike(fonts, font, targetPx, weight);
    if (selected.strike_ != nullptr) {
        const auto present = std::find_if(chain.begin(), chain.end(), [&](const auto &entry) {
            return entry.strikeId_ == selected.strikeId_;
        });
        if (present == chain.end()) {
            selected.strike_->missingGlyph();
            chain.push_back(selected);
        }
    }
    for (IRRender::FontId fallback : fonts.families_[font - 1].fallbackFonts_) {
        appendFallbackChain(fonts, fallback, targetPx, weight, chain);
    }
}

inline ResolvedNativeGlyph resolveGlyph(const NativeFace &face, char32_t codepoint) {
    return resolveNativeGlyph(face, codepoint);
}

inline ResolvedNativeGlyph resolveGlyph(
    IRComponents::C_FontLibrary &fonts,
    IRRender::FontId font,
    int targetPx,
    IRRender::FontWeight weight,
    char32_t codepoint
) {
    NativeFace face;
    appendFallbackChain(fonts, font, targetPx, weight, face.chain_);
    return resolveGlyph(face, codepoint);
}

// `resolve` in place: reuses the capacity of `spec`'s chain.
inline void bindNative(
    TextSpec &spec, IRComponents::C_ScreenTextQueue *queue, IRComponents::C_FontLibrary *fonts
) {
    std::vector<NativeFace::Strike> chain = std::move(spec.native_.chain_);
    chain.clear();
    spec.native_ = {};
    spec.native_.chain_ = std::move(chain);
    if (queue != nullptr && fonts != nullptr && queue->nativeEnabled_) {
        spec.native_.queue_ = queue;
        spec.native_.fonts_ = fonts;
        spec.native_.texelPxX_ = queue->texelScreenPx_.x;
        spec.native_.texelPxY_ = queue->texelScreenPx_.y;
        detail::appendFallbackChain(
            *fonts,
            spec.font_,
            spec.sizePx_ * queue->textScale_,
            IRRender::FontWeight::REGULAR,
            spec.native_.chain_
        );
        if (!spec.native_.chain_.empty()) {
            spec.native_.strike_ = spec.native_.chain_.front().strike_;
            spec.native_.strikeId_ = spec.native_.chain_.front().strikeId_;
            spec.native_.factor_ = spec.native_.chain_.front().factor_;
            for (const NativeFace::Strike &entry : spec.native_.chain_) {
                detail::makeStrikeResident(*fonts, *entry.strike_, entry.strikeId_);
            }
        }
    }
    if (spec.font_ != IRRender::kInvalidFontId && !isNative(spec)) {
        spec.font_ = IRRender::kInvalidFontId;
        spec.size_ = IRRender::TextSize::LARGE;
    }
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
    detail::bindNative(spec, queue, fonts);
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

// Records `font` at `sizePx` as a face per-entity text may draw in, so every
// `resolvePreparedFaces` binds it. Call where the face is chosen (a widget
// builder), never per entity.
inline void prepareFace(IRComponents::C_FontLibrary &fonts, IRRender::FontId font, int sizePx) {
    if (font != IRRender::kInvalidFontId) {
        fonts.preparedFaces_.try_emplace(
            detail::faceKey(font, sizePx),
            IRComponents::PreparedFace{font, sizePx}
        );
    }
}

inline void prepareFace(IRRender::FontId font, int sizePx) {
    if (font != IRRender::kInvalidFontId) {
        prepareFace(library(), font, sizePx);
    }
}

// Prepares every face a lookup requested since the last call, then binds each
// prepared face to this frame's screen text route as `resolve` would, making
// every strike in its fallback chain resident. Call before the per-entity
// ticks that look faces up (`Widget::detail::resolveThemeText` does, from
// every widget system's `beginTick`). The first call after a queue reset,
// `addFont` or `replaceFont` binds the whole table; a later call in the same frame binds
// only the faces prepared since, and returns at once when there are none.
// Reuses the table's nodes and chain capacity, so a steady frame allocates
// nothing here.
inline void
resolvePreparedFaces(IRComponents::C_ScreenTextQueue *queue, IRComponents::C_FontLibrary &fonts) {
    for (std::size_t i = 0; i < fonts.faceRequestCount_; ++i) {
        prepareFace(fonts, fonts.faceRequests_[i].font_, fonts.faceRequests_[i].sizePx_);
    }
    fonts.faceRequestCount_ = 0;
    // Every resolved key is a prepared one, so equal sizes mean every prepared
    // face is bound this frame.
    const bool bound = fonts.resolvedSerial_ == fonts.queueSerial_;
    if (bound && fonts.resolvedFaces_.size() == fonts.preparedFaces_.size()) {
        return;
    }
    for (const auto &[key, face] : fonts.preparedFaces_) {
        const auto [entry, added] = fonts.resolvedFaces_.try_emplace(key);
        if (bound && !added) {
            continue;
        }
        TextSpec &spec = entry->second;
        spec.size_ = IRRender::TextSize::LARGE;
        spec.font_ = face.font_;
        spec.sizePx_ = face.sizePx_;
        detail::bindNative(spec, queue, &fonts);
    }
    fonts.resolvedSerial_ = fonts.queueSerial_;
}

// The prepared face `font` at `sizePx` as this tick's `resolvePreparedFaces`
// bound it on the route `route`, or null when that route draws no native text,
// the face has no strike at `sizePx` in its font or fallbacks, or no prepass
// has run since the last queue reset. Safe per entity: one hash lookup, no
// allocation, library scan, face-table change or upload. The pointer is
// tick-local. A face nothing prepared (a widget restored from a save) reads as
// null and is requested, so the next `resolvePreparedFaces` prepares it.
inline const TextSpec *preparedSpec(const NativeFace &route, IRRender::FontId font, int sizePx) {
    if (font == IRRender::kInvalidFontId || route.queue_ == nullptr || route.fonts_ == nullptr) {
        return nullptr;
    }
    IRComponents::C_FontLibrary &fonts = *route.fonts_;
    if (fonts.resolvedSerial_ != fonts.queueSerial_) {
        return nullptr;
    }
    const auto found = fonts.resolvedFaces_.find(detail::faceKey(font, sizePx));
    if (found == fonts.resolvedFaces_.end()) {
        detail::requestFace(fonts, font, sizePx);
        return nullptr;
    }
    return isNative(found->second) ? &found->second : nullptr;
}

// The prepared face `font` at `sizePx` on the route `spec` was resolved on.
inline const TextSpec *preparedSpec(const TextSpec &spec, IRRender::FontId font, int sizePx) {
    return preparedSpec(spec.native_, font, sizePx);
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
    for (std::size_t index = 0; index < text.size();) {
        const char32_t codepoint = IRRender::decodeUtf8(text, index);
        if (codepoint == U'\n') {
            continue;
        }
        resolveNativeGlyph(spec.native_, codepoint);
    }
    for (const NativeFace::Strike &entry : spec.native_.chain_) {
        makeStrikeResident(fonts, *entry.strike_, entry.strikeId_);
    }
    const std::size_t first = queue.instances_.size();
    const std::uint32_t packed = color.toPackedRGBA();
    const std::uint32_t highlightPacked = highlight.color_.toPackedRGBA();
    const GuiRect runBounds =
        layoutNativeText(
            text,
            *spec.native_.strike_,
            spec.native_.factor_,
            nativeWrapPx(spec),
            [&](char32_t codepoint) { return resolveNativeGlyph(spec.native_, codepoint); },
            [&](const ResolvedNativeGlyph &resolved, auto pos, std::size_t byte) {
                const auto &glyph = *resolved.glyph_;
                if (glyph.width_ == 0 || glyph.height_ == 0) {
                    return;
                }
                const auto *region = fonts.atlas_.find({resolved.strikeId_, glyph.codepoint_});
                IR_ASSERT(region != nullptr, "resolve makes a native strike resident");
                if (region == nullptr) {
                    return;
                }
                resolved.strike_->queuedSerial_ = fonts.queueSerial_;
                const bool highlighted =
                    byte >= highlight.begin_ && byte < highlight.begin_ + highlight.length_;
                appendInstance(
                    queue,
                    {pos,
                     IRMath::ivec2(glyph.width_, glyph.height_) * resolved.factor_,
                     {region->x_, region->y_},
                     {region->width_, region->height_},
                     highlighted ? highlightPacked : packed,
                     IRComponents::ScreenTextKind::GLYPH,
                     static_cast<std::uint32_t>(resolved.factor_),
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
            "Native text unavailable: using lattice LARGE (requires the native text pass for "
            "the GUI route and a font strike at or below the requested size)"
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

namespace detail {

// `rect` in the queue's target pixels, grown to whole pixels.
inline GuiRect targetPixels(const IRComponents::C_ScreenTextQueue &pending, const GuiRect &rect) {
    const IRMath::ivec2 lo = IRMath::ivec2(
        IRMath::floor(pending.canvasOriginPx_ + IRMath::vec2(rect.pos_) * pending.texelScreenPx_)
    );
    const IRMath::ivec2 hi = IRMath::ivec2(
        IRMath::ceil(
            pending.canvasOriginPx_ + IRMath::vec2(rect.pos_ + rect.size_) * pending.texelScreenPx_
        )
    );
    return {lo, hi - lo};
}

inline bool
overlapsQueuedRun(const IRComponents::C_ScreenTextQueue &pending, const GuiRect &pixels) {
    for (const GuiRect &run : pending.runBounds_) {
        if (intersects(pixels, run)) {
            return true;
        }
    }
    return false;
}

// What is left of `instance` outside `hole`, both in target pixels: up to four
// pieces written to `pieces`, and their count. A glyph is cut on its own
// `scale_` grid, the hole widened to it, so a piece maps whole atlas texels.
inline int cutInstance(
    const IRComponents::ScreenTextInstance &instance,
    const GuiRect &hole,
    IRComponents::ScreenTextInstance *pieces
) {
    const bool glyph = instance.kind_ == IRComponents::ScreenTextKind::GLYPH;
    const IRMath::ivec2 step = IRMath::ivec2(glyph ? IRMath::max(1u, instance.scale_) : 1u);
    const IRMath::ivec2 size = instance.size_;
    const IRMath::ivec2 lo =
        IRMath::clamp(hole.pos_ - instance.origin_, IRMath::ivec2(0), size) / step * step;
    const IRMath::ivec2 hi = IRMath::min(
        size,
        (IRMath::clamp(hole.pos_ + hole.size_ - instance.origin_, IRMath::ivec2(0), size) + step -
         1) /
            step * step
    );
    const GuiRect remainders[4] = {
        {{0, 0}, {size.x, lo.y}},
        {{0, hi.y}, {size.x, size.y - hi.y}},
        {{0, lo.y}, {lo.x, hi.y - lo.y}},
        {{hi.x, lo.y}, {size.x - hi.x, hi.y - lo.y}},
    };
    int count = 0;
    for (const GuiRect &remainder : remainders) {
        if (isEmpty(remainder)) {
            continue;
        }
        IRComponents::ScreenTextInstance &piece = pieces[count++];
        piece = instance;
        piece.origin_ += remainder.pos_;
        piece.size_ = remainder.size_;
        if (glyph) {
            piece.atlasOrigin_ += remainder.pos_ / step;
            piece.atlasSize_ = remainder.size_ / step;
        }
    }
    return count;
}

} // namespace detail

// Only opaque GUI fills may queue a cover; translucent fills would composite
// twice. A cover is queued only over an earlier run it overlaps.
inline void queueCover(IRComponents::C_ScreenTextQueue &pending, const GuiRect &rect) {
    if (!pending.nativeEnabled_ || isEmpty(rect)) {
        return;
    }
    const GuiRect pixels = detail::targetPixels(pending, rect);
    if (detail::overlapsQueuedRun(pending, pixels)) {
        detail::appendInstance(
            pending,
            {pixels.pos_, pixels.size_, {}, {}, 0, IRComponents::ScreenTextKind::COVER, 1, 0}
        );
        pending.coverBounds_ = boundingBox(pending.coverBounds_, pixels);
    }
}

// Removes what is queued inside `rect`, glyphs and covers alike, as a GUI fill
// removes the lattice text under it. Queue order is kept. An instance the
// rect crosses is cut; with no room left for the pieces it is dropped whole.
inline void eraseUnder(IRComponents::C_ScreenTextQueue &pending, const GuiRect &rect) {
    if (!pending.nativeEnabled_ || isEmpty(rect)) {
        return;
    }
    const GuiRect hole = detail::targetPixels(pending, rect);
    // A cover reaches past the runs it hides, so the runs alone do not bound the queue.
    if (!detail::overlapsQueuedRun(pending, hole) && !intersects(hole, pending.coverBounds_)) {
        return;
    }
    auto &instances = pending.instances_;
    IRComponents::ScreenTextInstance pieces[4];
    std::size_t kept = 0;
    std::size_t total = 0;
    for (const IRComponents::ScreenTextInstance &instance : instances) {
        const int count = intersects(hole, {instance.origin_, instance.size_})
                              ? detail::cutInstance(instance, hole, pieces)
                              : 1;
        if (count > 0) {
            instances[kept++] = instance;
            total += static_cast<std::size_t>(count);
        }
    }
    pending.demandInstances_ += total - kept;
    if (total > instances.capacity()) {
        std::size_t whole = 0;
        for (std::size_t index = 0; index < kept; ++index) {
            if (!intersects(hole, {instances[index].origin_, instances[index].size_})) {
                instances[whole++] = instances[index];
            }
        }
        instances.resize(whole);
        pending.droppedInstances_ += total - whole;
        return;
    }
    instances.resize(total);
    // Back to front: a piece never lands on an instance not yet read.
    std::size_t write = total;
    for (std::size_t index = kept; index-- > 0;) {
        const IRComponents::ScreenTextInstance instance = instances[index];
        if (!intersects(hole, {instance.origin_, instance.size_})) {
            instances[--write] = instance;
            continue;
        }
        const int count = detail::cutInstance(instance, hole, pieces);
        write -= static_cast<std::size_t>(count);
        std::copy(pieces, pieces + count, instances.begin() + static_cast<std::ptrdiff_t>(write));
    }
}

// Hides the native text queued earlier under a GUI fill of `alpha`: an opaque
// fill is redrawn over it, any other erases it, since a redrawn translucent
// fill would composite twice.
inline void
hideUnder(IRComponents::C_ScreenTextQueue &pending, const GuiRect &rect, std::uint8_t alpha) {
    if (alpha == 255) {
        queueCover(pending, rect);
    } else {
        eraseUnder(pending, rect);
    }
}

inline void queueCover(const GuiRect &rect) {
    queueCover(screenQueue(), rect);
}

} // namespace IRPrefab::Text

#endif /* IR_PREFAB_TEXT_H */
