#include <gtest/gtest.h>

#include <irreden/render/text_table.hpp>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace {

using IRPrefab::TextTable::kHeaderRow;
using IRPrefab::TextTable::Layout;
using IRPrefab::TextTable::Line;
using IRPrefab::TextTable::Spec;

// One unit per byte: a monospaced face one unit wide.
int byteWidth(std::string_view text) {
    return static_cast<int>(text.size());
}

// A proportional face: 'i' and 'l' one unit, 'm' and 'w' three, the rest two.
int proportionalWidth(std::string_view text) {
    int width = 0;
    for (const char c : text) {
        width += (c == 'i' || c == 'l') ? 1 : (c == 'm' || c == 'w') ? 3 : 2;
    }
    return width;
}

// A line as "column@offset:text" joined by '|'.
std::string describe(const Line &line) {
    std::string out = std::to_string(line.row_) + ">";
    for (std::size_t index = 0; index < line.segments_.size(); ++index) {
        const auto &segment = line.segments_[index];
        out += (index == 0 ? "" : "|") + std::to_string(segment.column_) + "@" +
               std::to_string(segment.offset_) + ":" + segment.text_;
    }
    return out;
}

std::vector<std::string> describe(const Layout &layout) {
    std::vector<std::string> lines;
    for (const Line &line : layout.lines_) {
        lines.push_back(describe(line));
    }
    return lines;
}

Spec modes(int width) {
    Spec spec;
    spec.header_ = {"Mode", "Controls", "Sync out"};
    spec.rows_ = {
        {"1", "basic", "-"},
        {"2", "advanced", "-"},
        {"3", "advanced", "pocket operator"},
        {"4", "advanced", "MIDI clock"},
    };
    spec.width_ = width;
    spec.gap_ = 2;
    spec.minLastColumnWidth_ = 8;
    spec.stackedIndent_ = 2;
    return spec;
}

TEST(TextTable, ColumnsFitTheirWidestCellAndTheLastTakesTheRest) {
    const Layout layout = IRPrefab::TextTable::layout(modes(40), byteWidth);
    EXPECT_FALSE(layout.stacked_);
    EXPECT_EQ(layout.columnWidths_, (std::vector<int>{4, 8, 24}));
    EXPECT_EQ(layout.columnOffsets_, (std::vector<int>{0, 6, 16}));
    EXPECT_EQ(
        describe(layout),
        (std::vector<std::string>{
            "-1>0@0:Mode|1@6:Controls|2@16:Sync out",
            "0>0@0:1|1@6:basic|2@16:-",
            "1>0@0:2|1@6:advanced|2@16:-",
            "2>0@0:3|1@6:advanced|2@16:pocket operator",
            "3>0@0:4|1@6:advanced|2@16:MIDI clock",
        })
    );
    EXPECT_EQ(layout.lines_.front().row_, kHeaderRow);
}

TEST(TextTable, ACellWiderThanItsColumnWrapsInsideIt) {
    const Layout layout = IRPrefab::TextTable::layout(modes(26), byteWidth);
    EXPECT_FALSE(layout.stacked_);
    EXPECT_EQ(layout.columnWidths_.back(), 10);
    const std::vector<std::string> lines = describe(layout);
    ASSERT_EQ(lines.size(), 6u);
    EXPECT_EQ(lines[3], "2>0@0:3|1@6:advanced|2@16:pocket");
    EXPECT_EQ(lines[4], "2>2@16:operator");
    EXPECT_EQ(lines[5], "3>0@0:4|1@6:advanced|2@16:MIDI clock");
}

TEST(TextTable, AGivenWidthOrACapWrapsAnEarlierColumn) {
    Spec spec;
    spec.rows_ = {{"Effect on the active track", "hold function"}, {"Variation", "volume"}};
    spec.width_ = 40;
    spec.gap_ = 2;
    spec.columnMaxWidths_ = {12};
    Layout layout = IRPrefab::TextTable::layout(spec, byteWidth);
    EXPECT_EQ(layout.columnWidths_, (std::vector<int>{12, 26}));
    EXPECT_EQ(
        describe(layout),
        (std::vector<std::string>{
            "0>0@0:Effect on|1@14:hold function",
            "0>0@0:the active",
            "0>0@0:track",
            "1>0@0:Variation|1@14:volume",
        })
    );

    // A cap above the widest cell changes nothing; a given width holds even
    // when every cell is narrower, which is how two tables share a column.
    spec.columnMaxWidths_ = {60};
    EXPECT_EQ(IRPrefab::TextTable::layout(spec, byteWidth).columnWidths_.front(), 26);
    spec.columnWidths_ = {30};
    layout = IRPrefab::TextTable::layout(spec, byteWidth);
    EXPECT_EQ(layout.columnWidths_, (std::vector<int>{30, 8}));
    EXPECT_EQ(layout.columnOffsets_, (std::vector<int>{0, 32}));
}

TEST(TextTable, AWordWiderThanItsColumnIsCut) {
    Spec spec;
    spec.rows_ = {{"k", "solderless.engineering now"}};
    spec.width_ = 13;
    spec.gap_ = 1;
    const std::vector<std::string> lines = describe(IRPrefab::TextTable::layout(spec, byteWidth));
    EXPECT_EQ(
        lines,
        (std::vector<std::string>{
            "0>0@0:k|1@2:solderless.",
            "0>1@2:engineering",
            "0>1@2:now",
        })
    );
}

