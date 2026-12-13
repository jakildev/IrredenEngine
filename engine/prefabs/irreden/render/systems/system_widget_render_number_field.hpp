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
    IRPrefab::Widget::detail::GuiPainter painter_;
    std::string formattedText_;

    void beginTick() {
        painter_.begin();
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

        const IRPrefab::Widget::WidgetTheme &theme = painter_.theme();
        const IRPrefab::Text::TextSpec &themeText = painter_.themeText();

        painter_.frame(widget, state, guiPos.pos_, widget.size_);

        if (!field.editing_) {
            field.formatValue(formattedText_);
        }
        painter_.queue(
            IRPrefab::WidgetText::numberFieldText(
                widget,
                field,
                guiPos.pos_,
                theme,
                IRPrefab::WidgetText::numberFieldShownText(field, formattedText_),
                themeText
            ),
            IRPrefab::Widget::detail::stateText(theme, widget)
        );

        if (!field.editing_ || widget.disabled_) {
            return;
        }
        const IRPrefab::GuiRect cursor =
            IRPrefab::WidgetText::numberFieldCursor(widget, field, guiPos.pos_, theme, themeText);
        painter_.fillOpaque(
            cursor.pos_,
            cursor.size_,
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
