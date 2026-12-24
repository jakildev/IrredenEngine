#ifndef IR_PREFAB_PRESENTATION_PROBE_H
#define IR_PREFAB_PRESENTATION_PROBE_H

#include <irreden/ir_command.hpp>
#include <irreden/ir_engine.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>

#include <irreden/common/identity.hpp>
#include <irreden/render/gui_canvas.hpp>
#include <irreden/render/gui_rect.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/perf_hud.hpp>
#include <irreden/render/settings_menu.hpp>

#include <memory>
#include <string>

namespace IRPrefab::Presentation::detail {

struct ProbeState {
    int frame_ = 0;
    int warmupFrames_ = 0;
    bool settingsExpected_ = true;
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

inline void fireButton(IRInput::KeyMouseButtons button) {
    for (const auto &row : IRCommand::getCommandManager().getCommandRegistrations()) {
        if (row.button == button && row.id != IRCommand::kInvalidCommandId) {
            IRCommand::fire(row.id);
            return;
        }
    }
}

inline IRSystem::SystemId createProbeSystem(int warmupFrames, bool settingsExpected) {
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
                "help.starts_hidden",
                !HelpOverlay::isVisible(),
                "visible=" + std::to_string(HelpOverlay::isVisible())
            );
            fireButton(IRInput::kKeyButtonF1);
            return;
        }
        if (step == 1) {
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
            fireButton(IRInput::kKeyButtonGraveAccent);
            return;
        }
        if (step == 2) {
            report(
                "help.backtick_closes_panel",
                !HelpOverlay::isVisible(),
                "visible=" + std::to_string(HelpOverlay::isVisible())
            );
            fireButton(IRInput::kKeyButtonF3);
            return;
        }
        if (step == 3) {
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
                fireButton(IRInput::kKeyButtonEscape);
            }
            return;
        }
        if (step == 6) {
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
            }
            IRWindow::closeWindow();
        }
    });
}

} // namespace IRPrefab::Presentation::detail

#endif /* IR_PREFAB_PRESENTATION_PROBE_H */
