#ifndef IR_ENGINE_H
#define IR_ENGINE_H

#include <irreden/ir_args.hpp>
#include <irreden/utility/path_utils.hpp>
#include <irreden/video/auto_screenshot.hpp>
#include <irreden/world.hpp>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace IREngine {
using LuaBindingRegistration = std::function<void(IRScript::LuaScript &)>;

inline std::unique_ptr<World> g_world = nullptr;
inline std::vector<LuaBindingRegistration> g_luaBindingRegistrations;
inline std::filesystem::path g_scriptsDir;

inline World &getWorld() {
    IR_ASSERT(g_world != nullptr, "World not initalized");
    return *g_world;
}

inline void registerLuaBindings(const LuaBindingRegistration &registration) {
    g_luaBindingRegistrations.push_back(registration);
}

inline void clearLuaBindings() {
    g_luaBindingRegistrations.clear();
}

// Bare filenames (e.g. "config.lua") resolve from the per-creation
// scripts directory.  Paths that already contain a directory component
// (e.g. "data/configs/default.irconf") resolve directly from cwd.
inline std::string resolveScriptPath(const char *filename) {
    std::filesystem::path p(filename);
    if (!g_scriptsDir.empty() && !p.has_parent_path()) {
        return (g_scriptsDir / filename).string();
    }
    return filename;
}

namespace detail {

// Pre-init Lua config pass: reads `config = { ... }` fields from one
// resolved config file that must be applied *before* manager construction
// (today: `voxel_pool_edge` for `IRRender::VoxelPoolConfig::setSize`). init
// runs it on config.lua and then on the --config-preset file, so the preset's
// fields win. No-op for missing file / missing `config` table / missing
// field — each consumer keeps its built-in default. Defined in engine.cpp
// because the implementation pulls in sol2 + ir_render headers; keeping it
// out-of-line avoids transitively widening every includer of ir_engine.hpp.
//
// New init-affecting runtime params follow the same pattern: add a Lua
// field, extend this function to read it, document under
// `engine/world/CLAUDE.md` "Init-affecting runtime params".
void applyPreInitLuaConfig(const char *configFile);
void applyAutoRecordArgs();

// Fails the run before its first frame when --auto-screenshot or
// --auto-record was requested and no handler was declared for that verb
// (IRVideo::declareAutoCaptureHandler; the standard capture creators declare
// their own): one error line naming every unhandled flag, then g_world is
// reset and the process exits non-zero. Returns when every requested verb is
// handled. Out-of-line in engine.cpp so the logging and exit stay out of
// this header.
void exitIfAutoCaptureVerbUnhandled();

// The spawn-and-wait half of `IREngine.handOff`: posix_spawn + waitpid, or
// CreateProcessW + WaitForSingleObject on native Windows, with the GPU drained
// through the render device. Out-of-line in hand_off_process.cpp so platform
// headers stay out of this one.
std::unique_ptr<HandOffPlatform> makeProcessHandOffPlatform();

} // namespace detail

// The process-global engine argument parser, pre-loaded with the engine-common
// args (--auto-screenshot, --auto-record, --exit-after-frames,
// --config-preset, --worker-threads, --window-mode, --help/-h) by the
// IRArgs::Parser ctor. A launch target registers its own flags on this parser
// BEFORE calling init(argc, argv) — init parses it as its first action — then
// reads results back via args(). See engine/CLAUDE.md "CLI args go through
// IRArgs" for the no-custom-flags / custom-flags patterns. Inline so the
// function-local static is one shared instance across every translation unit.
inline IRArgs::Parser &args() {
    static IRArgs::Parser parser;
    return parser;
}

