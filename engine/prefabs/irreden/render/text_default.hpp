#ifndef IR_PREFAB_TEXT_DEFAULT_H
#define IR_PREFAB_TEXT_DEFAULT_H

#include <irreden/ir_profile.hpp>

#include <irreden/render/font_data.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/widget_theme.hpp>

namespace IRPrefab::Text {

// Whether `font` names a family registered in the library.
inline bool isLoaded(IRRender::FontId font) {
    return font != IRRender::kInvalidFontId && font <= library().families_.size();
}

// The font and pixel size text takes when its caller names none: every
// widget's text (the widget theme's font) and a Lua font spec that leaves out
// `font` or `size`. kInvalidFontId returns widgets to their lattice sets.
// Widget systems read it each frame, so it applies from the next frame.
inline void setDefault(IRRender::FontId font, int sizePx) {
    IR_ASSERT(
        font == IRRender::kInvalidFontId || isLoaded(font),
        "setDefault needs a registered font or kInvalidFontId"
    );
    IR_ASSERT(sizePx > 0, "setDefault needs a positive pixel size");
    IRPrefab::Widget::WidgetTheme &theme = IRPrefab::Widget::defaultTheme();
    theme.font_ = font;
    theme.sizePx_ = sizePx;
}

inline IRRender::FontId defaultFont() {
    return IRPrefab::Widget::defaultTheme().font_;
}

inline int defaultSizePx() {
    return IRPrefab::Widget::defaultTheme().sizePx_;
}

} // namespace IRPrefab::Text

#endif /* IR_PREFAB_TEXT_DEFAULT_H */
