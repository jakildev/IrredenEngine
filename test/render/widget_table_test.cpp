#include <gtest/gtest.h>
#include <irreden/ir_entity.hpp>

#include <irreden/asset/binary_io.hpp>
#include <irreden/render/components/component_font_library.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_widget_table.hpp>
#include <irreden/render/save_serializers_render.hpp>
#include <irreden/render/systems/system_widget_apply_table.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/text_table.hpp>
#include <irreden/render/widget_text_layout.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widgets.hpp>
#include <irreden/world/save_serialize.hpp>

#include <cstdint>
#include <string>
#include <vector>

// C_WidgetTable's line geometry is the one description WIDGET_APPLY_TABLE,
// WIDGET_RENDER_TABLE, the layout audit and setTableSelectedRow share. The
// render system reads the GUI canvas and cannot tick headless, so the layout
// is built here the way the renderer builds it, in the lattice text a
// headless run measures, and the geometry is pinned against it. The apply
// system's tick reads its arguments alone and is called directly.

namespace {

using IRComponents::C_WidgetTable;
namespace TextTable = IRPrefab::TextTable;
namespace WidgetText = IRPrefab::WidgetText;

constexpr int kWideTable = 400;

const IRPrefab::Widget::WidgetTheme &theme() {
    static const IRPrefab::Widget::WidgetTheme kTheme{};
    return kTheme;
}

int advance() {
    return IRPrefab::Text::advance(WidgetText::latticeThemeText());
}

int pitchOf(const C_WidgetTable &table) {
    return IRPrefab::Text::lineHeight(WidgetText::latticeThemeText()) + table.linePadding_;
}

// A view `bodyLines` body lines tall under `table`'s header, with a partial
// line's worth of slack, as a real widget height has.
int viewOf(const C_WidgetTable &table, int bodyLines) {
    return table.bodyTop() + bodyLines * table.linePitch() + table.built_.inset_.y +
           table.linePitch() / 2;
}

C_WidgetTable makeTableOf(int rows) {
    C_WidgetTable table;
    table.header_ = {"MODE", "HOLD"};
    for (int row = 0; row < rows; ++row) {
        table.rows_.push_back({"m" + std::to_string(row), "hold " + std::to_string(row)});
    }
    return table;
}

constexpr std::uint32_t kFirstEpoch = 1;

void build(C_WidgetTable &table, int width = kWideTable, std::uint32_t styleEpoch = kFirstEpoch) {
    WidgetText::buildTable(table, width, WidgetText::tableStyle(theme()), styleEpoch);
}

TEST(WidgetTable, BuildCountsTheHeaderLineAndOneLinePerRow) {
    C_WidgetTable table = makeTableOf(3);
    build(table);

    EXPECT_FALSE(table.built_.layout_.stacked_);
    EXPECT_EQ(table.built_.headerLines_, 1);
    EXPECT_EQ(table.bodyLines(), 3);
    EXPECT_EQ(table.linePitch(), pitchOf(table));
    EXPECT_EQ(table.bodyTop(), theme().padding_ + pitchOf(table));
}

TEST(WidgetTable, ATableWithoutAHeaderHasNoHeaderLines) {
    C_WidgetTable table = makeTableOf(2);
    table.header_.clear();
    build(table);

    EXPECT_EQ(table.built_.headerLines_, 0);
    EXPECT_EQ(table.bodyLines(), 2);
    EXPECT_EQ(table.bodyTop(), theme().padding_);
}

TEST(WidgetTable, ColumnMeasuresAreInCharactersOfTheTablesText) {
    C_WidgetTable table = makeTableOf(2);
    table.columnChars_ = {10};
    table.gapChars_ = 3;
    build(table);

    ASSERT_EQ(table.built_.layout_.columnWidths_.size(), 2u);
    EXPECT_EQ(table.built_.layout_.columnWidths_[0], 10 * advance());
    EXPECT_EQ(table.built_.layout_.columnOffsets_[1], 13 * advance());
}

// The thumb's room is taken off the width whether or not the table
// overflows, so adding rows never re-wraps the ones already there.
TEST(WidgetTable, TheLayoutWidthLeavesRoomForTheInsetsAndTheThumb) {
    C_WidgetTable table = makeTableOf(2);
    build(table);

    const auto &widths = table.built_.layout_.columnWidths_;
    const auto &offsets = table.built_.layout_.columnOffsets_;
    EXPECT_EQ(
        offsets[1] + widths[1],
        kWideTable - theme().padding_ * 4 -
            (IRPrefab::Widget::detail::kPositionThumbWidth + theme().borderThickness_)
    );
}

TEST(WidgetTable, ACellWiderThanItsColumnWrapsIntoSeveralLinesOfOneRow) {
    C_WidgetTable table = makeTableOf(3);
    table.rows_[1][1] = "hold the button down for a while and then let go";
    const int narrow = theme().padding_ * 4 + 32 * advance();
    build(table, narrow);

    ASSERT_FALSE(table.built_.layout_.stacked_);
    const auto [first, last] = table.rowLines(1);
    EXPECT_EQ(first, 1);
    EXPECT_GT(last, first);
    EXPECT_EQ(table.rowLines(2).first, last + 1);
    EXPECT_EQ(table.rowLines(7), (std::pair<int, int>{-1, -1}));
}

TEST(WidgetTable, ATableTooNarrowForItsLastColumnStacksAndDropsItsHeader) {
    C_WidgetTable table = makeTableOf(2);
    const int narrow = theme().padding_ * 4 + 10 * advance();
    build(table, narrow);

    EXPECT_TRUE(table.built_.layout_.stacked_);
    EXPECT_EQ(table.built_.headerLines_, 0);
    EXPECT_EQ(table.bodyLines(), 4);
    EXPECT_EQ(table.rowLines(1), (std::pair<int, int>{2, 3}));
}

// Whether the build after `change` made the layout again. The marker is an
// emptied layout, which no build leaves behind for a table with rows.
template <typename Change>
bool rebuiltAfter(
    C_WidgetTable &table,
    Change change,
    int width = kWideTable,
    std::uint32_t styleEpoch = kFirstEpoch
) {
    build(table);
    table.built_.layout_.lines_.clear();
    change();
    build(table, width, styleEpoch);
    return !table.built_.layout_.lines_.empty();
}

TEST(WidgetTable, BuildDoesNothingWhileRevisionEpochAndWidthAreTheOnesItWasMadeAt) {
    C_WidgetTable table = makeTableOf(3);
    EXPECT_FALSE(rebuiltAfter(table, [] {}));
}

TEST(WidgetTable, ANeverBuiltTableIsLaidOutAtTheFirstEpoch) {
    C_WidgetTable table = makeTableOf(3);
    ASSERT_NE(table.built_.revision_, table.revision_);
    build(table);
    EXPECT_EQ(table.bodyLines(), 3);
    EXPECT_EQ(table.built_.revision_, table.revision_);
    EXPECT_EQ(table.built_.styleEpoch_, kFirstEpoch);
    EXPECT_EQ(table.built_.width_, kWideTable);
}

TEST(WidgetTable, EachRebuildSignalRebuildsByItself) {
    C_WidgetTable table = makeTableOf(3);

    EXPECT_TRUE(rebuiltAfter(table, [&] { table.setRows(makeTableOf(5).rows_); }));
    EXPECT_TRUE(rebuiltAfter(table, [&] { table.setHeader({"A", "B"}); }));
    EXPECT_TRUE(rebuiltAfter(table, [&] { table.touch(); }));
    EXPECT_TRUE(rebuiltAfter(table, [] {}, kWideTable - 1)) << "the widget's width";
    EXPECT_TRUE(rebuiltAfter(table, [] {}, kWideTable, kFirstEpoch + 1)) << "the style epoch";
}

TEST(WidgetTable, ADirectContentWriteIsLaidOutAtTheNextTouch) {
    C_WidgetTable table = makeTableOf(3);
    build(table);
    const int pitch = table.linePitch();

    EXPECT_FALSE(rebuiltAfter(table, [&] { table.linePadding_ += 3; }));
    EXPECT_TRUE(rebuiltAfter(table, [&] { table.touch(); }));
    EXPECT_EQ(table.linePitch(), pitch + 3);
}

TEST(WidgetTable, TheStyleNamesEveryThemeAndTextValueTheLayoutReads) {
    const WidgetText::TableStyle base = WidgetText::tableStyle(theme());
    EXPECT_EQ(base, WidgetText::tableStyle(theme()));
    EXPECT_EQ(base.inset_, IRMath::ivec2(theme().padding_ * 2, theme().padding_));
    EXPECT_EQ(
        base.thumbReserve_,
        IRPrefab::Widget::detail::kPositionThumbWidth + theme().borderThickness_
    );

    IRPrefab::Widget::WidgetTheme padded{};
    padded.padding_ += 1;
    EXPECT_NE(WidgetText::tableStyle(padded), base);
    IRPrefab::Widget::WidgetTheme bordered{};
    bordered.borderThickness_ += 1;
    EXPECT_NE(WidgetText::tableStyle(bordered), base);

    const auto styleOf = [](auto change) {
        IRPrefab::Text::TextSpec spec = WidgetText::latticeThemeText();
        change(spec);
        return WidgetText::tableStyle(theme(), spec);
    };
    EXPECT_EQ(styleOf([](IRPrefab::Text::TextSpec &) {}), base);
    EXPECT_NE(styleOf([](IRPrefab::Text::TextSpec &spec) { spec.font_ = 3; }), base);
    EXPECT_NE(styleOf([](IRPrefab::Text::TextSpec &spec) { spec.sizePx_ += 1; }), base);
    EXPECT_NE(styleOf([](IRPrefab::Text::TextSpec &spec) { spec.native_.strikeId_ = 9; }), base);
    EXPECT_NE(styleOf([](IRPrefab::Text::TextSpec &spec) { spec.native_.factor_ = 2; }), base);
    EXPECT_NE(styleOf([](IRPrefab::Text::TextSpec &spec) { spec.native_.texelPxX_ = 2.0f; }), base);
    EXPECT_NE(styleOf([](IRPrefab::Text::TextSpec &spec) { spec.native_.texelPxY_ = 2.0f; }), base);

    IRComponents::C_FontLibrary fonts;
    const auto libraryStyle = [&fonts] {
        IRPrefab::Text::TextSpec spec = WidgetText::latticeThemeText();
        spec.native_.fonts_ = &fonts;
        return WidgetText::tableStyle(theme(), spec);
    };
    const WidgetText::TableStyle withLibrary = libraryStyle();
    fonts.preparedFaces_.try_emplace(1, IRComponents::PreparedFace{2, 12});
    const WidgetText::TableStyle withFace = libraryStyle();
    EXPECT_NE(withFace, withLibrary) << "a face prepared for a table's own font";
    ++fonts.nextStrikeId_;
    EXPECT_NE(libraryStyle(), withFace) << "a strike made for any face";
}

TEST(WidgetTable, ARebuildUnderANewStyleReadsItsInsets) {
    C_WidgetTable table = makeTableOf(3);
    build(table);
    const int bodyTop = table.bodyTop();

    IRPrefab::Widget::WidgetTheme padded{};
    padded.padding_ += 4;
    WidgetText::buildTable(table, kWideTable, WidgetText::tableStyle(padded), kFirstEpoch + 1);

    EXPECT_EQ(table.built_.inset_, IRMath::ivec2(padded.padding_ * 2, padded.padding_));
    EXPECT_EQ(table.bodyTop(), bodyTop + 4);
}

TEST(WidgetTable, SetRowsKeepsASelectionStillInsideTheRowsAndClearsAnyOther) {
    C_WidgetTable table = makeTableOf(5);
    table.selectedRow_ = 2;
    table.setRows(makeTableOf(3).rows_);
    EXPECT_EQ(table.selectedRow_, 2);

    table.setRows(makeTableOf(2).rows_);
    EXPECT_EQ(table.selectedRow_, -1);
}

TEST(WidgetTable, VisibleBodyLinesCountsWholeLinesUnderTheHeader) {
    C_WidgetTable table = makeTableOf(9);
    build(table);

    EXPECT_EQ(table.visibleBodyLines(viewOf(table, 4)), 4);
    EXPECT_EQ(table.visibleBodyLines(table.bodyTop()), 0);
    EXPECT_EQ(table.visibleBodyLines(0), 0);
}

TEST(WidgetTable, ScrollByStopsAtBothEndsAndWritesBackAClampedOffset) {
    C_WidgetTable table = makeTableOf(9);
    build(table);
    const int view = viewOf(table, 4);
    ASSERT_EQ(table.maxScrollOffset(view), 5);

    table.scrollBy(2, view);
    EXPECT_EQ(table.scrollOffset_, 2);
    table.scrollBy(40, view);
    EXPECT_EQ(table.scrollOffset_, 5);
    table.scrollBy(-40, view);
    EXPECT_EQ(table.scrollOffset_, 0);

    table.scrollOffset_ = 99;
    EXPECT_EQ(table.topLine(view), 5);
    table.scrollBy(0, view);
    EXPECT_EQ(table.scrollOffset_, 5);
}

TEST(WidgetTable, ATableThatFitsNeverScrolls) {
    C_WidgetTable table = makeTableOf(3);
    build(table);
    table.scrollBy(2, viewOf(table, 4));
    EXPECT_EQ(table.scrollOffset_, 0);
}

TEST(WidgetTable, ATableNeverBuiltIsEmptyAndResolvesNoRow) {
    C_WidgetTable table = makeTableOf(4);
    EXPECT_EQ(table.bodyLines(), 0);
    EXPECT_EQ(table.rowAtOffsetY(200, 10.0f), -1);
    table.scrollBy(3, 200);
    EXPECT_EQ(table.scrollOffset_, 0);
    int visited = 0;
    table.forEachVisibleLine(200, [&visited](int, const TextTable::Line &) { ++visited; });
    EXPECT_EQ(visited, 0);
}

TEST(WidgetTable, RowAtOffsetYFollowsTheScrollOffsetAndSkipsTheHeader) {
    C_WidgetTable table = makeTableOf(9);
    build(table);
    const int view = viewOf(table, 4);
    const float pitch = static_cast<float>(table.linePitch());
    const float body = static_cast<float>(table.bodyTop());

    EXPECT_EQ(table.rowAtOffsetY(view, -1.0f), -1);
    EXPECT_EQ(table.rowAtOffsetY(view, body - 1.0f), -1) << "the header is not a row";
    EXPECT_EQ(table.rowAtOffsetY(view, body), 0);
    EXPECT_EQ(table.rowAtOffsetY(view, body + 3.5f * pitch), 3);
    EXPECT_EQ(table.rowAtOffsetY(view, body + 4.1f * pitch), -1) << "the trailing partial line";

    table.scrollOffset_ = 5;
    EXPECT_EQ(table.rowAtOffsetY(view, body), 5);
    EXPECT_EQ(table.rowAtOffsetY(view, body + 3.5f * pitch), 8);
}

TEST(WidgetTable, RowAtOffsetYRejectsALinePastTheLastRow) {
    C_WidgetTable table = makeTableOf(2);
    build(table);
    const int view = viewOf(table, 4);
    const float below = static_cast<float>(table.bodyTop() + 2 * table.linePitch() + 1);
    EXPECT_EQ(table.rowAtOffsetY(view, below), -1);
}

TEST(WidgetTable, EveryLineOfAWrappedRowResolvesToThatRow) {
    C_WidgetTable table = makeTableOf(3);
    table.rows_[1][1] = "hold the button down for a while and then let go";
    build(table, theme().padding_ * 4 + 32 * advance());
    const auto [first, last] = table.rowLines(1);
    ASSERT_GT(last, first);
    const int view = viewOf(table, table.bodyLines());

    for (int line = first; line <= last; ++line) {
        const float y = static_cast<float>(table.bodyTop()) +
                        (static_cast<float>(line) + 0.5f) * static_cast<float>(table.linePitch());
        EXPECT_EQ(table.rowAtOffsetY(view, y), 1) << "line " << line;
    }
}

TEST(WidgetTable, RowCenterOffsetYIsAPointRowAtOffsetYResolvesBack) {
    C_WidgetTable table = makeTableOf(9);
    build(table);
    const int view = viewOf(table, 4);
    table.scrollOffset_ = 3;

    for (int row = 3; row < 7; ++row) {
        const float centre = table.rowCenterOffsetY(row, view);
        ASSERT_GE(centre, 0.0f) << "row " << row;
        EXPECT_EQ(table.rowAtOffsetY(view, centre), row);
    }
    EXPECT_LT(table.rowCenterOffsetY(2, view), 0.0f) << "above the view";
    EXPECT_LT(table.rowCenterOffsetY(7, view), 0.0f) << "below the view";
    EXPECT_LT(table.rowCenterOffsetY(40, view), 0.0f) << "no such row";
}

TEST(WidgetTable, ScrollRowIntoViewMovesTheLeastItCan) {
    C_WidgetTable table = makeTableOf(9);
    build(table);
    const int view = viewOf(table, 4);

    table.scrollRowIntoView(8, view);
    EXPECT_EQ(table.scrollOffset_, 5) << "a row below lands on the bottom line";
    table.scrollRowIntoView(6, view);
    EXPECT_EQ(table.scrollOffset_, 5) << "a visible row moves nothing";
    table.scrollRowIntoView(1, view);
    EXPECT_EQ(table.scrollOffset_, 1) << "a row above lands on the top line";
    table.scrollRowIntoView(-1, view);
    table.scrollRowIntoView(9, view);
    EXPECT_EQ(table.scrollOffset_, 1) << "a row outside the table is ignored";
}

TEST(WidgetTable, ScrollRowIntoViewShowsTheFirstLineOfARowTallerThanTheView) {
    C_WidgetTable table = makeTableOf(4);
    table.rows_[2][1] = "one two three four five six seven eight nine ten eleven twelve";
    build(table, theme().padding_ * 4 + 26 * advance());
    const auto [first, last] = table.rowLines(2);
    ASSERT_GT(last - first + 1, 2);

    table.scrollRowIntoView(2, viewOf(table, 2));
    EXPECT_EQ(table.scrollOffset_, first);
}

TEST(WidgetTable, ForEachVisibleLineGivesTheHeaderThenTheBodyFromTheTopLine) {
    C_WidgetTable table = makeTableOf(9);
    build(table);
    const int view = viewOf(table, 4);
    table.scrollOffset_ = 2;

    std::vector<int> slots;
    std::vector<int> rows;
    table.forEachVisibleLine(view, [&](int slot, const TextTable::Line &line) {
        slots.push_back(slot);
        rows.push_back(line.row_);
    });

    EXPECT_EQ(slots, (std::vector<int>{0, 1, 2, 3, 4}));
    EXPECT_EQ(rows, (std::vector<int>{TextTable::kHeaderRow, 2, 3, 4, 5}));
}

TEST(WidgetTable, ForEachVisibleLineStopsAtTheLastRowOfAShortTable) {
    C_WidgetTable table = makeTableOf(2);
    build(table);
    int visited = 0;
    table.forEachVisibleLine(viewOf(table, 6), [&visited](int, const TextTable::Line &) {
        ++visited;
    });
    EXPECT_EQ(visited, 3);
}

TEST(WidgetTable, AHeaderTallerThanTheViewStopsAtItsLastWholeLine) {
    C_WidgetTable table = makeTableOf(3);
    table.header_[1] = "one two three four five six seven eight nine ten eleven twelve";
    build(table, theme().padding_ * 4 + 26 * advance());
    const int headerLines = table.built_.headerLines_;
    ASSERT_GE(headerLines, 3);
    const int pitch = table.linePitch();
    const int insets = table.built_.inset_.y * 2;

    const auto slotsIn = [&table](int viewHeight) {
        std::vector<int> slots;
        table.forEachVisibleLine(viewHeight, [&slots](int slot, const TextTable::Line &) {
            slots.push_back(slot);
        });
        return slots;
    };
    EXPECT_EQ(slotsIn(insets + 2 * pitch), (std::vector<int>{0, 1}));
    EXPECT_EQ(slotsIn(insets + 2 * pitch - 1), (std::vector<int>{0}));
    EXPECT_TRUE(slotsIn(insets + pitch - 1).empty());
    EXPECT_TRUE(slotsIn(0).empty());
    EXPECT_EQ(slotsIn(insets + headerLines * pitch).size(), static_cast<std::size_t>(headerLines));
    EXPECT_EQ(
        slotsIn(insets + (headerLines + 1) * pitch).size(),
        static_cast<std::size_t>(headerLines) + 1
    );
}

TEST(WidgetTable, ThumbSpanIsEmptyWithoutOverflowAndStaysOnTheBodyTrack) {
    C_WidgetTable fits = makeTableOf(3);
    build(fits);
    EXPECT_EQ(fits.thumbSpan(viewOf(fits, 4), 4).height_, 0);

    C_WidgetTable table = makeTableOf(20);
    build(table);
    const int view = viewOf(table, 4);
    const int track = view - table.bodyTop();
    for (int offset = 0; offset <= table.maxScrollOffset(view); ++offset) {
        table.scrollOffset_ = offset;
        const IRComponents::WidgetThumbSpan thumb = table.thumbSpan(view, 4);
        EXPECT_GT(thumb.height_, 0);
        EXPECT_GE(thumb.offsetY_, 0);
        EXPECT_LE(thumb.offsetY_ + thumb.height_, track) << "offset " << offset;
    }
    table.scrollOffset_ = table.maxScrollOffset(view);
    const IRComponents::WidgetThumbSpan atEnd = table.thumbSpan(view, 4);
    EXPECT_EQ(atEnd.offsetY_ + atEnd.height_, track);
}

TEST(WidgetTable, ASegmentIsDrawnAtItsColumnOffsetOnItsLineSlot) {
    C_WidgetTable table = makeTableOf(3);
    build(table);
    const IRMath::ivec2 pos(50, 70);
    const TextTable::Line &second = table.built_.layout_.lines_[2];
    ASSERT_EQ(second.segments_.size(), 2u);

    const WidgetText::TextRun run = WidgetText::tableSegment(
        table,
        pos,
        2,
        second.segments_[1],
        WidgetText::widgetSpec(WidgetText::latticeThemeText(), table)
    );

    EXPECT_EQ(run.text_, "hold 1");
    EXPECT_EQ(run.pos_.x, pos.x + theme().padding_ * 2 + table.built_.layout_.columnOffsets_[1]);
    EXPECT_EQ(run.pos_.y, pos.y + theme().padding_ + 2 * table.linePitch());
    EXPECT_EQ(run.box_.y, table.linePitch());
}

// One WIDGET_APPLY_TABLE tick at a time over a selectable table at the canvas
// origin, as the INPUT pipeline runs it between two drawn frames.
class WidgetTableApply : public testing::Test {
  protected:
    WidgetTableApply() {
        m_table.selectable_ = true;
        build(m_table);
        m_widget.size_ = IRMath::ivec2(kWideTable, viewOf(m_table, 4));
    }

