#ifndef IR_PREFAB_PRESENTATION_H
#define IR_PREFAB_PRESENTATION_H

#include <irreden/ir_engine.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>

#include <irreden/common/command_suite_presentation.hpp>
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/perf_hud.hpp>
#include <irreden/render/presentation_probe.hpp>
#include <irreden/render/settings_menu.hpp>

#include <list>

namespace IRPrefab::Presentation {

enum class WidgetOwner { SUITE, CREATION };
enum class EscapeKey { SETTINGS, CLOSE, UNBOUND };

struct Options {
    EscapeKey escape_ = EscapeKey::SETTINGS;
    WidgetOwner widgets_ = WidgetOwner::SUITE;
};

constexpr bool includesSettings(const Options &options) {
    return options.escape_ == EscapeKey::SETTINGS;
}

constexpr bool includesWidgetSystems(const Options &options) {
    return includesSettings(options) && options.widgets_ == WidgetOwner::SUITE;
}

inline std::list<IRSystem::SystemId> inputSystems(const Options &options = {}) {
    if (!includesSettings(options)) {
        return {};
    }
    if (options.widgets_ == WidgetOwner::CREATION) {
        return {IRSystem::System<IRSystem::SETTINGS_MENU>::create()};
    }
    return SettingsMenu::inputSystems();
}

inline std::list<IRSystem::SystemId> renderSystems(const Options &options = {}) {
    IR_ASSERT(
        IRSystem::findSystem(IRSystem::TEXT_TO_TRIXEL) != IRSystem::kNullSystemId,
        "Presentation::renderSystems requires TEXT_TO_TRIXEL to be registered first"
    );
    std::list<IRSystem::SystemId> systems{
        IRSystem::System<IRSystem::PERF_HUD>::create(),
        IRSystem::System<IRSystem::HELP_OVERLAY>::create(),
    };
    if (includesWidgetSystems(options)) {
        systems.splice(systems.end(), SettingsMenu::renderSystems());
    }
    return systems;
}

inline void registerCommands(const Options &options = {}) {
    IRCommand::BindingOverrides overrides;
    if (options.escape_ == EscapeKey::CLOSE) {
        overrides.omit_ = {IRCommand::TOGGLE_SETTINGS_MENU};
        IRCommand::registerPresentationCommands(overrides);
        IRCommand::createCommand<IRCommand::CLOSE_WINDOW>(
            IRInput::KEY_MOUSE,
            IRInput::PRESSED,
            IRInput::kKeyButtonEscape
        );
        return;
    }
    if (options.escape_ == EscapeKey::UNBOUND) {
        overrides.omit_ = {IRCommand::TOGGLE_SETTINGS_MENU};
    }
    IRCommand::registerPresentationCommands(overrides);
}

inline bool chromeVisible() {
    return !IREngine::args().isScriptedRun();
}

inline void applyDefaultView(const IRVideo::AutoScreenshotShot &shot) {
    IRRender::setCameraZoom(shot.zoom_);
    IRRender::setCameraPosition2DIso(shot.cameraIso_);
    IRRender::setCameraVisualYaw(IRMath::degrees(shot.yawRadians_));
}

template <typename Pipeline>
void appendProbeIfRequested(Pipeline &renderPipeline, const Options &options = {}) {
    const int warmupFrames = IREngine::args().helpProbeWarmupFrames();
    if (warmupFrames <= 0) {
        return;
    }
    IRVideo::declareAutoCaptureHandler(IRVideo::AutoCaptureVerb::SCREENSHOT);
    renderPipeline.push_back(
        detail::createProbeSystem(warmupFrames, options.escape_ == EscapeKey::SETTINGS)
    );
}

} // namespace IRPrefab::Presentation

#endif /* IR_PREFAB_PRESENTATION_H */