// Sets cwd to the executable's directory and resolves creation scripts
// from a sibling scripts/ directory. All relative engine paths
// (shaders/, data/) resolve from the exe directory.
//
// A `--config-preset` path (read back from args(); empty when the target
// never parsed argv) resolves from the exe directory like every other
// relative engine path. Its `config` table overlays config.lua's in
// WorldConfig, and the pre-init pass (voxel_pool_edge) reads config.lua and
// then the preset, so a committed preset can size the pool. Every reader of
// the preset opens the path as given (cwd is the exe dir by then); resolving
// it through the scripts dir here would size the pool from a different file
// than World and the creation read when the path is a bare filename.
//
// The engine-common WorldConfig overrides ride the same read-back and land
// last, so they resolve defaults < config.lua < preset < command line. A
// target that never parsed argv reads back absent sentinels — no override.
//
// `--window-mode` resolves the same way, with the IR_WINDOW_MODE env var as the
// rung between the config files and the flag (fleet launchers set the env so
// unattended demos never take the screen; engine/window/CLAUDE.md "Window
// modes"). An env spelling outside the accepted set is warned about and
// ignored rather than fatal: it is launcher plumbing, not the user's command
// line, and the parser already rejects a bad flag value with exit 2.
inline void init(const char *argv0, const char *configFileName = "config.lua") {
    detail::applyAutoRecordArgs();
    const std::string configPreset = args().configPreset();
    const int requestedWorkerThreads = args().workerThreads();
    const std::optional<int> workerThreadsOverride =
        requestedWorkerThreads == IRArgs::kWorkerThreadsUnset
            ? std::nullopt
            : std::optional<int>{requestedWorkerThreads};
    const std::string requestedWindowMode = args().windowMode();
    WorldConfigOverrides overrides;
    overrides.workerThreads_ = workerThreadsOverride;
    if (!requestedWindowMode.empty()) {
        overrides.windowMode_ = IRWindow::parseWindowMode(requestedWindowMode);
        if (!overrides.windowMode_.has_value()) {
            IRE_LOG_WARN(
                "Ignoring window mode '{}' (valid: normal | background | hidden | offscreen); "
                "keeping the configured window_mode",
                requestedWindowMode
            );
        }
    }
    const std::string requestedSubdivisionMode = args().subdivisionMode();
    if (!requestedSubdivisionMode.empty()) {
        overrides.subdivisionMode_ = IRRender::subdivisionModeFromString(requestedSubdivisionMode);
        IR_ASSERT(
            overrides.subdivisionMode_.has_value(),
            "IRArgs accepted an unknown --subdivision-mode value"
        );
    }
    const int requestedBaseSubdivisions = args().baseSubdivisions();
    if (requestedBaseSubdivisions != IRArgs::kBaseSubdivisionsUnset) {
        overrides.baseSubdivisions_ = requestedBaseSubdivisions;
    }
    auto exePath = std::filesystem::weakly_canonical(std::filesystem::path(argv0));
    auto exeDir = exePath.parent_path();
    std::filesystem::current_path(exeDir);
    g_scriptsDir = exeDir / "scripts";
    detail::applyPreInitLuaConfig(resolveScriptPath(configFileName).c_str());
    if (!configPreset.empty()) {
        detail::applyPreInitLuaConfig(configPreset.c_str());
    }
    try {
        g_world = std::make_unique<World>(
            resolveScriptPath(configFileName).c_str(),
            configPreset.c_str(),
            overrides
        );
    } catch (const std::exception &error) {
        IRE_LOG_ERROR("World initialization failed: {}", error.what());
        g_world.reset();
        std::exit(EXIT_FAILURE);
    }
    const int autoProfileFrames = args().autoProfileFrames();
    g_world->configureAutoProfileWindow(
        autoProfileFrames > 0 ? static_cast<std::uint32_t>(autoProfileFrames) : 0u
    );
    g_world->setHandOffPlatform(detail::makeProcessHandOffPlatform());
    // A capture run must never block on a modal panel, including one whose
    // capture system has not armed yet.
    g_world->setCaptureRunRequested(
        args().wasProvided("--auto-screenshot") || args().wasProvided("--auto-record") ||
        args().autoRecordRealTime()
    );
    g_world->setupLuaBindings(g_luaBindingRegistrations);
    if (const auto dumpPath = IRUtility::envValue("IR_LUA_API_DUMP"); dumpPath.has_value()) {
        try {
            g_world->writeLuaApiDump(*dumpPath);
            g_world.reset();
            std::exit(EXIT_SUCCESS);
        } catch (const std::exception &error) {
            IRE_LOG_ERROR("Lua API dump failed: {}", error.what());
            g_world.reset();
            std::exit(EXIT_FAILURE);
        }
    }
}

