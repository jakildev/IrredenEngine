#include <gtest/gtest.h>
#include <irreden/world/config.hpp>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

class WorldConfigSubdivisionTest : public testing::Test {
  protected:
    void TearDown() override {
        std::error_code error;
        std::filesystem::remove(m_configFile, error);
        std::filesystem::remove(m_presetFile, error);
    }

    const char *writeConfig(const std::string &body) {
        return writeFile(m_configFile, m_configPath, "ir_world_config_subdivision.lua", body);
    }

    const char *writePreset(const std::string &body) {
        return writeFile(m_presetFile, m_presetPath, "ir_world_preset_subdivision.lua", body);
    }

    const char *writeFile(
        std::filesystem::path &file, std::string &path, const char *name, const std::string &body
    ) {
        file = std::filesystem::temp_directory_path() /
               (std::string{name} + "_" +
                testing::UnitTest::GetInstance()->current_test_info()->name());
        std::ofstream out{file};
        out << "config = {\n" << body << "\n}\n";
        path = file.string();
        return path.c_str();
    }

    std::filesystem::path m_configFile;
    std::filesystem::path m_presetFile;
    std::string m_configPath;
    std::string m_presetPath;
};

IRRender::SubdivisionMode subdivisionMode(IREngine::WorldConfig &config) {
    return static_cast<IRRender::SubdivisionMode>(config["subdivision_mode"].get_enum());
}

TEST_F(WorldConfigSubdivisionTest, PositionOnlyConfigSpellingParses) {
    IREngine::WorldConfig config{writeConfig("subdivision_mode = \"position_only\",")};
    EXPECT_EQ(subdivisionMode(config), IRRender::SubdivisionMode::POSITION_ONLY);
}

TEST_F(WorldConfigSubdivisionTest, OverridesReplacePresetValues) {
    const char *configPath =
        writeConfig("subdivision_mode = \"none\",\nvoxel_render_subdivisions = 1,");
    const char *presetPath =
        writePreset("subdivision_mode = \"full\",\nvoxel_render_subdivisions = 4,");
    IREngine::WorldConfigOverrides overrides;
    overrides.subdivisionMode_ = IRRender::SubdivisionMode::POSITION_ONLY;
    overrides.baseSubdivisions_ = 3;
    IREngine::WorldConfig config{configPath, presetPath, overrides};
    EXPECT_EQ(subdivisionMode(config), IRRender::SubdivisionMode::POSITION_ONLY);
    EXPECT_EQ(config["voxel_render_subdivisions"].get_integer(), 3);
}

TEST_F(WorldConfigSubdivisionTest, AbsentOverridesKeepPresetValues) {
    const char *configPath =
        writeConfig("subdivision_mode = \"none\",\nvoxel_render_subdivisions = 1,");
    const char *presetPath =
        writePreset("subdivision_mode = \"position\",\nvoxel_render_subdivisions = 4,");
    IREngine::WorldConfig config{configPath, presetPath};
    EXPECT_EQ(subdivisionMode(config), IRRender::SubdivisionMode::POSITION_ONLY);
    EXPECT_EQ(config["voxel_render_subdivisions"].get_integer(), 4);
}

TEST_F(WorldConfigSubdivisionTest, InvalidBaseOverrideKeepsConfiguredValue) {
    IREngine::WorldConfigOverrides overrides;
    overrides.baseSubdivisions_ = 0;
    IREngine::WorldConfig config{writeConfig("voxel_render_subdivisions = 5,"), nullptr, overrides};
    EXPECT_EQ(config["voxel_render_subdivisions"].get_integer(), 5);
}

} // namespace
