#ifndef COMPONENT_WIDGET_THEME_H
#define COMPONENT_WIDGET_THEME_H

#include <irreden/ir_math.hpp>
#include <irreden/input/ir_input_types.hpp>
#include <irreden/render/font_data.hpp>

namespace IRPrefab::Widget {

// Visual styling shared by every widget in a creation. Backs the
// `C_WidgetTheme` singleton below; widgets read from it at render time. The
// values lock in the look of the editor for every Phase 0 — Phase 10
// implementation that builds on top, so additions should be additive
// (new fields default to existing-color values) and renames are
// breaking.
struct WidgetTheme {
    // Surfaces
    IRMath::Color backgroundIdle_ = IRMath::Color{40, 44, 56, 255};
    IRMath::Color backgroundHover_ = IRMath::Color{60, 68, 88, 255};
    IRMath::Color backgroundPressed_ = IRMath::Color{90, 100, 124, 255};
    IRMath::Color backgroundDisabled_ = IRMath::Color{32, 34, 40, 255};
    IRMath::Color panelBackground_ = IRMath::Color{24, 26, 34, 220};
    IRMath::Color panelTitleBackground_ = IRMath::Color{52, 58, 76, 255};

    // Borders
    IRMath::Color borderIdle_ = IRMath::Color{96, 108, 132, 255};
    IRMath::Color borderHover_ = IRMath::Color{160, 200, 240, 255};
    IRMath::Color borderPressed_ = IRMath::Color{220, 240, 255, 255};
    IRMath::Color borderFocused_ = IRMath::Color{240, 200, 120, 255};
    IRMath::Color borderDisabled_ = IRMath::Color{64, 68, 80, 255};
    IRMath::Color focusRing_ = borderFocused_;
    IRMath::Color hintBackground_ = IRMath::Color{52, 60, 80, 255};
    IRMath::Color hintFocusedBackground_ = IRMath::Color{90, 100, 124, 255};
    IRMath::Color hintText_ = IRMath::Color{240, 240, 240, 255};
    IRInput::KeyModifierMask hintModifier_ = IRInput::kModifierAlt;

    // Text
    IRMath::Color textIdle_ = IRMath::Color{220, 224, 232, 255};
    IRMath::Color textDisabled_ = IRMath::Color{120, 124, 132, 255};
    IRMath::Color matchText_ = borderFocused_;

    // Slider track / thumb
    IRMath::Color sliderTrack_ = IRMath::Color{72, 80, 96, 255};
    IRMath::Color sliderThumbIdle_ = IRMath::Color{160, 168, 180, 255};
    IRMath::Color sliderThumbHover_ = IRMath::Color{210, 220, 240, 255};

    // Checkbox fill (when checked)
    IRMath::Color checkboxFill_ = IRMath::Color{160, 200, 240, 255};

    // List / dropdown row backgrounds (over the standard surface fill).
    IRMath::Color listRowSelected_ = IRMath::Color{72, 96, 140, 255};
    IRMath::Color listRowHover_ = IRMath::Color{52, 60, 80, 255};

    // Radio button selected-fill (centre dot).
    IRMath::Color radioFill_ = IRMath::Color{160, 200, 240, 255};

    // Text input cursor color.
    IRMath::Color textInputCursor_ = IRMath::Color{220, 224, 232, 255};

    // Scroll bar visuals.
    IRMath::Color scrollTrack_ = IRMath::Color{32, 36, 46, 255};
    IRMath::Color scrollThumb_ = IRMath::Color{120, 132, 156, 255};
    IRMath::Color scrollThumbHover_ = IRMath::Color{180, 200, 232, 255};

    // Widget text font; kInvalidFontId keeps the lattice set each widget's
    // TextSize names. A font draws every widget's text at `sizePx_` device
    // pixels, ignoring the widgets' own TextSize.
    IRRender::FontId font_ = IRRender::kInvalidFontId;
    int sizePx_ = 12;
    // Draws `font_` at the size nearest `sizePx_` that it draws from a strike
    // of its own at the frame's text scale (`Text::drawnSizePx`), so a text
    // scale change never leaves widget text on a replicated strike. `sizePx_`
    // stays the size that was asked for.
    bool snapSizeToStrikes_ = false;

    // Layout
    int borderThickness_ = 2;
    int padding_ = 4;
    int fontSize_ = 2;
    int sliderTrackThickness_ = 6;
    int sliderThumbWidth_ = 8;
    int checkboxBoxSize_ = 16;
    int radioBoxSize_ = 16;
    int textInputCursorWidth_ = 2;
    int scrollBarThickness_ = 10;
    int scrollThumbMinExtent_ = 16;
    int textCursorBlinkPeriodMs_ = 1100;
};

} // namespace IRPrefab::Widget

namespace IRComponents {

// Singleton row backing `IRPrefab::Widget::defaultTheme()`
// (`widget_theme.hpp`). Setup-time-only: a creation may mutate the theme
// once at init before constructing widgets. Every `WIDGET_RENDER_*` system
// touches the singleton from `create()` (`ensureThemeSingleton()`), so it
// reliably exists before frame 1 whether or not a creation customizes it.
// Per-tick readers must cache it in `beginTick` rather than reading the
// singleton per entity (the ECS footgun) — see the `WIDGET_RENDER_*`
// systems for the pattern.
struct C_WidgetTheme {
    IRPrefab::Widget::WidgetTheme theme_;
};

} // namespace IRComponents

#endif /* COMPONENT_WIDGET_THEME_H */
