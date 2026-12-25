#ifndef IR_PREFAB_PRESENTATION_H
#define IR_PREFAB_PRESENTATION_H

#include <irreden/ir_args.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>

#include <irreden/render/command_suite_presentation.hpp>
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/pipeline_suite_create.hpp>
#include <irreden/render/perf_hud.hpp>
#include <irreden/render/presentation_probe.hpp>
#include <irreden/render/settings_menu.hpp>
#include <irreden/render/text_scale_setting.hpp>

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

namespace detail {

inline void assertRegistered(IRSystem::SystemName name, const char *event) {
    IR_ASSERT(
        IRSystem::findSystem(name) != IRSystem::kNullSystemId,
        "Presentation with WidgetOwner::CREATION requires SystemName {} in the {} pipeline",
        static_cast<int>(name),
        event
    );
}

inline void assertCreationInputSystemsRegistered() {
    assertRegistered(IRSystem::HITBOX_MOUSE_TEST_GUI, "INPUT");
    for (const IRSystem::SystemName name : Widget::detail::selectedSystemNames(
             {IRComponents::WidgetKind::CHECKBOX,
              IRComponents::WidgetKind::DROPDOWN,
              IRComponents::WidgetKind::SLIDER,
              IRComponents::WidgetKind::BUTTON},
             Widget::detail::SuiteEvent::INPUT
         )) {
        assertRegistered(name, "INPUT");
    }
}

inline void assertCreationRenderSystemsRegistered() {
    for (const IRSystem::SystemName name : Widget::detail::selectedSystemNames(
             {IRComponents::WidgetKind::PANEL,
              IRComponents::WidgetKind::LABEL,
              IRComponents::WidgetKind::BUTTON,
              IRComponents::WidgetKind::CHECKBOX,
              IRComponents::WidgetKind::SLIDER,
              IRComponents::WidgetKind::DROPDOWN},
             Widget::detail::SuiteEvent::RENDER,
             false
         )) {
        assertRegistered(name, "RENDER");
    }
}

} // namespace detail

inline std::list<IRSystem::SystemId> inputSystems(const Options &options = {}) {
    if (!includesSettings(options)) {
        return {};
    }
    if (options.widgets_ == WidgetOwner::CREATION) {
        detail::assertCreationInputSystemsRegistered();
        return {IRSystem::System<IRSystem::SETTINGS_MENU>::create()};
    }
    return SettingsMenu::inputSystems();
}

inline std::list<IRSystem::SystemId> renderSystems(const Options &options = {}) {
    IR_ASSERT(
        IRSystem::findSystem(IRSystem::TEXT_TO_TRIXEL) != IRSystem::kNullSystemId,
        "Presentation::renderSystems requires TEXT_TO_TRIXEL to be registered first"
    );
    if (includesSettings(options) && !includesWidgetSystems(options)) {
        detail::assertCreationRenderSystemsRegistered();
    }
    std::list<IRSystem::SystemId> systems =
        Pipeline::detail::createSuite<Pipeline::kPresentation>({});
    if (includesWidgetSystems(options)) {
        systems.splice(systems.end(), SettingsMenu::renderSystems());
    }
    return systems;
}

inline void registerCommands(const Options &options = {}) {
    if (options.escape_ == EscapeKey::SETTINGS) {
        Text::registerTextScaleSetting();
    }
    if (options.escape_ != EscapeKey::UNBOUND) {
        IR_ASSERT(
            !IRCommand::isButtonBound(
                IRInput::KEY_MOUSE,
                IRInput::PRESSED,
                IRInput::kKeyButtonEscape
            ),
            "Presentation requires Escape to be unbound before registering SETTINGS or CLOSE"
        );
    }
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
    IRVideo::armDeterministicAutoCapture();
    renderPipeline.push_back(
        detail::createProbeSystem(warmupFrames, options.escape_ == EscapeKey::SETTINGS)
    );
}

} // namespace IRPrefab::Presentation

#endif /* IR_PREFAB_PRESENTATION_H */