    void tick() {
        m_system.tick(m_widget, m_state, m_table, m_position);
    }

    void pointAtFirstBodyLine() {
        m_state.hovered_ = true;
        m_system.mouseGuiTrixel_ = IRMath::vec2(
            20.0f,
            static_cast<float>(m_table.bodyTop()) + static_cast<float>(m_table.linePitch()) * 0.5f
        );
    }

    C_WidgetTable m_table = makeTableOf(9);
    IRComponents::C_Widget m_widget{IRComponents::WidgetKind::TABLE, IRMath::ivec2(0)};
    IRComponents::C_WidgetState m_state{};
    IRComponents::C_GuiPosition m_position{IRMath::ivec2(0)};
    IRSystem::System<IRSystem::WIDGET_APPLY_TABLE> m_system;
};

C_WidgetTable savedAndRestored(const C_WidgetTable &table) {
    IRAsset::MemoryBinaryWriter writer;
    IRWorld::SaveSerialize<C_WidgetTable>::write(writer, table);
    IRAsset::MemoryBinaryReader reader(writer.buffer().data(), writer.buffer().size());
    IRAsset::Result<C_WidgetTable> restored = IRWorld::SaveSerialize<C_WidgetTable>::read(reader);
    EXPECT_TRUE(restored.ok());
    return std::move(restored.value_);
}

TEST_F(WidgetTableApply, ARestoredTableKeepsItsScrollThroughInputBeforeItsFirstDraw) {
    m_table.scrollOffset_ = 3;
    ASSERT_EQ(m_table.revealRow_, -1);
    m_table = savedAndRestored(m_table);

    tick();
    EXPECT_EQ(m_table.scrollOffset_, 3) << "idle input";
    m_widget.disabled_ = true;
    tick();
    EXPECT_EQ(m_table.scrollOffset_, 3) << "a disabled table";
    m_widget.disabled_ = false;
    m_widget.visible_ = false;
    tick();
    EXPECT_EQ(m_table.scrollOffset_, 3) << "a hidden table";

    m_widget.visible_ = true;
    build(m_table);
    tick();
    EXPECT_EQ(m_table.topLine(m_widget.size_.y), 3);
    EXPECT_EQ(m_table.scrollOffset_, 3);
}

TEST_F(WidgetTableApply, AWheelBeforeTheLayoutMovesTheRequestTheLayoutThenClamps) {
    m_table.scrollOffset_ = 3;
    m_table.touch();
    m_state.hovered_ = true;

    m_system.wheelLines_ = 1;
    tick();
    EXPECT_EQ(m_table.scrollOffset_, 4);
    m_system.wheelLines_ = -9;
    tick();
    EXPECT_EQ(m_table.scrollOffset_, 0);
    m_system.wheelLines_ = 40;
    tick();

    m_system.wheelLines_ = 0;
    build(m_table);
    tick();
    EXPECT_EQ(m_table.scrollOffset_, m_table.maxScrollOffset(m_widget.size_.y));
}

TEST_F(WidgetTableApply, AReleaseBetweenReplacingTheRowsAndTheLayoutSelectsNothing) {
    pointAtFirstBodyLine();
    m_state.fireAction_ = true;
    tick();
    ASSERT_EQ(m_table.selectedRow_, 0) << "the same release over a current layout";
    ASSERT_EQ(m_state.dragValue_, 0.0f);

    m_table.setRows({});
    ASSERT_EQ(m_table.selectedRow_, -1);
    tick();
    EXPECT_EQ(m_table.selectedRow_, -1);
    EXPECT_EQ(m_state.dragValue_, -1.0f) << "no row is hovered";

    m_table.setRows(makeTableOf(2).rows_);
    build(m_table);
    tick();
    EXPECT_EQ(m_table.selectedRow_, 0) << "a release after the layout selects again";
}

TEST_F(WidgetTableApply, ADisabledTableWithALayoutClampsItsOffsetAndHoversNoRow) {
    pointAtFirstBodyLine();
    m_state.fireAction_ = true;
    m_system.wheelLines_ = 1;
    m_table.scrollOffset_ = 99;
    m_widget.disabled_ = true;
    tick();

    EXPECT_EQ(m_table.scrollOffset_, m_table.maxScrollOffset(m_widget.size_.y));
    EXPECT_EQ(m_state.dragValue_, -1.0f);
    EXPECT_EQ(m_table.selectedRow_, -1);
}

class WidgetTableSelection : public testing::Test {
  protected:
    IREntity::EntityId makeNineRowTable(int selected = -1) {
        C_WidgetTable table = makeTableOf(9);
        table.selectable_ = true;
        table.selectedRow_ = selected;
        return IRPrefab::Widget::makeTable(
            IRMath::ivec2(0, 0),
            IRMath::ivec2(kWideTable, 90),
            table
        );
    }

