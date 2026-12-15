#include <gtest/gtest.h>

#include <irreden/world/config.hpp>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

// `WorldConfig` is the one `LuaScript::getTable("config")` caller that hands
// the result straight to `LuaConfig::parse`. A missing global comes back as an
// invalid table, whose `operator[]` indexes a null `lua_State*`, so this call
// site falls back to the entry defaults rather than forwarding it. A
// `config.lua` carrying only creation-owned tables is the reachable input.
class WorldConfigMissingTableTest : public testing::Test {
  protected:
    void SetUp() override {
        m_configFile =
            std::filesystem::temp_directory_path() / "ir_world_config_no_config_table.lua";
        m_presetFile =
            std::filesystem::temp_directory_path() / "ir_world_config_preset_no_config_table.lua";
        std::ofstream out{m_configFile};
        out << "-- Declares no `config` global.\nunrelated = { init_window_width = 640 }\n";
    }

    void TearDown() override {
        std::error_code error;
        std::filesystem::remove(m_configFile, error);
        std::filesystem::remove(m_presetFile, error);
    }

    std::filesystem::path m_configFile;
    std::filesystem::path m_presetFile;
};

TEST_F(WorldConfigMissingTableTest, MissingConfigTableKeepsDefaults) {
    IREngine::WorldConfig config{m_configFile.string().c_str()};

    EXPECT_EQ(config["init_window_width"].get_integer(), 1920);
    EXPECT_EQ(config["init_window_height"].get_integer(), 1080);
    EXPECT_FALSE(config["fullscreen"].get_boolean());
}

TEST_F(WorldConfigMissingTableTest, PresetWithoutConfigTableLoads) {
    std::ofstream out{m_presetFile};
    out << "perf_grid = { entity_count = 1000000 }\n";
    out.close();

    EXPECT_NO_THROW((IREngine::WorldConfig{
        m_configFile.string().c_str(), m_presetFile.string().c_str()
    }));
}

TEST_F(WorldConfigMissingTableTest, MissingPresetFailsWithItsPath) {
    const std::filesystem::path missingPreset =
        std::filesystem::temp_directory_path() / "ir_world_config_missing_preset.lua";

    try {
        IREngine::WorldConfig config{m_configFile.string().c_str(), missingPreset.string().c_str()};
        FAIL() << "Expected the missing preset to fail";
    } catch (const std::runtime_error &error) {
        EXPECT_NE(std::string{error.what()}.find(missingPreset.string()), std::string::npos);
    }
}

TEST_F(WorldConfigMissingTableTest, MalformedPresetFailsWithItsPath) {
    std::ofstream out{m_presetFile};
    out << "config = { init_window_width = }\n";
    out.close();

    try {
        IREngine::WorldConfig config{m_configFile.string().c_str(), m_presetFile.string().c_str()};
        FAIL() << "Expected the malformed preset to fail";
    } catch (const std::runtime_error &error) {
        EXPECT_NE(std::string{error.what()}.find(m_presetFile.string()), std::string::npos);
    }
}

} // namespace
