#ifndef TEXT_TABLE_H
#define TEXT_TABLE_H

// A table of text: column widths, each cell wrapped inside its own column,
// and the lines that result. The layout holds no font and no canvas. Every
// width and offset is in the unit of the `Measure` it is given, so the
// caller draws each segment at its offset however it draws text; the
// overload that takes a `Text::TextSpec` measures in GUI trixels.
//
// Every column but the last is as wide as its widest cell (or its given
// width, or its cap); the last takes what is left of the table's width. A
// table whose last column would be narrower than `minLastColumnWidth_` is
// stacked instead: each cell on lines of its own, the first at the left edge
// and the others set in. A stacked table has no header line, since nothing
// lines up under one.

#include <irreden/ir_math.hpp>

#include <irreden/render/text_metrics.hpp>
#include <irreden/render/utf8.hpp>

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace IRPrefab::TextTable {

/// `Line::row_` of the header line.
inline constexpr int kHeaderRow = -1;

/// The width of a run of text, in the unit the layout works in.
using Measure = std::function<int(std::string_view)>;

struct Spec {
    /// Empty: no header line.
    std::vector<std::string> header_;
    /// A row shorter than the widest has empty cells at its end.
    std::vector<std::vector<std::string>> rows_;
    int width_ = 0;
    int gap_ = 0;
    int minLastColumnWidth_ = 0;
    int stackedIndent_ = 0;
    /// Per column, in order. A missing or zero entry leaves the column as wide
    /// as its widest cell. Giving every table of a document the same first
    /// width lines their columns up with one another.
    std::vector<int> columnWidths_;
    /// Per column, in order: the most a fitted column grows to. A missing or
    /// zero entry is no cap. A cell wider than its column wraps inside it.
    std::vector<int> columnMaxWidths_;
};

struct Segment {
    int column_ = 0;
    /// From the table's left edge.
    int offset_ = 0;
    std::string text_;
};

struct Line {
    /// Index into `Spec::rows_`, or `kHeaderRow`.
    int row_ = 0;
    /// In column order; a cell with nothing on this line has no segment.
    std::vector<Segment> segments_;
};

struct Layout {
    std::vector<int> columnOffsets_;
    std::vector<int> columnWidths_;
    std::vector<Line> lines_;
    bool stacked_ = false;
};

namespace detail {

/// The bytes of the longest run of whole UTF-8 characters at the start of
/// `text` that `measure` puts within `width`: one character at least.
inline std::size_t fittingPrefix(std::string_view text, int width, const Measure &measure) {
    std::size_t fits = 0;
    std::size_t at = 0;
    while (at < text.size()) {
        IRRender::decodeUtf8(text, at);
        if (fits > 0 && measure(text.substr(0, at)) > width) {
            break;
        }
        fits = at;
    }
    return fits;
}

/// `text` as lines no wider than `width`, broken at spaces. A word wider
/// than a line is cut. Runs of spaces collapse; empty text is no line.
inline std::vector<std::string> wrap(std::string_view text, int width, const Measure &measure) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t at = 0;
    while (at < text.size()) {
        if (text[at] == ' ') {
            ++at;
            continue;
        }
        const std::size_t end = IRMath::min(text.find(' ', at), text.size());
        std::string_view word = text.substr(at, end - at);
        at = end;

        if (!line.empty()) {
            std::string joined = line + ' ';
            joined += word;
            if (measure(joined) <= width) {
                line = std::move(joined);
                continue;
            }
            lines.push_back(std::move(line));
            line.clear();
        }
        while (measure(word) > width) {
            const std::size_t bytes = fittingPrefix(word, width, measure);
            if (bytes >= word.size()) {
                break;
            }
            lines.emplace_back(word.substr(0, bytes));
            word.remove_prefix(bytes);
        }
        line = word;
    }
    if (!line.empty()) {
        lines.push_back(std::move(line));
    }
    return lines;
}

inline int entryOr(const std::vector<int> &values, std::size_t index, int fallback) {
    return index < values.size() && values[index] > 0 ? values[index] : fallback;
}

inline std::string_view cellOf(const std::vector<std::string> &row, std::size_t column) {
    return column < row.size() ? std::string_view(row[column]) : std::string_view();
}

} // namespace detail

