#ifndef SYSTEM_WIDGET_RENDER_HINTS_H
#define SYSTEM_WIDGET_RENDER_HINTS_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_widget_hotkey.hpp>
#include <irreden/render/components/component_widget_input_frame.hpp>
#include <irreden/render/gui_text_batch.hpp>
#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widget_keycap.hpp>
#include <irreden/render/widgets.hpp>

namespace IRSystem {

template <> struct System<WIDGET_RENDER_HINTS> {
    IRPrefab::Widget::detail::GuiPainter painter_;
    IRPrefab::Text::TextSpec keycapText_;
    std::size_t lastHintGlyphCommandCount_ = 0;
    IREntity::EntityId lastFocusRingWidget_ = IREntity::kNullEntity;
    bool hintsVisible_ = false;

    void beginTick() {
        painter_.begin();
        keycapText_ = IRPrefab::Widget::keycapTextSpec(painter_.themeText());
        lastHintGlyphCommandCount_ = 0;
        lastFocusRingWidget_ = IREntity::kNullEntity;
        const auto *frame = IREntity::singletonOrNull<IRComponents::C_WidgetInputFrame>();
        hintsVisible_ = frame != nullptr && frame->hintsVisible_;
        if (frame == nullptr || !frame->focusVisible_ ||
            !IREntity::entityExists(frame->focusedWidget_)) {
            return;
        }
        const auto widget =
            IREntity::getComponentOptional<IRComponents::C_Widget>(frame->focusedWidget_);
        const auto position =
            IREntity::getComponentOptional<IRComponents::C_GuiPosition>(frame->focusedWidget_);
        if (!widget || !position) {
            return;
        }
        painter_.border(
            (*position)->pos_ - IRMath::ivec2(1),
            (*widget)->size_ + IRMath::ivec2(2),
            painter_.theme().focusRing_,
            IRRender::kWidgetBorderDistance,
            1
        );
        lastFocusRingWidget_ = frame->focusedWidget_;
    }

    void tick(
        const IRComponents::C_Widget &widget,
        const IRComponents::C_WidgetState &state,
        const IRComponents::C_WidgetHotkey &hotkey,
        const IRComponents::C_GuiPosition &position
    ) {
        if (!widget.visible_) {
            return;
        }

        if (widget.disabled_) {
            return;
        }
        if (!hintsVisible_ || hotkey.hint_.empty()) {
            return;
        }
        const IRPrefab::Widget::WidgetTheme &theme = painter_.theme();
        lastHintGlyphCommandCount_ += IRPrefab::Widget::detail::drawKeycapAndCountNativeGlyphs(
            painter_.canvas(),
            painter_.scratch(),
            painter_.commands(),
            position.pos_,
            hotkey.hint_,
            state.focused_ ? theme.hintFocusedBackground_ : theme.hintBackground_,
            theme.hintText_,
            keycapText_
        );
    }

    void endTick() {
        lastHintGlyphCommandCount_ += painter_.commands().size();
        painter_.flush();
    }

    static SystemId create() {
        IRPrefab::Widget::ensureThemeSingleton();
        return registerSystem<
            WIDGET_RENDER_HINTS,
            IRComponents::C_Widget,
            IRComponents::C_WidgetState,
            IRComponents::C_WidgetHotkey,
            IRComponents::C_GuiPosition,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("WidgetRenderHints");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_RENDER_HINTS_H */
