#include <irreden/ir_profile.hpp>
#include <irreden/ir_platform.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_job.hpp>
#include <irreden/ir_audio.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/render/gui_canvas.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_default.hpp>
#include <irreden/profile/profile_report.hpp>
#include <irreden/video/auto_screenshot.hpp>
#include <irreden/input/components/component_entity_event_handlers.hpp>
#include <irreden/audio/components/component_midi_lua_handlers.hpp>
#include <irreden/common/static_audit.hpp>
#include <irreden/common/static_residents.hpp>

#include <irreden/world.hpp>
#include <irreden/world/main_loop_frame.hpp>
#include <irreden/world/run_verdict_lua.hpp>

#include <array>
#include <chrono>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace IREngine {

namespace {

class AudioMidiBracket final : public HandOffMidiBracket {
  public:
    explicit AudioMidiBracket(IRAudio::AudioManager &audioManager)
        : m_audioManager(audioManager) {}

    void release() override {
        m_audioManager.releaseMidiPorts();
    }

    std::vector<std::string> restore() override {
        return m_audioManager.restoreMidiPorts();
    }

  private:
    IRAudio::AudioManager &m_audioManager;
};

using BufferWriteCounter = std::uint64_t IRRender::BufferWriteStats::*;
constexpr std::array<std::pair<const char *, BufferWriteCounter>, 6> kBufferWriteCounters{{
    {"bufferPartialWriteAllocations", &IRRender::BufferWriteStats::partialWriteAllocations_},
    {"bufferPartialWriteAllocatedBytes", &IRRender::BufferWriteStats::partialWriteAllocatedBytes_},
    {"bufferStagedPatches", &IRRender::BufferWriteStats::stagedPatches_},
    {"bufferStagedBytes", &IRRender::BufferWriteStats::stagedBytes_},
    {"bufferFullReplacements", &IRRender::BufferWriteStats::fullReplacements_},
    {"bufferMidFrameWaits", &IRRender::BufferWriteStats::midFrameWaits_},
}};

using DeviceErrorCounter = std::uint64_t IRRender::DeviceErrorStats::*;
constexpr std::array<std::pair<const char *, DeviceErrorCounter>, 2> kDeviceErrorCounters{{
    {"commandBufferErrors", &IRRender::DeviceErrorStats::commandBufferErrors_},
    {"skippedFrames", &IRRender::DeviceErrorStats::skippedFrames_},
}};

using RenderPassCounter = std::uint64_t IRRender::RenderPassStats::*;
constexpr std::array<std::pair<const char *, RenderPassCounter>, 2> kRenderPassCounters{{
    {"renderPasses", &IRRender::RenderPassStats::renderPasses_},
    {"draws", &IRRender::RenderPassStats::draws_},
}};

template <typename Stats, std::size_t N>
void appendFrameDelta(
    const std::array<std::pair<const char *, std::uint64_t Stats::*>, N> &counters,
    const Stats &current,
    Stats &atLastFrame,
    std::vector<Stats> &frames
) {
    Stats delta;
    for (const auto &[name, counter] : counters) {
        delta.*counter = current.*counter - atLastFrame.*counter;
    }
    frames.push_back(delta);
    atLastFrame = current;
}

template <typename Stats, std::size_t N>
void appendCounterEntries(
    const std::array<std::pair<const char *, std::uint64_t Stats::*>, N> &counters,
    const std::vector<Stats> &frames,
    std::vector<IRProfile::DeviceCounterEntry> &entries
) {
    const size_t warmupFrames = frames.size() / IRProfile::kProfileWarmupDivisor;
    for (const auto &[name, counter] : counters) {
        IRProfile::DeviceCounterEntry entry{name};
        for (size_t frame = 0; frame < frames.size(); ++frame) {
            const uint64_t value = frames[frame].*counter;
            entry.total_ += value;
            entry.steadyTotal_ += frame >= warmupFrames ? value : 0;
            entry.maxPerFrame_ = IRMath::max(entry.maxPerFrame_, value);
        }
        entries.push_back(std::move(entry));
    }
}

// The `gui_font` / `gui_font_size` config keys: empty keeps the lattice sets,
// `builtin` names Irreden Mono, anything else is a font file path relative to
// the run directory. A font that fails to load keeps the lattice sets.
void applyGuiFontConfig(const std::string &fontName, int sizePx) {
    if (fontName.empty()) {
        return;
    }
    if (sizePx <= 0) {
        IRE_LOG_WARN("gui_font_size must be above zero, not {}; keeping the lattice font", sizePx);
        return;
    }
    const IRRender::FontId font =
        fontName == "builtin" ? IRPrefab::Text::builtinFont() : IRPrefab::Text::loadFont(fontName);
    if (font == IRRender::kInvalidFontId) {
        IRE_LOG_WARN("gui_font '{}' did not load; keeping the lattice font", fontName);
        return;
    }
    IRPrefab::Text::setDefault(font, sizePx);
}

// The `gui_text_scale` config key: 0 follows the display's content scale, a
// positive value pins native text at that whole scale.
void applyGuiTextScaleConfig(int scale) {
    if (scale < 0) {
        IRE_LOG_WARN("gui_text_scale must be 0 or above, not {}; following the display", scale);
        return;
    }
    if (scale > 0) {
        IRPrefab::Text::setTextScale(scale);
    }
}

} // namespace

