#ifndef SYSTEM_WIDGET_RENDER_TABLE_H
#define SYSTEM_WIDGET_RENDER_TABLE_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_widget_table.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/text_table.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widget_draw.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/trixel_rect.hpp>

namespace IRSystem {

// Renders a table widget, and owns its layout: `buildTable` runs first, so a
// change of content, width, theme insets or text route is laid out on the
// frame it is drawn, and a waiting `revealRow_` is scrolled to once the
// layout holds the row.
//
// Paints a bordered background, a header band behind the header lines, a band
// on every line of the selected row and (on a selectable table) of the row
// under the cursor, then every visible line's cells at their column offsets.
// A table whose body overflows the view also paints a position thumb beside
// the body; the thumb is not a hit target.
template <> struct System<WIDGET_RENDER_TABLE> {
    IRPrefab::Widget::detail::GuiPainter painter_;
    // The world-scoped layout inputs as of this dispatch. A table lays out
    // again when `styleEpoch_` has moved since its layout was made.
    IRPrefab::WidgetText::TableStyle style_;
    std::uint32_t styleEpoch_ = 0;

    void beginTick() {
        painter_.begin();
        const IRPrefab::WidgetText::TableStyle style =
            IRPrefab::WidgetText::tableStyle(painter_.theme(), painter_.themeText());
        if (styleEpoch_ == 0 || style != style_) {
            style_ = style;
            ++styleEpoch_;
        }
    }

    void tick(
        const IRComponents::C_Widget &widget,
        IRComponents::C_WidgetTable &table,
        const IRComponents::C_WidgetState &state,
        const IRComponents::C_GuiPosition &guiPos
    ) {
        if (!widget.visible_ || widget.size_.x <= 0 || widget.size_.y <= 0) {
            return;
        }

        const IRPrefab::Widget::WidgetTheme &theme = painter_.theme();
        const IRPrefab::Text::TextSpec &themeText = painter_.themeText();
        const int viewHeight = widget.size_.y;

        IRPrefab::WidgetText::buildTable(table, widget.size_.x, style_, styleEpoch_, themeText);
        if (table.revealRow_ >= 0) {
            table.scrollRowIntoView(table.revealRow_, viewHeight);
            table.revealRow_ = -1;
        }

        painter_.fillOpaque(
            guiPos.pos_,
            widget.size_,
            IRPrefab::Widget::detail::stateBackground(theme, widget, IRComponents::C_WidgetState{}),
            IRRender::kWidgetBackgroundDistance
        );
        const int pitch = table.linePitch();
        const int insetY = table.built_.inset_.y;
        if (table.built_.headerLines_ > 0) {
            painter_.fillOpaque(
                guiPos.pos_,
                IRMath::ivec2(widget.size_.x, IRMath::min(table.bodyTop(), viewHeight)),
                theme.panelTitleBackground_,
                IRRender::kWidgetBorderDistance
            );
        }

        const int hoveredRow = state.hovered_ && table.selectable_ && !widget.disabled_
                                   ? static_cast<int>(state.dragValue_)
                                   : -1;
        table.forEachVisibleLine(viewHeight, [&](int slot, const IRPrefab::TextTable::Line &line) {
            if (line.row_ < 0) {
                return;
            }
            const bool selected = line.row_ == table.selectedRow_;
            if (!selected && line.row_ != hoveredRow) {
                return;
            }
            painter_.fillOpaque(
                IRMath::ivec2(guiPos.pos_.x, guiPos.pos_.y + insetY + slot * pitch),
                IRMath::ivec2(widget.size_.x, pitch),
                selected ? theme.listRowSelected_ : theme.listRowHover_,
                IRRender::kWidgetBorderDistance
            );
        });

        const IRMath::Color textColor = IRPrefab::Widget::detail::stateText(theme, widget);
        const IRPrefab::Text::TextSpec &tableText =
            IRPrefab::WidgetText::widgetSpec(themeText, table);
        table.forEachVisibleLine(viewHeight, [&](int slot, const IRPrefab::TextTable::Line &line) {
            for (const IRPrefab::TextTable::Segment &segment : line.segments_) {
                painter_.queue(
                    IRPrefab::WidgetText::tableSegment(
                        table,
                        guiPos.pos_,
                        slot,
                        segment,
                        tableText
                    ),
                    textColor
                );
            }
        });

        IRPrefab::Widget::detail::paintPositionThumb(
            painter_,
            guiPos.pos_,
            widget.size_,
            table.bodyTop(),
            viewHeight - table.bodyTop(),
            table.thumbSpan(viewHeight, theme.scrollThumbMinExtent_)
        );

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
            WIDGET_RENDER_TABLE,
            IRComponents::C_Widget,
            IRComponents::C_WidgetTable,
            IRComponents::C_WidgetState,
            IRComponents::C_GuiPosition,
            AlsoWrites<IRComponents::C_TriangleCanvasTextures>>("WidgetRenderTable");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_RENDER_TABLE_H */