    static C_WidgetTable &tableOf(IREntity::EntityId widget) {
        return IREntity::getComponent<C_WidgetTable>(widget);
    }

    IREntity::EntityManager m_entity_manager;
};

TEST_F(WidgetTableSelection, MakeTableBuildsAnInteractiveTableWidget) {
    const IREntity::EntityId widget = makeNineRowTable();

    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_Widget>(widget).kind_,
        IRComponents::WidgetKind::TABLE
    );
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_WidgetState>(widget).has_value());
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_HitBox2DGui>(widget).has_value());
    EXPECT_EQ(IRPrefab::Widget::tableSelectedRow(widget), -1);
}

TEST_F(WidgetTableSelection, MakeTableClampsAnInitialSelectionAndAsksToRevealIt) {
    const IREntity::EntityId widget = makeNineRowTable(40);
    EXPECT_EQ(tableOf(widget).selectedRow_, 8);
    EXPECT_EQ(tableOf(widget).revealRow_, 8);
}

// The reveal waits for the renderer, which lays the table out first: rows set
// and a row selected in one frame are both in the layout it scrolls against.
TEST_F(WidgetTableSelection, ChangingTheSelectionAsksTheRendererToRevealIt) {
    const IREntity::EntityId widget = makeNineRowTable();

    IRPrefab::Widget::setTableSelectedRow(widget, 6);

    EXPECT_EQ(tableOf(widget).selectedRow_, 6);
    EXPECT_EQ(tableOf(widget).revealRow_, 6);
}

