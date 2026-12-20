#include <gtest/gtest.h>

#include "common/scoped_temp_dir.hpp"

#include <irreden/world/config.hpp>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

class WorldConfigAudioMonitorTest : public testing::Test {
  protected:
    void SetUp() override {
        m_configFile = m_directory / "config.lua";
        m_presetFile = m_directory / "preset.lua";
    }

    const char *
    write(const std::filesystem::path &path, const std::string &body, std::string &pathStorage) {
        std::ofstream out{path};
        out << "config = {\n" << body << "\n}\n";
        pathStorage = path.string();
        return pathStorage.c_str();
    }

    IRTest::ScopedTempDir m_tempDir{"world-audio-monitor"};
    const std::filesystem::path &m_directory = m_tempDir.path();
    std::filesystem::path m_configFile;
    std::filesystem::path m_presetFile;
    std::string m_configPath;
    std::string m_presetPath;
};

TEST_F(WorldConfigAudioMonitorTest, DefaultsAreDisabledAndUseTheDefaultOutput) {
    IREngine::WorldConfig config{write(m_configFile, "init_window_width = 640,", m_configPath)};

    EXPECT_FALSE(config["video_capture_audio_monitor_enabled"].get_boolean());
    EXPECT_TRUE(config["video_capture_audio_monitor_device_name"].get_string().empty());
}

TEST_F(WorldConfigAudioMonitorTest, PresetOverlaysMonitorFieldsOnly) {
    const char *configPath =
        write(m_configFile, "video_capture_audio_sample_rate = 44100,", m_configPath);
    const char *presetPath = write(
        m_presetFile,
        "video_capture_audio_monitor_enabled = true,\n"
        "video_capture_audio_monitor_device_name = \"Studio Output\",",
        m_presetPath
    );

    IREngine::WorldConfig config{configPath, presetPath};

    EXPECT_TRUE(config["video_capture_audio_monitor_enabled"].get_boolean());
    EXPECT_EQ(config["video_capture_audio_monitor_device_name"].get_string(), "Studio Output");
    EXPECT_EQ(config["video_capture_audio_sample_rate"].get_integer(), 44'100);
}

} // namespace
