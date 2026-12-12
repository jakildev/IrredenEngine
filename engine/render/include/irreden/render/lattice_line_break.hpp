#ifndef IR_RENDER_LATTICE_LINE_BREAK_H
#define IR_RENDER_LATTICE_LINE_BREAK_H

// The one line-break rule of lattice text. Measuring (IRPrefab::Text) and
// drawing (IRRender::renderText, IRPrefab::GuiText::expandTextToCommands)
// both walk a run byte by byte through `lineBreakAt`, so a run measures as
// it draws. Every extent is in texels at the run's scale, relative to the
// start of the current line.

#include <irreden/ir_math.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

namespace IRRender {

// A line limit under which no line wraps; newlines still break.
constexpr int kNoLineLimit = std::numeric_limits<int>::max();

enum class LineBreak : std::uint8_t {
    NONE,
    // The line breaks and this byte draws at the new line's start.
    BEFORE,
    // The line breaks and this byte (a newline or a wrapping space) draws nothing.
    CONSUMED,
};

// Advance of the word that starts at byte `first`, up to the next space or newline.
constexpr int wordAdvance(std::string_view text, std::size_t first, int stepX) {
    int width = 0;
    for (std::size_t i = first; i < text.size() && text[i] != ' ' && text[i] != '\n'; ++i) {
        width += stepX;
    }
    return width;
}

// Whether the line breaks at byte `i`, with the pen `lineX` texels past the
// line's start. A space breaks when the word after it would pass
// `lineLimit`; any other glyph breaks when its `glyphWidth` cell would, even
// at a line's start. `lineLimit` may be zero or negative (every glyph
// breaks); kNoLineLimit turns wrapping off.
constexpr LineBreak lineBreakAt(
    std::string_view text, std::size_t i, int lineX, int glyphWidth, int stepX, int lineLimit
) {
    const char c = text[i];
    if (c == '\n') {
        return LineBreak::CONSUMED;
    }
    if (lineLimit == kNoLineLimit) {
        return LineBreak::NONE;
    }
    if (c == ' ') {
        return lineX + stepX + wordAdvance(text, i + 1, stepX) > lineLimit ? LineBreak::CONSUMED
                                                                           : LineBreak::NONE;
    }
    return lineX + glyphWidth > lineLimit ? LineBreak::BEFORE : LineBreak::NONE;
}

// The line limit a drawn run wraps at: `wrapWidth` texels past its aligned
// origin, the canvas's right edge for a negative wrap, and none for zero.
constexpr int drawnLineLimit(int wrapWidth, int canvasWidth, int alignedOriginX) {
    if (wrapWidth > 0) {
        return wrapWidth;
    }
    return wrapWidth < 0 ? canvasWidth - alignedOriginX : kNoLineLimit;
}

// The pen after laying out the first `stop` bytes of a run.
struct LatticeLineCursor {
    int x_ = 0;
    int widestLine_ = 0;
    int lineCount_ = 1;
};

inline LatticeLineCursor layOutLatticeLines(
    std::string_view text, std::size_t stop, int glyphWidth, int stepX, int lineLimit
) {
    LatticeLineCursor cursor;
    for (std::size_t i = 0; i < stop; ++i) {
        const LineBreak lineBreak = lineBreakAt(text, i, cursor.x_, glyphWidth, stepX, lineLimit);
        if (lineBreak != LineBreak::NONE) {
            cursor.widestLine_ = IRMath::max(cursor.widestLine_, cursor.x_);
            cursor.x_ = 0;
            ++cursor.lineCount_;
        }
        if (lineBreak != LineBreak::CONSUMED) {
            cursor.x_ += stepX;
        }
    }
    return cursor;
}

} // namespace IRRender

#endif /* IR_RENDER_LATTICE_LINE_BREAK_H */
