#include <gtest/gtest.h>

#include "common/scoped_temp_dir.hpp"
#include <irreden/world/config.hpp>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

// `application_id` is the taskbar identity `World` hands to the window before
// it is created. Empty means "leave the OS default", so a config that never
// names the key must read empty.
class WorldConfigApplicationIdTest : public testing::Test {
  protected:
    const char *writeConfig(const std::string &line) {
        m_configFile = m_tempDir / "config.lua";
        std::ofstream out{m_configFile};
        out << "config = {\n" << line << "\n}\n";
        m_configPath = m_configFile.string();
        return m_configPath.c_str();
    }

    IRTest::ScopedTempDir m_tempDir{"world-config-application-id"};
    std::filesystem::path m_configFile;
    std::string m_configPath;
};

TEST_F(WorldConfigApplicationIdTest, DefaultsToEmpty) {
    IREngine::WorldConfig config{writeConfig("init_window_width = 640,")};
    EXPECT_EQ(config["application_id"].get_string(), "");
}

TEST_F(WorldConfigApplicationIdTest, ConfigValueParses) {
    IREngine::WorldConfig config{writeConfig("application_id = \"dev.example.tool\",")};
    EXPECT_EQ(config["application_id"].get_string(), "dev.example.tool");
}

} // namespace
