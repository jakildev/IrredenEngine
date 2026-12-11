#ifndef COMPONENT_FONT_LIBRARY_H
#define COMPONENT_FONT_LIBRARY_H

#include <irreden/render/font_data.hpp>
#include <irreden/render/glyph_atlas.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace IRComponents {

struct C_FontLibrary {
    std::deque<IRRender::FontFamily> families_;
    std::unordered_map<std::string, IRRender::FontId> paths_;
    IRRender::GlyphAtlas atlas_{1024, true};
    // Non-zero at an atlas strike id whose every glyph is in `atlas_`.
    std::vector<std::uint8_t> residentStrikes_;
    std::vector<std::size_t> residentGlyphCounts_;
    IRRender::FontId builtinFont_ = IRRender::kInvalidFontId;
    std::uint32_t nextStrikeId_ = 1;
    std::uint64_t queueSerial_ = 1;

    void onDestroy() {
        atlas_.release();
    }
};

} // namespace IRComponents

#endif /* COMPONENT_FONT_LIBRARY_H */