World::World(
    const char *configFileName,
    const char *configPresetFile,
    const WorldConfigOverrides &overrides
)
    : m_worldConfig{configFileName, configPresetFile, overrides}
    , m_IRGLFWWindow{
          ivec2(
              m_worldConfig["init_window_width"].get_integer(),
              m_worldConfig["init_window_height"].get_integer()
          ),
          m_worldConfig["fullscreen"].get_boolean(),
          m_worldConfig["monitor_index"].get_integer(),
          m_worldConfig["monitor_name"].get_string(),
          static_cast<IRWindow::WindowMode>(m_worldConfig["window_mode"].get_enum())
      }
    , m_lua{}
    , m_entityManager{}
    , m_commandManager{}
    , m_systemManager{}
    , m_jobManager{m_worldConfig["worker_thread_count"].get_integer()}
    , m_inputManager{}
    , m_renderingResourceManager{}
    , m_renderer{
          ivec2(
              m_worldConfig["game_resolution_width"].get_integer(),
              m_worldConfig["game_resolution_height"].get_integer()
          ),
          static_cast<IRRender::FitMode>(m_worldConfig["fit_mode"].get_enum())
      }
    , m_audioManager{}
    , m_timeManager{}
    , m_videoManager{}
    , m_waitForFirstUpdateInput{
          m_worldConfig["start_updates_on_first_key_press"].get_boolean()
      }
    , m_startRecordingOnFirstInput{
          m_worldConfig["start_recording_on_first_key_press"].get_boolean()
      }
    , m_hasHandledFirstInput{false}
    , m_maxUpdateTicksPerFrame{static_cast<uint32_t>(
          m_worldConfig["max_update_ticks_per_frame"].get_integer()
      )}
    , m_inputLatencyTestDelayMs{m_worldConfig["input_latency_test_delay_ms"].get_number()} {
    auto iconHandle = IRRender::loadImageAsync("data/images/irreden_engine_logo_v6_alpha.png");
    IRRender::setSubdivisionMode(
        static_cast<IRRender::SubdivisionMode>(m_worldConfig["subdivision_mode"].get_enum())
    );
    IRRender::setVoxelRenderSubdivisions(m_worldConfig["voxel_render_subdivisions"].get_integer());
    IRE_LOG_INFO(
        "Resolved voxel subdivision: mode = {}, base_subdivisions = {}",
        IRRender::subdivisionModeName(IRRender::getSubdivisionMode()),
        IRRender::getVoxelRenderSubdivisions()
    );
    IRRender::setGuiScale(m_worldConfig["gui_scale"].get_integer());
    IRPrefab::GuiCanvas::setPixelated(m_worldConfig["gui_pixelated"].get_boolean());
    applyGuiFontConfig(
        m_worldConfig["gui_font"].get_string(),
        m_worldConfig["gui_font_size"].get_integer()
    );
    applyGuiTextScaleConfig(m_worldConfig["gui_text_scale"].get_integer());
    IRRender::setHoveredTrixelVisible(m_worldConfig["hovered_trixel_visible"].get_boolean());
    IRRender::device()->setMaxFramesInFlight(
        static_cast<uint32_t>(IRMath::max(m_worldConfig["max_frames_in_flight"].get_integer(), 0))
    );
    IRRender::device()->setOverlapCpuBoundFrames(
        m_worldConfig["metal_cpu_bound_overlap"].get_boolean()
    );
    m_renderer.setPresentedPickPreviousCompletedFault(
        m_worldConfig["presented_pick_previous_completed_test_fault"].get_boolean()
    );
    IRProfile::CPUProfiler::instance().setEnabled(m_worldConfig["profiling_enabled"].get_boolean());
    IRRender::gpuStageTiming().enabled_ = m_worldConfig["gpu_stage_timing"].get_boolean();
    IRRender::gpuStageTiming().legacyFinishTiming_ =
        m_worldConfig["gpu_stage_timing_legacy"].get_boolean();
    auto iconData = iconHandle.take();
    GLFWimage iconGlfw{iconData.width_, iconData.height_, iconData.pixels_.data()};
    m_IRGLFWWindow.setWindowIcon(&iconGlfw);
    m_renderer.printRenderInfo();
    IRAudio::IAudioCaptureSource *audioCaptureSource = &IRAudio::getAudioCaptureSource();
    if (m_worldConfig["video_capture_audio_input_synthetic"].get_boolean()) {
        audioCaptureSource = &m_audioManager.getSyntheticAudioCaptureSource();
    }
    m_videoManager.configureCapture(
        m_worldConfig["video_capture_output_file"].get_string(),
        m_worldConfig["video_capture_fps"].get_integer(),
        m_worldConfig["video_capture_bitrate"].get_integer(),
        m_worldConfig["video_capture_audio_input_enabled"].get_boolean(),
        m_worldConfig["video_capture_audio_input_device_name"].get_string(),
        m_worldConfig["video_capture_audio_monitor_enabled"].get_boolean(),
        m_worldConfig["video_capture_audio_monitor_device_name"].get_string(),
        m_worldConfig["video_capture_audio_sample_rate"].get_integer(),
        m_worldConfig["video_capture_audio_channels"].get_integer(),
        m_worldConfig["video_capture_audio_bitrate"].get_integer(),
        m_worldConfig["video_capture_audio_mux_enabled"].get_boolean(),
        m_worldConfig["video_capture_audio_wav_enabled"].get_boolean(),
        m_worldConfig["video_capture_audio_sync_offset_ms"].get_number(),
        audioCaptureSource
    );
    m_videoManager.configureCaptureOutputResolution(
        m_worldConfig["video_capture_output_width"].get_integer(),
        m_worldConfig["video_capture_output_height"].get_integer()
    );
    m_videoManager.configureCapturePostEffects(
        m_worldConfig["video_capture_post_effects"].get_boolean()
    );
    m_videoManager.configureScreenshotOutputDir(
        m_worldConfig["screenshot_output_dir"].get_string()
    );
    // Size the EntityManager's per-worker deferred-mutation
    // staging vector now that JobManager exists. Slot 0 is main,
    // slots 1..N are IRJob worker threads, so the total is
    // `workerCount() + 1`.
    m_entityManager.resizeWorkerStaging(static_cast<std::size_t>(m_jobManager.workerCount() + 1));
    // Materialize the Lua entity-event handler registry before any script can
    // run. `IREntity::singleton<T>()` lazy-creates through the eager
    // main-thread `createEntity`, so a *first* registration arriving from a Lua
    // callback inside a system tick would be a structural change mid-iteration
    // — the silent address-invalidation footgun. Seeding here makes every later
    // accessor call a pure lookup.
    // Keep the singleton unnamed: setName would survive destroyAllEntities (which
    // prunes no names — only destroyAllExceptPreserved does), leaving a stale
    // name -> dead-id entry that asserts on the next getEntityByName.
    IREntity::singleton<IRComponents::C_EntityEventHandlers>();
    IREntity::singleton<IRComponents::C_MidiLuaHandlers>();
    m_fileDialogPanel = [this](const IRWindow::FileDialogRequest &request) {
        return IRWindow::platformOpenFileDialog(m_IRGLFWWindow.getRawWindow(), request);
    };
    IR_PROFILE_MAIN_THREAD;
    IRE_LOG_INFO("Initalized game world");
}

World::~World() {
    // No-op after `end()` (which ran during `gameLoop()` while the GL context
    // was still live and already cleared the observers). On the `IREngine` path
    // this runs at the tail of `IREngine::gameLoop()`, which resets `g_world`
    // while the driver is still loaded; `end()` is still the real cleanup,
    // since it also covers the exception path and any owner driving `World`
    // directly. Releasing device resources from here instead would reach a
    // torn-down driver on any path that does destruct at process exit — MSYS2
    // unloads the GL driver first, so `glDeleteQueries` from the
    // GpuStageTimingObserver dtor hits dead driver state. Idempotent,
    // so it stays a safety net for a path that never ran the loop.
    m_systemManager.clearTickObservers();
}

