#include <gtest/gtest.h>
#include <irreden/world/config.hpp>

#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>

namespace {

using IRWindow::WindowMode;

// `window_mode` rides the same config < override precedence as the worker
// pool: the creation's config.lua spelling is parsed through
// IRWindow::parseWindowMode, and a resolved `--window-mode` / IR_WINDOW_MODE
// value replaces it. A spelling outside the set is a config error, not a
// silent fallback to normal — the one way a fleet host would otherwise end
// up with a demo on screen.
class WorldConfigWindowModeTest : public testing::Test {
  protected:
    void TearDown() override {
        std::error_code error;
        std::filesystem::remove(m_configFile, error);
    }

    const char *writeConfig(const std::string &windowModeLine) {
        m_configFile =
            std::filesystem::temp_directory_path() /
            ("ir_world_config_window_mode_" +
             std::string{testing::UnitTest::GetInstance()->current_test_info()->name()} + ".lua");
        std::ofstream out{m_configFile};
        out << "config = {\n" << windowModeLine << "\n}\n";
        m_configPath = m_configFile.string();
        return m_configPath.c_str();
    }

    std::filesystem::path m_configFile;
    std::string m_configPath;
};

TEST_F(WorldConfigWindowModeTest, DesktopSizingRequiresExplicitOptIn) {
    IREngine::WorldConfig defaults{writeConfig("")};
    EXPECT_FALSE(defaults["desktop_window"].get_boolean());
    EXPECT_EQ(defaults["desktop_min_height"].get_integer(), 0);
    IREngine::WorldConfig tool{
        writeConfig("desktop_window = true, desktop_min_width = 980, desktop_min_height = 600,")
    };
    EXPECT_TRUE(tool["desktop_window"].get_boolean());
    EXPECT_EQ(tool["desktop_min_width"].get_integer(), 980);
    EXPECT_EQ(tool["desktop_min_height"].get_integer(), 600);
}

TEST_F(WorldConfigWindowModeTest, DefaultsToNormal) {
    IREngine::WorldConfig config{writeConfig("init_window_width = 640,")};
    EXPECT_EQ(static_cast<WindowMode>(config["window_mode"].get_enum()), WindowMode::NORMAL);
}

TEST_F(WorldConfigWindowModeTest, LoadingScreenDefaultsToInteractiveOpenGLAndAllowsOptOut) {
    IREngine::WorldConfig defaults{writeConfig("")};
    EXPECT_TRUE(defaults["loading_screen"].get_boolean());
    EXPECT_EQ(defaults.showLoadingScreen(), IRPlatform::kIsOpenGL);
    IREngine::WorldConfig disabled{writeConfig("loading_screen = false,")};
    EXPECT_FALSE(disabled.showLoadingScreen());
}

TEST_F(WorldConfigWindowModeTest, LoadingScreenRespectsResolvedWindowModeAndCaptureOverrides) {
    for (const auto mode : {WindowMode::HIDDEN, WindowMode::BACKGROUND, WindowMode::OFFSCREEN}) {
        IREngine::WorldConfig config{
            writeConfig("loading_screen = true,"),
            nullptr,
            IREngine::WorldConfigOverrides{.windowMode_ = mode}
        };
        EXPECT_FALSE(config.showLoadingScreen());
    }
    IREngine::WorldConfig capture{
        writeConfig("loading_screen = true,"),
        nullptr,
        IREngine::WorldConfigOverrides{.suppressLoadingScreen_ = true}
    };
    EXPECT_FALSE(capture.showLoadingScreen());
}

TEST_F(WorldConfigWindowModeTest, ConfigSpellingParses) {
    IREngine::WorldConfig config{writeConfig("window_mode = \"hidden\",")};
    EXPECT_EQ(static_cast<WindowMode>(config["window_mode"].get_enum()), WindowMode::HIDDEN);
}

TEST_F(WorldConfigWindowModeTest, OverrideReplacesTheConfigValue) {
    IREngine::WorldConfig config{
        writeConfig("window_mode = \"hidden\","),
        nullptr,
        IREngine::WorldConfigOverrides{.windowMode_ = WindowMode::BACKGROUND}
    };
    EXPECT_EQ(static_cast<WindowMode>(config["window_mode"].get_enum()), WindowMode::BACKGROUND);
}

TEST_F(WorldConfigWindowModeTest, AbsentOverrideKeepsTheConfigValue) {
    IREngine::WorldConfig config{writeConfig("window_mode = \"background\",")};
    EXPECT_EQ(static_cast<WindowMode>(config["window_mode"].get_enum()), WindowMode::BACKGROUND);
}

TEST_F(WorldConfigWindowModeTest, RejectsASpellingOutsideTheSet) {
    // IR_ASSERT throws std::runtime_error in debug builds; the test binary is
    // built debug, so the parse failure is the exception, not a process death.
    const char *path = writeConfig("window_mode = \"minimized\",");
    EXPECT_THROW(IREngine::WorldConfig config{path}, std::runtime_error);
}

} // namespace
