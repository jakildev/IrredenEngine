#ifndef SYSTEM_WIDGET_RENDER_LIST_H
#define SYSTEM_WIDGET_RENDER_LIST_H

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

// Renders a list widget: bordered background + one row per visible item
// from C_WidgetList::topIndex downward. The hover band is the visible row
// WIDGET_APPLY_LIST cached in state.dragValue_; the selected row gets the
// persistent listRowSelected_ tint. A list whose items overflow the view also
// paints a position thumb on its right edge; the thumb is not a hit target.
template <> struct System<WIDGET_RENDER_LIST> {
    static constexpr int kThumbWidth = 3;

    IRPrefab::Widget::detail::GuiPainter painter_;

    void beginTick() {
        painter_.begin();
    }

    void tick(
        const IRComponents::C_Widget &widget,
        const IRComponents::C_WidgetList &list,
        const IRComponents::C_WidgetState &state,
        const IRComponents::C_GuiPosition &guiPos
    ) {
        if (!widget.visible_) {
            return;
        }

        const IRPrefab::Widget::WidgetTheme &theme = painter_.theme();
        const IRPrefab::Text::TextSpec &themeText = painter_.themeText();

        if (widget.size_.x <= 0 || widget.size_.y <= 0)
            return;

        const int itemH = list.rowHeight();
        const int rows = list.visibleRows(widget.size_.y);
        const int top = list.topIndex(widget.size_.y);
        const int n = static_cast<int>(list.items_.size());

        painter_.fillOpaque(
            guiPos.pos_,
            widget.size_,
            IRPrefab::Widget::detail::stateBackground(theme, widget, IRComponents::C_WidgetState{}),
            IRRender::kWidgetBackgroundDistance
        );

        for (int row = 0; row < rows; ++row) {
            const int idx = top + row;
            if (idx >= n)
                break;
            const IRMath::ivec2 rowPos(guiPos.pos_.x, guiPos.pos_.y + row * itemH);
            const IRMath::ivec2 rowSize(widget.size_.x, itemH);

            const bool isSelected = (idx == list.selectedIndex_);
            const bool isHoverRow =
                state.hovered_ && (state.dragValue_ >= static_cast<float>(row) &&
                                   state.dragValue_ < static_cast<float>(row + 1));

            if (isSelected) {
                painter_.fillOpaque(
                    rowPos,
                    rowSize,
                    theme.listRowSelected_,
                    IRRender::kWidgetBorderDistance
                );
            } else if (isHoverRow) {
                painter_.fillOpaque(
                    rowPos,
                    rowSize,
                    theme.listRowHover_,
                    IRRender::kWidgetBorderDistance
                );
            }

            painter_.queue(
                IRPrefab::WidgetText::listRow(list, guiPos.pos_, theme, row, idx, themeText),
                IRPrefab::Widget::detail::stateText(theme, widget)
            );
        }

        const IRComponents::C_WidgetList::ThumbSpan thumb =
            list.thumbSpan(widget.size_.y, theme.scrollThumbMinExtent_);
        if (thumb.height_ > 0) {
            const int thumbWidth = IRMath::min(kThumbWidth, widget.size_.x);
            const IRMath::ivec2 trackPos(
                guiPos.pos_.x + widget.size_.x - theme.borderThickness_ - thumbWidth,
                guiPos.pos_.y
            );
            painter_.fillOpaque(
                trackPos,
                IRMath::ivec2(thumbWidth, widget.size_.y),
                theme.scrollTrack_,
                IRRender::kWidgetBorderDistance
            );
            painter_.fillOpaque(
                IRMath::ivec2(trackPos.x, trackPos.y + thumb.offsetY_),
                IRMath::ivec2(thumbWidth, thumb.height_),
                theme.scrollThumb_,
                IRRender::kWidgetBorderDistance
            );
        }

        painter_.border(
            guiPos.pos_,
            widget.size_,
            IRPrefab::Widget::detail::stateBorder(theme, widget, state),
            IRRender::kWidgetBorderDistance,
            theme.borderThickness_
        );
    }

    void endTick() {
        painter_.flush();
    }

    static SystemId create() {
        IRPrefab::Widget::ensureThemeSingleton();
        return registerSystem<
            WIDGET_RENDER_LIST,
            IRComponents::C_Widget,
            IRComponents::C_WidgetList,
            IRComponents::C_WidgetState,
            IRComponents::C_GuiPosition,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("WidgetRenderList");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_RENDER_LIST_H */