void World::setupLuaBindings(const std::vector<LuaBindingRegistration> &bindings) {
    sol::state &lua = m_lua.lua();
    sol::table ir = lua["ir"].valid() ? lua["ir"].get<sol::table>() : lua.create_named_table("ir");
    sol::table render = ir["render"].valid() ? ir["render"].get<sol::table>() : lua.create_table();
    ir["render"] = render;

    render["getFrameTimeBudgetMs"] = []() { return IRRender::kFrameTimeBudgetMs; };
    render["isGpuTimingEnabled"] = []() { return IRRender::gpuStageTiming().enabled_; };
    render["setGpuTimingEnabled"] = [](bool enabled) {
        IRRender::gpuStageTiming().enabled_ = enabled;
    };
    render["isCpuTimingEnabled"] = []() { return IRProfile::cpuFrameHistogram().enabled_; };
    render["setCpuTimingEnabled"] = [](bool enabled) {
        IRProfile::cpuFrameHistogram().enabled_ = enabled;
    };
    render["getCpuPassTimings"] = [&lua]() {
        sol::table out = lua.create_table();
        int index = 1;
        for (const auto &[name, stats] : IRProfile::cpuFrameHistogram().lastFrame()) {
            sol::table row = lua.create_table();
            row["name"] = name;
            row["ms"] = stats.totalMs_;
            row["maxMs"] = stats.maxMs_;
            row["count"] = stats.count_;
            out[index++] = row;
        }
        return out;
    };
    render["getCpuPassTiming"] = [](std::string_view name) {
        return IRProfile::cpuFrameHistogram().lastFrameMs(name);
    };
    render["getPassTimings"] = [&lua]() {
        sol::table out = lua.create_table();
        const auto &registry = IRRender::gpuStageRegistry();
        const auto &timing = IRRender::gpuStageTiming();
        int index = 1;
        for (const auto &info : registry) {
            sol::table row = lua.create_table();
            row["name"] = info.name_;
            const float ms = timing.*info.field_;
            const float budget = IRRender::budgetMsFor(info);
            row["ms"] = ms;
            row["budgetMs"] = budget;
            row["budgetShare"] = info.budgetShare_;
            row["overBudget"] = ms > budget;
            out[index++] = row;
        }
        return out;
    };
    // Unknown names return 0.0f — indistinguishable from a pass that
    // legitimately took 0ms. Callers that need to detect typos should
    // enumerate names via `getPassTimings` first. The registry is tiny,
    // so linear lookup is fine.
    render["getPassTiming"] = [](std::string_view name) {
        const auto &registry = IRRender::gpuStageRegistry();
        const auto &timing = IRRender::gpuStageTiming();
        for (const auto &info : registry) {
            if (info.name_ == name)
                return timing.*info.field_;
        }
        return 0.0f;
    };
    // Voxel cull diagnostic. Returns last-sampled visible + total
    // voxel counts plus the running average + max collected since the
    // last enableFrameTiming(true). Only populated while
    // gpu_stage_timing is enabled.
    render["getVoxelCullStats"] = [&lua]() {
        sol::table out = lua.create_table();
        const auto &timing = IRRender::gpuStageTiming();
        const auto &acc = IRRender::voxelCullAccumulator();
        out["visible"] = timing.visibleVoxelCount_;
        out["total"] = timing.totalVoxelCount_;
        out["feeder"] = timing.feederVoxelCount_;
        out["samples"] = acc.sampleCount_;
        out["avgVisible"] =
            acc.sampleCount_ > 0 ? static_cast<double>(acc.visibleSum_) / acc.sampleCount_ : 0.0;
        out["avgTotal"] =
            acc.sampleCount_ > 0 ? static_cast<double>(acc.totalSum_) / acc.sampleCount_ : 0.0;
        out["avgFeeder"] =
            acc.sampleCount_ > 0 ? static_cast<double>(acc.feederSum_) / acc.sampleCount_ : 0.0;
        out["maxVisible"] = acc.maxVisible_;
        out["maxTotal"] = acc.maxTotal_;
        out["maxFeeder"] = acc.maxFeeder_;
        return out;
    };

    bindHandOffLua(
        m_lua,
        [this](const HandOffRequest &request) { return handOff(request); },
        []() { return IRJob::isMainThread(); }
    );
    bindRunVerdictLua(
        m_lua,
        m_runVerdict,
        []() { IRWindow::closeWindow(); },
        []() { return IRJob::isMainThread(); }
    );
    bindToolSpawnLua(m_lua, m_toolService, []() { return IRJob::isMainThread(); });
    m_lua.setFileDialogInvoker([this](const IRWindow::FileDialogRequest &request) {
        return openFileDialog(request);
    });

    for (const auto &bind : bindings) {
        bind(m_lua);
    }
}

void World::writeLuaApiDump(const std::filesystem::path &path) {
    m_lua.writeApiDump(path);
}

HandOffResult World::handOff(const HandOffRequest &request) {
    if (m_handOffPlatform == nullptr) {
        IRE_LOG_INFO("IREngine.handOff: no process platform on this world; ignoring the handoff");
        HandOffResult unsupported;
        unsupported.error_ = "no process platform";
        return unsupported;
    }
    AudioMidiBracket midiBracket{m_audioManager};
    const HandOffOutcome outcome = runHandOff(
        request,
        HandOffEnvironment::fromProcess(),
        *m_handOffPlatform,
        m_toolService,
        &midiBracket
    );
    if (outcome.leaseLost_) {
        m_handOffLeaseLost = true;
    } else if (outcome.suspended_) {
        m_timeManager.resumeAfterSuspend();
    }
    return outcome.result_;
}

void World::setToolRoot(const std::filesystem::path &root) {
    m_toolService.setRoot(root);
}

std::optional<std::filesystem::path> World::toolRoot() const {
    return m_toolService.root();
}

std::expected<void, std::string> World::selectToolRoot(std::string_view id) {
    return m_toolService.selectRoot(id);
}

std::expected<ToolHandle, std::string> World::spawnTool(const ToolSpawnRequest &request) {
    return m_toolService.spawn(request);
}

void World::setHandOffPlatform(std::unique_ptr<HandOffPlatform> platform) {
    m_handOffPlatform = std::move(platform);
}

