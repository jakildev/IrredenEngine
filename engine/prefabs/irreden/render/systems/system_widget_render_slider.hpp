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
    IRComponents::C_TriangleCanvasTextures *canvas_ = nullptr;
    IRPrefab::Widget::WidgetTheme theme_;
    IRPrefab::Text::TextSpec themeText_;
    IRRender::RectFillScratch scratch_;
    std::vector<IRRender::GlyphDrawCommand> textCmds_;

    void beginTick() {
        IREntity::EntityId guiCanvas = IRRender::getCanvas("gui");
        canvas_ = &IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(guiCanvas);
        theme_ = IRPrefab::Widget::defaultTheme();
        themeText_ = IRPrefab::Widget::detail::resolveThemeText(theme_);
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

        if (!canvas_)
            return;

        const int W = widget.size_.x;
        const int H = widget.size_.y;
        if (W <= 0 || H <= 0)
            return;

        // Top half is the optional label, bottom half is track + thumb.
        const int labelH = IRPrefab::WidgetText::sliderLabelHeight(slider, themeText_);
        const int trackY = guiPos.pos_.y + labelH + (H - labelH - theme_.sliderTrackThickness_) / 2;
        const int trackX = guiPos.pos_.x;

        IRPrefab::WidgetText::queue(
            textCmds_,
            IRPrefab::WidgetText::sliderLabel(slider, guiPos.pos_, themeText_),
            canvas_->size_,
            IRPrefab::Widget::detail::stateText(theme_, widget)
        );

        // Track
        IRPrefab::Widget::detail::fillOpaque(
            *canvas_,
            IRMath::ivec2(trackX, trackY),
            IRMath::ivec2(W, theme_.sliderTrackThickness_),
            theme_.sliderTrack_,
            IRRender::kWidgetBackgroundDistance,
            scratch_,
            themeText_
        );

        // Thumb
        const IRPrefab::GuiRect thumb =
            IRPrefab::Widget::sliderThumbRect(widget, slider, guiPos, theme_, themeText_);
        const IRMath::Color thumbColor = widget.disabled_ ? theme_.backgroundDisabled_
                                         : state.hovered_ ? theme_.sliderThumbHover_
                                                          : theme_.sliderThumbIdle_;
        IRPrefab::Widget::detail::fillOpaque(
            *canvas_,
            thumb.pos_,
            thumb.size_,
            thumbColor,
            IRRender::kWidgetBorderDistance,
            scratch_,
            themeText_
        );

        if (!slider.label_.empty()) {
            const IRPrefab::WidgetText::SliderValueText value =
                IRPrefab::WidgetText::sliderValueText(slider);
            IRPrefab::WidgetText::queue(
                textCmds_,
                IRPrefab::WidgetText::sliderValue(widget, slider, guiPos.pos_, value, themeText_),
                canvas_->size_,
                IRPrefab::Widget::detail::stateText(theme_, widget)
            );
        }
    }

    void endTick() {
        IRPrefab::GuiText::dispatchGuiText(textCmds_);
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