// Parses the engine-common args (plus any the target pre-registered on args())
// as its FIRST action — so --help and unknown-arg exit(2) resolve before the
// cwd change and World (window/GL/Metal) construction — then runs the same
// exe-dir setup as the argv0 overload. This is the entry point a no-custom-arg
// target uses: IREngine::init(argc, argv) gives it --help / --auto-screenshot
// / --auto-record / --exit-after-frames / --auto-profile / --config-preset /
// --worker-threads / --window-mode / --subdivision-mode / --base-subdivisions
// with no parser code.
inline void init(int argc, char **argv, const char *configFileName = "config.lua") {
    IR_ASSERT(argc > 0, "init(argc, argv) needs argv[0] for exe-dir resolution");
    args().parse(argc, argv);
    init(argc > 0 ? argv[0] : "", configFileName);
}

inline void
runScript(const char *scriptFileName, ScriptErrorPolicy errorPolicy = ScriptErrorPolicy::LOG) {
    getWorld().runScript(resolveScriptPath(scriptFileName).c_str(), errorPolicy);
}

inline void enableFrameTiming(bool enabled) {
    getWorld().enableFrameTiming(enabled);
}

inline void setProfileWorkload(std::string workload) {
    getWorld().setProfileWorkload(std::move(workload));
}

inline void holdAutoProfileWindow() {
    getWorld().holdAutoProfileWindow();
}

/// Restarts frame timing on the current frame. That frame has no input-latency
/// poll record; a RENDER-stage call also has no latency record.
inline void restartAutoProfileWindow() {
    getWorld().restartAutoProfileWindow();
}

namespace detail {
// The appenders are parameters so a test can observe the active branches:
// the IRVideo creators latch the process-lifetime auto-capture flag.
template <typename Pipeline, std::size_t N, typename AppendScreenshot, typename AppendRecord>
void appendCaptureSystems(
    Pipeline &pipeline,
    const IRArgs::Parser &parsed,
    const IRVideo::AutoScreenshotShot (&shots)[N],
    int settleFrames,
    AppendScreenshot &&appendScreenshot,
    AppendRecord &&appendRecord
) {
    appendScreenshot(pipeline, parsed.autoScreenshotWarmupFrames(), shots, settleFrames);
    appendRecord(pipeline, parsed.autoRecordFrames());
}
} // namespace detail

// Appends every capture system the engine-common args request to a RENDER
// pipeline that has not been registered yet: the `--auto-screenshot` cycler
// over `shots` and the `--auto-record` clip. Each is a no-op when its arg is
// absent. `--auto-profile` needs no system here: gameLoop() consumes it. A
// configurator that selects among shot tables, or a pipeline composed inside
// a Lua-bindings callback, keeps the IRVideo calls (engine/video/CLAUDE.md).
template <typename Pipeline, std::size_t N>
void appendCaptureSystems(
    Pipeline &pipeline, const IRVideo::AutoScreenshotShot (&shots)[N], int settleFrames = 3
) {
    detail::appendCaptureSystems(
        pipeline,
        args(),
        shots,
        settleFrames,
        [](Pipeline &target, int warmupFrames, const auto &table, int settle) {
            IRVideo::appendAutoScreenshotIfRequested(target, warmupFrames, table, settle);
        },
        [](Pipeline &target, int frames) { IRVideo::appendAutoRecordIfRequested(target, frames); }
    );
}