IRWindow::FileDialogResult World::openFileDialog(const IRWindow::FileDialogRequest &request) {
    IRWindow::FileDialogHost host;
    host.onMainThread_ = IRJob::isMainThread();
    host.captureRun_ = m_captureRunRequested || IRVideo::isAutoCaptureActive();
    host.windowMode_ = m_IRGLFWWindow.getWindowMode();

    bool shown = false;
    IRWindow::FileDialogPanel panel;
    if (m_fileDialogPanel) {
        panel = [this, &shown](const IRWindow::FileDialogRequest &normalized) {
            shown = true;
            IRE_LOG_INFO("File dialog: opening ('{}')", normalized.title_);
            return m_fileDialogPanel(normalized);
        };
    }
    const IRWindow::FileDialogResult result = IRWindow::runFileDialog(request, host, panel);
    if (shown) {
        // The panel parked the main thread mid-frame: without the re-baseline
        // its whole lifetime would arrive as UPDATE catch-up and one RENDER
        // delta.
        m_timeManager.resumeAfterSuspend();
    }
    if (result.status_ == IRWindow::FileDialogStatus::ACCEPTED) {
        IRE_LOG_INFO("File dialog: accepted {} path(s)", result.paths_.size());
    } else {
        IRE_LOG_INFO(
            "File dialog: {}{}{}",
            IRWindow::fileDialogStatusName(result.status_),
            result.error_.empty() ? "" : ": ",
            result.error_
        );
    }
    return result;
}

void World::setFileDialogPanel(IRWindow::FileDialogPanel panel) {
    m_fileDialogPanel = std::move(panel);
}

void World::setCaptureRunRequested(bool requested) {
    m_captureRunRequested = requested;
}

struct World::FrameStages {
    World &world_;

    bool shouldUpdate() {
        return world_.m_timeManager.shouldUpdate();
    }
    void pollEvents() {
        IRRender::device()->prepareInput();
        world_.m_IRGLFWWindow.pollEvents();
        world_.m_inputLatency.recordPoll(IRRender::steadyClockSeconds);
        world_.m_renderer.recordPickInputPoll(IRRender::steadyClockSeconds());
    }
    void input() {
        world_.input();
    }
    bool holdForFirstInput() {
        if (!world_.m_hasHandledFirstInput && IRInput::hasAnyButtonPressedThisFrame()) {
            world_.m_hasHandledFirstInput = true;
            if (world_.m_startRecordingOnFirstInput && !world_.m_videoManager.isRecording()) {
                world_.m_videoManager.toggleRecording();
            }
        }
        if (world_.m_waitForFirstUpdateInput && !world_.m_hasHandledFirstInput) {
            // Consume one fixed update slot while paused so render still advances and we
            // don't accumulate a large catch-up update burst after unpausing.
            world_.m_timeManager.skipUpdate();
            return true;
        }
        return false;
    }
    void update() {
        world_.update();
    }
    void render() {
        if (world_.m_inputLatencyTestDelayMs > 0.0) {
            std::this_thread::sleep_for(
                std::chrono::duration<double, std::milli>(world_.m_inputLatencyTestDelayMs)
            );
        }
        world_.render();
    }
    bool halted() const {
        return world_.m_handOffLeaseLost;
    }
};

void World::runScript(const char *fileName, ScriptErrorPolicy errorPolicy) {
    const auto result = m_lua.scriptFile(fileName);
    if (result.has_value() || errorPolicy == ScriptErrorPolicy::LOG) {
        return;
    }
    m_runVerdict.fail("script '" + std::string{fileName} + "' failed: " + result.error());
    IRWindow::closeWindow();
}

int World::gameLoop(std::uint32_t exitAfterRenderFrames) {
    using Clock = std::chrono::steady_clock;
    m_autoProfileWindow.setExitAfterFrames(exitAfterRenderFrames);
    try {
        start();
        const bool failedBeforeFirstFrame = m_runVerdict.failed();
        if (!failedBeforeFirstFrame && IRVideo::isAutoCaptureActive()) {
            // Deterministic captures advance exactly one UPDATE tick per
            // render pass. Real-time auto-record keeps the wall-clock
            // accumulator so its tick window stays aligned with live audio.
            if (IRVideo::isAutoCaptureFixedStep()) {
                m_timeManager.enableFixedStep();
            }
            // Auto-capture disarms `m_waitForFirstUpdateInput`. It holds the sim at
            // the single priming tick until a real key press arrives. Under
            // `--auto-screenshot` there is no input source, so the gate can
            // never open; under the GUI-test path (createGuiTestSystem also
            // sets g_autoCaptureActive and arms synthetic input) an input
            // source does exist, but the sim should still advance deterministically
            // rather than wait on the shot table's first injected press.
            // Left armed, every frame of the capture window renders the same
            // priming tick. A live run keeps the gate.
            //
            // This block must stay ABOVE the priming `update()` below.
            // `enableFixedStep()` zeroes the UPDATE lag accumulator, and
            // `endEvent<UPDATE>()` decrements it and bumps the tick counter
            // unconditionally — so a priming tick running before the reset is
            // never accounted for, and every captured frame would read
            // `IRTime::tick()` one high.
            if (m_waitForFirstUpdateInput) {
                m_waitForFirstUpdateInput = false;
                IRE_LOG_INFO(
                    "Auto-capture active: ignoring start_updates_on_first_key_press so the "
                    "sim advances during the capture window."
                );
            }
        }
        if (!failedBeforeFirstFrame && m_waitForFirstUpdateInput) {
            // Prime render-facing state so paused mode shows initialized voxels.
            update();
        }
        constexpr auto pacingSetting =
            IRPlatform::kIsOpenGL ? "opengl_frame_pacing" : "metal_frame_overlap";
        const bool paceFrames = m_worldConfig[pacingSetting].get_boolean();
        while (!failedBeforeFirstFrame && !m_IRGLFWWindow.shouldClose()) {
            const auto iterationStart = Clock::now();
            IRRender::device()->prepareCpuFrame(paceFrames);
            m_toolService.tick();
            m_timeManager.beginMainLoop();
            m_timeManager.clampUpdateLag(m_maxUpdateTicksPerFrame);

            if (m_frameTimingEnabled) {
                m_inputLatency.beginFrame(
                    IRRender::device()->framesInFlight(),
                    IRRender::steadyClockSeconds
                );
            }

            FrameStages stages{*this};
            const uint32_t updateTicksThisFrame = runMainLoopFrame(stages);
            if (m_handOffLeaseLost) {
                break;
            }
            const AutoProfileFrameResult profileFrame = m_autoProfileWindow.onRenderedFrame();
            if (profileFrame.exitAfterFramesComplete_) {
                IRE_LOG_INFO("exit-after-frames: reached {} render frames", exitAfterRenderFrames);
            }
            if (profileFrame.profileComplete_) {
                IRE_LOG_INFO("auto-profile: reached its render-frame window");
            }
            if (profileFrame.shouldClose()) {
                IRWindow::closeWindow();
            }
            // Histogram frame boundary. It sits outside render() so render()'s
            // own IR_PROFILE_SCOPE has exited and lands in the frame it
            // measured; the HUD reads the swapped "last frame" map next frame,
            // so display state is stable across that frame's
            // INPUT/UPDATE/RENDER cycle.
            IRProfile::cpuFrameHistogram().endFrame();

            if (m_frameTimingEnabled) {
                auto elapsed = Clock::now() - iterationStart;
                float ms = std::chrono::duration<float, std::milli>(elapsed).count();
                m_frameTimesMs.push_back(ms);
                m_frameUpdateTicks.push_back(updateTicksThisFrame);
                recordDeviceCounters();
                m_frameTotalUpdateTicks += updateTicksThisFrame;
                if (updateTicksThisFrame > m_frameMaxUpdateTicksPerFrame) {
                    m_frameMaxUpdateTicksPerFrame = updateTicksThisFrame;
                }
            }
        }
    } catch (...) {
        IRE_LOG_ERROR("Unhandled exception in game loop, running cleanup");
        end();
        throw;
    }
    const int exitStatus = m_runVerdict.finalize();
    end();
    return exitStatus;
}

