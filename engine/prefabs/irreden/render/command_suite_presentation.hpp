#ifndef COMMAND_SUITE_PRESENTATION_H
#define COMMAND_SUITE_PRESENTATION_H

#include <irreden/common/command_suite_registry.hpp>

#include <irreden/input/commands/command_close_window.hpp>
#include <irreden/render/commands/command_toggle_help_overlay.hpp>
#include <irreden/render/commands/command_toggle_perf_hud.hpp>
#include <irreden/render/commands/command_toggle_settings_menu.hpp>
#include <irreden/render/text_scale_setting.hpp>

#include <algorithm>

namespace IRCommand {

inline void registerPresentationCommands(const BindingOverrides &overrides = {}) {
    registerBindings(kPresentationSuite, overrides);
    if (std::ranges::find(overrides.omit_, TOGGLE_SETTINGS_MENU) == overrides.omit_.end()) {
        IRPrefab::Text::registerTextScaleSetting();
    }
}

} // namespace IRCommand

#endif /* COMMAND_SUITE_PRESENTATION_H */