TEST(TextTable, ACutNeverSplitsAUtf8Character) {
    Spec spec;
    // Four two-byte characters; the measure counts characters.
    spec.rows_ = {{"\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"}};
    spec.width_ = 3;
    const auto characters = [](std::string_view text) {
        int count = 0;
        for (const char c : text) {
            count += (static_cast<unsigned char>(c) & 0xC0u) != 0x80u ? 1 : 0;
        }
        return count;
    };
    const Layout layout = IRPrefab::TextTable::layout(spec, characters);
    ASSERT_EQ(layout.lines_.size(), 2u);
    EXPECT_EQ(layout.lines_[0].segments_[0].text_, "\xC3\xA9\xC3\xA9\xC3\xA9");
    EXPECT_EQ(layout.lines_[1].segments_[0].text_, "\xC3\xA9");
}

TEST(TextTable, WidthsFollowTheMeasureNotTheCharacterCount) {
    Spec spec;
    spec.rows_ = {{"ill", "x"}, {"mw", "y"}};
    spec.width_ = 20;
    spec.gap_ = 1;
    const Layout layout = IRPrefab::TextTable::layout(spec, proportionalWidth);
    // "ill" is three characters and three units; "mw" is two and six.
    EXPECT_EQ(layout.columnWidths_.front(), 6);
    EXPECT_EQ(layout.columnOffsets_.back(), 7);
}

TEST(TextTable, TooNarrowForItsLastColumnStacksWithoutAHeader) {
    const Layout layout = IRPrefab::TextTable::layout(modes(20), byteWidth);
    EXPECT_TRUE(layout.stacked_);
    EXPECT_EQ(layout.columnOffsets_, (std::vector<int>{0, 2, 2}));
    EXPECT_EQ(layout.columnWidths_, (std::vector<int>{20, 18, 18}));
    const std::vector<std::string> lines = describe(layout);
    ASSERT_EQ(lines.size(), 12u);
    EXPECT_EQ(lines[0], "0>0@0:1");
    EXPECT_EQ(lines[1], "0>1@2:basic");
    EXPECT_EQ(lines[2], "0>2@2:-");
    EXPECT_EQ(lines[8], "2>2@2:pocket operator");
    for (const Line &line : layout.lines_) {
        EXPECT_NE(line.row_, kHeaderRow);
        EXPECT_EQ(line.segments_.size(), 1u);
    }
}

TEST(TextTable, ShortAndEmptyRowsKeepTheirLine) {
    Spec spec;
    spec.header_ = {"Key", "Does"};
    spec.rows_ = {{"F"}, {}, {"", "alone"}};
    spec.width_ = 30;
    spec.gap_ = 2;
    EXPECT_EQ(
        describe(IRPrefab::TextTable::layout(spec, byteWidth)),
        (std::vector<std::string>{"-1>0@0:Key|1@5:Does", "0>0@0:F", "1>", "2>1@5:alone"})
    );

    spec.minLastColumnWidth_ = 99;
    EXPECT_EQ(
        describe(IRPrefab::TextTable::layout(spec, byteWidth)),
        (std::vector<std::string>{"0>0@0:F", "1>", "2>1@0:alone"})
    );
}

TEST(TextTable, RunsOfSpacesCollapseAndNoColumnsIsNoLayout) {
    Spec spec;
    spec.rows_ = {{"  a   b  "}};
    spec.width_ = 10;
    EXPECT_EQ(
        describe(IRPrefab::TextTable::layout(spec, byteWidth)),
        (std::vector<std::string>{"0>0@0:a b"})
    );

    const Layout empty = IRPrefab::TextTable::layout(Spec{}, byteWidth);
    EXPECT_TRUE(empty.lines_.empty());
    EXPECT_TRUE(empty.columnWidths_.empty());
    EXPECT_FALSE(empty.stacked_);
}

TEST(TextTable, EveryLineFitsTheTableAtAnyWidth) {
    for (int width = 1; width <= 60; ++width) {
        const Layout layout = IRPrefab::TextTable::layout(modes(width), byteWidth);
        for (const Line &line : layout.lines_) {
            for (const auto &segment : line.segments_) {
                // A single character is the least a line can hold.
                const int extent = segment.offset_ + byteWidth(segment.text_);
                EXPECT_TRUE(extent <= width || segment.text_.size() == 1)
                    << "width " << width << ": " << describe(line);
            }
        }
        std::string joined;
        for (const Line &line : layout.lines_) {
            for (const auto &segment : line.segments_) {
                joined += segment.text_;
            }
        }
        std::string wanted;
        const Spec spec = modes(width);
        if (!layout.stacked_) {
            for (const auto &cell : spec.header_) {
                wanted += cell;
            }
        }
        for (const auto &row : spec.rows_) {
            for (const auto &cell : row) {
                wanted += cell;
            }
        }
        const auto strip = [](std::string text) {
            std::erase(text, ' ');
            return text;
        };
        // Columns interleave line by line, so compare the characters shown.
        std::string shown = strip(joined);
        std::string all = strip(wanted);
        std::sort(shown.begin(), shown.end());
        std::sort(all.begin(), all.end());
        EXPECT_EQ(shown, all) << "width " << width;
    }
}

} // namespace
