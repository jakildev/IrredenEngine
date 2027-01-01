#ifndef WIDGET_DRAW_H
#define WIDGET_DRAW_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/trixel_text.hpp>
#include <irreden/render/trixel_font.hpp>
#include <irreden/render/gui_text_batch.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>

#include <irreden/render/widget_theme.hpp>
#include <irreden/render/components/component_widget.hpp>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace IRPrefab::WidgetText {
struct TextRun;
} // namespace IRPrefab::WidgetText

namespace IRPrefab::Widget::detail {

// Widget text renders through the batched compute path (IRPrefab::GuiText)
// at this base font size. 1 == the native glyph cell (no upscale); a widget's
// own TextSize picks the cell. A higher-resolution GUI canvas can raise this
// for larger body text without touching call sites.
constexpr int kWidgetTextFontSize = 1;

inline IRPrefab::Text::TextSpec
widgetTextSpec(IRRender::TextSize size = IRRender::TextSize::LARGE) {
    return {size, kWidgetTextFontSize, 0};
}

// `widgetTextSpec(size)`, held for the process so the per-widget overloads
// below can return a reference on every path.
inline const IRPrefab::Text::TextSpec &latticeWidgetTextSpec(IRRender::TextSize size) {
    static_assert(static_cast<int>(IRRender::TextSize::SMALL) == 1);
    static const std::array<IRPrefab::Text::TextSpec, 2> specs{
        widgetTextSpec(IRRender::TextSize::LARGE),
        widgetTextSpec(IRRender::TextSize::SMALL)
    };
    return specs[static_cast<std::size_t>(size)];
}

// The theme's text spec bound to this frame (`Text::resolve`), with every
// prepared widget face bound alongside it (`Text::resolvePreparedFaces`).
// Widget systems resolve it once in `beginTick` and pass it to every
// placement helper.
inline IRPrefab::Text::TextSpec resolveThemeText(const WidgetTheme &theme) {
    IRPrefab::Text::TextSpec spec = widgetTextSpec();
    spec.font_ = theme.font_;
    spec.sizePx_ = theme.sizePx_;
    spec = IRPrefab::Text::resolve(spec);
    if (spec.native_.fonts_ != nullptr) {
        IRPrefab::Text::resolvePreparedFaces(spec.native_.queue_, *spec.native_.fonts_);
    }
    return spec;
}

// A widget's spec under the resolved theme spec `themeText`: the theme's font
// when it draws natively, else the lattice set the widget's own `size` names.
// Returned by reference, never copied: a native spec owns its fallback chain,
// so a copy per widget would allocate. The reference outlives neither
// `themeText` nor the tick.
inline const IRPrefab::Text::TextSpec &
widgetTextSpec(const IRPrefab::Text::TextSpec &themeText, IRRender::TextSize size) {
    if (IRPrefab::Text::isNative(themeText)) {
        return themeText;
    }
    return latticeWidgetTextSpec(size);
}
const IRPrefab::Text::TextSpec &
widgetTextSpec(IRPrefab::Text::TextSpec &&themeText, IRRender::TextSize size) = delete;

// A widget's spec when it names its own `font`: that face while it draws
// natively on the route `themeText` was resolved on, else the spec the theme
// gives `size`. The face is the one `resolveThemeText` bound this tick, so
// this neither reads a singleton nor touches the atlas nor allocates, and is
// safe per entity; an unprepared one draws the theme's spec until the next
// `resolveThemeText` prepares it. Borrowed, like the overload above.
inline const IRPrefab::Text::TextSpec &widgetTextSpec(
    const IRPrefab::Text::TextSpec &themeText,
    IRRender::TextSize size,
    const IRComponents::WidgetFont &font
) {
    if (const IRPrefab::Text::TextSpec *spec =
            IRPrefab::Text::preparedSpec(themeText.native_, font.font_, font.sizePx_)) {
        return *spec;
    }
    return widgetTextSpec(themeText, size);
}
const IRPrefab::Text::TextSpec &widgetTextSpec(
    IRPrefab::Text::TextSpec &&themeText,
    IRRender::TextSize size,
    const IRComponents::WidgetFont &font
) = delete;

// Prepares the face `font` names for the widget that carries it.
inline void prepareWidgetFont(const IRComponents::WidgetFont &font) {
    IRPrefab::Text::prepareFace(font.font_, font.sizePx_);
}

// `IRRender::fillRect` that is opaque to text: the native text `queue` holds
// under the fill is hidden, as the fill hides the lattice text under it,
// whatever the fill's alpha. A null `queue` is a plain fill.
inline void fillOpaque(
    IRComponents::C_TriangleCanvasTextures &canvas,
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    IRMath::Color color,
    int distance,
    IRRender::RectFillScratch &scratch,
    IRComponents::C_ScreenTextQueue *queue
) {
    IRRender::fillRect(canvas, pos, size, color, distance, scratch);
    if (queue != nullptr) {
        IRPrefab::Text::hideUnder(*queue, {pos, size}, color.alpha_);
    }
}

inline void fillOpaque(
    IRComponents::C_TriangleCanvasTextures &canvas,
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    IRMath::Color color,
    int distance,
    IRRender::RectFillScratch &scratch,
    const IRPrefab::Text::TextSpec &themeText
) {
    fillOpaque(canvas, pos, size, color, distance, scratch, themeText.native_.queue_);
}

// The chevron is a 6-wide "v" of lattice diamonds; its display spans one row
// above and below its three bitmap rows, and the width leaves room for the
// parity-alignment shift.
constexpr int kDropdownChevronWidth = 7;
constexpr int kDropdownChevronHeight = 5;
constexpr int kDropdownTextChevronGap = 1;
constexpr int kDropdownTextParityAllowance = 1;

inline int dropdownHorizontalInset(int padding) {
    return padding * 2;
}

inline int dropdownMinimumWidth(std::string_view text, int padding) {
    return dropdownHorizontalInset(padding) + kDropdownTextParityAllowance +
           IRPrefab::Text::measure(text, widgetTextSpec()).size_.x + kDropdownTextChevronGap +
           kDropdownChevronWidth + dropdownHorizontalInset(padding);
}

// Picks the background color for a widget given its interactive state.
// Centralized so every widget render system follows the same palette.
inline IRMath::Color stateBackground(
    const WidgetTheme &theme,
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetState &state
) {
    if (widget.disabled_)
        return theme.backgroundDisabled_;
    if (state.pressed_)
        return theme.backgroundPressed_;
    if (state.hovered_)
        return theme.backgroundHover_;
    return theme.backgroundIdle_;
}

inline IRMath::Color stateBorder(
    const WidgetTheme &theme,
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetState &state
) {
    if (widget.disabled_)
        return theme.borderDisabled_;
    if (widget.borderOverride_.alpha_ != 0)
        return widget.borderOverride_;
    if (state.pressed_)
        return theme.borderPressed_;
    if (state.hovered_)
        return theme.borderHover_;
    if (state.focused_)
        return theme.borderFocused_;
    return theme.borderIdle_;
}

inline IRMath::Color stateText(const WidgetTheme &theme, const IRComponents::C_Widget &widget) {
    return widget.disabled_ ? theme.textDisabled_ : theme.textIdle_;
}

// One widget render system's GUI painting state, reused frame to frame: the
// GUI canvas, the theme (the `C_WidgetTheme` singleton, never a copy) with its
// text spec resolved for the frame, rect scratch, and the glyph commands the
// system's ticks queue. `begin` from `beginTick`, so no tick looks anything
// up; `flush` from `endTick`. A system may flush more than once a frame to
// order its text against later fills (the dropdown's open panels).
class GuiPainter {
  public:
    void begin() {
        begin(
            IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(
                IRRender::getCanvas("gui")
            )
        );
    }

