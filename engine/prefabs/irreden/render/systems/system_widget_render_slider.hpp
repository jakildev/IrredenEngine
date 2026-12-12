#ifndef SYSTEM_WIDGET_RENDER_SLIDER_H
#define SYSTEM_WIDGET_RENDER_SLIDER_H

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
#include <irreden/render/widgets.hpp>
#include <irreden/render/trixel_rect.hpp>

#include <string>

namespace IRSystem {

template <> struct System<WIDGET_RENDER_SLIDER> {
    IRPrefab::Widget::detail::GuiPainter painter_;

    void beginTick() {
        painter_.begin();
    }

    void tick(
        const IRComponents::C_Widget &widget,
        const IRComponents::C_WidgetSlider &slider,
        const IRComponents::C_WidgetState &state,
        const IRComponents::C_GuiPosition &guiPos
    ) {
        if (!widget.visible_) {
            return;
        }

        const IRPrefab::Widget::WidgetTheme &theme = painter_.theme();
        const IRPrefab::Text::TextSpec &themeText = painter_.themeText();

        const int W = widget.size_.x;
        const int H = widget.size_.y;
        if (W <= 0 || H <= 0)
            return;

        // Top half is the optional label, bottom half is track + thumb.
        const int labelH = IRPrefab::WidgetText::sliderLabelHeight(slider, themeText);
        const int trackY = guiPos.pos_.y + labelH + (H - labelH - theme.sliderTrackThickness_) / 2;
        const int trackX = guiPos.pos_.x;

        painter_.queue(
            IRPrefab::WidgetText::sliderLabel(slider, guiPos.pos_, themeText),
            IRPrefab::Widget::detail::stateText(theme, widget)
        );

        // Track
        painter_.fillOpaque(
            IRMath::ivec2(trackX, trackY),
            IRMath::ivec2(W, theme.sliderTrackThickness_),
            theme.sliderTrack_,
            IRRender::kWidgetBackgroundDistance
        );

        // Thumb
        const IRPrefab::GuiRect thumb =
            IRPrefab::Widget::sliderThumbRect(widget, slider, guiPos, theme, themeText);
        const IRMath::Color thumbColor = widget.disabled_ ? theme.backgroundDisabled_
                                         : state.hovered_ ? theme.sliderThumbHover_
                                                          : theme.sliderThumbIdle_;
        painter_.fillOpaque(thumb.pos_, thumb.size_, thumbColor, IRRender::kWidgetBorderDistance);

        if (!slider.label_.empty()) {
            const IRPrefab::WidgetText::SliderValueText value =
                IRPrefab::WidgetText::sliderValueText(slider);
            painter_.queue(
                IRPrefab::WidgetText::sliderValue(widget, slider, guiPos.pos_, value, themeText),
                IRPrefab::Widget::detail::stateText(theme, widget)
            );
        }
    }

    void endTick() {
        painter_.flush();
    }

    static SystemId create() {
        IRPrefab::Widget::ensureThemeSingleton();
        return registerSystem<
            WIDGET_RENDER_SLIDER,
            IRComponents::C_Widget,
            IRComponents::C_WidgetSlider,
            IRComponents::C_WidgetState,
            IRComponents::C_GuiPosition,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("WidgetRenderSlider");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_RENDER_SLIDER_H */
