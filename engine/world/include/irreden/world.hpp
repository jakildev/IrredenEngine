#ifndef WORLD_H
#define WORLD_H

#include <irreden/window/file_dialog.hpp>
#include <irreden/window/ir_glfw_window.hpp>
#include <irreden/input/input_manager.hpp>
#include <irreden/ir_command.hpp>
// #include <irreden/command/command_manager.hpp>
#include <irreden/system/system_manager.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/render/input_latency.hpp>
#include <irreden/render/render_manager.hpp>
#include <irreden/render/rendering_rm.hpp>
#include <irreden/render/startup.hpp>
#include <irreden/ir_audio.hpp>
#include <irreden/audio/audio_manager.hpp>
#include <irreden/ir_time.hpp>
#include <irreden/time/time_manager.hpp>
#include <irreden/video/video_manager.hpp>
#include <irreden/world/auto_profile_window.hpp>
#include <irreden/world/config.hpp>
#include <irreden/world/hand_off.hpp>
#include <irreden/world/run_verdict.hpp>
#include <irreden/world/tool_spawn.hpp>
#include <sol/sol.hpp>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace IRWorld::detail {
struct PlacementRun;
class WindowPlacement;
} // namespace IRWorld::detail

namespace IREngine {

[[deprecated("pass your own config path, e.g. \"data/configs/default.irconf\"")]]
constexpr const char *kTestLuaConfig = "data/configs/default.irconf";

class World {
  public:
    using LuaBindingRegistration = std::function<void(IRScript::LuaScript &)>;
    /// @p configPresetFile: optional Lua file overlaying config.lua's
    /// `config` table (empty = none); see @c WorldConfig.
    /// @p overrides: engine-common command-line values applied after both
    /// config files; absent fields leave their configured values unchanged.
    World(
        const char *configFileName,
        const char *configPresetFile = "",
        const WorldConfigOverrides &overrides = {},
        const std::filesystem::path &creationManifestPath = {},
        std::string_view executableStem = {}
    );
    virtual ~World();
    int gameLoop(std::uint32_t exitAfterRenderFrames = 0);
    void setupLuaBindings(const std::vector<LuaBindingRegistration> &bindings);
    void writeLuaApiDump(const std::filesystem::path &path);
    void
    runScript(const char *fileName, ScriptErrorPolicy errorPolicy = ScriptErrorPolicy::FAIL_LOAD);
    const std::string &failureReason() const {
        return m_runVerdict.failureReason();
    }
    void enableFrameTiming(bool enabled);
    void setProfileWorkload(std::string workload);
    void configureAutoProfileWindow(std::uint32_t profileFrames);
    void holdAutoProfileWindow();
    void restartAutoProfileWindow();
    int entityCountOverride();
    /// Blocks the main thread in a child run (`IREngine.handOff`); returns
    /// unsupported without a platform. A lost GPU lease ends the loop before
    /// another update or render.
    HandOffResult handOff(const HandOffRequest &request);
    void setHandOffPlatform(std::unique_ptr<HandOffPlatform> platform);
    /// Blocks the main thread in the native open panel
    /// (`IREngine::openFileDialog`, docs/design/native-file-dialog.md). No
    /// update or render runs while it is open; the loop clock is re-baselined
    /// when it closes. Refused without showing anything in a capture run,
    /// outside `WindowMode::NORMAL` and off the main thread.
    IRWindow::FileDialogResult openFileDialog(const IRWindow::FileDialogRequest &request);
    /// Replaces the native panel; an empty one makes every call UNSUPPORTED.
    void setFileDialogPanel(IRWindow::FileDialogPanel panel);
    /// Marks the run as a capture run from its command line, before any
    /// capture system has armed.
    void setCaptureRunRequested(bool requested);
    void setToolRoot(const std::filesystem::path &root);
    std::optional<std::filesystem::path> toolRoot() const;
    std::expected<void, std::string> selectToolRoot(std::string_view id);
    std::expected<ToolHandle, std::string> spawnTool(const ToolSpawnRequest &request);

