#include <irreden/ir_profile.hpp>
#include <irreden/asset/key_value_store.hpp>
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
#include <irreden/render/run_profile.hpp>
#include <irreden/render/components/component_window_sized_gui.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_default.hpp>
#include <irreden/render/window_sized_gui.hpp>
#include <irreden/profile/profile_report.hpp>
#include <irreden/video/auto_screenshot.hpp>
#include <irreden/input/components/component_entity_event_handlers.hpp>
#include <irreden/audio/components/component_midi_lua_handlers.hpp>
#include <irreden/common/static_audit.hpp>
#include <irreden/common/static_residents.hpp>
#include <irreden/common/identity.hpp>

#include <irreden/world.hpp>
#include <irreden/world/live_resize_frame_hook.hpp>
#include <irreden/world/main_loop_frame.hpp>
#include <irreden/world/run_verdict_lua.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace IREngine {

// Persist logical client dimensions separately from the user's explicit
// Settings save. Maximizing should preserve the previous restored size.
struct World::WindowPlacement {
    static constexpr const char *kPath = "save_files/desktop_window.irkv";
    IRMath::ivec2 normal_{};
    bool maximized_ = false;

    void observe(GLFWwindow *window) {
        if (glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
            return;
        }
        maximized_ = glfwGetWindowAttrib(window, GLFW_MAXIMIZED) != 0;
        if (!maximized_) {
            IRWindow::getWindowSize(normal_);
        }
    }

    void install(GLFWwindow *window, WorldConfig &config) {
        const int widthFloor = config["desktop_min_width"].get_integer();
        const int heightFloor = config["desktop_min_height"].get_integer();
        const int minWidth =
            widthFloor > 0 ? widthFloor : config["init_window_width"].get_integer();
        const int minHeight =
            heightFloor > 0 ? heightFloor : config["init_window_height"].get_integer();
        glfwSetWindowSizeLimits(window, minWidth, minHeight, GLFW_DONT_CARE, GLFW_DONT_CARE);
        IRWindow::getWindowSize(normal_);
        const auto saved = IRAsset::loadKeyValueStore(kPath);
        if (saved.ok()) {
            int x, y, width, height;
            glfwGetMonitorWorkarea(glfwGetPrimaryMonitor(), &x, &y, &width, &height);
            int left, top, right, bottom;
            glfwGetWindowFrameSize(window, &left, &top, &right, &bottom);
            const auto extent = [&](const char *key, int minimum, int available) {
                const double value = saved.value_.getNumber(key, minimum);
                return value >= minimum && value <= 32768
                           ? IRMath::min(static_cast<int>(value), IRMath::max(minimum, available))
                           : minimum;
            };
            normal_ = {
                extent("width", minWidth, width - left - right),
                extent("height", minHeight, height - top - bottom)
            };
            IRWindow::setWindowSize(normal_);
            glfwSetWindowPos(
                window,
                x + (width - normal_.x) / 2,
                y + top + (height - top - bottom - normal_.y) / 2
            );
            if (saved.value_.getBool("maximized", false)) {
                glfwMaximizeWindow(window);
            }
        }
        observe(window);
    }

    void save(GLFWwindow *window) {
        observe(window);
        IRAsset::KeyValueStore store;
        store.set("width", static_cast<double>(normal_.x));
        store.set("height", static_cast<double>(normal_.y));
        store.set("maximized", maximized_);
        if (!IRAsset::saveKeyValueStore(kPath, store).ok()) {
            IRE_LOG_WARN("Could not save desktop window size");
        }
    }
};

