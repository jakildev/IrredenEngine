#include <gtest/gtest.h>
#include <irreden/utility/file_utils.hpp>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

class FileUtilsTest : public testing::Test {
  protected:
    void SetUp() override {
        const testing::TestInfo *info = testing::UnitTest::GetInstance()->current_test_info();
        m_root =
            std::filesystem::temp_directory_path() / (std::string{"ir_file_utils_"} + info->name());
        std::error_code error;
        std::filesystem::remove_all(m_root, error);
    }

    void TearDown() override {
        std::error_code error;
        std::filesystem::remove_all(m_root, error);
    }

    std::filesystem::path m_root;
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
