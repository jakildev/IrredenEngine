#ifndef SYSTEM_WIDGET_RENDER_LABEL_H
#define SYSTEM_WIDGET_RENDER_LABEL_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/trixel_text.hpp>

namespace IRSystem {

template <> struct System<WIDGET_RENDER_LABEL> {
    IRPrefab::Widget::detail::GuiPainter painter_;

    void beginTick() {
        painter_.begin();
    }

    void tick(
        const IRComponents::C_Widget &widget,
        const IRComponents::C_WidgetLabel &label,
        const IRComponents::C_GuiPosition &guiPos
    ) {
        if (!widget.visible_) {
            return;
        }

        if (label.text_.empty())
            return;
        const IRMath::Color color =
            (label.colorOverride_.alpha_ == 0)
                ? IRPrefab::Widget::detail::stateText(painter_.theme(), widget)
                : label.colorOverride_;
        painter_.queue(
            IRPrefab::WidgetText::label(label, guiPos.pos_, painter_.themeText()),
            color
        );
    }

    void endTick() {
        painter_.flush();
    }

    static SystemId create() {
        IRPrefab::Widget::ensureThemeSingleton();
        return registerSystem<
            WIDGET_RENDER_LABEL,
            IRComponents::C_Widget,
            IRComponents::C_WidgetLabel,
            IRComponents::C_GuiPosition,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("WidgetRenderLabel");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_RENDER_LABEL_H */
