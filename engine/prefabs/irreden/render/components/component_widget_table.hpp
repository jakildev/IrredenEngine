#ifndef COMPONENT_WIDGET_TABLE_H
#define COMPONENT_WIDGET_TABLE_H

#include <irreden/ir_math.hpp>

#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/font_data.hpp>
#include <irreden/render/text_table.hpp>
#include <irreden/render/trixel_font.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace IRComponents {

// TABLE — rows of text cells in columns, under an optional header row that
// stays in place while the rows scroll by whole text lines. A cell wider than
// its column wraps inside it, so one row may take several lines.
//
// The layout (`built_`) is derived: `IRPrefab::WidgetText::buildTable` makes
// it, and WIDGET_RENDER_TABLE calls that every frame. It is text wrapping and
// string copies over every row, so it is made again only on one of three
// signals, each with one owner:
//   - content: `setHeader` / `setRows` / `touch` advance `revision_`. A direct
//     write to a content field is not laid out until the next `touch`.
//   - the theme's insets and the text route: WIDGET_RENDER_TABLE holds its
//     own copy, compares it once per dispatch and advances its style epoch.
//   - the width the rows wrap to: the layout records the one it was made for.
struct C_WidgetTable {
    /// Empty: no header row.
    std::vector<std::string> header_;
    /// A row shorter than the widest has empty cells at its end.
    std::vector<std::vector<std::string>> rows_;

    /// Index into `rows_`, or -1. Only a `selectable_` table takes a click.
    int selectedRow_ = -1;
    bool selectable_ = false;
    /// Requested index of the topmost visible body line. It may be stale, as
    /// `C_WidgetList::scrollOffset_` may: read the first line from `topLine`.
    int scrollOffset_ = 0;
    /// A row to bring into view once the layout holds it; -1 when none waits.
    int revealRow_ = -1;

    // Column measures are in characters of the table's own text (its
    // advance), so they hold at every text scale.
    int gapChars_ = 2;
    /// A table whose last column would be narrower than this stacks each cell
    /// on lines of its own (`IRPrefab::TextTable::Spec::minLastColumnWidth_`).
    int minLastColumnChars_ = 8;
    int stackedIndentChars_ = 2;
    /// Per column: a fixed width. Missing or zero fits the widest cell. The
    /// last column takes the rest of the table whatever its entry says.
    std::vector<int> columnChars_;
    /// Per column: the most a fitted column grows to. Missing or zero is no cap.
    std::vector<int> columnMaxChars_;
    /// Trixels added to the text's line height for the line pitch.
    int linePadding_ = 2;

    IRRender::TextSize textSize_ = IRRender::TextSize::LARGE;
    WidgetFont font_{};

    /// Advanced by every content change; starts above the value a layout that
    /// was never made holds.
    std::uint32_t revision_ = 1;

    struct Built {
        /// `revision_` and the renderer's style epoch the layout was made at;
        /// zero is a layout that was never made.
        std::uint32_t revision_ = 0;
        std::uint32_t styleEpoch_ = 0;
        /// The widget width the rows were wrapped for.
        int width_ = -1;
        IRPrefab::TextTable::Layout layout_;
        /// Leading lines of `layout_` that are the header row.
        int headerLines_ = 0;
        /// Trixels from one line's top to the next.
        int linePitch_ = 1;
        /// From the widget's corner to the first line's text.
        IRMath::ivec2 inset_ = IRMath::ivec2(0);
    };
    Built built_;

    // --- Content ----------------------------------------------------------

    void touch() {
        ++revision_;
    }

    void setHeader(std::vector<std::string> header) {
        header_ = std::move(header);
        touch();
    }

    /// A selection past the new rows clears.
    void setRows(std::vector<std::vector<std::string>> rows) {
        rows_ = std::move(rows);
        if (selectedRow_ >= static_cast<int>(rows_.size())) {
            selectedRow_ = -1;
        }
        touch();
    }

    // --- Line geometry ----------------------------------------------------
    //
    // WIDGET_APPLY_TABLE (wheel, click row), WIDGET_RENDER_TABLE (lines,
    // bands, thumb), the layout audit and any headless test aiming a scripted
    // click all derive from these helpers, so the row a click resolves to is
    // the row that was painted. `viewHeight` is the widget's
    // `C_Widget::size_.y`; offsets are relative to its top edge. Every helper
    // reads the layout as last built, and reports an empty table before that.

    /// False from a content change until the table is laid out again. The
    /// geometry below then describes the old rows, or none: it must not clamp
    /// `scrollOffset_` or resolve a row of the new content.
    bool layoutHoldsContent() const {
        return built_.revision_ == revision_;
    }

    int linePitch() const {
        return IRMath::max(1, built_.linePitch_);
    }

    int bodyLines() const {
        return static_cast<int>(built_.layout_.lines_.size()) - built_.headerLines_;
    }

    /// Offset from the widget's top edge to the first body line.
    int bodyTop() const {
        return built_.inset_.y + built_.headerLines_ * linePitch();
    }