inline Layout layout(const Spec &spec, const Measure &measure) {
    Layout result;
    std::size_t columns = spec.header_.size();
    for (const auto &row : spec.rows_) {
        columns = IRMath::max(columns, row.size());
    }
    if (columns == 0) {
        return result;
    }

    const int width = IRMath::max(1, spec.width_);
    const int gap = IRMath::max(0, spec.gap_);
    result.columnWidths_.resize(columns, 0);
    result.columnOffsets_.resize(columns, 0);

    int used = 0;
    for (std::size_t column = 0; column + 1 < columns; ++column) {
        int fitted = detail::entryOr(spec.columnWidths_, column, 0);
        if (fitted == 0) {
            fitted = measure(detail::cellOf(spec.header_, column));
            for (const auto &row : spec.rows_) {
                fitted = IRMath::max(fitted, measure(detail::cellOf(row, column)));
            }
            fitted = IRMath::min(fitted, detail::entryOr(spec.columnMaxWidths_, column, fitted));
        }
        result.columnWidths_[column] = fitted;
        result.columnOffsets_[column] = used;
        used += fitted + gap;
    }
    const std::size_t last = columns - 1;
    result.columnOffsets_[last] = used;
    const int lastWidth = detail::entryOr(spec.columnWidths_, last, width - used);
    result.columnWidths_[last] = IRMath::max(1, lastWidth);
    result.stacked_ = columns > 1 && lastWidth < spec.minLastColumnWidth_;

    if (result.stacked_) {
        const int indent = IRMath::clamp(spec.stackedIndent_, 0, width - 1);
        for (std::size_t column = 0; column < columns; ++column) {
            result.columnOffsets_[column] = column == 0 ? 0 : indent;
            result.columnWidths_[column] = width - result.columnOffsets_[column];
        }
        for (std::size_t row = 0; row < spec.rows_.size(); ++row) {
            const std::size_t before = result.lines_.size();
            for (std::size_t column = 0; column < columns; ++column) {
                for (auto &piece : detail::wrap(
                         detail::cellOf(spec.rows_[row], column),
                         result.columnWidths_[column],
                         measure
                     )) {
                    result.lines_.push_back(
                        {static_cast<int>(row),
                         {{static_cast<int>(column),
                           result.columnOffsets_[column],
                           std::move(piece)}}}
                    );
                }
            }
            if (result.lines_.size() == before) {
                result.lines_.push_back({static_cast<int>(row), {}});
            }
        }
        return result;
    }

    const auto addRow = [&](int rowIndex, const std::vector<std::string> &cells) {
        std::vector<std::vector<std::string>> pieces(columns);
        std::size_t lineCount = 1;
        for (std::size_t column = 0; column < columns; ++column) {
            pieces[column] = detail::wrap(
                detail::cellOf(cells, column),
                IRMath::max(1, result.columnWidths_[column]),
                measure
            );
            lineCount = IRMath::max(lineCount, pieces[column].size());
        }
        for (std::size_t lineIndex = 0; lineIndex < lineCount; ++lineIndex) {
            Line line{rowIndex, {}};
            for (std::size_t column = 0; column < columns; ++column) {
                if (lineIndex < pieces[column].size()) {
                    line.segments_.push_back(
                        {static_cast<int>(column),
                         result.columnOffsets_[column],
                         std::move(pieces[column][lineIndex])}
                    );
                }
            }
            result.lines_.push_back(std::move(line));
        }
    };
    if (!spec.header_.empty()) {
        addRow(kHeaderRow, spec.header_);
    }
    for (std::size_t row = 0; row < spec.rows_.size(); ++row) {
        addRow(static_cast<int>(row), spec.rows_[row]);
    }
    return result;
}

/// The table as text drawn with `text` measures it, in GUI trixels.
inline Layout layout(const Spec &spec, const Text::TextSpec &text) {
    return layout(spec, [&text](std::string_view run) {
        return run.empty() ? 0 : Text::measure(run, text).size_.x;
    });
}

} // namespace IRPrefab::TextTable

#endif /* TEXT_TABLE_H */
