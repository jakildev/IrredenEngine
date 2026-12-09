#include <irreden/ir_command.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_window.hpp>

// Prefab dispatch instantiates `Command<NAME>::create()` for each entry in
// `PrefabCommands`. Keeping every specialization include in this translation
// unit avoids spreading the prefab catalog into registration and Lua users.
#include <irreden/input/commands/command_close_window.hpp>
#include <irreden/render/commands/command_background_zoom_in.hpp>
#include <irreden/render/commands/command_background_zoom_out.hpp>
#include <irreden/render/commands/command_gui_zoom.hpp>
#include <irreden/render/commands/command_move_camera.hpp>
#include <irreden/render/commands/command_toggle_help_overlay.hpp>
#include <irreden/render/commands/command_toggle_perf_hud.hpp>
#include <irreden/render/commands/command_toggle_settings_menu.hpp>
// command_set_trixel_color.hpp is WIP and includes non-existent ir_ecs.hpp;
// SET_TRIXEL_COLOR is deliberately absent from PrefabCommands.
#include <irreden/render/commands/command_toggle_culling_freeze.hpp>
#include <irreden/render/commands/command_toggle_culling_minimap.hpp>
#include <irreden/render/commands/command_zoom_in.hpp>
#include <irreden/render/commands/command_zoom_out.hpp>
#include <irreden/update/commands/command_toggle_periodic_idle_pause.hpp>
#include <irreden/video/commands/command_take_screenshot.hpp>
#include <irreden/video/commands/command_take_screenshot_canvas.hpp>
#include <irreden/video/commands/command_toggle_recording.hpp>
#include <irreden/voxel/commands/command_randomize_voxels.hpp>
#include <irreden/voxel/commands/command_spawn_particle_mouse_position.hpp>

#include <algorithm>

namespace IRCommand {

namespace {

template <CommandNames... commands>
CommandId bindPrefabCommandFromList(
    CommandList<commands...>,
    CommandNames name,
    IRInput::InputTypes inputType,
    IRInput::ButtonStatuses triggerStatus,
    int button,
    IRInput::KeyModifierMask requiredModifiers,
    IRInput::KeyModifierMask blockedModifiers
) {
    CommandId id = kInvalidCommandId;
    const bool matched =
        ((name == commands ? (id = createCommand<commands>(
                                  inputType,
                                  triggerStatus,
                                  button,
                                  requiredModifiers,
                                  blockedModifiers
                              ),
                              true)
                           : false) ||
         ...);
    return matched ? id : kInvalidCommandId;
}

template <CommandNames... commands>
bool fireByNameFromList(CommandList<commands...>, CommandNames name) {
    return ((name == commands ? (Command<commands>::create()(), true) : false) || ...);
}

} // namespace

CommandManager *g_commandManager = nullptr;
CommandManager &getCommandManager() {
    IR_ASSERT(g_commandManager != nullptr, "CommandManager not initialized");
    return *g_commandManager;
}

void fire(CommandId id) {
    getCommandManager().fireUserCommand(id);
}

void registerBindings(std::span<const DefaultBinding> bindings, const BindingOverrides &overrides) {
    for (const DefaultBinding &binding : bindings) {
        if (std::ranges::find(overrides.omit_, binding.command_) != overrides.omit_.end()) {
            continue;
        }
        // First matching pair wins, so a remap list never chains one
        // substitution into another (W->A, A->Up leaves W on A).
        int button = binding.button_;
        const auto remap = std::ranges::find(overrides.remap_, button, &std::pair<int, int>::first);
        if (remap != overrides.remap_.end()) {
            button = remap->second;
        }
        const CommandId id = bindPrefabCommand(
            binding.command_,
            binding.inputType_,
            binding.status_,
            button,
            binding.requiredModifiers_
        );
        // bindPrefabCommand already logged the specifics; assert so a manifest
        // row without a PrefabCommands entry cannot silently thin the suite.
        IR_ASSERT(
            id != kInvalidCommandId,
            "registerBindings: manifest row has no Command<NAME> specialization"
        );
    }
}

CommandId bindPrefabCommand(
    CommandNames name,
    IRInput::InputTypes inputType,
    IRInput::ButtonStatuses triggerStatus,
    int button,
    IRInput::KeyModifierMask requiredModifiers,
    IRInput::KeyModifierMask blockedModifiers
) {
    const CommandId id = bindPrefabCommandFromList(
        PrefabCommands{},
        name,
        inputType,
        triggerStatus,
        button,
        requiredModifiers,
        blockedModifiers
    );
    if (id != kInvalidCommandId) {
        return id;
    }
    IRE_LOG_ERROR(
        "IRCommand::bindPrefabCommand: no Command<{}> specialization registered "
        "(CommandNames value {})",
        commandNameToString(name),
        static_cast<int>(name)
    );
    return kInvalidCommandId;
}

void fireByName(CommandNames name) {
    if (fireByNameFromList(PrefabCommands{}, name)) {
        return;
    }
    IRE_LOG_ERROR(
        "IRCommand::fireByName: no Command<{}> specialization registered (CommandNames value {})",
        commandNameToString(name),
        static_cast<int>(name)
    );
}

} // namespace IRCommand
