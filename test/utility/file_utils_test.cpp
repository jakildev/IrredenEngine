#include <gtest/gtest.h>

#include "common/scoped_temp_dir.hpp"
#include <irreden/utility/file_utils.hpp>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

class FileUtilsTest : public testing::Test {
  protected:
    IRTest::ScopedTempDir m_tempDir{"file-utils"};
    const std::filesystem::path &m_root = m_tempDir.path();
};

TEST_F(FileUtilsTest, OverwritesExistingFile) {
    const std::filesystem::path path = m_root / "file.txt";
    std::filesystem::create_directories(m_root);
    std::ofstream(path) << "old";

    EXPECT_TRUE(IRUtility::writeFileAtomic(path, "new").empty());

    std::ifstream file(path);
    std::string text;
    file >> text;
    EXPECT_EQ(text, "new");
}

TEST_F(FileUtilsTest, CreatesMissingParentDirectory) {
    const std::filesystem::path path = m_root / "nested" / "file.txt";

    EXPECT_TRUE(IRUtility::writeFileAtomic(path, "contents").empty());
    EXPECT_TRUE(std::filesystem::exists(path));
}

TEST_F(FileUtilsTest, FailedWriteRemovesTemporaryFile) {
    const std::filesystem::path path = m_root / "directory";
    std::filesystem::create_directories(path);

    EXPECT_FALSE(IRUtility::writeFileAtomic(path, "contents").empty());
    EXPECT_FALSE(std::filesystem::exists(path.string() + ".tmp"));
}

} // namespace
