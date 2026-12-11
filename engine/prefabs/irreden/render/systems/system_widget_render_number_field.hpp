#ifndef SYSTEM_WIDGET_RENDER_NUMBER_FIELD_H
#define SYSTEM_WIDGET_RENDER_NUMBER_FIELD_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/widget_theme.hpp>

namespace IRSystem {

template <> struct System<WIDGET_RENDER_NUMBER_FIELD> {
    IRComponents::C_TriangleCanvasTextures *canvas_ = nullptr;
    IRPrefab::Widget::WidgetTheme theme_;
    IRPrefab::Text::TextSpec themeText_;
    IRRender::RectFillScratch scratch_;
    std::vector<IRRender::GlyphDrawCommand> textCmds_;
    std::string formattedText_;

    void beginTick() {
        const IREntity::EntityId guiCanvas = IRRender::getCanvas("gui");
        canvas_ = &IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(guiCanvas);
        theme_ = IRPrefab::Widget::defaultTheme();
        themeText_ = IRPrefab::Widget::detail::resolveThemeText(theme_);
        formattedText_.reserve(48);
    }

    void tick(
        const IRComponents::C_Widget &widget,
        const IRComponents::C_WidgetNumberField &field,
        const IRComponents::C_WidgetState &state,
        const IRComponents::C_GuiPosition &guiPos
    ) {
        if (!widget.visible_) {
            return;
        }

        if (!canvas_) {
            return;
        }
        IRPrefab::Widget::detail::fillOpaque(
            *canvas_,
            guiPos.pos_,
            widget.size_,
            IRPrefab::Widget::detail::stateBackground(theme_, widget, state),
            IRRender::kWidgetBackgroundDistance,
            scratch_,
            themeText_
        );
        IRRender::drawBorder(
            *canvas_,
            guiPos.pos_,
            widget.size_,
            IRPrefab::Widget::detail::stateBorder(theme_, widget, state),
            IRRender::kWidgetBorderDistance,
            theme_.borderThickness_,
            scratch_
        );

        if (!field.editing_) {
            field.formatValue(formattedText_);
        }
        IRPrefab::WidgetText::queue(
            textCmds_,
            IRPrefab::WidgetText::numberFieldText(
                widget,
                field,
                guiPos.pos_,
                theme_,
                IRPrefab::WidgetText::numberFieldShownText(field, formattedText_),
                themeText_
            ),
            canvas_->size_,
            IRPrefab::Widget::detail::stateText(theme_, widget)
        );

        if (!field.editing_ || widget.disabled_) {
            return;
        }
        const IRPrefab::GuiRect cursor =
            IRPrefab::WidgetText::numberFieldCursor(widget, field, guiPos.pos_, theme_, themeText_);
        IRPrefab::Widget::detail::fillOpaque(
            *canvas_,
            cursor.pos_,
            cursor.size_,
            theme_.textInputCursor_,
            IRRender::kWidgetBorderDistance,
            scratch_,
            themeText_
        );
    }

    void endTick() {
        IRPrefab::GuiText::dispatchGuiText(textCmds_);
    }

    static SystemId create() {
        IRPrefab::Widget::ensureThemeSingleton();
        return registerSystem<
            WIDGET_RENDER_NUMBER_FIELD,
            IRComponents::C_Widget,
            IRComponents::C_WidgetNumberField,
            IRComponents::C_WidgetState,
            IRComponents::C_GuiPosition,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("WidgetRenderNumberField");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_RENDER_NUMBER_FIELD_H */