    /// Whole header lines that fit in the view. Fewer than the header has
    /// leaves no room for the body.
    int visibleHeaderLines(int viewHeight) const {
        return IRMath::min(
            built_.headerLines_,
            IRMath::max(0, viewHeight - built_.inset_.y * 2) / linePitch()
        );
    }

    /// Whole body lines that fit under the header. A trailing partial line is
    /// not a line.
    int visibleBodyLines(int viewHeight) const {
        return IRMath::max(0, viewHeight - built_.inset_.y - bodyTop()) / linePitch();
    }

    int maxScrollOffset(int viewHeight) const {
        return IRMath::max(0, bodyLines() - visibleBodyLines(viewHeight));
    }

    /// Index of the first visible body line: `scrollOffset_` clamped to the
    /// content.
    int topLine(int viewHeight) const {
        return IRMath::clamp(scrollOffset_, 0, maxScrollOffset(viewHeight));
    }

    /// Moves the view by @p lines (positive = toward the end), stopping at
    /// either end of the content.
    void scrollBy(int lines, int viewHeight) {
        scrollOffset_ = IRMath::clamp(topLine(viewHeight) + lines, 0, maxScrollOffset(viewHeight));
    }

    /// The body lines of row @p row as `[first, last]`, or `{-1, -1}` when the
    /// layout holds no such row.
    std::pair<int, int> rowLines(int row) const {
        std::pair<int, int> span{-1, -1};
        const auto &lines = built_.layout_.lines_;
        for (std::size_t line = static_cast<std::size_t>(built_.headerLines_); line < lines.size();
             ++line) {
            if (lines[line].row_ != row) {
                continue;
            }
            const int bodyLine = static_cast<int>(line) - built_.headerLines_;
            if (span.first < 0) {
                span.first = bodyLine;
            }
            span.second = bodyLine;
        }
        return span;
    }

    /// Brings row @p row into view with the least movement. A row taller than
    /// the view shows its first line at the top. A row the layout does not
    /// hold is ignored.
    void scrollRowIntoView(int row, int viewHeight) {
        const auto [first, last] = rowLines(row);
        const int visible = visibleBodyLines(viewHeight);
        if (first < 0 || visible == 0) {
            return;
        }
        const int top = topLine(viewHeight);
        if (first < top || last - first + 1 > visible) {
            scrollOffset_ = first;
        } else if (last >= top + visible) {
            scrollOffset_ = last - visible + 1;
        } else {
            scrollOffset_ = top;
        }
    }

    /// Row @p offsetY trixels below the widget's top edge, or -1 when that
    /// point is on the header, on the trailing partial line, or past the
    /// last row.
    int rowAtOffsetY(int viewHeight, float offsetY) const {
        const float inBody = offsetY - static_cast<float>(bodyTop());
        if (inBody < 0.0f) {
            return -1;
        }
        const int visibleLine = static_cast<int>(inBody / static_cast<float>(linePitch()));
        if (visibleLine >= visibleBodyLines(viewHeight)) {
            return -1;
        }
        const int bodyLine = topLine(viewHeight) + visibleLine;
        if (bodyLine >= bodyLines()) {
            return -1;
        }
        return built_.layout_.lines_[static_cast<std::size_t>(built_.headerLines_ + bodyLine)].row_;
    }

    /// Offset from the widget's top edge to the centre of the first visible
    /// line of row @p row, or a negative value when none of it is in view.
    float rowCenterOffsetY(int row, int viewHeight) const {
        const auto [first, last] = rowLines(row);
        const int top = topLine(viewHeight);
        const int shown = IRMath::max(first, top);
        if (first < 0 || shown > last || shown >= top + visibleBodyLines(viewHeight)) {
            return -1.0f;
        }
        return static_cast<float>(bodyTop()) +
               (static_cast<float>(shown - top) + 0.5f) * static_cast<float>(linePitch());
    }

    /// Calls `visit(slot, line)` for every line in view: the visible header
    /// lines, then the visible body lines. `slot` counts lines down from the
    /// first header line; `line` is the `IRPrefab::TextTable::Line`.
    template <typename Visit> void forEachVisibleLine(int viewHeight, Visit &&visit) const {
        const auto &lines = built_.layout_.lines_;
        const int shownHeader = visibleHeaderLines(viewHeight);
        for (int slot = 0; slot < shownHeader; ++slot) {
            visit(slot, lines[static_cast<std::size_t>(slot)]);
        }
        const int top = topLine(viewHeight);
        const int shown = IRMath::min(visibleBodyLines(viewHeight), bodyLines() - top);
        for (int bodyLine = 0; bodyLine < shown; ++bodyLine) {
            visit(
                built_.headerLines_ + bodyLine,
                lines[static_cast<std::size_t>(built_.headerLines_ + top + bodyLine)]
            );
        }
    }

    /// Where the position thumb sits along the body, below `bodyTop()`. Its
    /// height is zero when every body line fits.
    WidgetThumbSpan thumbSpan(int viewHeight, int minHeight) const {
        return WidgetThumbSpan::of(
            viewHeight - bodyTop(),
            visibleBodyLines(viewHeight),
            bodyLines(),
            topLine(viewHeight),
            minHeight
        );
    }
};

} // namespace IRComponents

#endif /* COMPONENT_WIDGET_TABLE_H */
