#ifndef COMPONENT_FONT_LIBRARY_H
#define COMPONENT_FONT_LIBRARY_H

#include <irreden/render/font_data.hpp>
#include <irreden/render/glyph_atlas.hpp>

#include <deque>
#include <string>
#include <unordered_map>

namespace IRComponents {

struct C_FontLibrary {
    std::deque<IRRender::FontFamily> families_;
    std::unordered_map<std::string, IRRender::FontId> paths_;
    IRRender::GlyphAtlas atlas_{1024, true};
    IRRender::FontId builtinFont_ = IRRender::kInvalidFontId;

    void onDestroy() {
        atlas_.release();
    }
};

} // namespace IRComponents

#endif /* COMPONENT_FONT_LIBRARY_H */
