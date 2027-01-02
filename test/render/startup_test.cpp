#include <irreden/render/startup_failure.hpp>

#include <gtest/gtest.h>

#include <string>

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
