#ifndef SYSTEM_WIDGET_RENDER_TEXT_INPUT_H
#define SYSTEM_WIDGET_RENDER_TEXT_INPUT_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/trixel_text.hpp>

namespace IRSystem {

// Renders a single-line text input. Background + border use the
// standard stateful palette (border switches to borderFocused_ when
// state.focused_ is set). The text is drawn left-aligned, vertically
// centered. The cursor is a 2-px vertical rect blink-toggled by a
// frame counter on the system itself, painted only when the widget
// holds keyboard focus.
template <> struct System<WIDGET_RENDER_TEXT_INPUT> {
    IRPrefab::Widget::detail::GuiPainter painter_;
    int frameCounter_ = 0;

    void beginTick() {
        painter_.begin();
        ++frameCounter_;
    }

    void tick(
        const IRComponents::C_Widget &widget,
        const IRComponents::C_WidgetTextInput &textInput,
        const IRComponents::C_WidgetState &state,
        const IRComponents::C_GuiPosition &guiPos
    ) {
        if (!widget.visible_) {
            return;
        }

        const IRPrefab::Widget::WidgetTheme &theme = painter_.theme();
        const IRPrefab::Text::TextSpec &themeText = painter_.themeText();

        painter_.frame(widget, state, guiPos.pos_, widget.size_);

        const auto viewport = IRPrefab::WidgetText::textInputViewport(
            widget,
            textInput,
            guiPos.pos_,
            theme,
            themeText
        );
        painter_.queue(viewport.text_, IRPrefab::Widget::detail::stateText(theme, widget));

        if (!state.focused_ || widget.disabled_)
            return;

        // Blink: cursor visible during the first half of each blink
        // period, hidden during the second. textCursorBlinkPeriodFrames_
        // is the FULL period.
        const int period = IRMath::max(2, theme.textCursorBlinkPeriodFrames_);
        const bool cursorVisible = (frameCounter_ % period) < (period / 2);
        if (!cursorVisible)
            return;

        painter_.fillOpaque(
            viewport.cursor_.pos_,
            viewport.cursor_.size_,
            theme.textInputCursor_,
            IRRender::kWidgetBorderDistance
        );
    }

    void endTick() {
        painter_.flush();
    }

    static SystemId create() {
        IRPrefab::Widget::ensureThemeSingleton();
        return registerSystem<
            WIDGET_RENDER_TEXT_INPUT,
            IRComponents::C_Widget,
            IRComponents::C_WidgetTextInput,
            IRComponents::C_WidgetState,
            IRComponents::C_GuiPosition,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("WidgetRenderTextInput");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_RENDER_TEXT_INPUT_H */