void World::input() {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_UPDATE);
    IR_PROFILE_SCOPE("input");

    m_inputManager.tick();
    m_inputManager.advanceInputState(IRTime::Events::INPUT);
    if (m_frameTimingEnabled) {
        m_renderer.mouseTrixelPick();
    }
    m_audioManager.getMidiIn().tick();
    m_audioManager.getAudioPlayback().tickPlayback();

    m_systemManager.executePipeline(IRTime::Events::INPUT);
    IRPrefab::Static::drain();
    m_renderer.prepareMouseTrixelPickQuery();
}

void World::start() {
    // Cross-system pipeline-group validation runs once after
    // every system + pipeline is registered, before the first tick.
    // FATALs on the first conflict, naming both systems + the
    // offending component. Single-system groups (every legacy
    // `registerPipeline` call) are trivially clean and short-circuit.
    m_systemManager.validateAllPipelineGroups();
    m_timeManager.start();
    IRProfile::CPUProfiler::instance().mainThread();
}

void World::end() {
    m_toolService.shutdown();
    IRRender::device()->prepareCpuFrame(false);
    if (m_frameTimingEnabled && !m_frameDeviceErrors.empty()) {
        // The last overlapped submission can report its error only at this join.
        const auto errors = IRRender::device()->deviceStats().errors_;
        for (const auto &[name, counter] : kDeviceErrorCounters) {
            m_frameDeviceErrors.back().*counter +=
                errors.*counter - m_deviceErrorsAtLastFrame.*counter;
        }
        m_deviceErrorsAtLastFrame = errors;
    }
    buildAndWriteProfileReport();
    // Release the GPU stage-timing observer's GL timestamp queries here, while
    // the render context is guaranteed live. The observer is World-owned;
    // clearing it from ~World() instead is safe on the IREngine path, which
    // resets g_world at gameLoop's tail, but would still reach a
    // torn-down driver on any path that destructs at process exit.
    // `clearTickObservers()` is idempotent, so the dtor's later call no-ops.
    m_systemManager.clearTickObservers();
    m_videoManager.shutdown();
    // Ensure component onDestroy hooks run while managers are still valid
    // (e.g. MIDI cleanup that sends NOTE_OFF on shutdown).
    m_entityManager.destroyAllEntities();
    // The MIDI clock's STOP leaves after those NOTE_OFFs and before logging
    // ends, so its pulse count is the run's last MIDI line.
    m_audioManager.getMidiClock().stop();
    IRProfile::CPUProfiler::instance().shutdown();
    // Last log before shutdownLogging() flips g_loggingEnabled off — the
    // observable proof that deterministic teardown ran. The same line
    // in ~World() is swallowed, since end() always runs first on both the loop
    // and exception paths and disables logging just below.
    IRE_LOG_INFO("Clean shutdown complete.");
    IRProfile::shutdownLogging();
}

void World::update() {
    m_timeManager.beginEvent<IRTime::UPDATE>();
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_UPDATE);
    IR_PROFILE_SCOPE("update");

    m_inputManager.advanceInputState(IRTime::Events::UPDATE);
    m_commandManager.executeUserKeyboardCommandsAll();
    m_systemManager.executePipeline(IRTime::Events::UPDATE);
    IRPrefab::Static::drain();
    IRPrefab::Static::audit();
    m_entityManager.destroyMarkedEntities();
    m_videoManager.notifyFixedUpdate();
    m_timeManager.endEvent<IRTime::UPDATE>();
}

void World::render() {
    m_timeManager.beginEvent<IRTime::RENDER>();
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_RENDER);
    IR_PROFILE_SCOPE("render");

    m_inputManager.advanceInputState(IRTime::Events::RENDER);
    const uint64_t frameId = ++m_renderFrameId;
    if (m_inputLatency.enabled()) {
        m_inputLatency.recordRender(
            frameId,
            IRRender::steadyClockSeconds,
            IRRender::device()->frameStartPacingSample()
        );
    }
    IRRender::device()->setPresentingFrame(frameId);
    m_renderer.beginFrame();
    m_renderer.renderFrame();
    IRPrefab::Static::drain();
    m_videoManager.render();
    m_renderer.presentFrame();
    takeFrameCompletions();

    m_timeManager.endEvent<IRTime::RENDER>();
}

int World::entityCountOverride() {
    return m_worldConfig["entity_count_override"].get_integer();
}

