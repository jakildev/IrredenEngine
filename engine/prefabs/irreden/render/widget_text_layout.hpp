#ifndef WIDGET_TEXT_LAYOUT_H
#define WIDGET_TEXT_LAYOUT_H

// Where every widget kind, and every free-text entity, places its text. Each
// WIDGET_RENDER_* system and TEXT_TO_TRIXEL queue their glyphs through these
// helpers, and the GUI layout audit (gui_layout_audit.hpp) measures the
// commands the same helpers queue: a placement formula has exactly one copy,
// so the audit reads the text a renderer draws.

#include <irreden/ir_math.hpp>

#include <irreden/render/components/component_font_library.hpp>
#include <irreden/render/components/component_text_style.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_widget_table.hpp>
#include <irreden/render/components/component_widget_theme.hpp>
#include <irreden/render/gui_rect.hpp>
#include <irreden/render/gui_text_batch.hpp>
#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/text_table.hpp>
#include <irreden/render/trixel_font.hpp>
#include <irreden/render/widget_draw.hpp>

#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace IRPrefab::WidgetText {

// The theme's text spec as `Widget::detail::resolveThemeText` binds it for a
// frame. The default is the lattice theme, for callers outside a widget tick.
using ThemeText = IRPrefab::Text::TextSpec;

inline const ThemeText &latticeThemeText() {
    return Widget::detail::latticeWidgetTextSpec(IRRender::TextSize::LARGE);
}

// The spec parameter of every helper whose result borrows it: a returned run
// or spec points into it, so it binds only a spec that outlives the call, and
// a temporary is a compile error rather than a dangling result.
class BorrowedSpec {
  public:
    BorrowedSpec(const Text::TextSpec &spec)
        : m_spec(&spec) {}
    BorrowedSpec(Text::TextSpec &&) = delete;
    BorrowedSpec(const Text::TextSpec &&) = delete;

    const Text::TextSpec &get() const {
        return *m_spec;
    }

  private:
    const Text::TextSpec *m_spec;
};

// Everything a renderer queues for one run but the colour. `text_` views a
// string, and `spec_` a spec, the caller owns for as long as the run is
// queued. The spec is borrowed because a native one owns its fallback chain,
// and copying it per widget would allocate.
struct TextRun {
    std::string_view text_;
    IRMath::ivec2 pos_ = IRMath::ivec2(0);
    IRComponents::TextAlignH alignH_ = IRComponents::TextAlignH::LEFT;
    IRComponents::TextAlignV alignV_ = IRComponents::TextAlignV::TOP;
    // Alignment box; 0 on an axis aligns against the canvas extent.
    IRMath::ivec2 box_ = IRMath::ivec2(0);
    const Text::TextSpec *spec_ = &latticeThemeText();
};

// Queues `run`: onto the screen text queue when its spec draws natively,
// otherwise into `commands` as lattice glyphs. `highlight` recolours a byte span.
inline void queue(
    std::vector<IRRender::GlyphDrawCommand> &commands,
    const TextRun &run,
    IRMath::ivec2 canvasSize,
    IRMath::Color color,
    Text::detail::ColorSpan highlight = {}
) {
    if (Text::detail::queueResolved(
            run.text_,
            run.pos_,
            *run.spec_,
            color,
            run.alignH_,
            run.alignV_,
            run.box_,
            highlight
        )) {
        return;
    }
    const std::size_t firstCommand = commands.size();
    IRPrefab::GuiText::queueGuiText(
        commands,
        run.text_,
        run.pos_,
        canvasSize,
        color,
        run.spec_->fontSize_,
        run.alignH_,
        run.alignV_,
        run.box_.x,
        run.box_.y,
        run.spec_->wrapWidth_,
        run.spec_->size_
    );
    const std::size_t begin = firstCommand + highlight.begin_;
    const std::size_t end = IRMath::min(begin + highlight.length_, commands.size());
    for (std::size_t command = begin; command < end; ++command) {
        commands[command].colorPacked = highlight.color_.toPackedRGBA();
    }
}

} // namespace IRPrefab::WidgetText

