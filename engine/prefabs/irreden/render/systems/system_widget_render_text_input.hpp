#ifndef SYSTEM_WIDGET_RENDER_TEXT_INPUT_H
#define SYSTEM_WIDGET_RENDER_TEXT_INPUT_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_widget_input_frame.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/trixel_text.hpp>

#include <chrono>

namespace IRSystem {

// Renders a single-line text input. Background + border use the
// standard stateful palette (border switches to borderFocused_ when
// state.focused_ is set). The text is drawn left-aligned, vertically
// centered.
template <> struct System<WIDGET_RENDER_TEXT_INPUT> {
    using Clock = std::chrono::steady_clock;
    IRPrefab::Widget::detail::GuiPainter painter_;
    Clock::time_point blinkStart_{};
    IREntity::EntityId focus_ = IREntity::kNullEntity;
    int cursor_ = -1;
    std::size_t length_ = 0;

    void beginTick() {
        painter_.begin();
        const auto focus = IREntity::singleton<IRComponents::C_WidgetInputFrame>().focusedWidget_;
        if (focus != focus_) {
            focus_ = focus;
            cursor_ = -1;
        }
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

        // Start each focus or edit with a full visible half-cycle. Delete
        // changes the buffer length without necessarily moving the caret.
        const auto now = Clock::now();
        if (cursor_ != textInput.cursorPos_ || length_ != textInput.text_.size()) {
            cursor_ = textInput.cursorPos_;
            length_ = textInput.text_.size();
            blinkStart_ = now;
        }
        const int period = IRMath::max(2, theme.textCursorBlinkPeriodMs_);
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::milliseconds>(now - blinkStart_);
        if ((elapsed.count() % period) >= period / 2)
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
