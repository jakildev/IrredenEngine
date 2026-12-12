#ifndef WIDGET_DRAW_H
#define WIDGET_DRAW_H

#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/trixel_text.hpp>
#include <irreden/render/trixel_font.hpp>
#include <irreden/render/gui_text_batch.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>

#include <irreden/render/widget_theme.hpp>
#include <irreden/render/components/component_widget.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace IRPrefab::Widget::detail {

// Widget text renders through the batched compute path (IRPrefab::GuiText)
// at this base font size. 1 == the native glyph cell (no upscale); a widget's
// own TextSize picks the cell. A higher-resolution GUI canvas can raise this
// for larger body text without touching call sites.
constexpr int kWidgetTextFontSize = 1;

inline IRPrefab::Text::TextSpec
widgetTextSpec(IRRender::TextSize size = IRRender::TextSize::LARGE) {
    return {size, kWidgetTextFontSize, 0};
}

// The theme's text spec bound to this frame (`Text::resolve`), with every
// widget face a lookup asked for since the last call prepared. Widget systems
// resolve it once in `beginTick` and pass it to every placement helper.
inline IRPrefab::Text::TextSpec resolveThemeText(const WidgetTheme &theme) {
    IRPrefab::Text::TextSpec spec = widgetTextSpec();
    spec.font_ = theme.font_;
    spec.sizePx_ = theme.sizePx_;
    spec = IRPrefab::Text::resolve(spec);
    if (spec.native_.fonts_ != nullptr) {
        IRPrefab::Text::prepareRequestedFaces(*spec.native_.fonts_);
    }
    return spec;
}

// A widget's spec under the resolved theme spec `themeText`: the theme's font
// when it draws natively, else the lattice set the widget's own `size` names.
inline IRPrefab::Text::TextSpec
widgetTextSpec(const IRPrefab::Text::TextSpec &themeText, IRRender::TextSize size) {
    if (IRPrefab::Text::isNative(themeText)) {
        return themeText;
    }
    IRPrefab::Text::TextSpec spec = widgetTextSpec(size);
    spec.native_ = themeText.native_;
    return spec;
}

// A widget's spec when it names its own `font`: that face while it draws
// natively on the route `themeText` was resolved on, else the spec the theme
// gives `size`. The face is the one its builder prepared
// (`Text::prepareFace`), so this neither reads a singleton nor touches the
// atlas and is safe per entity; an unprepared one draws the theme's spec until
// the next `resolveThemeText` prepares it.
inline IRPrefab::Text::TextSpec widgetTextSpec(
    const IRPrefab::Text::TextSpec &themeText,
    IRRender::TextSize size,
    const IRComponents::WidgetFont &font
) {
    if (font.font_ != IRRender::kInvalidFontId) {
        if (const auto spec = IRPrefab::Text::preparedSpec(
                widgetTextSpec(),
                themeText.native_,
                font.font_,
                font.sizePx_
            )) {
            return *spec;
        }
    }
    return widgetTextSpec(themeText, size);
}

// Prepares the face `font` names for the widget that carries it.
inline void prepareWidgetFont(const IRComponents::WidgetFont &font) {
    IRPrefab::Text::prepareFace(font.font_, font.sizePx_);
}

// `IRRender::fillRect`, plus a cover over any native text queued earlier that
// the fill hides. Only a fully opaque fill covers.
inline void fillOpaque(
    IRComponents::C_TriangleCanvasTextures &canvas,
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    IRMath::Color color,
    int distance,
    IRRender::RectFillScratch &scratch,
    const IRPrefab::Text::TextSpec &themeText
) {
    IRRender::fillRect(canvas, pos, size, color, distance, scratch);
    if (themeText.native_.queue_ != nullptr && color.alpha_ == 255) {
        IRPrefab::Text::queueCover(*themeText.native_.queue_, {pos, size});
    }
}

// The chevron is a 6-wide "v" of lattice diamonds; its display spans one row
// above and below its three bitmap rows, and the width leaves room for the
// parity-alignment shift.
constexpr int kDropdownChevronWidth = 7;
constexpr int kDropdownChevronHeight = 5;
constexpr int kDropdownTextChevronGap = 1;
constexpr int kDropdownTextParityAllowance = 1;

inline int dropdownHorizontalInset(int padding) {
    return padding * 2;
}

inline int dropdownMinimumWidth(std::string_view text, int padding) {
    return dropdownHorizontalInset(padding) + kDropdownTextParityAllowance +
           IRPrefab::Text::measure(text, widgetTextSpec()).size_.x + kDropdownTextChevronGap +
           kDropdownChevronWidth + dropdownHorizontalInset(padding);
}

// Picks the background color for a widget given its interactive state.
// Centralized so every widget render system follows the same palette.
inline IRMath::Color stateBackground(
    const WidgetTheme &theme,
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetState &state
) {
    if (widget.disabled_)
        return theme.backgroundDisabled_;
    if (state.pressed_)
        return theme.backgroundPressed_;
    if (state.hovered_)
        return theme.backgroundHover_;
    return theme.backgroundIdle_;
}

inline IRMath::Color stateBorder(
    const WidgetTheme &theme,
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetState &state
) {
    if (widget.disabled_)
        return theme.borderDisabled_;
    if (state.pressed_)
        return theme.borderPressed_;
    if (state.hovered_)
        return theme.borderHover_;
    if (state.focused_)
        return theme.borderFocused_;
    return theme.borderIdle_;
}

inline IRMath::Color stateText(const WidgetTheme &theme, const IRComponents::C_Widget &widget) {
    return widget.disabled_ ? theme.textDisabled_ : theme.textIdle_;
}

} // namespace IRPrefab::Widget::detail

#endif /* WIDGET_DRAW_H */