inline void
IRPrefab::Widget::detail::GuiPainter::queue(const WidgetText::TextRun &run, IRMath::Color color) {
    WidgetText::queue(m_commands, run, m_canvas->size_, color);
}

namespace IRPrefab::WidgetText {

// Centred both ways inside `[pos, pos + size)`.
inline TextRun
centered(std::string_view text, IRMath::ivec2 pos, IRMath::ivec2 size, BorrowedSpec spec) {
    TextRun run;
    run.text_ = text;
    run.pos_ = pos;
    run.alignH_ = IRComponents::TextAlignH::CENTER;
    run.alignV_ = IRComponents::TextAlignV::CENTER;
    run.box_ = size;
    run.spec_ = &spec.get();
    return run;
}

// Left-aligned at `pos`, centred vertically within `height`.
inline TextRun
leftCentered(std::string_view text, IRMath::ivec2 pos, int height, BorrowedSpec spec) {
    TextRun run;
    run.text_ = text;
    run.pos_ = pos;
    run.alignV_ = IRComponents::TextAlignV::CENTER;
    run.box_ = IRMath::ivec2(0, height);
    run.spec_ = &spec.get();
    return run;
}

// Borrowed from `themeText` or this tick's prepared faces, never copied (see
// `Widget::detail::widgetTextSpec`).
inline const Text::TextSpec &widgetSpec(BorrowedSpec themeText, IRRender::TextSize size) {
    return Widget::detail::widgetTextSpec(themeText.get(), size);
}

// The spec of a widget component that carries its own text size and font.
template <typename WidgetData>
inline const Text::TextSpec &widgetSpec(BorrowedSpec themeText, const WidgetData &data) {
    return Widget::detail::widgetTextSpec(themeText.get(), data.textSize_, data.font_);
}

inline TextRun buttonCaption(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetButton &button,
    IRMath::ivec2 pos,
    BorrowedSpec themeText = latticeThemeText()
) {
    return centered(button.label_, pos, widget.size_, widgetSpec(themeText, button));
}

inline TextRun checkboxCaption(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetCheckbox &checkbox,
    IRMath::ivec2 pos,
    const IRPrefab::Widget::WidgetTheme &theme,
    BorrowedSpec themeText = latticeThemeText()
) {
    return leftCentered(
        checkbox.label_,
        IRMath::ivec2(pos.x + theme.checkboxBoxSize_ + theme.padding_ * 2, pos.y),
        widget.size_.y,
        widgetSpec(themeText, checkbox)
    );
}

inline TextRun radioCaption(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetRadio &radio,
    IRMath::ivec2 pos,
    const IRPrefab::Widget::WidgetTheme &theme,
    BorrowedSpec themeText = latticeThemeText()
) {
    return leftCentered(
        radio.label_,
        IRMath::ivec2(pos.x + theme.radioBoxSize_ + theme.padding_ * 2, pos.y),
        widget.size_.y,
        widgetSpec(themeText, IRRender::TextSize::LARGE)
    );
}

// A slider's label row: one line of its text, or 0 with no label. The label
// and the value readout share it; the track and thumb sit below it.
inline int sliderLabelHeight(
    const IRComponents::C_WidgetSlider &slider, const ThemeText &themeText = latticeThemeText()
) {
    return slider.label_.empty() ? 0 : Text::lineHeight(widgetSpec(themeText, slider));
}

inline TextRun sliderLabel(
    const IRComponents::C_WidgetSlider &slider,
    IRMath::ivec2 pos,
    BorrowedSpec themeText = latticeThemeText()
) {
    return leftCentered(
        slider.label_,
        pos,
        sliderLabelHeight(slider, themeText.get()),
        widgetSpec(themeText, slider)
    );
}

// The value readout's text, in a buffer the caller keeps alive while the run
// is queued, so the renderer formats it without allocating.
struct SliderValueText {
    char text_[16];
};

inline SliderValueText sliderValueText(const IRComponents::C_WidgetSlider &slider) {
    SliderValueText value;
    std::snprintf(value.text_, sizeof(value.text_), "%.2f", slider.currentValue_);
    return value;
}

// Right-aligned within the label row; drawn only when the slider has a label.
inline TextRun sliderValue(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetSlider &slider,
    IRMath::ivec2 pos,
    const SliderValueText &value,
    BorrowedSpec themeText = latticeThemeText()
) {
    TextRun run;
    run.text_ = value.text_;
    run.pos_ = pos;
    run.alignH_ = IRComponents::TextAlignH::RIGHT;
    run.alignV_ = IRComponents::TextAlignV::CENTER;
    run.box_ = IRMath::ivec2(widget.size_.x, sliderLabelHeight(slider, themeText.get()));
    run.spec_ = &widgetSpec(themeText, slider);
    return run;
}

inline int panelTitleBarHeight(
    const IRComponents::WidgetFont &font,
    const IRPrefab::Widget::WidgetTheme &theme,
    const ThemeText &themeText = latticeThemeText()
) {
    return Text::lineHeight(
               Widget::detail::widgetTextSpec(themeText, IRRender::TextSize::LARGE, font)
           ) +
           theme.padding_ * 2;
}

inline int panelTitleBarHeight(
    const IRComponents::C_WidgetPanel &panel,
    const IRPrefab::Widget::WidgetTheme &theme,
    const ThemeText &themeText = latticeThemeText()
) {
    return panelTitleBarHeight(panel.font_, theme, themeText);
}

inline TextRun panelTitle(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetPanel &panel,
    IRMath::ivec2 pos,
    const IRPrefab::Widget::WidgetTheme &theme,
    BorrowedSpec themeText = latticeThemeText()
) {
    return centered(
        panel.title_,
        pos,
        IRMath::ivec2(widget.size_.x, panelTitleBarHeight(panel, theme, themeText.get())),
        Widget::detail::widgetTextSpec(themeText.get(), IRRender::TextSize::LARGE, panel.font_)
    );
}

// The number field's text: the edit buffer while editing, else the formatted
// value, which the caller formats into a string it owns.
inline std::string_view
numberFieldShownText(const IRComponents::C_WidgetNumberField &field, const std::string &formatted) {
    return field.editing_ ? std::string_view(field.editBuffer_) : std::string_view(formatted);
}

inline int numberFieldCursorWidth(
    const IRComponents::C_WidgetNumberField &field, const IRPrefab::Widget::WidgetTheme &theme
) {
    return field.editing_ ? theme.textInputCursorWidth_ : 0;
}

// Right-aligned, clear of the edit cursor's reserve at the right edge.
inline TextRun numberFieldText(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetNumberField &field,
    IRMath::ivec2 pos,
    const IRPrefab::Widget::WidgetTheme &theme,
    std::string_view shownText,
    BorrowedSpec themeText = latticeThemeText()
) {
    const int padding = theme.padding_ * 2;
    TextRun run;
    run.text_ = shownText;
    run.pos_ = IRMath::ivec2(pos.x + padding, pos.y);
    run.alignH_ = IRComponents::TextAlignH::RIGHT;
    run.alignV_ = IRComponents::TextAlignV::CENTER;
    run.box_ = IRMath::ivec2(
        IRMath::max(0, widget.size_.x - padding * 2 - numberFieldCursorWidth(field, theme)),
        widget.size_.y
    );
    run.spec_ = &widgetSpec(themeText, field);
    return run;
}

// The edit caret: the shown text is right-aligned against the caret's
// reserve, so the caret sits at the reserve's left edge, one line tall.
inline GuiRect numberFieldCursor(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetNumberField &field,
    IRMath::ivec2 pos,
    const IRPrefab::Widget::WidgetTheme &theme,
    const ThemeText &themeText = latticeThemeText()
) {
    const int padding = theme.padding_ * 2;
    const int width = numberFieldCursorWidth(field, theme);
    const int height = Text::measure({}, widgetSpec(themeText, field)).size_.y;
    return {
        IRMath::ivec2(
            pos.x + widget.size_.x - padding - width,
            pos.y + (widget.size_.y - height) / 2
        ),
        IRMath::ivec2(width, height)
    };
}

struct TextInputViewport {
    TextRun text_;
    GuiRect cursor_;
};

// A single-line window follows the insertion point without modifying the value.
// Reserve cursor width even while unfocused so focus and blinking do not reflow it.
inline TextInputViewport textInputViewport(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetTextInput &textInput,
    IRMath::ivec2 pos,
    const IRPrefab::Widget::WidgetTheme &theme,
    BorrowedSpec themeText = latticeThemeText()
) {
    const int width = IRMath::max(0, widget.size_.x);
    const int inset = IRMath::min(theme.padding_ * 2, width / 2);
    const int innerWidth = width - inset * 2;
    const int cursorWidth = IRMath::min(theme.textInputCursorWidth_, innerWidth);
    const Text::TextSpec &spec = widgetSpec(themeText, IRRender::TextSize::LARGE);
    const int capacity = (innerWidth - cursorWidth) / Text::advance(spec);
    const int length = static_cast<int>(textInput.text_.size());
    const int cursor = IRMath::clamp(textInput.cursorPos_, 0, length);
    const int first = IRMath::clamp(cursor - capacity / 2, 0, IRMath::max(0, length - capacity));
    TextInputViewport viewport;
    const std::string_view shown = std::string_view(textInput.text_).substr(first, capacity);
    viewport.text_ = leftCentered(shown, IRMath::ivec2(pos.x + inset, pos.y), widget.size_.y, spec);
    const int cursorHeight =
        IRMath::min(Text::measure({}, spec).size_.y, IRMath::max(0, widget.size_.y));
    viewport.cursor_ = {
        IRMath::ivec2(
            pos.x + inset + Text::caretOffset(shown, cursor - first, spec),
            pos.y + (widget.size_.y - cursorHeight) / 2
        ),
        IRMath::ivec2(cursorWidth, cursorHeight)
    };
    return viewport;
}

inline TextRun textInputText(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetTextInput &textInput,
    IRMath::ivec2 pos,
    const IRPrefab::Widget::WidgetTheme &theme,
    BorrowedSpec themeText = latticeThemeText()
) {
    return textInputViewport(widget, textInput, pos, theme, themeText).text_;
}

// Item `index` drawn on visible row `row` (0 = the top row).
inline TextRun listRow(
    const IRComponents::C_WidgetList &list,
    IRMath::ivec2 pos,
    const IRPrefab::Widget::WidgetTheme &theme,
    int row,
    int index,
    BorrowedSpec themeText = latticeThemeText()
) {
    const int itemH = list.rowHeight();
    return leftCentered(
        list.items_[static_cast<std::size_t>(index)],
        IRMath::ivec2(pos.x + theme.padding_ * 2, pos.y + row * itemH),
        itemH,
        widgetSpec(themeText, list)
    );
}

// Every world-scoped value a table's layout reads: the theme's insets and the
// text route its cells are measured on. WIDGET_RENDER_TABLE holds one, compares
// it once per dispatch and advances its style epoch on a difference; a value
// the layout starts to read is added here first.
struct TableStyle {
    IRMath::ivec2 inset_ = IRMath::ivec2(0);
    // Width kept free beside the rows for the position thumb.
    int thumbReserve_ = 0;
    IRRender::FontId font_ = IRRender::kInvalidFontId;
    int sizePx_ = 0;
    std::uint32_t strikeId_ = 0;
    int factor_ = 1;
    float texelPxX_ = 1.0f;
    float texelPxY_ = 1.0f;
    // A table that names its own font measures in a prepared face: one more
    // prepared face, or one more strike made for any of them, is a change.
    std::size_t preparedFaces_ = 0;
    std::uint32_t nextStrikeId_ = 0;