    void begin(IRComponents::C_TriangleCanvasTextures &canvas) {
        m_canvas = &canvas;
        m_theme = &defaultTheme();
        m_themeText = resolveThemeText(*m_theme);
    }

    IRComponents::C_TriangleCanvasTextures &canvas() const {
        return *m_canvas;
    }
    IRMath::ivec2 canvasSize() const {
        return m_canvas->size_;
    }
    const WidgetTheme &theme() const {
        return *m_theme;
    }
    const IRPrefab::Text::TextSpec &themeText() const {
        return m_themeText;
    }
    IRRender::RectFillScratch &scratch() {
        return m_scratch;
    }
    std::vector<IRRender::GlyphDrawCommand> &commands() {
        return m_commands;
    }

    // A plain `IRRender::fillRect`: native text queued earlier stays over it.
    void fill(IRMath::ivec2 pos, IRMath::ivec2 size, IRMath::Color color, int distance) {
        IRRender::fillRect(*m_canvas, pos, size, color, distance, m_scratch);
    }

    void fillOpaque(IRMath::ivec2 pos, IRMath::ivec2 size, IRMath::Color color, int distance) {
        detail::fillOpaque(*m_canvas, pos, size, color, distance, m_scratch, m_themeText);
    }

    void border(
        IRMath::ivec2 pos, IRMath::ivec2 size, IRMath::Color color, int distance, int thickness
    ) {
        IRRender::drawBorder(*m_canvas, pos, size, color, distance, thickness, m_scratch);
    }

