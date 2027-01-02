#include <irreden/render/startup_failure.hpp>

#include <gtest/gtest.h>

#include <string>
#include <utility>

TEST(StartupTest, WrapsPathAndFirstErrorLineWithoutTraceback) {
    const std::string first =
        "script '/a long path/to/scripts/main.lua' failed: " + std::string(140, 'x') +
        " last character!";
    const std::string reason = first + "\r\nstack traceback:\n  hidden";
    const auto lines = IRRender::detail::startupFailureLines(reason, 30);
    ASSERT_GT(lines.size(), 2u);
    std::string joined;
    for (auto line : lines) {
        EXPECT_LE(line.size(), 30u);
        joined += line;
    }
    EXPECT_EQ(joined, first);
}

TEST(StartupTest, PrefersSpacesAndStillBreaksLongWords) {
    const auto lines = IRRender::detail::startupFailureLines("startup failure", 10);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines.front(), "startup ");
    EXPECT_EQ(lines.back(), "failure");
}

TEST(StartupTest, NeverBreaksInsideAUtf8Character) {
    const std::string reason = "/Users/Zo\xC3\xAB/\xE2\x82\xAC\xF0\x90\x8D\x88/main.lua";
    for (std::size_t columns = 4; columns <= reason.size(); ++columns) {
        std::string joined;
        for (auto line : IRRender::detail::startupFailureLines(reason, columns)) {
            EXPECT_NE(static_cast<unsigned char>(line.front()) & 0xC0, 0x80) << columns;
            EXPECT_LE(line.size(), columns);
            joined += line;
        }
        EXPECT_EQ(joined, reason) << columns;
    }
}

TEST(StartupTest, LongFailureStaysInABoundedScreenAndReachesItsLastLine) {
    using namespace IRRender::detail;
    const std::string reason = std::string(65536, 'x') + "end";
    constexpr int kAdvance = 8;
    constexpr int kLineHeight = 19;
    for (const auto &[width, height] :
         {std::pair{1, 1}, {320, 180}, {640, 360}, {1280, 720}, {30000, 30000}}) {
        const auto layout = startupFailureLayout(width, height, kAdvance, kLineHeight);
        EXPECT_GE(layout.width_, kStartupFailureMinWidth);
        EXPECT_LE(layout.width_, kStartupScreenWidth);
        EXPECT_GE(layout.height_, kStartupFailureMinHeight);
        EXPECT_LE(layout.height_, kStartupScreenHeight);
        EXPECT_LE(layout.columns_ * kAdvance + 2 * kStartupFailureInset, layout.width_);
        EXPECT_LE(
            kStartupFailureHeader + layout.rows_ * kLineHeight + kStartupFailureFooter,
            layout.height_
        );

        const auto lines = startupFailureLines(reason, layout.columns_);
        const std::size_t rows = layout.rows_;
        ASSERT_GT(lines.size(), rows);
        std::size_t first = 0;
        std::size_t seen = rows;
        while (seen < lines.size()) {
            const auto next =
                startupFailureScroll(StartupFailureScroll::PAGE_DOWN, first, lines.size(), rows);
            ASSERT_GT(next, first);
            EXPECT_LE(next, first + rows);
            first = next;
            seen = first + rows;
        }
        EXPECT_EQ(seen, lines.size());
        EXPECT_TRUE(lines.back().ends_with("end"));
        EXPECT_EQ(first, startupFailureScroll(StartupFailureScroll::END, 0, lines.size(), rows));
    }
}

TEST(StartupTest, ScrollStopsAtBothEndsAndAfterAResize) {
    using namespace IRRender::detail;
    EXPECT_EQ(startupFailureScroll(StartupFailureScroll::LINE_UP, 0, 20, 7), 0u);
    EXPECT_EQ(startupFailureScroll(StartupFailureScroll::PAGE_UP, 3, 20, 7), 0u);
    EXPECT_EQ(startupFailureScroll(StartupFailureScroll::LINE_DOWN, 12, 20, 7), 13u);
    EXPECT_EQ(startupFailureScroll(StartupFailureScroll::LINE_DOWN, 13, 20, 7), 13u);
    EXPECT_EQ(startupFailureScroll(StartupFailureScroll::START, 13, 20, 7), 0u);
    EXPECT_EQ(startupFailureScroll(StartupFailureScroll::END, 0, 3, 7), 0u);
    EXPECT_EQ(startupFailureScroll(StartupFailureScroll::NONE, 900, 20, 7), 13u);
}