    bool operator==(const TableStyle &) const = default;
};

inline TableStyle tableStyle(
    const IRPrefab::Widget::WidgetTheme &theme, BorrowedSpec themeText = latticeThemeText()
) {
    const Text::TextSpec &spec = themeText.get();
    TableStyle style;
    style.inset_ = IRMath::ivec2(theme.padding_ * 2, theme.padding_);
    style.thumbReserve_ = IRPrefab::Widget::detail::kPositionThumbWidth + theme.borderThickness_;
    style.font_ = spec.font_;
    style.sizePx_ = spec.sizePx_;
    style.strikeId_ = spec.native_.strikeId_;
    style.factor_ = spec.native_.factor_;
    style.texelPxX_ = spec.native_.texelPxX_;
    style.texelPxY_ = spec.native_.texelPxY_;
    if (spec.native_.fonts_ != nullptr) {
        style.preparedFaces_ = spec.native_.fonts_->preparedFaces_.size();
        style.nextStrikeId_ = spec.native_.fonts_->nextStrikeId_;
    }
    return style;
}

// Lays `table` out for a widget `widgetWidth` wide under `style`, and does
// nothing when its content revision, `styleEpoch` and that width are the ones
// its layout was made at. `styleEpoch` is the caller's count of changes to
// `style`, above zero; `themeText` is the spec `style` was taken from.
//
// The width always leaves room for the position thumb, so whether the table
// overflows never changes how it wraps.
inline void buildTable(
    IRComponents::C_WidgetTable &table,
    int widgetWidth,
    const TableStyle &style,
    std::uint32_t styleEpoch,
    BorrowedSpec themeText = latticeThemeText()
) {
    IRComponents::C_WidgetTable::Built &built = table.built_;
    if (built.revision_ == table.revision_ && built.styleEpoch_ == styleEpoch &&
        built.width_ == widgetWidth) {
        return;
    }

    const Text::TextSpec &spec = widgetSpec(themeText, table);
    const int advance = IRMath::max(1, Text::advance(spec));
    const auto inChars = [advance](const std::vector<int> &chars) {
        std::vector<int> widths(chars.size());
        for (std::size_t column = 0; column < chars.size(); ++column) {
            widths[column] = IRMath::max(0, chars[column]) * advance;
        }
        return widths;
    };
    TextTable::Spec layoutSpec;
    layoutSpec.header_ = table.header_;
    layoutSpec.rows_ = table.rows_;
    layoutSpec.width_ = widgetWidth - style.inset_.x * 2 - style.thumbReserve_;
    layoutSpec.gap_ = IRMath::max(0, table.gapChars_) * advance;
    layoutSpec.minLastColumnWidth_ = IRMath::max(0, table.minLastColumnChars_) * advance;
    layoutSpec.stackedIndent_ = IRMath::max(0, table.stackedIndentChars_) * advance;
    layoutSpec.columnWidths_ = inChars(table.columnChars_);
    layoutSpec.columnMaxWidths_ = inChars(table.columnMaxChars_);

    built.layout_ = TextTable::layout(layoutSpec, spec);
    built.headerLines_ = 0;
    for (const TextTable::Line &line : built.layout_.lines_) {
        if (line.row_ != TextTable::kHeaderRow) {
            break;
        }
        ++built.headerLines_;
    }
    built.linePitch_ = Text::lineHeight(spec) + IRMath::max(0, table.linePadding_);
    built.inset_ = style.inset_;
    built.revision_ = table.revision_;
    built.styleEpoch_ = styleEpoch;
    built.width_ = widgetWidth;
}

// `segment` of a table line drawn in line slot `slot` (0 = the widget's first
// text line, header lines included). `tableText` is the table's own spec,
// `widgetSpec(themeText, table)`: a caller placing every segment of a table
// resolves it once.
inline TextRun tableSegment(
    const IRComponents::C_WidgetTable &table,
    IRMath::ivec2 pos,
    int slot,
    const TextTable::Segment &segment,
    BorrowedSpec tableText
) {
    const IRMath::ivec2 inset = table.built_.inset_;
    const int pitch = table.linePitch();
    return leftCentered(
        segment.text_,
        IRMath::ivec2(pos.x + inset.x + segment.offset_, pos.y + inset.y + slot * pitch),
        pitch,
        tableText
    );
}

// The selected item, or a dash with nothing selected.
inline std::string_view dropdownHeaderLabel(const IRComponents::C_WidgetDropdown &dd) {
    if (!dd.activeTypeahead().empty()) {
        return dd.activeTypeahead();
    }
    const int n = static_cast<int>(dd.items_.size());
    if (dd.selectedIndex_ >= 0 && dd.selectedIndex_ < n) {
        return dd.items_[static_cast<std::size_t>(dd.selectedIndex_)];
    }
    return "---";
}

inline TextRun dropdownHeader(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetDropdown &dd,
    IRMath::ivec2 pos,
    const IRPrefab::Widget::WidgetTheme &theme,
    BorrowedSpec themeText = latticeThemeText()
) {
    return leftCentered(
        dropdownHeaderLabel(dd),
        IRMath::ivec2(
            pos.x + IRPrefab::Widget::detail::dropdownHorizontalInset(theme.padding_),
            pos.y
        ),
        widget.size_.y,
        widgetSpec(themeText, dd)
    );
}

// The header's text region: the header less the chevron's reserve at its
// right edge, the reserve `dropdownMinimumWidth` sizes a header for.
inline GuiRect dropdownHeaderTextRegion(
    const IRComponents::C_Widget &widget,
    IRMath::ivec2 pos,
    const IRPrefab::Widget::WidgetTheme &theme
) {
    const int reserve = IRPrefab::Widget::detail::kDropdownTextChevronGap +
                        IRPrefab::Widget::detail::kDropdownChevronWidth +
                        IRPrefab::Widget::detail::dropdownHorizontalInset(theme.padding_);
    return {pos, IRMath::ivec2(IRMath::max(0, widget.size_.x - reserve), widget.size_.y)};
}

// The open item strip where @p layout places it: the visible window only.
inline GuiRect dropdownStripRect(
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetDropdown &dd,
    IRMath::ivec2 pos,
    const IRComponents::C_WidgetDropdown::StripLayout &layout
) {
    return {
        IRMath::ivec2(pos.x, pos.y + layout.offsetY_),
        IRMath::ivec2(widget.size_.x, dd.stripHeight(layout))
    };
}

inline TextRun dropdownStripRow(
    const IRComponents::C_WidgetDropdown &dd,
    IRMath::ivec2 pos,
    const IRComponents::C_WidgetDropdown::StripLayout &layout,
    const IRPrefab::Widget::WidgetTheme &theme,
    int index,
    BorrowedSpec themeText = latticeThemeText()
) {
    return leftCentered(
        dd.items_[static_cast<std::size_t>(index)],
        IRMath::ivec2(
            pos.x + IRPrefab::Widget::detail::dropdownHorizontalInset(theme.padding_),
            pos.y + dd.itemTopOffsetY(layout, index)
        ),
        dd.rowHeight(),
        widgetSpec(themeText, dd)
    );
}

inline void queueDropdownStripRow(
    std::vector<IRRender::GlyphDrawCommand> &commands,
    const IRComponents::C_WidgetDropdown &dd,
    IRMath::ivec2 pos,
    const IRComponents::C_WidgetDropdown::StripLayout &layout,
    const IRPrefab::Widget::WidgetTheme &theme,
    int index,
    IRMath::ivec2 canvasSize,
    IRMath::Color textColor,
    const ThemeText &themeText = latticeThemeText()
) {
    const IRComponents::C_WidgetDropdown::MatchSpan span =
        dd.matchSpan(dd.items_[static_cast<std::size_t>(index)]);
    queue(
        commands,
        dropdownStripRow(dd, pos, layout, theme, index, themeText),
        canvasSize,
        textColor,
        {static_cast<std::size_t>(span.begin_),
         static_cast<std::size_t>(span.length_),
         theme.matchText_}
    );
}

inline TextRun label(
    const IRComponents::C_WidgetLabel &labelData,
    IRMath::ivec2 pos,
    BorrowedSpec themeText = latticeThemeText()
) {
    TextRun run;
    run.text_ = labelData.text_;
    run.pos_ = pos;
    run.spec_ = &widgetSpec(themeText, labelData);
    return run;
}

// The buffers a voxel-text style lays out into, kept by the caller across
// calls so a frame's layout reuses their capacity.
struct StyledTextScratch {
    IRRender::VoxelTextLayout voxelLayout_;
    IRRender::VoxelTextScratch voxelScratch_;
};

// One free-text entity (C_TextSegment + C_TextStyle), as TEXT_TO_TRIXEL draws
// it: isometric voxel letters for a voxel style, glyphs otherwise.
inline void queueStyledText(
    std::vector<IRRender::GlyphDrawCommand> &commands,
    std::string_view text,
    IRMath::ivec2 pos,
    IRMath::ivec2 canvasSize,
    const IRComponents::C_TextStyle &style,
    StyledTextScratch &scratch
) {
    if (IRRender::isVoxelTextStyle(style.voxel_)) {
        IRRender::layoutVoxelText(text, style.voxel_, scratch.voxelLayout_, scratch.voxelScratch_);
        IRPrefab::GuiText::expandVoxelTextToCommands(
            commands,
            scratch.voxelLayout_,
            pos,
            canvasSize,
            style.faceColors_,
            style.alignH_,
            style.alignV_,
            style.boxWidth_,
            style.boxHeight_
        );
        return;
    }
    IRPrefab::GuiText::expandTextToCommands(
        commands,
        text,
        pos,
        canvasSize,
        style.color_,
        style.wrapWidth_,
        style.alignH_,
        style.alignV_,
        style.boxWidth_,
        style.boxHeight_,
        style.fontSize_,
        style.textSize_
    );
}

// The union of the glyph cells `commands` draw, in GUI-canvas trixels: a
// command's cell is its styleFlags cell scaled by its font size. A glyph whose
// font rows are all unlit (a space) draws nothing and adds nothing. Empty
// when no command draws. `fontBuffer` is `GuiText::buildFontBuffer()`.
inline GuiRect drawnCellBounds(
    std::span<const IRRender::GlyphDrawCommand> commands, std::span<const std::uint32_t> fontBuffer
) {
    GuiRect bounds{};
    for (const IRRender::GlyphDrawCommand &cmd : commands) {
        const int fontSize = static_cast<int>(cmd.styleFlags & 0xFFu);
        const int cellW = static_cast<int>(
            (cmd.styleFlags >> IRRender::kGlyphStyleCellWidthShift) & IRRender::kGlyphStyleCellMask
        );
        const int cellH = static_cast<int>(
            (cmd.styleFlags >> IRRender::kGlyphStyleCellHeightShift) & IRRender::kGlyphStyleCellMask
        );
        bool lit = false;
        for (int row = 0; row < cellH && !lit; ++row) {
            const std::size_t index = static_cast<std::size_t>(cmd.firstFontRow) + row;
            lit = index < fontBuffer.size() && fontBuffer[index] != 0u;
        }
        if (!lit) {
            continue;
        }
        const IRMath::ivec2 pos(
            static_cast<std::int16_t>(cmd.positionPacked & 0xFFFFu),
            static_cast<std::int16_t>(cmd.positionPacked >> 16)
        );
        bounds = boundingBox(bounds, {pos, IRMath::ivec2(cellW, cellH) * fontSize});
    }
    return bounds;
}

} // namespace IRPrefab::WidgetText

#endif /* WIDGET_TEXT_LAYOUT_H */
