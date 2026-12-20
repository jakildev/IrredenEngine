#include <gtest/gtest.h>
#include <irreden/ir_utility.hpp>

#include "../common/env_var.hpp"
#include "../common/scoped_temp_dir.hpp"

#include <filesystem>
#include <fstream>
#include <string>

namespace {

TEST(EnvStringTest, ReadsSetValueAndTreatsUnsetOrEmptyAsEmpty) {
    {
        IRTest::ScopedEnv set("IR_TEST_ENV_STRING", "C:/msys64/usr/bin/bash.exe");
        EXPECT_EQ(IRUtility::envString("IR_TEST_ENV_STRING"), "C:/msys64/usr/bin/bash.exe");
    }
    {
        IRTest::ScopedEnv empty("IR_TEST_ENV_STRING", "");
        EXPECT_EQ(IRUtility::envString("IR_TEST_ENV_STRING"), "");
    }
    IRTest::ScopedEnv unset("IR_TEST_ENV_STRING", nullptr);
    EXPECT_EQ(IRUtility::envString("IR_TEST_ENV_STRING"), "");
}

TEST(EnvFlagTest, TreatsNonEmptyValuesAsSet) {
    {
        IRTest::ScopedEnv one("IR_TEST_ENV_FLAG", "1");
        EXPECT_TRUE(IRUtility::envFlagSet("IR_TEST_ENV_FLAG"));
    }
    {
        IRTest::ScopedEnv zero("IR_TEST_ENV_FLAG", "0");
        EXPECT_TRUE(IRUtility::envFlagSet("IR_TEST_ENV_FLAG"));
    }
    {
        IRTest::ScopedEnv empty("IR_TEST_ENV_FLAG", "");
        EXPECT_FALSE(IRUtility::envFlagSet("IR_TEST_ENV_FLAG"));
    }
    IRTest::ScopedEnv unset("IR_TEST_ENV_FLAG", nullptr);
    EXPECT_FALSE(IRUtility::envFlagSet("IR_TEST_ENV_FLAG"));
}

TEST(EnvValueTest, OwnsSetValueAndTreatsUnsetOrEmptyAsAbsent) {
    {
        IRTest::ScopedEnv set("IR_TEST_ENV_VALUE", "1");
        const auto value = IRUtility::envValue("IR_TEST_ENV_VALUE");
        ASSERT_TRUE(value.has_value());
        EXPECT_EQ(*value, "1");
    }
    {
        IRTest::ScopedEnv set("IR_TEST_ENV_VALUE", "0");
        const auto value = IRUtility::envValue("IR_TEST_ENV_VALUE");
        ASSERT_TRUE(value.has_value());
        EXPECT_EQ(*value, "0");
    }
    {
        IRTest::ScopedEnv empty("IR_TEST_ENV_VALUE", "");
        EXPECT_FALSE(IRUtility::envValue("IR_TEST_ENV_VALUE").has_value());
    }
    IRTest::ScopedEnv unset("IR_TEST_ENV_VALUE", nullptr);
    EXPECT_FALSE(IRUtility::envValue("IR_TEST_ENV_VALUE").has_value());
}

// ─────────────────────────────────────────────
// joinPath
// ─────────────────────────────────────────────

TEST(JoinPathTest, JoinsDirectoryFilenameAndExtension) {
    std::string result = IRUtility::joinPath("data", "texture", ".png");
    std::string expected = (std::filesystem::path("data") / "texture.png").string();
    EXPECT_EQ(result, expected);
}

TEST(JoinPathTest, PrependsDotToExtensionIfMissing) {
    std::string result = IRUtility::joinPath("data", "file", "txt");
    std::string expected = (std::filesystem::path("data") / "file.txt").string();
    EXPECT_EQ(result, expected);
}

TEST(JoinPathTest, LeavesExtensionWithLeadingDotUnchanged) {
    std::string result = IRUtility::joinPath("dir", "base", ".hpp");
    std::string expected = (std::filesystem::path("dir") / "base.hpp").string();
    EXPECT_EQ(result, expected);
}

TEST(JoinPathTest, EmptyExtensionProducesNoExtension) {
    std::string result = IRUtility::joinPath("dir", "base", "");
    std::string expected = (std::filesystem::path("dir") / "base").string();
    EXPECT_EQ(result, expected);
}

TEST(JoinPathTest, EmptyDirectoryGivesFilenameOnly) {
    std::string result = IRUtility::joinPath("", "base", ".txt");
    EXPECT_EQ(result, "base.txt");
}

// ─────────────────────────────────────────────
// pathWithExtension
// ─────────────────────────────────────────────

TEST(PathWithExtensionTest, ReplacesExistingExtension) {
    std::string result = IRUtility::pathWithExtension("file.txt", ".md");
    EXPECT_EQ(result, "file.md");
}

TEST(PathWithExtensionTest, PrependsDotToExtensionIfMissing) {
    std::string result = IRUtility::pathWithExtension("file.txt", "md");
    EXPECT_EQ(result, "file.md");
}

TEST(PathWithExtensionTest, AddsExtensionWhenNonePresent) {
    std::string result = IRUtility::pathWithExtension("file", ".txt");
    EXPECT_EQ(result, "file.txt");
}

TEST(PathWithExtensionTest, WorksWithSubdirectoryPath) {
    std::string result = IRUtility::pathWithExtension("data/textures/tile.png", ".vxs");
    std::string expected =
        (std::filesystem::path("data/textures/tile.png").replace_extension(".vxs")).string();
    EXPECT_EQ(result, expected);
}

// ─────────────────────────────────────────────
// formatNumberedFilename
// ─────────────────────────────────────────────

TEST(FormatNumberedFilenameTest, ZeroPadsToWidth) {
    EXPECT_EQ(IRUtility::formatNumberedFilename("screenshot_", 7, 4, ".png"), "screenshot_0007.png");
}

TEST(FormatNumberedFilenameTest, NoWidthMeansNoPadding) {
    EXPECT_EQ(IRUtility::formatNumberedFilename("frame", 42, 0, ".jpg"), "frame42.jpg");
}

TEST(FormatNumberedFilenameTest, IndexZeroWithWidth) {
    EXPECT_EQ(IRUtility::formatNumberedFilename("log", 0, 3, ".txt"), "log000.txt");
}

TEST(FormatNumberedFilenameTest, IndexWiderThanFieldWritesFullNumber) {
    // std::setw only pads; it never truncates
    EXPECT_EQ(IRUtility::formatNumberedFilename("f", 99999, 3, ".ext"), "f99999.ext");
}

TEST(FormatNumberedFilenameTest, PrependsDotToExtensionIfMissing) {
    EXPECT_EQ(IRUtility::formatNumberedFilename("file", 1, 2, "ext"), "file01.ext");
}

TEST(FormatNumberedFilenameTest, SingleDigitIndexWithWidth1) {
    EXPECT_EQ(IRUtility::formatNumberedFilename("a", 5, 1, ".b"), "a5.b");
}

// ─────────────────────────────────────────────
// readFileAsString
// ─────────────────────────────────────────────

TEST(ReadFileTest, ReturnsNulloptForMissingFile) {
    const IRTest::ScopedTempDir dir("utility-read-missing");

    EXPECT_FALSE(IRUtility::readFile(dir / "missing_file").has_value());
}

TEST(ReadFileTest, ReturnsNulloptForDirectory) {
    const IRTest::ScopedTempDir dir("utility-read-directory");

    EXPECT_FALSE(IRUtility::readFile(dir.path()).has_value());
}

TEST(ReadFileTest, ReadsBinaryBytesUnchanged) {
    const IRTest::ScopedTempDir dir("utility-read-binary");
    const std::string expected{"first\0second\n", 13};
    const std::filesystem::path path = dir.write("binary_file", expected);

    const std::optional<std::string> result = IRUtility::readFile(path);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, expected);
}

TEST(ReadFileAsStringTest, ReadsExistingFileContent) {
    const IRTest::ScopedTempDir dir("utility-read-string");
    const std::string expected = "hello utility\nline two\n";
    const std::filesystem::path tmp = dir.write("read.txt", expected);

    EXPECT_EQ(IRUtility::readFileAsString(tmp.string()), expected);
}

TEST(ReadFileAsStringTest, ReadsEmptyFile) {
    const IRTest::ScopedTempDir dir("utility-read-empty");
    const std::filesystem::path tmp = dir.write("empty.txt", "");

    EXPECT_EQ(IRUtility::readFileAsString(tmp.string()), "");
}

} // namespace
