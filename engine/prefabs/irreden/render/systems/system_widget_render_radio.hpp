#ifndef SYSTEM_WIDGET_RENDER_RADIO_H
#define SYSTEM_WIDGET_RENDER_RADIO_H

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

namespace IRSystem {

// Renders a single radio button: a box-outline indicator on the left,
// optional fill when selected, and a label to its right. Visually the
// radio button is drawn as a recessed square box rather than a circle
// because the trixel rasterizer paints axis-aligned rects natively;
// circle drawing would require either an SDF path or per-pixel
// stamping. The framework lives in widget-space so a square indicator
// reads identically once paired with the rest of the widget set.
template <> struct System<WIDGET_RENDER_RADIO> {
    IRPrefab::Widget::detail::GuiPainter painter_;

    void beginTick() {
        painter_.begin();
    }

    void tick(
        const IRComponents::C_Widget &widget,
        const IRComponents::C_WidgetRadio &radio,
        const IRComponents::C_WidgetState &state,
        const IRComponents::C_GuiPosition &guiPos
    ) {
        if (!widget.visible_) {
            return;
        }

        const IRPrefab::Widget::WidgetTheme &theme = painter_.theme();
        IRPrefab::Widget::detail::paintToggleBox(
            painter_,
            widget,
            state,
            guiPos.pos_,
            theme.radioBoxSize_,
            radio.selected_,
            theme.radioFill_
        );
        painter_.queue(
            IRPrefab::WidgetText::radioCaption(
                widget,
                radio,
                guiPos.pos_,
                theme,
                painter_.themeText()
            ),
            IRPrefab::Widget::detail::stateText(theme, widget)
        );
    }

    void endTick() {
        painter_.flush();
    }

    static SystemId create() {
        IRPrefab::Widget::ensureThemeSingleton();
        return registerSystem<
            WIDGET_RENDER_RADIO,
            IRComponents::C_Widget,
            IRComponents::C_WidgetRadio,
            IRComponents::C_WidgetState,
            IRComponents::C_GuiPosition,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("WidgetRenderRadio");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_RENDER_RADIO_H */
