#ifndef CONFIG_H
#define CONFIG_H

#include <irreden/ir_math.hpp>
#include <irreden/ir_script.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/window/ir_glfw_window.hpp>

#include <optional>
#include <stdexcept>
#include <string>

using namespace IRMath;

namespace IREngine {

struct WorldConfigOverrides {
    std::optional<int> workerThreads_;
    std::optional<IRWindow::WindowMode> windowMode_;
    std::optional<IRRender::SubdivisionMode> subdivisionMode_;
    std::optional<int> baseSubdivisions_;
    bool suppressLoadingScreen_ = false;
    /// The run ends itself after a set number of render frames.
    bool exitAfterFrames_ = false;
};

// FUTURE: drop the runtime ILuaValue interface and make WorldConfig
// fully compile-time, with each entry typed via a constexpr key list.
class WorldConfig {
  public:
    /// @p presetFile (optional) is a second Lua file whose `config` table
    /// overlays @p luaConfigFile's: only the keys it carries change, so a
    /// per-run preset (`--config-preset`) can set two capture keys without
    /// restating the creation's whole config.
    ///
    /// @p overrides are applied on top of both files so precedence reads
    /// defaults < config.lua < preset < command line. An absent field leaves
    /// its configured value alone.
    WorldConfig(
        const char *luaConfigFile,
        const char *presetFile = nullptr,
        const WorldConfigOverrides &overrides = {}
    )
        : m_lua{luaConfigFile}
        , m_config{} {
        m_config.addEntry(
            "loading_screen",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(true)
        );
        // Opt-in desktop tools follow the client area. Zero minimums
        // use the corresponding authored initial window dimension.
        m_config.addEntry(
            "desktop_window",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        m_config.addEntry(
            "desktop_min_width",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(0)
        );
        m_config.addEntry(
            "desktop_min_height",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(0)
        );
        m_config.addEntry(
            "init_window_width",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(1920)
        );
        m_config.addEntry(
            "init_window_height",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(1080)
        );
        m_config.addEntry(
            "game_resolution_width",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(1920)
        );
        m_config.addEntry(
            "game_resolution_height",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(1080)
        );
        m_config.addEntry(
            "fit_mode",
            std::make_unique<IRScript::LuaValue<IRScript::ENUM, IRRender::FitMode>>(
                IRRender::FitMode::FIT,
                [](const std::string &enumString) {
                    if (enumString == "fit")
                        return IRRender::FitMode::FIT;
                    if (enumString == "stretch")
                        return IRRender::FitMode::STRETCH;
                    IR_ASSERT(false, "Invalid enum value for fit_mode");
                    return IRRender::FitMode::UNKNOWN;
                }
            )
        );
        m_config.addEntry(
            "fullscreen",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        m_config.addEntry(
            "monitor_index",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(-1)
        );
        m_config.addEntry(
            "monitor_name",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::STRING>>("")
        );
        // The process's taskbar identity on Windows, matched against the
        // shortcut that starts the creation. Empty leaves the OS default, and
        // every other host ignores it.
        m_config.addEntry(
            "application_id",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::STRING>>("")
        );
        m_config.addEntry(
            "window_mode",
            std::make_unique<IRScript::LuaValue<IRScript::ENUM, IRWindow::WindowMode>>(
                IRWindow::WindowMode::NORMAL,
                [](const std::string &enumString) {
                    const auto mode = IRWindow::parseWindowMode(enumString);
                    IR_ASSERT(
                        mode.has_value(),
                        "Invalid enum value for window_mode (normal | background | hidden | "
                        "offscreen)"
                    );
                    return mode.value_or(IRWindow::WindowMode::NORMAL);
                }
            )
        );
        m_config.addEntry(
            "subdivision_mode",
            std::make_unique<IRScript::LuaValue<IRScript::ENUM, IRRender::SubdivisionMode>>(
                IRRender::SubdivisionMode::FULL,
                [](const std::string &enumString) {
                    const auto mode = IRRender::subdivisionModeFromString(enumString);
                    IR_ASSERT(
                        mode.has_value(),
                        "Invalid enum value for subdivision_mode "
                        "(none | position | position_only | full)"
                    );
                    return mode.value_or(IRRender::SubdivisionMode::FULL);
                }
            )
        );
        m_config.addEntry(
            "voxel_render_subdivisions",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(1)
        );
        m_config.addEntry(
            "video_capture_output_file",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::STRING>>("capture.mp4")
        );
        m_config.addEntry(
            "video_capture_fps",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(60)
        );
        m_config.addEntry(
            "video_capture_bitrate",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(10'000'000)
        );
        // Encoded frame size; both 0 = follow the render output resolution;
        // one non-zero derives the other from the render output's aspect.
        m_config.addEntry(
            "video_capture_output_width",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(0)
        );
        m_config.addEntry(
            "video_capture_output_height",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(0)
        );
        // A recording reads the presented image, screen post effects (the
        // glitch pass) included; false records the raw composite and says so
        // at every recording start.
        m_config.addEntry(
            "video_capture_post_effects",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(true)
        );
        m_config.addEntry(
            "video_capture_audio_input_enabled",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        m_config.addEntry(
            "video_capture_audio_input_synthetic",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        m_config.addEntry(
            "video_capture_audio_input_device_name",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::STRING>>("")
        );
        m_config.addEntry(
            "video_capture_audio_monitor_enabled",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        m_config.addEntry(
            "video_capture_audio_monitor_device_name",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::STRING>>("")
        );
        m_config.addEntry(
            "video_capture_audio_sample_rate",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(48'000)
        );
        m_config.addEntry(
            "video_capture_audio_channels",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(2)
        );
        m_config.addEntry(
            "video_capture_audio_bitrate",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(320'000)
        );
        m_config.addEntry(
            "video_capture_audio_mux_enabled",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(true)
        );
        m_config.addEntry(
            "video_capture_audio_wav_enabled",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(true)
        );
        m_config.addEntry(
            "video_capture_audio_sync_offset_ms",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::NUMBER>>(0.0)
        );
        m_config.addEntry(
            "screenshot_output_dir",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::STRING>>(
                "save_files/screenshots"
            )
        );
        m_config.addEntry(
            "start_updates_on_first_key_press",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        m_config.addEntry(
            "start_recording_on_first_key_press",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        m_config.addEntry(
            "profiling_enabled",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(true)
        );
        m_config.addEntry(
            "gui_scale",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(1)
        );
        m_config.addEntry(
            "hovered_trixel_visible",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(true)
        );
        m_config.addEntry(
            "gui_pixelated",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        m_config.addEntry(
            "gui_font",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::STRING>>("")
        );
        m_config.addEntry(
            "gui_font_size",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(12)
        );
        m_config.addEntry(
            "gui_text_scale",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(0)
        );
        m_config.addEntry(
            "gpu_stage_timing",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        m_config.addEntry(
            "gpu_stage_timing_legacy",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        m_config.addEntry(
            "entity_count_override",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(0)
        );
        m_config.addEntry(
            "worker_thread_count",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(-1)
        );
        m_config.addEntry(
            "max_update_ticks_per_frame",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(8)
        );
        // Test-only fixed CPU load: busy-wait this many milliseconds between
        // a frame's last OS-event poll and its RENDER. 0 (the default) adds
        // nothing.
        m_config.addEntry(
            "input_latency_test_delay_ms",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::NUMBER>>(0.0)
        );
        // Measurement-only: how many presented frames may still be executing
        // when present() returns (0 serializes CPU and GPU, at most 2). No
        // creation sets it; a perf preset selects an arm.
        m_config.addEntry(
            "max_frames_in_flight",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(1)
        );
        m_config.addEntry(
            "opengl_frame_pacing",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(true)
        );
        m_config.addEntry(
            "metal_frame_overlap",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(true)
        );
        // Measurement-only: with Metal frame overlap on, a CPU-bound frame
        // stays overlapped instead of waiting for its GPU half. No creation
        // sets it; a perf preset selects an arm.
        m_config.addEntry(
            "metal_cpu_bound_overlap",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        // Measurement-only: the Metal overlap pacing wait before a frame's CPU
        // start spins instead of sleeping. No creation sets it; a perf preset
        // selects an experimental arm.
        m_config.addEntry(
            "metal_overlap_start_spin_only",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        // Measurement-only: split the Metal overlap start sleep into slices
        // of this many milliseconds. Zero keeps the shipping one-sleep path.
        m_config.addEntry(
            "metal_overlap_start_sleep_slice_ms",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::NUMBER>>(0.0)
        );
        // Measurement-only: "short" or "long" pins the Metal overlap
        // predictor's lead mode; empty lets the predictor choose. No creation
        // sets it; a perf preset selects an experimental arm.
        m_config.addEntry(
            "metal_overlap_test_lead_mode",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::STRING>>("")
        );
        // Measurement-only: holds back the GPU work of chosen Metal frames by
        // this many milliseconds. Zero injects nothing. The first frame is a row
        // of the profile report's per-frame records; an interval of zero injects
        // once. No creation sets these; a perf preset selects an arm.
        m_config.addEntry(
            "metal_test_gpu_delay_ms",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::NUMBER>>(0.0)
        );
        m_config.addEntry(
            "metal_test_gpu_delay_first_frame",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(0)
        );
        m_config.addEntry(
            "metal_test_gpu_delay_frame_interval",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(0)
        );
        m_config.addEntry(
            "presented_pick_previous_completed_test_fault",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::BOOLEAN>>(false)
        );
        sol::table configTable = m_lua.getTable("config");
        // A config file with no `config` global yields an invalid table, whose
        // `operator[]` would index a null `lua_State*`; an empty table takes
        // the same every-key-missing path and leaves the defaults standing.
        m_config.parse(configTable.valid() ? configTable : m_lua.lua().create_table());
        // A preset may carry only creation-owned tables (perf_grid's do), so a
        // missing `config` table is not a fault.
        if (presetFile != nullptr && presetFile[0] != '\0') {
            IRScript::LuaScript preset;
            const auto loadResult = preset.scriptFile(presetFile);
            if (!loadResult.has_value()) {
                throw std::runtime_error{
                    "Failed to load config preset '" + std::string{presetFile} +
                    "': " + loadResult.error()
                };
            }
            sol::table presetTable = preset.getTable("config");
            if (presetTable.valid()) {
                IRE_LOG_INFO("Config preset overlay: {}", presetFile);
                m_config.overlay(presetTable);
            }
        }
        applyWorkerThreadsOverride(overrides.workerThreads_);
        applyWindowModeOverride(overrides.windowMode_);
        applySubdivisionModeOverride(overrides.subdivisionMode_);
        applyBaseSubdivisionsOverride(overrides.baseSubdivisions_);
        m_showLoadingScreen =
            !overrides.suppressLoadingScreen_ && m_config["loading_screen"].get_boolean() &&
            m_config["window_mode"].get_enum() == static_cast<int>(IRWindow::WindowMode::NORMAL);
    }

    bool showLoadingScreen() const {
        return m_showLoadingScreen;
    }

    IRScript::ILuaValue &operator[](const std::string &key) {
        return m_config[key];
    }

  private:
    /// Replaces the parsed `worker_thread_count` with the command-line
    /// value. Re-adding the entry is the write path — `ILuaValue` is
    /// parse-only, and `addEntry` replaces by key.
    void applyWorkerThreadsOverride(std::optional<int> workerThreadsOverride) {
        if (!workerThreadsOverride.has_value()) {
            return;
        }
        const int requested = *workerThreadsOverride;
        if (requested < IRJob::JobManager::kAutoWorkerCount) {
            IRE_LOG_WARN(
                "Ignoring --worker-threads {}: below {} (auto); keeping worker_thread_count = {}",
                requested,
                IRJob::JobManager::kAutoWorkerCount,
                m_config["worker_thread_count"].get_integer()
            );
            return;
        }
        IRE_LOG_INFO("--worker-threads override: worker_thread_count = {}", requested);
        m_config.addEntry(
            "worker_thread_count",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(requested)
        );
    }

    /// Replaces the parsed `window_mode` with the command-line / environment
    /// value; same re-add write path as the worker-thread override.
    void applyWindowModeOverride(std::optional<IRWindow::WindowMode> windowModeOverride) {
        if (!windowModeOverride.has_value()) {
            return;
        }
        IRE_LOG_INFO(
            "--window-mode / IR_WINDOW_MODE override: window_mode = {}",
            IRWindow::windowModeName(*windowModeOverride)
        );
        m_config.addEntry(
            "window_mode",
            std::make_unique<IRScript::LuaValue<IRScript::ENUM, IRWindow::WindowMode>>(
                *windowModeOverride,
                [mode = *windowModeOverride](const std::string &) { return mode; }
            )
        );
    }

    void
    applySubdivisionModeOverride(std::optional<IRRender::SubdivisionMode> subdivisionModeOverride) {
        if (!subdivisionModeOverride.has_value()) {
            return;
        }
        IRE_LOG_INFO(
            "--subdivision-mode override: subdivision_mode = {}",
            IRRender::subdivisionModeName(*subdivisionModeOverride)
        );
        m_config.addEntry(
            "subdivision_mode",
            std::make_unique<IRScript::LuaValue<IRScript::ENUM, IRRender::SubdivisionMode>>(
                *subdivisionModeOverride,
                [mode = *subdivisionModeOverride](const std::string &) { return mode; }
            )
        );
    }

    void applyBaseSubdivisionsOverride(std::optional<int> baseSubdivisionsOverride) {
        if (!baseSubdivisionsOverride.has_value()) {
            return;
        }
        const int requested = *baseSubdivisionsOverride;
        if (requested < 1) {
            IRE_LOG_WARN(
                "Ignoring --base-subdivisions {}: below 1; keeping "
                "voxel_render_subdivisions = {}",
                requested,
                m_config["voxel_render_subdivisions"].get_integer()
            );
            return;
        }
        IRE_LOG_INFO("--base-subdivisions override: voxel_render_subdivisions = {}", requested);
        m_config.addEntry(
            "voxel_render_subdivisions",
            std::make_unique<IRScript::LuaValue<IRScript::LuaType::INTEGER>>(requested)
        );
    }

    IRScript::LuaScript m_lua;
    IRScript::LuaConfig m_config;
    bool m_showLoadingScreen = false;
};

}; // namespace IREngine

#endif /* CONFIG_H */
