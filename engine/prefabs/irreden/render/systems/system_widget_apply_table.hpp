#ifndef SYSTEM_WIDGET_APPLY_TABLE_H
#define SYSTEM_WIDGET_APPLY_TABLE_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_widget_table.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_widget_input_frame.hpp>

namespace IRSystem {

// Per-kind follower for tables, against the layout WIDGET_RENDER_TABLE built
// on the frame before:
//   1. Scroll the hovered table one text line per mouse-wheel event, and
//      write the clamped offset back so `scrollOffset_` never points past
//      the content.
//   2. Cache the row under the cursor in state.dragValue_ (-1 for none) so
//      the renderer can paint a hover band on every line of that row.
//   3. On fireAction, select the clicked row of a `selectable_` table. The
//      widget's hitbox covers its whole bounds, so this system resolves the
//      row from the cursor's GUI-trixel Y itself. The header is never a row.
//
// While that layout does not hold the table's content (a restored table, rows
// replaced since the last frame), the offset stays a request the next layout
// clamps, and no row is hovered or selected.
template <> struct System<WIDGET_APPLY_TABLE> {
    IRMath::vec2 mouseGuiTrixel_ = IRMath::vec2(0.0f);
    // Lines the frame's wheel events ask for; positive scrolls toward the end.
    int wheelLines_ = 0;

    void beginTick() {
        const auto &frame = IREntity::singleton<IRComponents::C_WidgetInputFrame>();
        mouseGuiTrixel_ = frame.mouseGuiTrixel_;
        wheelLines_ = -frame.wheelNotches_;
    }

    void tick(
        const IRComponents::C_Widget &widget,
        IRComponents::C_WidgetState &state,
        IRComponents::C_WidgetTable &table,
        const IRComponents::C_GuiPosition &guiPos
    ) {
        const int viewHeight = widget.size_.y;
        const bool interactive = widget.visible_ && !widget.disabled_;
        const int lines = interactive && state.hovered_ ? wheelLines_ : 0;
        if (!table.layoutHoldsContent()) {
            table.scrollOffset_ = IRMath::max(0, table.scrollOffset_ + lines);
            state.dragValue_ = -1.0f;
            return;
        }

        // scrollBy clamps, so the offset is written back clamped either way.
        table.scrollBy(lines, viewHeight);
        if (!interactive) {
            state.dragValue_ = -1.0f;
            return;
        }

        const int row =
            table.rowAtOffsetY(viewHeight, mouseGuiTrixel_.y - static_cast<float>(guiPos.pos_.y));
        state.dragValue_ = static_cast<float>(row);

        if (state.fireAction_ && table.selectable_ && row >= 0) {
            table.selectedRow_ = row;
        }
    }

    static SystemId create() {
        return registerSystem<
            WIDGET_APPLY_TABLE,
            IRComponents::C_Widget,
            IRComponents::C_WidgetState,
            IRComponents::C_WidgetTable,
            IRComponents::C_GuiPosition>("WidgetApplyTable");
    }
};

} // namespace IRSystem

#endif /* SYSTEM_WIDGET_APPLY_TABLE_H */