    // The standard interactive frame: the state background, then the state
    // border at the theme's thickness.
    void frame(
        const IRComponents::C_Widget &widget,
        const IRComponents::C_WidgetState &state,
        IRMath::ivec2 pos,
        IRMath::ivec2 size
    ) {
        fillOpaque(
            pos,
            size,
            stateBackground(*m_theme, widget, state),
            IRRender::kWidgetBackgroundDistance
        );
        border(
            pos,
            size,
            stateBorder(*m_theme, widget, state),
            IRRender::kWidgetBorderDistance,
            m_theme->borderThickness_
        );
    }

    // `WidgetText::queue` into this painter's commands; defined beside
    // `TextRun` in widget_text_layout.hpp, the header every caller builds
    // its run from.
    void queue(const IRPrefab::WidgetText::TextRun &run, IRMath::Color color);

    void flush() {
        IRPrefab::GuiText::dispatchGuiText(m_commands);
    }

  private:
    IRComponents::C_TriangleCanvasTextures *m_canvas = nullptr;
    const WidgetTheme *m_theme = nullptr;
    IRPrefab::Text::TextSpec m_themeText;
    IRRender::RectFillScratch m_scratch;
    std::vector<IRRender::GlyphDrawCommand> m_commands;
};

// Width of the passive position thumb a scrolling list or table paints inside
// its right border.
inline constexpr int kPositionThumbWidth = 3;

// The passive position thumb of a widget at `pos`, `size`: a track from
// `trackTop` below the widget's top edge, `trackHeight` tall, inside the
// right border, and `thumb` on it. Paints nothing when `thumb` is empty.
inline void paintPositionThumb(
    GuiPainter &painter,
    IRMath::ivec2 pos,
    IRMath::ivec2 size,
    int trackTop,
    int trackHeight,
    IRComponents::WidgetThumbSpan thumb
) {
    if (thumb.height_ <= 0) {
        return;
    }
    const WidgetTheme &theme = painter.theme();
    const int thumbWidth = IRMath::min(kPositionThumbWidth, size.x);
    const IRMath::ivec2 trackPos(
        pos.x + size.x - theme.borderThickness_ - thumbWidth,
        pos.y + trackTop
    );
    painter.fillOpaque(
        trackPos,
        IRMath::ivec2(thumbWidth, trackHeight),
        theme.scrollTrack_,
        IRRender::kWidgetBorderDistance
    );
    painter.fillOpaque(
        IRMath::ivec2(trackPos.x, trackPos.y + thumb.offsetY_),
        IRMath::ivec2(thumbWidth, thumb.height_),
        theme.scrollThumb_,
        IRRender::kWidgetBorderDistance
    );
}

// The checkbox / radio indicator: a `boxSize` square at the widget's left
// edge, vertically centred, in the standard frame, with an inset `fill`
// square when `on`.
inline void paintToggleBox(
    GuiPainter &painter,
    const IRComponents::C_Widget &widget,
    const IRComponents::C_WidgetState &state,
    IRMath::ivec2 pos,
    int boxSize,
    bool on,
    IRMath::Color fill
) {
    const IRMath::ivec2 boxPos(pos.x, pos.y + (widget.size_.y - boxSize) / 2);
    painter.frame(widget, state, boxPos, IRMath::ivec2(boxSize));
    if (!on) {
        return;
    }
    const int inset = painter.theme().borderThickness_ + 2;
    painter.fillOpaque(
        boxPos + IRMath::ivec2(inset),
        IRMath::ivec2(boxSize - 2 * inset),
        fill,
        IRRender::kWidgetLabelDistance
    );
}

} // namespace IRPrefab::Widget::detail

#endif /* WIDGET_DRAW_H */
