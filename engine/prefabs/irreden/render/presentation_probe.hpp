#ifndef IR_PREFAB_PRESENTATION_PROBE_H
#define IR_PREFAB_PRESENTATION_PROBE_H

#include <irreden/ir_command.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/common/identity.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/render/gui_canvas.hpp>
#include <irreden/render/gui_rect.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/perf_hud.hpp>
#include <irreden/render/settings_menu.hpp>

#include <memory>
#include <string>

namespace IRPrefab::Presentation::detail {

struct ProbeState {
    int frame_ = 0;
    int warmupFrames_ = 0;
    bool settingsExpected_ = true;
    std::string expectedHoverText_;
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
        const std::string expected = std::string{Identity::title()} + " · " +
                                     IRCommand::keyButtonToString(registration.button) + " help";
        return idle.rfind(expected, 0) == 0;
    }
    return false;
}

inline bool aimHoverProbe(ProbeState &state) {
    IREntity::EntityId target = HoverHelp::probeTarget();
    if (target == IREntity::kNullEntity) {
        IREntity::forEachComponent<IRComponents::C_HoverHelp>(
            [&target](IREntity::EntityId &entity, IRComponents::C_HoverHelp &) {
                if (target == IREntity::kNullEntity) {
                    target = entity;
                }
            }
        );
    }
    if (target != IREntity::kNullEntity) {
        const auto help = IREntity::getComponentOptional<IRComponents::C_HoverHelp>(target);
        const auto transform =
            IREntity::getComponentOptional<IRComponents::C_WorldTransform>(target);
        if (help && transform) {
            state.expectedHoverText_ = HoverHelp::text((*help)->textId_);
            IRInput::injectMouseMove(
                IRRender::worldPos3DToMouseScreenPx((*transform)->translation_)
            );
            return true;
        }
    }
    if (!HoverHelp::state().sceneDefault_.empty()) {
        int width = 0;
        int height = 0;
        IRWindow::getWindow().getWindowSize(width, height);
        state.expectedHoverText_ = HoverHelp::state().sceneDefault_;
        IRInput::injectMouseMove(IRMath::ivec2(width / 2, height / 2));
        return true;
    }
    return false;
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
            report(
                "strip.hover_shows_help",
                !state->expectedHoverText_.empty() &&
                    HoverHelp::currentText() == state->expectedHoverText_,
                std::string{HoverHelp::currentText()}
            );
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
            IRWindow::closeWindow();
        }
    });
}

} // namespace IRPrefab::Presentation::detail

#endif /* IR_PREFAB_PRESENTATION_PROBE_H */
