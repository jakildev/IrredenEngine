#ifndef COMPONENT_FONT_LIBRARY_H
#define COMPONENT_FONT_LIBRARY_H

#include <irreden/render/font_data.hpp>
#include <irreden/render/glyph_atlas.hpp>
#include <irreden/render/text_metrics.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace IRComponents {

// A face per-entity text draws in. Only its font and pixel size outlive a
// tick: strikes, chains and atlas regions are resolved again by every
// `IRPrefab::Text::resolvePreparedFaces` into `C_FontLibrary::resolvedFaces_`.
struct PreparedFace {
    IRRender::FontId font_ = IRRender::kInvalidFontId;
    int sizePx_ = 0;
};

struct FaceRequest {
    IRRender::FontId font_ = IRRender::kInvalidFontId;
    int sizePx_ = 0;
};

// Unprepared faces a frame's per-entity lookups can note for the next prepass;
// a miss past this many waits for a later frame.
constexpr std::size_t kMaxFaceRequests = 8;

struct C_FontLibrary {
    std::deque<IRRender::FontFamily> families_;
    std::unordered_map<std::string, IRRender::FontId> paths_;
    IRRender::GlyphAtlas atlas_{1024, true};
    // Non-zero at an atlas strike id whose every glyph is in `atlas_`.
    std::vector<std::uint8_t> residentStrikes_;
    std::vector<std::size_t> residentGlyphCounts_;
    // Keyed by `IRPrefab::Text::detail::faceKey`. Grows only outside entity
    // iteration (`prepareFace`, `resolvePreparedFaces`).
    std::unordered_map<std::uint64_t, PreparedFace> preparedFaces_;
    // Every prepared face bound to the screen text route, under the same key.
    // Tick-local: readable only while `resolvedSerial_ == queueSerial_`, which
    // a queue reset, `addFont` or `replaceFont` ends. Node-based, so a rehash moves no
    // spec a lookup returned.
    std::unordered_map<std::uint64_t, IRPrefab::Text::TextSpec> resolvedFaces_;
    std::uint64_t resolvedSerial_ = 0;
    std::array<FaceRequest, kMaxFaceRequests> faceRequests_{};
    std::size_t faceRequestCount_ = 0;
    IRRender::FontId builtinFont_ = IRRender::kInvalidFontId;
    // The user's text scale; 0 follows the display's content scale.
    int textScaleSetting_ = 0;
    std::uint32_t nextStrikeId_ = 1;
    std::uint64_t queueSerial_ = 1;

    void onDestroy() {
        atlas_.release();
    }
};

} // namespace IRComponents

#endif /* COMPONENT_FONT_LIBRARY_H */