void World::enableFrameTiming(bool enabled) {
    m_frameTimingEnabled = enabled;
    IRRender::device()->setGpuFrameTimingEnabled(enabled);
    m_inputLatency.reset(
        enabled && IRRender::device()->frameEndEvent() != IRRender::FrameEndEvent::NOT_MEASURED,
        1024
    );
    m_systemManager.setTimingEnabled(enabled);
    m_renderer.resetMouseTrixelPickStats(enabled);
    if (enabled) {
        m_frameTimesMs.clear();
        m_frameTimesMs.reserve(1024);
        m_frameUpdateTicks.clear();
        m_frameUpdateTicks.reserve(1024);
        m_frameTotalUpdateTicks = 0;
        m_frameMaxUpdateTicksPerFrame = 0;
        m_frameBufferWrites.clear();
        m_frameBufferWrites.reserve(1024);
        m_framePassStats.clear();
        m_framePassStats.reserve(1024);
        m_frameDeviceErrors.clear();
        m_frameDeviceErrors.reserve(1024);
        const IRRender::RenderDeviceStats deviceStats = IRRender::device()->deviceStats();
        m_bufferWritesAtLastFrame = deviceStats.bufferWrites_;
        m_passStatsAtLastFrame = deviceStats.renderPasses_;
        m_deviceErrorsAtLastFrame = deviceStats.errors_;
        m_gpuProcessPeakBytes = 0;
        m_systemManager.resetTimingStats();
        IRRender::buildLightOcclusionGridTiming().reset();
        IRRender::computeLightVolumeTiming().reset();
        IRRender::fogLosBuildTiming().reset();
        IRRender::fogWindowGatherTiming().reset();
        IRRender::voxelCullAccumulator().reset();
        IRRender::renderRunWitness().reset();
        IRRender::resetGpuStageAccumulators();
        // The profiled window owns the IR_PROFILE_SCOPE histogram so its rows
        // reach the report without the HUD. Disabling leaves `enabled_` alone.
        IRProfile::cpuFrameHistogram().enabled_ = true;
        IRProfile::cpuFrameHistogram().resetRun();
    }
}

void World::setProfileWorkload(std::string workload) {
    m_profileWorkload = std::move(workload);
}

void World::configureAutoProfileWindow(std::uint32_t profileFrames) {
    m_autoProfileWindow.configureProfileFrames(profileFrames);
}

void World::holdAutoProfileWindow() {
    m_autoProfileWindow.hold();
}

void World::restartAutoProfileWindow() {
    const std::uint32_t startFrame = m_autoProfileWindow.restart();
    if (startFrame == 0) {
        return;
    }
    enableFrameTiming(true);
    IRE_LOG_INFO("auto-profile: window starting on render frame {}", startFrame);
}

void World::takeFrameCompletions() {
    IRRender::FrameCompletion completion;
    while (IRRender::device()->pollFrameCompletion(completion)) {
        m_inputLatency.addCompletion(completion);
    }
}

void World::recordDeviceCounters() {
    const IRRender::RenderDeviceStats current = IRRender::device()->deviceStats();
    appendFrameDelta(
        kBufferWriteCounters,
        current.bufferWrites_,
        m_bufferWritesAtLastFrame,
        m_frameBufferWrites
    );
    appendFrameDelta(
        kRenderPassCounters,
        current.renderPasses_,
        m_passStatsAtLastFrame,
        m_framePassStats
    );
    appendFrameDelta(
        kDeviceErrorCounters,
        current.errors_,
        m_deviceErrorsAtLastFrame,
        m_frameDeviceErrors
    );
    m_gpuProcessPeakBytes = IRMath::max<uint64_t>(
        m_gpuProcessPeakBytes,
        IRRender::device()->gpuMemoryStats().processAllocatedBytes_
    );
}