namespace {
IRAudio::AudioManager openAudio(IRRender::detail::Startup &startup) {
    startup.phase(15, "Opening audio and MIDI devices");
    return IRAudio::AudioManager{};
}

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
constexpr std::array<std::pair<const char *, BufferWriteCounter>, 8> kBufferWriteCounters{{
    {"bufferPartialWriteAllocations", &IRRender::BufferWriteStats::partialWriteAllocations_},
    {"bufferPartialWriteAllocatedBytes", &IRRender::BufferWriteStats::partialWriteAllocatedBytes_},
    {"bufferStagedPatches", &IRRender::BufferWriteStats::stagedPatches_},
    {"bufferStagedBytes", &IRRender::BufferWriteStats::stagedBytes_},
    {"bufferStagedGpuCopies", &IRRender::BufferWriteStats::stagedGpuCopies_},
    {"bufferStagedIndexBytes", &IRRender::BufferWriteStats::stagedIndexBytes_},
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

// The `metal_overlap_test_lead_mode` config key. An unknown name logs and
// leaves the predictor choosing, so a mistyped preset arm is visible in the
// log rather than silently measuring the default.
IRRender::OverlapLeadOverride overlapLeadOverride(const std::string &name) {
    if (name == "short") {
        return IRRender::OverlapLeadOverride::SHORT;
    }
    if (name == "long") {
        return IRRender::OverlapLeadOverride::LONG;
    }
    if (!name.empty()) {
        IRE_LOG_ERROR("metal_overlap_test_lead_mode '{}' is not short, long or empty", name);
    }
    return IRRender::OverlapLeadOverride::PREDICTED;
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

std::unique_ptr<World::WindowPlacement> World::prepareWindow(bool showLoadingScreen) {
    std::unique_ptr<WindowPlacement> placement;
    auto *window = m_IRGLFWWindow.getRawWindow();
    if (showLoadingScreen && m_worldConfig["desktop_window"].get_boolean() &&
        !glfwGetWindowMonitor(window)) {
        placement = std::make_unique<WindowPlacement>();
        placement->install(window, m_worldConfig);
    }
    m_startup.open(showLoadingScreen);
    return placement;
}

World::World(
    const char *configFileName,
    const char *configPresetFile,
    const WorldConfigOverrides &overrides,
    const std::filesystem::path &creationManifestPath,
    std::string_view executableStem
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
          static_cast<IRWindow::WindowMode>(m_worldConfig["window_mode"].get_enum()),
          m_worldConfig.showLoadingScreen() ||
              (IRPlatform::kIsWindows && m_worldConfig["desktop_window"].get_boolean())
      }
    , m_windowPlacement{prepareWindow(m_worldConfig.showLoadingScreen())}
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
    , m_audioManager{openAudio(m_startup)}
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
    m_startup.trace("managers");
    m_startup.phase(18, "Configuring fonts and video");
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
    IRRender::device()->setOverlapStartWaitSpinOnly(
        m_worldConfig["metal_overlap_start_spin_only"].get_boolean()
    );
    IRRender::device()->setOverlapStartSleepSliceMs(
        m_worldConfig["metal_overlap_start_sleep_slice_ms"].get_number()
    );
    IRRender::device()->setOverlapLeadOverride(
        overlapLeadOverride(m_worldConfig["metal_overlap_test_lead_mode"].get_string())
    );
    m_renderer.setPresentedPickPreviousCompletedFault(
        m_worldConfig["presented_pick_previous_completed_test_fault"].get_boolean()
    );
    IRProfile::CPUProfiler::instance().setEnabled(m_worldConfig["profiling_enabled"].get_boolean());
    IRRender::gpuStageTiming().enabled_ = m_worldConfig["gpu_stage_timing"].get_boolean();
    IRRender::gpuStageTiming().legacyFinishTiming_ =
        m_worldConfig["gpu_stage_timing_legacy"].get_boolean();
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
    if (!creationManifestPath.empty()) {
        IRPrefab::Identity::load(creationManifestPath, executableStem);
        if (IRPrefab::Identity::loaded()) {
            IRWindow::setWindowTitle(IRPrefab::Identity::title());
        }
    }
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
    m_startup.trace("bindings");
    m_startup.phase(24, "Registering Lua bindings");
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
    m_startup.phase(30, "Preparing creation resources");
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
    bool paceFrames_;

    bool shouldUpdate() {
        return world_.m_timeManager.shouldUpdate();
    }
    void pollEvents() {
        IRRender::device()->prepareInput();
        auto &window = world_.m_IRGLFWWindow;
        const auto gui = IREntity::getComponentOptional<IRComponents::C_WindowSizedGui>(
            IRRender::getCanvas("gui")
        );
        const bool live = shouldDrawLiveResizeFrames(
            IRPlatform::kOperatingSystem,
            gui && (*gui)->liveResize_,
            world_.m_captureRunRequested,
            window.getWindowMode()
        );
        LiveResizeFrameHook hook(window, [this]() {
            auto *device = IRRender::device();
            device->prepareCpuFrame(paceFrames_);
            device->setLiveResizePresent(true);
            world_.render();
            device->setLiveResizePresent(false);
        });
        if (live) {
            hook.arm();
        }
        window.pollEvents();
        hook.disarm();
        if (hook.framesDrawn() > 0) {
            IRRender::device()->prepareCpuFrame(paceFrames_);
        }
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
    if (m_worldConfig.showLoadingScreen() && IRRender::detail::Startup::active()) {
        m_startup.phase(30, "Running " + std::filesystem::path(fileName).filename().string());
    }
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
        m_startup.finish();
        start();
        const bool failedBeforeFirstFrame = m_runVerdict.failed();
        auto *window = m_IRGLFWWindow.getRawWindow();
        const bool desktop = m_worldConfig["desktop_window"].get_boolean() &&
                             !failedBeforeFirstFrame && !m_captureRunRequested &&
                             !IRVideo::isAutoCaptureActive() && exitAfterRenderFrames == 0 &&
                             m_IRGLFWWindow.getWindowMode() == IRWindow::WindowMode::NORMAL &&
                             window && !glfwGetWindowMonitor(window);
        if (desktop) {
            const auto gui = IRRender::getCanvas("gui");
            const auto options =
                IREntity::getComponentOptional<IRComponents::C_WindowSizedGui>(gui);
            if (options) {
                (*options)->liveResize_ = true;
            } else {
                IREntity::setComponent(gui, IRComponents::C_WindowSizedGui{.liveResize_ = true});
            }
            if (!m_windowPlacement) {
                m_windowPlacement = std::make_unique<WindowPlacement>();
                m_windowPlacement->install(window, m_worldConfig);
            }
        }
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
            if (desktop) {
                m_windowPlacement->observe(window);
            }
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

            FrameStages stages{*this, paceFrames};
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
            if (const std::uint32_t startFrame = m_autoProfileWindow.beginFrame();
                startFrame != 0) {
                enableFrameTiming(true);
                IRE_LOG_INFO("auto-profile: window starting on render frame {}", startFrame);
            }
        }
        // Save only after the creation's close guard accepts shutdown.
        if (desktop && !m_handOffLeaseLost && !m_runVerdict.failed()) {
            m_windowPlacement->save(window);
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
    const auto previousSize = m_renderer.getGameResolution();
    const auto guiCanvas = IRRender::getCanvas("gui");
    const auto windowGui =
        IREntity::getComponentOptional<IRComponents::C_WindowSizedGui>(guiCanvas);
    const bool followViewport = windowGui.has_value();
    m_renderer.beginFrame(
        followViewport,
        IRPrefab::WindowSizedGui::resizeCanvasDrawLayers,
        windowGui && (*windowGui)->rectangularDisplay_
    );
    m_inputLatency.recordDrawableWait(IRRender::device()->drawableWaitSeconds());
    if (m_renderer.getGameResolution() != previousSize) {
        // A safe point for Lua to move or replace widgets, including during
        // native resize loops where no input or simulation tick intervenes.
        auto callback = m_lua.lua()["ir"]["render"]["onResize"];
        if (callback.valid()) {
            const auto size = IRPrefab::GuiCanvas::size();
            sol::protected_function resize = callback;
            auto result = resize(size.x, size.y);
            if (!result.valid()) {
                sol::error error = result;
                m_runVerdict.fail(std::string{"ir.render.onResize: "} + error.what());
                IRWindow::closeWindow();
            }
        }
    }
    m_renderer.renderFrame();
    IRPrefab::Static::drain();
    m_videoManager.render();
    m_renderer.presentFrame();
    if (frameId == 1) {
        m_startup.trace("present");
    }
    m_inputLatency.recordFrameOverlap(IRRender::device()->frameOverlapRecord());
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
        IRRender::resetRunProfile();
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
    m_autoProfileWindow.requestRestart();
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
    if (report.deviceCountersSupported_) {
        report.frameStagedBytes_.reserve(m_frameBufferWrites.size());
        for (const IRRender::BufferWriteStats &frame : m_frameBufferWrites) {
            report.frameStagedBytes_.push_back(frame.stagedBytes_);
        }
    }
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
    takeFrameCompletions();
    report.inputLatency_ = m_inputLatency.takeSummary(IRRender::device()->frameEndEvent());
    report.inputLatency_.stalePickInputTicks_ = m_renderer.staleMouseTrixelPickInputTicks();
    report.inputLatency_.presentedSubmissions_ = IRRender::device()->profiledSubmissions();
    report.inputLatency_.midFrameGpuDrains_ = IRRender::device()->deviceStats().midFrameDrains_;
    report.inputLatency_.pickAgeMs_ = m_renderer.pickAgeAtDispatchMs();
    IRRender::appendRunProfile(report);
    IRProfile::appendCpuScopePhases(report, IRProfile::cpuFrameHistogram());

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

    for (const IRTime::Events event :
         {IRTime::Events::INPUT, IRTime::Events::UPDATE, IRTime::Events::RENDER}) {
        for (const auto &group : m_systemManager.getPipelineGroups(event)) {
            for (const IRSystem::SystemId systemId : group) {
                // A classed system reports one row per class that dispatched.
                const IRSystem::CadenceClassId classCount =
                    m_systemManager.isSystemCadenceClassed(systemId) ? IRSystem::kCadenceClassCount
                                                                     : 1;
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
    }

    IRProfile::writeProfileReport(report, "save_files/profile_report.txt");
    IRE_LOG_INFO(
        "Profile report written to save_files/profile_report.txt ({} frames)",
        report.totalFrames_
    );
}

} // namespace IREngine