    // void setPlayer(const IREntity::EntityId& player);
    // void setCameraPosition3D(const vec3& position);
  private:
    /// Null when @p run keeps no window placement.
    std::unique_ptr<IRWorld::detail::WindowPlacement>
    installWindowPlacement(const IRWorld::detail::PlacementRun &run);
    std::unique_ptr<IRWorld::detail::WindowPlacement> prepareWindow(bool exitAfterFrames);

    IRRender::detail::Startup m_startup;
    WorldConfig m_worldConfig;
    IRWindow::IRGLFWWindow m_IRGLFWWindow;
    std::unique_ptr<IRWorld::detail::WindowPlacement> m_windowPlacement;
    // m_lua must lead the manager block: EntityManager's archetype columns
    // can hold sol::object refs. Members
    // destruct in reverse declaration order, so sol::state has to outlive
    // EntityManager or those refs UAF on shutdown. A second consumer rides
    // the same ordering: EntityManager's staged structural-change
    // queue holds lambdas capturing `LuaScript *` (IREntity.deferredCreate's
    // attach op), which a reorder would leave dangling. That queue is
    // normally empty at teardown, so no test would catch the regression —
    // treat this order as load-bearing for both reasons.
    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    // The worker pool lives between World construction and destruction and
    // owns g_jobManager for that interval.
    IRJob::JobManager m_jobManager;
    IRInput::InputManager m_inputManager;
    IRCommand::CommandManager m_commandManager;
    IRRender::RenderingResourceManager m_renderingResourceManager;
    IRRender::RenderManager m_renderer;
    IRAudio::AudioManager m_audioManager;
    IRTime::TimeManager m_timeManager;
    IRVideo::VideoManager m_videoManager;
    ToolService m_toolService;
    RunVerdict m_runVerdict;
    bool m_loopStarted = false;
    bool m_waitForFirstUpdateInput = false;
    bool m_startRecordingOnFirstInput = false;
    bool m_hasHandledFirstInput = false;
    uint32_t m_maxUpdateTicksPerFrame = 8;
    std::unique_ptr<HandOffPlatform> m_handOffPlatform;
    bool m_handOffLeaseLost = false;
    IRWindow::FileDialogPanel m_fileDialogPanel;
    bool m_captureRunRequested = false;
    AutoProfileWindow m_autoProfileWindow;

    // Agent-readable profiling: frame timing accumulation
    bool m_frameTimingEnabled = false;
    std::string m_profileWorkload;
    std::vector<float> m_frameTimesMs;
    std::vector<uint32_t> m_frameUpdateTicks;
    uint32_t m_frameTotalUpdateTicks = 0;
    uint32_t m_frameMaxUpdateTicksPerFrame = 0;
    // Per-frame differences of the device's cumulative counters.
    std::vector<IRRender::BufferWriteStats> m_frameBufferWrites;
    IRRender::BufferWriteStats m_bufferWritesAtLastFrame;
    std::vector<IRRender::DeviceErrorStats> m_frameDeviceErrors;
    IRRender::DeviceErrorStats m_deviceErrorsAtLastFrame;
    std::vector<IRRender::RenderPassStats> m_framePassStats;
    IRRender::RenderPassStats m_passStatsAtLastFrame;
    uint64_t m_gpuProcessPeakBytes = 0;
    IRRender::InputLatencyAccumulator m_inputLatency;
    // Incremented once per RENDER; the frame id the input latency probe and
    // the render device pair a frame's end by.
    uint64_t m_renderFrameId = 0;
    double m_inputLatencyTestDelayMs = 0.0;
    // adding to world for user should just be attaching things to world ecs
    // entity! I have tried this before btw but wasnt ready
    struct FrameStages;

    void requestVerdictClose();
    void recordDeviceCounters();
    void takeFrameCompletions();

    void input();
    void update();
    void start();
    void end();
    void render();
    void buildAndWriteProfileReport();
};

} // namespace IREngine

#endif /* WORLD_H */
