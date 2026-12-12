#ifndef SYSTEM_WIDGET_RENDER_BUTTON_H
#define SYSTEM_WIDGET_RENDER_BUTTON_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/trixel_rect.hpp>

namespace IRSystem {

template <> struct System<WIDGET_RENDER_BUTTON> {
    IRPrefab::Widget::detail::GuiPainter painter_;

    void beginTick() {
        painter_.begin();
    }

    void tick(
        const IRComponents::C_Widget &widget,
        const IRComponents::C_WidgetButton &button,
        const IRComponents::C_WidgetState &state,
        const IRComponents::C_GuiPosition &guiPos
    ) {
        if (!widget.visible_) {
            return;
        }

        painter_.frame(widget, state, guiPos.pos_, widget.size_);
        painter_.queue(
            IRPrefab::WidgetText::buttonCaption(widget, button, guiPos.pos_, painter_.themeText()),
            IRPrefab::Widget::detail::stateText(painter_.theme(), widget)
        );
    }

    void endTick() {
        painter_.flush();
    }

    static SystemId create() {
        IRPrefab::Widget::ensureThemeSingleton();
        return registerSystem<
            WIDGET_RENDER_BUTTON,
            IRComponents::C_Widget,
            IRComponents::C_WidgetButton,
            IRComponents::C_WidgetState,
            IRComponents::C_GuiPosition,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("WidgetRenderButton");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_RENDER_BUTTON_H */