void World::buildAndWriteProfileReport() {
    if (!m_frameTimingEnabled)
        return;

    IRProfile::ProfileReport report;
    report.workload_ = m_profileWorkload;
    report.totalFrames_ = static_cast<uint32_t>(m_frameTimesMs.size());
    const auto &gpuFrame = IRRender::device()->gpuFrameTimingStats();
    report.gpuFrameTimingSupported_ = gpuFrame.supported_;
    report.gpuFrameAttempted_ = gpuFrame.attemptedFrames_;
    report.gpuFrameInvalid_ = gpuFrame.invalidFrames_;
    report.gpuFrameCommandBuffers_ = gpuFrame.commandBuffers_;
    if (gpuFrame.validFrames_ > 0) {
        for (const auto &[name, metric] :
             {std::pair{"envelope", gpuFrame.envelope_},
              std::pair{"commandBufferSpans", gpuFrame.commandBufferSpans_}}) {
            report.gpuFrameTimings_.push_back(
                {name,
                 static_cast<float>(metric.totalMs_),
                 static_cast<float>(metric.minMs_),
                 static_cast<float>(metric.maxMs_),
                 static_cast<uint32_t>(gpuFrame.validFrames_)}
            );
        }
    }
    report.deviceCountersSupported_ = IRRender::device()->deviceStats().supported_;
    report.gpuProcessPeakBytes_ = m_gpuProcessPeakBytes;
    appendCounterEntries(kBufferWriteCounters, m_frameBufferWrites, report.deviceCounters_);
    appendCounterEntries(kRenderPassCounters, m_framePassStats, report.deviceCounters_);
    appendCounterEntries(kDeviceErrorCounters, m_frameDeviceErrors, report.deviceCounters_);
    const IRRender::DeviceErrorStats errors = IRRender::device()->deviceStats().errors_;
    report.firstCommandBufferErrorFrame_ = errors.firstCommandBufferErrorFrame_;
    report.firstCommandBufferError_ = std::string(errors.firstCommandBufferError_);
    report.frameTimesMs_ = std::move(m_frameTimesMs);
    report.frameUpdateTicks_ = std::move(m_frameUpdateTicks);
    report.totalUpdateTicks_ = m_frameTotalUpdateTicks;
    report.maxUpdateTicksPerFrame_ = m_frameMaxUpdateTicksPerFrame;
    report.entityCount_ = IREntity::getLiveEntityCount();
    report.archetypeCount_ = static_cast<uint32_t>(m_entityManager.getArchetypeNodes().size());
    const auto &occlusionGridTiming = IRRender::buildLightOcclusionGridTiming();
    takeFrameCompletions();
    report.inputLatency_ = m_inputLatency.takeSummary(IRRender::device()->frameEndEvent());
    report.inputLatency_.stalePickInputTicks_ = m_renderer.staleMouseTrixelPickInputTicks();
    report.inputLatency_.presentedSubmissions_ = IRRender::device()->profiledSubmissions();
    report.inputLatency_.midFrameGpuDrains_ = IRRender::device()->deviceStats().midFrameDrains_;
    report.inputLatency_.pickAgeMs_ = m_renderer.pickAgeAtDispatchMs();
    report.cpuPhases_.push_back(
        {"BuildLightOcclusionGrid::Clear",
         occlusionGridTiming.clear_.totalMs_,
         occlusionGridTiming.clear_.maxMs_,
         occlusionGridTiming.clear_.sampleCount_}
    );
    report.cpuPhases_.push_back(
        {"BuildLightOcclusionGrid::Refresh",
         occlusionGridTiming.refresh_.totalMs_,
         occlusionGridTiming.refresh_.maxMs_,
         occlusionGridTiming.refresh_.sampleCount_}
    );
    report.cpuPhases_.push_back(
        {"BuildLightOcclusionGrid::Visit",
         occlusionGridTiming.visit_.totalMs_,
         occlusionGridTiming.visit_.maxMs_,
         occlusionGridTiming.visit_.sampleCount_}
    );
    report.cpuPhases_.push_back(
        {"BuildLightOcclusionGrid::Upload",
         occlusionGridTiming.upload_.totalMs_,
         occlusionGridTiming.upload_.maxMs_,
         occlusionGridTiming.upload_.sampleCount_}
    );
    const auto &lightVolumeTiming = IRRender::computeLightVolumeTiming();
    report.cpuPhases_.push_back(
        {"ComputeLightVolume::Clear",
         lightVolumeTiming.clear_.totalMs_,
         lightVolumeTiming.clear_.maxMs_,
         lightVolumeTiming.clear_.sampleCount_}
    );
    report.cpuPhases_.push_back(
        {"ComputeLightVolume::Populate",
         lightVolumeTiming.populate_.totalMs_,
         lightVolumeTiming.populate_.maxMs_,
         lightVolumeTiming.populate_.sampleCount_}
    );
    report.cpuPhases_.push_back(
        {"ComputeLightVolume::Upload",
         lightVolumeTiming.upload_.totalMs_,
         lightVolumeTiming.upload_.maxMs_,
         lightVolumeTiming.upload_.sampleCount_}
    );

    for (const auto &[name, phase] :
         {std::pair{"FogLosBuild::Build", IRRender::fogLosBuildTiming().build_},
          std::pair{"FogLosBuild::Upload", IRRender::fogLosBuildTiming().upload_},
          std::pair{"FogWindowGather", IRRender::fogWindowGatherTiming().gather_},
          std::pair{"PerAxisCanvas::Allocate", IRRender::renderRunWitness().perAxisAllocate_},
          std::pair{"PerAxisCanvas::Release", IRRender::renderRunWitness().perAxisRelease_},
          std::pair{"PerAxisCanvas::Park", IRRender::renderRunWitness().perAxisPark_},
          std::pair{"PerAxisCanvas::Unpark", IRRender::renderRunWitness().perAxisUnpark_}}) {
        report.cpuPhases_.push_back({name, phase.totalMs_, phase.maxMs_, phase.sampleCount_});
    }
    IRProfile::appendCpuScopePhases(report, IRProfile::cpuFrameHistogram());

    const auto &cull = IRRender::voxelCullAccumulator();
    report.voxelCullStats_.winnersSum_ = cull.winnersSum_;
    report.voxelCullStats_.winnerCandidatesSum_ = cull.winnerCandidatesSum_;
    report.voxelCullStats_.maxWinners_ = cull.maxWinners_;
    report.voxelCullStats_.winnerSampleCount_ = cull.winnerSampleCount_;
    report.voxelCullStats_.visibleSum_ = cull.visibleSum_;
    report.voxelCullStats_.totalSum_ = cull.totalSum_;
    report.voxelCullStats_.feederSum_ = cull.feederSum_;
    report.voxelCullStats_.axisEntrySum_ = cull.axisEntrySum_;
    report.voxelCullStats_.sunFaceAdmittedSum_ = cull.sunFaceAdmittedSum_;
    report.voxelCullStats_.maxAxisEntries_ = cull.maxAxisEntries_;
    report.voxelCullStats_.maxSunFaceAdmitted_ = cull.maxSunFaceAdmitted_;
    report.voxelCullStats_.maxVisible_ = cull.maxVisible_;
    report.voxelCullStats_.maxTotal_ = cull.maxTotal_;
    report.voxelCullStats_.maxFeeder_ = cull.maxFeeder_;
    report.voxelCullStats_.sampleCount_ = cull.sampleCount_;

    const auto &occlusionChunks = IRRender::buildLightOcclusionGridTiming();
    report.lightOcclusionChunkStats_.visitedSum_ = occlusionChunks.chunksVisitedSum_;
    report.lightOcclusionChunkStats_.totalSum_ = occlusionChunks.chunksTotalSum_;
    report.lightOcclusionChunkStats_.staleVisitedSum_ = occlusionChunks.chunksStaleVisitedSum_;
    report.lightOcclusionChunkStats_.worldBoundsRebuiltSum_ =
        occlusionChunks.worldBoundsRebuiltSum_;
    report.lightOcclusionChunkStats_.maxVisited_ = occlusionChunks.chunksVisitedMax_;
    report.lightOcclusionChunkStats_.maxTotal_ = occlusionChunks.chunksTotalMax_;
    report.lightOcclusionChunkStats_.maxStaleVisited_ = occlusionChunks.chunksStaleVisitedMax_;
    report.lightOcclusionChunkStats_.maxWorldBoundsRebuilt_ =
        occlusionChunks.worldBoundsRebuiltMax_;
    report.lightOcclusionChunkStats_.sampleCount_ = occlusionChunks.chunkSampleCount_;

    const auto &witness = IRRender::renderRunWitness();
    constexpr float kDegreesPerRadian = 180.0f / IRMath::kPi;
    report.witness_.yawFirstDeg_ = witness.yawFirst_ * kDegreesPerRadian;
    report.witness_.yawLastDeg_ = witness.yawLast_ * kDegreesPerRadian;
    report.witness_.yawTravelDeg_ = witness.yawTravel_ * kDegreesPerRadian;
    report.witness_.zoomFirst_ = witness.zoomFirst_;
    report.witness_.zoomLast_ = witness.zoomLast_;
    report.witness_.zoomMin_ = witness.zoomMin_;
    report.witness_.zoomMax_ = witness.zoomMax_;
    report.witness_.poseSamples_ = witness.poseSamples_;
    report.witness_.explicitPivotSamples_ = witness.explicitPivotSamples_;
    report.witness_.rejectionCandidates_ = witness.rejectionCandidates_;
    report.witness_.rejectionUnsampled_ = witness.rejectionUnsampled_;
    report.witness_.rejectionHidden_ = witness.rejectionHidden_;
    report.witness_.rejectionSurviving_ = witness.rejectionSurviving_;
    report.witness_.censusSamples_ = witness.censusSamples_;
    report.witness_.censusRecords_ = witness.censusRecords_;
    report.witness_.censusOwners_ = witness.censusOwners_;
    report.witness_.censusInterior_ = witness.censusInterior_;
    report.witness_.censusUnsampled_ = witness.censusUnsampled_;
    report.witness_.overflowSamples_ = witness.overflowSamples_;
    report.witness_.maxOverflowEntries_ = witness.maxOverflowEntries_;
    report.witness_.maxOverflowDropped_ = witness.maxOverflowDropped_;
    report.witness_.maxStoreDropped_ = witness.maxStoreDropped_;
    report.witness_.overflowCap_ = witness.overflowCap_;
    const auto summarizeUploads = [](const IRRender::VoxelUploadBytes &uploads) {
        IRProfile::VoxelUploadSummary summary;
        summary.firstFrameBytes_ = uploads.firstFrame_;
        summary.laterMeanBytes_ = uploads.frames_ > 1 ? static_cast<double>(uploads.laterSum_) /
                                                            static_cast<double>(uploads.frames_ - 1)
                                                      : 0.0;
        summary.laterMaxBytes_ = uploads.laterMax_;
        summary.frames_ = uploads.frames_;
        return summary;
    };
    report.witness_.recordUploads_ = summarizeUploads(witness.recordUploads_);
    report.witness_.maskUploads_ = summarizeUploads(witness.maskUploads_);

    IRRender::renderRunWitness().closePoolFrame();
    const IRPrefab::Static::Stats residents = IRPrefab::Static::stats();
    report.staticResidents_.static_ = residents.static_;
    report.staticResidents_.settling_ = residents.settling_;
    report.staticResidents_.settled_ = residents.settled_;
    report.staticResidents_.promoted_ = residents.counters_.promoted_;
    report.staticResidents_.thawed_ = residents.counters_.thawed_;
    report.staticResidents_.resettled_ = residents.counters_.resettled_;
    report.staticResidents_.restarted_ = residents.counters_.restarted_;
    report.staticResidents_.held_ = residents.counters_.held_;
    report.staticResidents_.heldByGlobal_ = residents.counters_.heldByGlobal_;
    report.staticResidents_.refused_ = residents.counters_.refused_;
    report.staticResidents_.promotionMsMax_ = residents.counters_.promotionMsMax_;
    report.staticResidents_.drainMsMax_ = residents.counters_.drainMsMax_;
    report.staticResidents_.positionBytes_ = witness.positionBytes_;
    report.staticResidents_.maxFramePositionBytes_ = witness.maxFramePositionBytes_;
    report.staticResidents_.positionUploadFrames_ = witness.positionUploadFrames_;
    report.staticResidents_.cullSlots_ = witness.cullSlots_;
    report.staticResidents_.maxFrameCullSlots_ = witness.maxFrameCullSlots_;
    report.staticResidents_.cullRebuildFrames_ = witness.cullRebuildFrames_;
    report.staticResidents_.cullWholeCacheSlots_ = witness.cullWholeCacheSlots_;
    report.staticResidents_.cullWholeCacheFrames_ = witness.cullWholeCacheFrames_;
    report.staticResidents_.cullWriteNotifications_ = witness.cullWriteNotifications_;
    report.staticResidents_.cullWriteFrames_ = witness.cullWriteFrames_;
    report.staticResidents_.poolFrames_ = witness.poolFrames_;

    // Collect per-system timing, grouped by pipeline
    auto pipelineName = [](IRTime::Events e) -> const char * {
        switch (e) {
        case IRTime::Events::INPUT:
            return "INPUT";
        case IRTime::Events::UPDATE:
            return "UPDATE";
        case IRTime::Events::RENDER:
            return "RENDER";
        default:
            return "OTHER";
        }
    };

    const auto &pipelines = m_systemManager.getPipelines();
    for (auto &[event, systemList] : pipelines) {
        for (auto systemId : systemList) {
            // A classed system reports one row per class that dispatched.
            const IRSystem::CadenceClassId classCount =
                m_systemManager.isSystemCadenceClassed(systemId) ? IRSystem::kCadenceClassCount : 1;
            for (IRSystem::CadenceClassId cls = 0; cls < classCount; ++cls) {
                const auto &acc = m_systemManager.getTimingAccum(systemId, cls);
                if (acc.callCount_ == 0)
                    continue;
                IRProfile::SystemTimingEntry entry;
                entry.name_ = m_systemManager.getTimingRowName(systemId, cls);
                entry.pipeline_ = pipelineName(event);
                entry.totalNs_ = acc.totalNs_;
                entry.minNs_ = acc.minNs_;
                entry.maxNs_ = acc.maxNs_;
                entry.callCount_ = acc.callCount_;
                entry.totalEntityCount_ = acc.totalEntityCount_;
                entry.totalWalkedCount_ = acc.totalWalkedCount_;
                report.systemTimings_.push_back(std::move(entry));
            }
        }
    }

    auto &gpu = IRRender::gpuStageTiming();
    if (gpu.enabled_ && report.totalFrames_ > 0) {
        // Drain the per-stage accumulator filled by `gpu_stage_timing_observer`
        // each frame (indexed parallel to `gpuStageRegistry()`). This is a real
        // running sum / min / max across every sampled frame — not the old
        // last-frame-snapshot approximation, which reported Avg == Max on every
        // stage because `GpuStageTiming::*Ms_` only retains the latest sample
        // Stages with no resolved invocation (no writer, or readback never
        // ready) stay at windowSampleCount_ == 0 and are skipped by the report writer.
        const auto &accumulators = IRRender::gpuStageAccumulators();
        const auto &registry = IRRender::gpuStageRegistry();
        for (std::size_t i = 0; i < registry.size(); ++i) {
            const auto &acc = accumulators[i];
            IRProfile::GpuStageEntry stage;
            stage.name_ = std::string(registry[i].name_);
            stage.totalMs_ = static_cast<float>(acc.sumMs_);
            stage.minMs_ = acc.minMs_;
            stage.maxMs_ = acc.maxMs_;
            stage.sampleCount_ = acc.sampleCount_;
            stage.windowTotalMs_ = static_cast<float>(acc.window_.sumMs_);
            stage.windowMinMs_ = acc.window_.minMs_;
            stage.windowMaxMs_ = acc.window_.maxMs_;
            stage.windowSampleCount_ = acc.window_.sampleCount_;
            report.gpuStages_.push_back(std::move(stage));
        }
    }

    IRProfile::writeProfileReport(report, "save_files/profile_report.txt");
    IRE_LOG_INFO(
        "Profile report written to save_files/profile_report.txt ({} frames)",
        report.totalFrames_
    );
}

} // namespace IREngine