inline int entityCountOverride() {
    return getWorld().entityCountOverride();
}

// The C++ face of `IREngine.handOff` (engine/script/CLAUDE.md): blocks the main
// thread in a child run launched through ir-run and resumes when it exits.
inline HandOffResult handOff(const HandOffRequest &request) {
    return getWorld().handOff(request);
}

// The native open panel: one file, several files, or a folder, with a title,
// a starting directory and extension filters. Modal: blocks the main thread
// until the user answers, then returns the chosen absolute UTF-8 paths, or an
// empty list with the reason in `status_` (cancelled, refused in a capture or
// unattended run, unsupported host, failed). The Lua face is the opt-in
// `IRDialog.open` (`LuaScript::bindLuaFileDialog`), which also grants the
// picked paths to the confined Lua readers. docs/design/native-file-dialog.md.
inline IRWindow::FileDialogResult openFileDialog(const IRWindow::FileDialogRequest &request) {
    return getWorld().openFileDialog(request);
}

inline void setToolRoot(const std::filesystem::path &root) {
    getWorld().setToolRoot(root);
}

inline std::optional<std::filesystem::path> toolRoot() {
    return getWorld().toolRoot();
}

// The launcher's worktree switch: process state follows the selected root,
// the tool root (the base) never moves. No Lua binding calls it directly.
inline std::expected<void, std::string> selectToolRoot(std::string_view id) {
    return getWorld().selectToolRoot(id);
}

inline std::expected<ToolHandle, std::string> spawnTool(const ToolSpawnRequest &request) {
    return getWorld().spawnTool(request);
}

// Destroys the World when the loop exits, so every manager destructor runs
// while main() is still on the stack and the window/graphics driver are alive.
// Leaving it to process-exit static destruction is the hazard: a
// `glDelete*` from a member or observer dtor reaches an already-unloaded
// driver. Managers destruct in reverse member-declaration order either way.
//
// Engine access after gameLoop() returns is unsupported: getWorld() and every
// IR<Module>::get*Manager() accessor assert on the cleared global in debug.
//
// Lua handler references need no release hook here, and adding one would be
// redundant: the registry is a singleton component, so its
// sol::protected_functions ride an archetype column that World::end()'s
// destroyAllEntities() drops during gameLoop(), and World declares m_lua
// before the manager block so column teardown always unrefs
// against a live lua_State.
inline int gameLoop() {
    detail::exitIfAutoCaptureVerbUnhandled();
    const int requestedExitAfterFrames = args().exitAfterFrames();
    const bool exitAfterFramesProvided = args().wasProvided("--exit-after-frames");
    if (exitAfterFramesProvided && requestedExitAfterFrames < 1) {
        IRE_LOG_WARN(
            "Ignoring --exit-after-frames value {}; expected a positive render-frame count",
            requestedExitAfterFrames
        );
    }
    const std::uint32_t exitAfterRenderFrames =
        requestedExitAfterFrames > 0 ? static_cast<std::uint32_t>(requestedExitAfterFrames) : 0u;
    // A target that shadows --auto-profile owns its timing and its exit;
    // autoProfileFrames() reads 0 for it.
    const int autoProfileFrames = args().autoProfileFrames();
    if (args().wasProvided("--auto-profile") && !args().isShadowed("--auto-profile") &&
        autoProfileFrames < 1) {
        IRE_LOG_WARN(
            "Ignoring --auto-profile value {}; expected a positive render-frame count",
            autoProfileFrames
        );
    }
    if (autoProfileFrames > 0) {
        const auto profileFrames = static_cast<std::uint32_t>(autoProfileFrames);
        IRE_LOG_INFO("auto-profile: timing {} render frames, then exiting", profileFrames);
        enableFrameTiming(true);
    }
    const int exitStatus = getWorld().gameLoop(exitAfterRenderFrames);
    g_world.reset();
    return exitStatus;
}

} // namespace IREngine

#endif /* IR_ENGINE_H */
