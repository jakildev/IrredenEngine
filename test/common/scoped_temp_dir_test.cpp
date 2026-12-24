#include <gtest/gtest.h>

#include "scoped_temp_dir.hpp"

#include <filesystem>
#include <memory>

namespace {

TEST(ScopedTempDirTest, LiveInstancesGetDistinctExistingDirectories) {
    IRTest::ScopedTempDir first("distinct");
    IRTest::ScopedTempDir second("distinct");

    EXPECT_NE(first.path(), second.path());
    EXPECT_TRUE(std::filesystem::is_directory(first.path()));
    EXPECT_TRUE(std::filesystem::is_directory(second.path()));
}

TEST(ScopedTempDirTest, WriteCreatesParentsAndReadRoundTrips) {
    IRTest::ScopedTempDir dir("roundtrip");

    const auto written = dir.write("nested/deeper/file.txt", "payload");

    EXPECT_EQ(written, dir / "nested/deeper/file.txt");
    EXPECT_TRUE(std::filesystem::is_regular_file(written));
    EXPECT_EQ(dir.read("nested/deeper/file.txt"), "payload");
    EXPECT_EQ(dir.read("missing.txt"), "");
}

TEST(ScopedTempDirTest, DirectoryIsRemovedOnDestruction) {
    auto dir = std::make_unique<IRTest::ScopedTempDir>("removed");
    const std::filesystem::path path = dir->path();
    dir->write("a/b.txt", "x");
    ASSERT_TRUE(std::filesystem::exists(path));

    dir.reset();

    EXPECT_FALSE(std::filesystem::exists(path));
}

TEST(ScopedTempDirTest, DestructionToleratesAnAlreadyRemovedTree) {
    auto dir = std::make_unique<IRTest::ScopedTempDir>("preremoved");
    std::filesystem::remove_all(dir->path());

    EXPECT_NO_THROW(dir.reset());
}

} // namespace
