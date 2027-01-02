#include <irreden/ir_engine.hpp>

#include <irreden/ir_render.hpp>
#include <irreden/ir_script.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>
#include <irreden/render/voxel_pool_config.hpp>

#include <cstdlib>

namespace IREngine::detail {

void applyAutoRecordArgs() {
    if (args().autoRecordRealTime()) {
        IRVideo::requestAutoRecordRealTime();
    }
}

void applyPreInitLuaConfig(const char *configFile) {
    IRScript::LuaScript script{configFile};
    sol::table config = script.getTable("config");
    if (!config.valid()) {
        return;
    }

    sol::object edge = config["voxel_pool_edge"];
    if (edge.valid() && edge.is<int>()) {
        const int parsed = edge.as<int>();
        if (parsed > 0) {
            IRRender::VoxelPoolConfig::setSize(parsed);
            IRE_LOG_INFO("voxel_pool_edge from {}: {}", configFile, parsed);
            if (parsed > IRRender::VoxelPoolConfig::kMaxEdge) {
                IRE_LOG_WARN(
                    "config.voxel_pool_edge {} exceeds the maximum {}; clamped",
                    parsed,
                    IRRender::VoxelPoolConfig::kMaxEdge
                );
            }
        } else {
            IRE_LOG_WARN(
                "config.voxel_pool_edge must be a positive integer; got {} (using default {})",
                parsed,
                IRRender::VoxelPoolConfig::kDefaultEdge
            );
        }
    }
}

bool attendedRun(const IRArgs::Parser &parser, IRWindow::WindowMode mode, bool captureActive) {
    return mode == IRWindow::WindowMode::NORMAL && !parser.isScriptedRun() &&
           parser.exitAfterFrames() <= 0 && !captureActive;
}

void exitIfStartupFailed() {
    const auto &reason = getWorld().failureReason();
    if (reason.empty()) {
        return;
    }
    if (attendedRun(
            args(),
            IRWindow::getWindow().getWindowMode(),
            IRVideo::isAutoCaptureActive()
        )) {
        IRRender::detail::Startup::active()->showFailure(reason);
    }
    // Creations can discard the loop status or return their own launcher code.
    getWorld().gameLoop();
    g_world.reset();
    std::exit(EXIT_FAILURE);
}

void exitIfAutoCaptureVerbUnhandled() {
    if (args().getFlag("--help-probe") && !args().wasProvided("--auto-screenshot")) {
        IRE_LOG_ERROR("--help-probe requires --auto-screenshot [warmup frames]");
        g_world.reset();
        std::exit(EXIT_FAILURE);
    }
    const IRVideo::AutoCaptureVerbs requested{
        args().wasProvided("--auto-screenshot"),
        args().wasProvided("--auto-record")
    };
    const IRVideo::AutoCaptureVerbs unhandled =
        IRVideo::unhandledAutoCaptureVerbs(requested, IRVideo::declaredAutoCaptureHandlers());
    if (!unhandled.any()) {
        return;
    }
    if (args().getFlag("--help-probe") && unhandled.screenshot_) {
        IRE_LOG_ERROR(
            "--help-probe was requested but no presentation probe was appended; call "
            "IRPrefab::Presentation::appendProbeIfRequested before registerPipeline."
        );
        g_world.reset();
        std::exit(EXIT_FAILURE);
    }
    IRE_LOG_ERROR(
        "No capture handler registered for {}: this run could never capture or exit, so "
        "it fails before the first frame. Wire capture with "
        "IREngine::appendCaptureSystems before registerPipeline (see "
        "engine/video/CLAUDE.md).",
        IRVideo::autoCaptureFlagList(unhandled)
    );
    // An unhandled verb would render until a watchdog killed it, holding the
    // launcher's gpu lock throughout. Exit here, not through gameLoop()'s
    // return: almost every main() ignores that status. The world is reset
    // first so manager teardown runs while the graphics driver is loaded.
    g_world.reset();
    std::exit(EXIT_FAILURE);
}

} // namespace IREngine::detail