// A caller that mirrors its state into the table every frame must not undo a
// wheel scroll that moved the selected row out of view.
TEST_F(WidgetTableSelection, ReselectingTheSameRowAsksForNoReveal) {
    const IREntity::EntityId widget = makeNineRowTable();
    IRPrefab::Widget::setTableSelectedRow(widget, 6);
    tableOf(widget).revealRow_ = -1;

    IRPrefab::Widget::setTableSelectedRow(widget, 6);

    EXPECT_EQ(tableOf(widget).revealRow_, -1);
}

TEST_F(WidgetTableSelection, SelectionClampsToTheRowsAndANegativeRowClears) {
    const IREntity::EntityId widget = makeNineRowTable();

    IRPrefab::Widget::setTableSelectedRow(widget, 99);
    EXPECT_EQ(IRPrefab::Widget::tableSelectedRow(widget), 8);
    IRPrefab::Widget::setTableSelectedRow(widget, -5);
    EXPECT_EQ(IRPrefab::Widget::tableSelectedRow(widget), -1);
}

TEST_F(WidgetTableSelection, SettersAdvanceTheRevisionTheLayoutIsBuiltFrom) {
    const IREntity::EntityId widget = makeNineRowTable();
    const std::uint32_t before = tableOf(widget).revision_;

    IRPrefab::Widget::setTableRows(widget, makeTableOf(2).rows_);
    IRPrefab::Widget::setTableHeader(widget, {"A", "B"});

    EXPECT_EQ(tableOf(widget).revision_, before + 2);
    EXPECT_EQ(tableOf(widget).rows_.size(), 2u);
    EXPECT_EQ(tableOf(widget).header_[0], "A");
}

} // namespace
