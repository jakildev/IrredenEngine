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
        const IRComponents::C_WidgetList &list,
        const IRComponents::C_WidgetState &state,
        const IRComponents::C_GuiPosition &guiPos
    ) {
        if (!widget.visible_) {
            return;
        }

        if (!canvas_)
            return;
        if (widget.size_.x <= 0 || widget.size_.y <= 0)
            return;

        const int itemH = list.rowHeight();
        const int rows = list.visibleRows(widget.size_.y);
        const int top = list.topIndex(widget.size_.y);
        const int n = static_cast<int>(list.items_.size());

        IRPrefab::Widget::detail::fillOpaque(
            *canvas_,
            guiPos.pos_,
            widget.size_,
            IRPrefab::Widget::detail::stateBackground(
                theme_,
                widget,
                IRComponents::C_WidgetState{}
            ),
            IRRender::kWidgetBackgroundDistance,
            scratch_,
            themeText_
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
                IRPrefab::Widget::detail::fillOpaque(
                    *canvas_,
                    rowPos,
                    rowSize,
                    theme_.listRowSelected_,
                    IRRender::kWidgetBorderDistance,
                    scratch_,
                    themeText_
                );
            } else if (isHoverRow) {
                IRPrefab::Widget::detail::fillOpaque(
                    *canvas_,
                    rowPos,
                    rowSize,
                    theme_.listRowHover_,
                    IRRender::kWidgetBorderDistance,
                    scratch_,
                    themeText_
                );
            }

            IRPrefab::WidgetText::queue(
                textCmds_,
                IRPrefab::WidgetText::listRow(list, guiPos.pos_, theme_, row, idx, themeText_),
                canvas_->size_,
                IRPrefab::Widget::detail::stateText(theme_, widget)
            );
        }

        const IRComponents::C_WidgetList::ThumbSpan thumb =
            list.thumbSpan(widget.size_.y, theme_.scrollThumbMinExtent_);
        if (thumb.height_ > 0) {
            const int thumbWidth = IRMath::min(kThumbWidth, widget.size_.x);
            const IRMath::ivec2 trackPos(
                guiPos.pos_.x + widget.size_.x - theme_.borderThickness_ - thumbWidth,
                guiPos.pos_.y
            );
            IRPrefab::Widget::detail::fillOpaque(
                *canvas_,
                trackPos,
                IRMath::ivec2(thumbWidth, widget.size_.y),
                theme_.scrollTrack_,
                IRRender::kWidgetBorderDistance,
                scratch_,
                themeText_
            );
            IRPrefab::Widget::detail::fillOpaque(
                *canvas_,
                IRMath::ivec2(trackPos.x, trackPos.y + thumb.offsetY_),
                IRMath::ivec2(thumbWidth, thumb.height_),
                theme_.scrollThumb_,
                IRRender::kWidgetBorderDistance,
                scratch_,
                themeText_
            );
        }

        IRRender::drawBorder(
            *canvas_,
            guiPos.pos_,
            widget.size_,
            IRPrefab::Widget::detail::stateBorder(theme_, widget, state),
            IRRender::kWidgetBorderDistance,
            theme_.borderThickness_,
            scratch_
        );
    }

    void endTick() {
        IRPrefab::GuiText::dispatchGuiText(textCmds_);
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
