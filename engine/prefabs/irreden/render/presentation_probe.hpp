#ifndef IR_PREFAB_PRESENTATION_PROBE_H
#define IR_PREFAB_PRESENTATION_PROBE_H

#include <irreden/ir_command.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/common/identity.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/input/components/component_hitbox_2d_gui.hpp>
#include <irreden/render/gui_canvas.hpp>
#include <irreden/render/gui_rect.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/perf_hud.hpp>
#include <irreden/render/settings_menu.hpp>
#include <irreden/render/text_scale_setting.hpp>

#include <memory>
#include <optional>
#include <string>

namespace IRPrefab::Presentation::detail {

enum class HoverSubject { NONE, ENTITY, SCENE_DEFAULT, SETTINGS_ROW };

struct ProbeState {
    int frame_ = 0;
    int warmupFrames_ = 0;
    bool settingsExpected_ = true;
    std::string expectedHoverText_;
    // Unset until chosen; null when nothing can be hovered.
    std::optional<IREntity::EntityId> hoverTarget_;
    bool hoverTargetNamed_ = false;
    HoverSubject hoverSubject_ = HoverSubject::NONE;
    // Whether the strip's sentence must come from requiredSource_. A null
    // requiredSource_ then matches nothing: the idle line has no source either.
    bool sourceRequired_ = false;
    IREntity::EntityId requiredSource_ = IREntity::kNullEntity;
    // Settings row that stands in when nothing else can be hovered, else -1.
    int hoverRow_ = -1;
};

struct ProbeAssertionContext {
    bool pass_ = false;
    const std::string *actual_ = nullptr;
};

inline bool probePredicate(const void *rawContext, std::string &actual) {
    const auto &context = *static_cast<const ProbeAssertionContext *>(rawContext);
    actual = *context.actual_;
    return context.pass_;
}

inline void report(const char *name, bool pass, const std::string &actual) {
    const ProbeAssertionContext context{pass, &actual};
    const GuiTest::Assertion assertion = GuiTest::predicate(probePredicate, &context, name);
    const GuiTest::LatchState latch;
    GuiTest::evaluate(latch, 0, "help_probe", &assertion, 1);
}

// The probe's only intentional exit. scripts/gui-verify.py fails a --help-probe
// run that never logs this line, however many assertions passed before it ended.
inline void finishProbe() {
    IR_LOG_INFO("HELP-PROBE-COMPLETE");
    IRWindow::closeWindow();
}

inline bool rectInsideCanvas(const GuiRect &rect) {
    return contains({IRMath::ivec2(0), GuiCanvas::size()}, rect);
}

inline bool everySettingsRowDescribed(const std::vector<IRComponents::SettingEntry> &settings) {
    if (settings.empty()) {
        return false;
    }
    for (const IRComponents::SettingEntry &setting : settings) {
        if (setting.description_.empty()) {
            return false;
        }
    }
    return true;
}

inline void pressAndRelease(IRInput::KeyMouseButtons button) {
    IRInput::injectButton(button, IRInput::PRESSED);
    IRInput::injectButton(button, IRInput::RELEASED);
}

inline bool idleLineHasHelpKey(std::string_view idle) {
    const std::string helpName = IRCommand::commandNameToString(IRCommand::TOGGLE_HELP_OVERLAY);
    for (const auto &registration : IRCommand::getCommandManager().getCommandRegistrations()) {
        if (registration.name != helpName) {
            continue;
        }
        const std::string expected = std::string{Identity::title()} +
                                     std::string{HoverHelp::kIdleSeparator} +
                                     IRCommand::keyButtonToString(registration.button) + " help";
        return idle.rfind(expected, 0) == 0;
    }
    return false;
}

// Whether the help strip reads `entity` when the pointer is over it.
inline bool stripReadsTarget(IREntity::EntityId entity) {
    const auto widget = IREntity::getComponentOptional<IRComponents::C_Widget>(entity);
    if (!widget) {
        return true;
    }
    const auto hitbox = IREntity::getComponentOptional<IRComponents::C_HitBox2DGui>(entity);
    return hitbox && IRSystem::System<IRSystem::HOVER_HELP>::readable(**hitbox, **widget);
}

// The named probe target, unfiltered so that a wrong choice fails, else the
// first entity with help that the strip reads. Call before the help panel
// opens: an editor hides its widgets while the panel is up.
inline IREntity::EntityId chooseHoverTarget() {
    IREntity::EntityId target = HoverHelp::probeTarget();
    if (target != IREntity::kNullEntity) {
        return target;
    }
    IREntity::forEachComponent<IRComponents::C_HoverHelp>(
        [&target](IREntity::EntityId &entity, IRComponents::C_HoverHelp &) {
            if (target == IREntity::kNullEntity && stripReadsTarget(entity)) {
                target = entity;
            }
        }
    );
    return target;
}

inline void selectHoverTarget(ProbeState &state) {
    state.hoverTargetNamed_ = HoverHelp::probeTarget() != IREntity::kNullEntity;
    state.hoverTarget_ = chooseHoverTarget();
}

// GUI-canvas point to aim at for a widget; empty for a scene entity, which
// is aimed through its world transform.
inline std::optional<IRMath::vec2> widgetAimPoint(IREntity::EntityId entity) {
    if (!IREntity::getComponentOptional<IRComponents::C_Widget>(entity) ||
        !IREntity::getComponentOptional<IRComponents::C_GuiPosition>(entity)) {
        return std::nullopt;
    }
    return SettingsMenu::detail::widgetCenterGui(entity);
}

// Index of the first settings row the creation itself described, else -1. The
// engine registers the text-scale row for every creation, so it never counts.
inline int firstCreationDescribedRow(const std::vector<IRComponents::SettingEntry> &settings) {
    for (std::size_t i = 0; i < settings.size(); ++i) {
        if (!settings[i].description_.empty() && settings[i].name_ != Text::kTextScaleSettingName) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// Picks what the probe hovers and the sentence it expects. Only a creation that
// named no target falls back: a named one that cannot be read leaves no
// expected sentence, so the hover check fails.
inline void resolveHoverSubject(ProbeState &state) {
    const IREntity::EntityId target = state.hoverTarget_.value_or(IREntity::kNullEntity);
    if (target != IREntity::kNullEntity && IREntity::entityExists(target)) {
        const auto help = IREntity::getComponentOptional<IRComponents::C_HoverHelp>(target);
        if (help && IREntity::getComponentOptional<IRComponents::C_WorldTransform>(target)) {
            state.hoverSubject_ = HoverSubject::ENTITY;
            state.expectedHoverText_ = HoverHelp::text((*help)->textId_);
            state.sourceRequired_ = state.hoverTargetNamed_;
            state.requiredSource_ = target;
            return;
        }
    }
    if (state.hoverTargetNamed_) {
        return;
    }
    if (!HoverHelp::state().sceneDefault_.empty()) {
        state.hoverSubject_ = HoverSubject::SCENE_DEFAULT;
        state.expectedHoverText_ = HoverHelp::state().sceneDefault_;
        return;
    }
    if (!state.settingsExpected_) {
        return;
    }
    const auto &settings = Settings::registry().settings_;
    state.hoverRow_ = firstCreationDescribedRow(settings);
    if (state.hoverRow_ >= 0) {
        state.hoverSubject_ = HoverSubject::SETTINGS_ROW;
        // The row's widget exists only while the menu is open.
        state.sourceRequired_ = true;
        state.expectedHoverText_ = settings[static_cast<std::size_t>(state.hoverRow_)].description_;
    }
}

// Resolves the subject and moves the pointer to it; false when the pointer did
// not move. A settings row is hovered later, once the menu is open.
inline bool aimHoverProbe(ProbeState &state) {
    if (!state.hoverTarget_) {
        selectHoverTarget(state);
    }
    resolveHoverSubject(state);
    if (state.hoverSubject_ == HoverSubject::ENTITY) {
        const std::optional<IRMath::vec2> widgetPoint = widgetAimPoint(*state.hoverTarget_);
        IRInput::injectMouseMove(
            widgetPoint
                ? IRRender::guiTrixelToScreenPx(*widgetPoint)
                : IRRender::worldPos3DToMouseScreenPx(
                      IREntity::getComponent<IRComponents::C_WorldTransform>(*state.hoverTarget_)
                          .translation_
                  )
        );
        return true;
    }
    if (state.hoverSubject_ == HoverSubject::SCENE_DEFAULT) {
        int width = 0;
        int height = 0;
        IRWindow::getWindow().getWindowSize(width, height);
        IRInput::injectMouseMove(IRMath::ivec2(width / 2, height / 2));
        return true;
    }
    return false;
}

inline bool requiredSourceMatches(const ProbeState &state) {
    return !state.sourceRequired_ || (state.requiredSource_ != IREntity::kNullEntity &&
                                      HoverHelp::currentSource() == state.requiredSource_);
}

// Whether the strip reads the expected sentence, and reads it from the required
// entity: another entity can carry the same sentence.
inline bool hoverShowsHelp(const ProbeState &state) {
    return !state.expectedHoverText_.empty() &&
           HoverHelp::currentText() == state.expectedHoverText_ && requiredSourceMatches(state);
}

inline void reportHoverShowsHelp(const ProbeState &state) {
    std::string actual{HoverHelp::currentText()};
    if (!requiredSourceMatches(state)) {
        actual += " (source=" + std::to_string(HoverHelp::currentSource()) +
                  ", expected=" + std::to_string(state.requiredSource_) + ")";
    }
    report("strip.hover_shows_help", hoverShowsHelp(state), actual);
}

inline IRSystem::SystemId createProbeSystem(int warmupFrames, bool settingsExpected) {
    IRInput::beginSyntheticInput();
    auto state = std::make_shared<ProbeState>();
    state->warmupFrames_ = warmupFrames;
    state->settingsExpected_ = settingsExpected;
    return IRSystem::createFrameSystem("PresentationProbe", [state]() {
        if (state->frame_++ < state->warmupFrames_) {
            return;
        }
        const int step = state->frame_ - state->warmupFrames_ - 1;
        if (step == 0) {
            report(
                "strip.starts_hidden",
                HoverHelp::stripRect() == IRMath::ivec4(0),
                std::string{HoverHelp::currentText()}
            );
            HoverHelp::showStrip(true);
            selectHoverTarget(*state);
            report(
                "help.starts_hidden",
                !HelpOverlay::isVisible(),
                "visible=" + std::to_string(HelpOverlay::isVisible())
            );
            pressAndRelease(IRInput::kKeyButtonF1);
            return;
        }
        if (step == 1) {
            const std::string idle{HoverHelp::currentText()};
            report("strip.idle_is_title", idleLineHasHelpKey(idle), idle);
            aimHoverProbe(*state);
            return;
        }
        if (step == 2) {
            const std::string text = HelpOverlay::builtText();
            const auto &identity = Identity::state();
            bool allCommandsListed = true;
            bool named = true;
            for (const auto &row : IRCommand::getCommandManager().getCommandRegistrations()) {
                allCommandsListed = allCommandsListed && text.find(row.name) != std::string::npos;
                named = named && !row.name.empty();
            }
            bool sourcesListed = !identity.sources_.empty();
            for (const auto &source : identity.sources_) {
                sourcesListed = sourcesListed && text.find(source.path_) != std::string::npos;
            }
            const std::string about = HelpOverlay::aboutText();
            report(
                "help.f1_opens_panel",
                HelpOverlay::isVisible() && HelpOverlay::lastGlyphCommandCount() > 0,
                "glyphs=" + std::to_string(HelpOverlay::lastGlyphCommandCount())
            );
            report(
                "help.about_matches_manifest",
                identity.loaded_ && about.find(identity.title_) != std::string::npos &&
                    about.find(identity.description_) != std::string::npos,
                about
            );
            report(
                "help.every_command_has_row",
                allCommandsListed,
                "registrations=" +
                    std::to_string(IRCommand::getCommandManager().getCommandRegistrations().size())
            );
            report(
                "help.code_lists_sources",
                sourcesListed,
                "sources=" + std::to_string(identity.sources_.size())
            );
            report("help.no_unnamed_bindings", named, "named=" + std::to_string(named));
            report(
                "help.panel_inside_canvas",
                rectInsideCanvas(HelpOverlay::panelRect()),
                "canvas=" + std::to_string(GuiCanvas::size().x) + "x" +
                    std::to_string(GuiCanvas::size().y)
            );
            pressAndRelease(IRInput::kKeyButtonGraveAccent);
            return;
        }
        if (step == 4) {
            report(
                "help.backtick_closes_panel",
                !HelpOverlay::isVisible(),
                "visible=" + std::to_string(HelpOverlay::isVisible())
            );
            if (state->hoverRow_ < 0) {
                reportHoverShowsHelp(*state);
            }
            pressAndRelease(IRInput::kKeyButtonF3);
            return;
        }
        if (step == 6) {
            report(
                "perf.f3_toggles_hud",
                PerfHud::isVisible() && PerfHud::lastGlyphCommandCount() > 0,
                "glyphs=" + std::to_string(PerfHud::lastGlyphCommandCount())
            );
            report(
                "perf.hud_inside_canvas",
                rectInsideCanvas(PerfHud::panelRect()),
                PerfHud::builtText()
            );
            if (state->settingsExpected_) {
                pressAndRelease(IRInput::kKeyButtonEscape);
            }
            return;
        }
        if (step == 9) {
            if (state->settingsExpected_) {
                report(
                    "settings.escape_opens_menu",
                    SettingsMenu::isOpen() && !isEmpty(SettingsMenu::panelRect()),
                    "rows=" + std::to_string(SettingsMenu::liveRowCount())
                );
                report(
                    "settings.quit_button_present",
                    SettingsMenu::quitButton() != IREntity::kNullEntity,
                    "quit=" + std::to_string(SettingsMenu::quitButton())
                );
                IRInput::injectMouseMove(SettingsMenu::rowWidgetScreenPx(0));
            }
            return;
        }
        if (step == 10) {
            if (state->settingsExpected_) {
                const auto &settings = Settings::registry().settings_;
                report(
                    "settings.every_row_described",
                    everySettingsRowDescribed(settings),
                    "rows=" + std::to_string(settings.size())
                );
                report(
                    "settings.row_help_in_strip",
                    !settings.empty() && HoverHelp::currentText() == settings.front().description_,
                    std::string{HoverHelp::currentText()}
                );
            }
            if (state->hoverRow_ < 0) {
                finishProbe();
            } else {
                state->requiredSource_ = SettingsMenu::rowWidget(state->hoverRow_);
                IRInput::injectMouseMove(SettingsMenu::rowWidgetScreenPx(state->hoverRow_));
            }
            return;
        }
        if (step == 11 && state->hoverRow_ >= 0) {
            reportHoverShowsHelp(*state);
            finishProbe();
        }
    });
}

} // namespace IRPrefab::Presentation::detail

#endif /* IR_PREFAB_PRESENTATION_PROBE_H */
