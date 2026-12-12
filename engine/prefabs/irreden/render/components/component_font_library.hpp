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

// A face per-entity text draws in, bound ahead of the ticks that queue it:
// `chain_` is the font's fallback chain at `sizePx_` (empty when neither the
// font nor a fallback has a strike there), every strike resident in the atlas.
// `addFont` binds the faces of its font; `replaceFont` rebinds every face.
struct PreparedFace {
    IRRender::FontId font_ = IRRender::kInvalidFontId;
    int sizePx_ = 0;
    std::vector<IRPrefab::Text::NativeFace::Strike> chain_;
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
    // iteration (`prepareFace`, `prepareRequestedFaces`); node-based, so a
    // rehash moves no face.
    std::unordered_map<std::uint64_t, PreparedFace> preparedFaces_;
    std::array<FaceRequest, kMaxFaceRequests> faceRequests_{};
    std::size_t faceRequestCount_ = 0;
    IRRender::FontId builtinFont_ = IRRender::kInvalidFontId;
    std::uint32_t nextStrikeId_ = 1;
    std::uint64_t queueSerial_ = 1;

    void onDestroy() {
        atlas_.release();
    }
};

} // namespace IRComponents

#endif /* COMPONENT_FONT_LIBRARY_H */
