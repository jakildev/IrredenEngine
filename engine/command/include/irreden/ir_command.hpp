#ifndef IR_COMMAND_H
#define IR_COMMAND_H

#include <irreden/ir_platform.hpp>
#include <irreden/ir_input.hpp>

#include <irreden/command/ir_command_types.hpp>
#include <irreden/command/command_manager.hpp>

#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace IRCommand {

/// Global pointer to the active `CommandManager`; managed by the engine runtime.
/// Prefer @ref getCommandManager() for safe access.
extern CommandManager *g_commandManager;
/// Returns a reference to the active `CommandManager`. Asserts if not initialised.
CommandManager &getCommandManager();

/// Imperatively invoke a registered command by its runtime id. Forwards to
/// @ref CommandManager::fireUserCommand. Out-of-range ids are logged and
/// silently dropped — no exception, no crash. Use this to trigger a
/// command from a system body or any other non-input code path, e.g. a
/// scripted event firing a `SCREENSHOT` binding without a keystroke. The
/// id is the value returned by @ref createCommand (C++) or
/// `IRCommand.bindPrefab` / `IRCommand.createCommand` (Lua).
void fire(CommandId id);

/// Imperatively invoke a prefab command's `Command<NAME>::create()` body
/// without registering it against an input trigger. Commands are dispatched
/// through @ref PrefabCommands; values outside that list log an error.
/// Convenient for firing prefab commands from Lua or from C++ code that wants
/// the side effect without the register-then-fire dance.
void fireByName(CommandNames name);

/// Register a prefab command's `Command<NAME>::create()` body against an
/// input trigger, dispatched at runtime by `name`. Same shape as the
/// existing `createCommand<NAME>(...)` template, but `name` is a runtime
/// enum value — useful when the binding caller (Lua, an editor UI) only
/// knows the command identity at runtime. Out-of-range or unimplemented
/// enum values log an error and return `kInvalidCommandId`. Counterpart
/// to @ref fireByName for the registration path.
CommandId bindPrefabCommand(
    CommandNames name,
    IRInput::InputTypes inputType,
    IRInput::ButtonStatuses triggerStatus,
    int button,
    IRInput::KeyModifierMask requiredModifiers = IRInput::kModifierNone,
    IRInput::KeyModifierMask blockedModifiers = IRInput::kModifierNone
);

/// Reports whether the (@p inputType, @p triggerStatus, @p button) triple
/// already has a binding. Forwards to @ref CommandManager::isButtonBound —
/// see it for the scan target, the deliberate modifier-blindness, the MIDI
/// carve-out, and the cost contract.
///
/// The point of the query is to let creation code guard an ad-hoc bind
/// against what the engine already registered, instead of mirroring the
/// engine's key list in a hand-maintained "reserved keys" table that drifts
/// (`.claude/rules/cpp-ecs.md` §"System-owned invariants"). No dedup policy
/// is imposed: @ref createCommand still appends unconditionally, and stacking
/// one key under different modifier masks stays legal.
inline bool
isButtonBound(IRInput::InputTypes inputType, IRInput::ButtonStatuses triggerStatus, int button) {
    return getCommandManager().isButtonBound(inputType, triggerStatus, button);
}

inline bool isButtonBound(
    IRInput::InputTypes inputType,
    IRInput::ButtonStatuses triggerStatus,
    int button,
    IRInput::KeyModifierMask heldModifiers
) {
    return getCommandManager().isButtonBound(inputType, triggerStatus, button, heldModifiers);
}

/// The action catalog: stable-id actions with runtime-assignable chords
/// (`command/action_registry.hpp`). Keyboard dispatch, widget buttons, Lua and
/// direct calls all run an action through the same `invoke_`.
inline ActionRegistry &actions() {
    return getCommandManager().actions();
}

/// The per-creation keymap file the action registry persists to.
inline KeymapStore &keymap() {
    return getCommandManager().keymap();
}

inline bool registerAction(ActionSpec spec) {
    return actions().registerAction(std::move(spec));
}

inline bool invokeAction(std::string_view id) {
    return actions().invokeAction(id);
}

/// Sentinel returned by @ref bindPrefabCommand on a name that has no
/// `Command<NAME>` specialization. `CommandId` is `uint32_t`, so the
/// max-value spelling lets callers distinguish a real registration
/// (always less than `m_userCommands.size()` at the time of call) from
/// the unimplemented-name path.
inline constexpr CommandId kInvalidCommandId = ~CommandId{0};

template <CommandNames... commands> struct CommandList {
    static constexpr bool contains(CommandNames name) {
        return ((name == commands) || ...);
    }
};

/// Commands with working `Command<NAME>::create()` specializations. Runtime
/// prefab binding and firing both expand this list.
using PrefabCommands = CommandList<
    ZOOM_IN,
    ZOOM_OUT,
    BACKGROUND_ZOOM_IN,
    BACKGROUND_ZOOM_OUT,
    CLOSE_WINDOW,
    MOVE_CAMERA_LEFT_START,
    MOVE_CAMERA_RIGHT_START,
    MOVE_CAMERA_UP_START,
    MOVE_CAMERA_DOWN_START,
    MOVE_CAMERA_LEFT_END,
    MOVE_CAMERA_RIGHT_END,
    MOVE_CAMERA_UP_END,
    MOVE_CAMERA_DOWN_END,
    SCREENSHOT,
    SCREENSHOT_CANVAS,
    RECORD_TOGGLE,
    SPAWN_PARTICLE_MOUSE_POSITION,
    TOGGLE_PERIODIC_IDLE_PAUSE,
    GUI_ZOOM_IN,
    GUI_ZOOM_OUT,
    TOGGLE_CULLING_FREEZE,
    TOGGLE_CULLING_MINIMAP,
    TOGGLE_HELP_OVERLAY,
    TOGGLE_SETTINGS_MENU,
    TOGGLE_PERF_HUD,
    RANDOMIZE_VOXELS>;

/// One row of the command catalog: the display label and the help-overlay
/// description for a `CommandNames` value. Descriptions are engine-public
/// text rendered by the uppercase-only trixel font — keep them to one short
/// clause (~40 chars) so a line fits the overlay column.
struct CommandInfo {
    CommandNames name_;
    const char *id_;
    const char *displayName_;
    const char *description_;
};

/// The command catalog — one row per `CommandNames` value, indexed by the
/// enum value itself. Replaces the former hand-listed `commandNameToString`
/// switch, whose `default:` arm silently rendered omitted values as
/// "UNKNOWN"; the static_asserts below turn that omission class into a
/// compile error instead. Values with no `Command<NAME>` specialization
/// still get a row — the label is what `fireByName`'s diagnostic prints.
#define IR_COMMAND_INFO(name, displayName, description) {name, #name, displayName, description}
inline constexpr CommandInfo kCommandInfo[] = {
    IR_COMMAND_INFO(NULL_COMMAND, "NULL", ""),
    IR_COMMAND_INFO(EXAMPLE, "EXAMPLE", ""),
    IR_COMMAND_INFO(ZOOM_IN, "ZOOM IN", "ZOOM THE CAMERA IN ONE STEP"),
    IR_COMMAND_INFO(ZOOM_OUT, "ZOOM OUT", "ZOOM THE CAMERA OUT ONE STEP"),
    IR_COMMAND_INFO(BACKGROUND_ZOOM_IN, "BG ZOOM IN", "ZOOM THE BACKGROUND CANVAS IN"),
    IR_COMMAND_INFO(BACKGROUND_ZOOM_OUT, "BG ZOOM OUT", "ZOOM THE BACKGROUND CANVAS OUT"),
    IR_COMMAND_INFO(CLOSE_WINDOW, "CLOSE WINDOW", "CLOSE THE WINDOW AND EXIT"),
    IR_COMMAND_INFO(MOVE_CAMERA_LEFT_START, "CAMERA LEFT", "PAN THE CAMERA LEFT WHILE HELD"),
    IR_COMMAND_INFO(MOVE_CAMERA_RIGHT_START, "CAMERA RIGHT", "PAN THE CAMERA RIGHT WHILE HELD"),
    IR_COMMAND_INFO(MOVE_CAMERA_UP_START, "CAMERA UP", "PAN THE CAMERA UP WHILE HELD"),
    IR_COMMAND_INFO(MOVE_CAMERA_DOWN_START, "CAMERA DOWN", "PAN THE CAMERA DOWN WHILE HELD"),
    IR_COMMAND_INFO(MOVE_CAMERA_LEFT_END, "CAMERA LEFT END", "STOP PANNING THE CAMERA LEFT"),
    IR_COMMAND_INFO(MOVE_CAMERA_RIGHT_END, "CAMERA RIGHT END", "STOP PANNING THE CAMERA RIGHT"),
    IR_COMMAND_INFO(MOVE_CAMERA_UP_END, "CAMERA UP END", "STOP PANNING THE CAMERA UP"),
    IR_COMMAND_INFO(MOVE_CAMERA_DOWN_END, "CAMERA DOWN END", "STOP PANNING THE CAMERA DOWN"),
    IR_COMMAND_INFO(SCREENSHOT, "SCREENSHOT", "SAVE A SCREENSHOT OF THE WINDOW"),
    IR_COMMAND_INFO(SCREENSHOT_CANVAS, "SCREENSHOT CANVAS", "SAVE THE CANVAS WITHOUT OVERLAYS"),
    IR_COMMAND_INFO(RECORD_START, "RECORD START", "START RECORDING VIDEO"),
    IR_COMMAND_INFO(RECORD_STOP, "RECORD STOP", "STOP RECORDING VIDEO"),
    IR_COMMAND_INFO(RECORD_TOGGLE, "RECORD TOGGLE", "START OR STOP RECORDING VIDEO"),
    IR_COMMAND_INFO(STOP_VELOCITY, "STOP VELOCITY", "ZERO THE TARGET ENTITY VELOCITY"),
    IR_COMMAND_INFO(RESHAPE_SPHERE, "RESHAPE SPHERE", "RESHAPE THE TARGET INTO A SPHERE"),
    IR_COMMAND_INFO(RESHAPE_RECTANGULAR_PRISM, "RESHAPE PRISM", "RESHAPE THE TARGET INTO A BOX"),
    IR_COMMAND_INFO(RANDOMIZE_VOXELS, "RANDOMIZE VOXELS", "RECOLOR EVERY UNLOCKED VOXEL SET"),
    IR_COMMAND_INFO(LOCK_VOXEL_SCALE, "LOCK VOXEL SCALE", "PIN THE VOXEL SCALE TO ITS VALUE"),
    IR_COMMAND_INFO(UNLOCK_VOXEL_SCALE, "UNLOCK VOXEL SCALE", "LET THE VOXEL SCALE TRACK ZOOM"),
    IR_COMMAND_INFO(
        SPAWN_PARTICLE_MOUSE_POSITION, "SPAWN PARTICLE", "SPAWN A PARTICLE AT THE CURSOR"
    ),
    IR_COMMAND_INFO(SET_TRIXEL_COLOR, "SET TRIXEL", "SET THE TRIXEL UNDER THE CURSOR"),
    IR_COMMAND_INFO(
        TOGGLE_PERIODIC_IDLE_PAUSE, "TOGGLE PAUSE", "PAUSE OR RESUME PERIODIC IDLE MOTION"
    ),
    IR_COMMAND_INFO(GUI_ZOOM_IN, "GUI ZOOM IN", "ENLARGE THE GUI CANVAS SCALE"),
    IR_COMMAND_INFO(GUI_ZOOM_OUT, "GUI ZOOM OUT", "SHRINK THE GUI CANVAS SCALE"),
    IR_COMMAND_INFO(
        TOGGLE_CULLING_FREEZE, "TOGGLE CULL FREEZE", "FREEZE THE CULL VIEWPORT AT THIS POSE"
    ),
    IR_COMMAND_INFO(TOGGLE_CULLING_MINIMAP, "TOGGLE MINIMAP", "SHOW OR HIDE THE CULLING MINIMAP"),
    IR_COMMAND_INFO(TOGGLE_HELP_OVERLAY, "TOGGLE HELP", "SHOW OR HIDE THIS COMMAND LIST"),
    IR_COMMAND_INFO(TOGGLE_SETTINGS_MENU, "TOGGLE SETTINGS", "OPEN OR CLOSE THE SETTINGS MENU"),
    IR_COMMAND_INFO(TOGGLE_PERF_HUD, "TOGGLE PERF HUD", "SHOW OR HIDE THE FRAME RATE HUD"),
};
#undef IR_COMMAND_INFO

static_assert(
    static_cast<int>(std::size(kCommandInfo)) == kCommandNameCount,
    "kCommandInfo needs one row per CommandNames value — add the row (and bump "
    "kCommandNameCount) in the same change that adds the enum entry"
);

/// Compile-time check that row `i` describes enum value `i`, so the O(1)
/// index lookup below is sound and a row inserted in the wrong place can't
/// silently mislabel two commands.
inline constexpr bool commandInfoRowsAligned() {
    for (int i = 0; i < kCommandNameCount; ++i) {
        if (static_cast<int>(kCommandInfo[i].name_) != i) {
            return false;
        }
    }
    return true;
}
static_assert(
    commandInfoRowsAligned(),
    "kCommandInfo rows must appear in CommandNames declaration order — the table is indexed "
    "by enum value"
);

/// Register a declarative @ref DefaultBinding manifest, honoring @p overrides.
///
/// The one registration primitive behind the engine's default-key suites and
/// any caller-authored binding table: filter by `overrides.omit`, substitute
/// buttons per `overrides.remap`, then dispatch each surviving row through
/// @ref bindPrefabCommand. Rows register in manifest order, so the debug help
/// overlay (which lists `PRESSED` registrations in registration order) reads
/// the same as the equivalent hand-written `createCommand<NAME>` sequence.
///
/// A row whose command has no `Command<NAME>` specialization logs an error via
/// `bindPrefabCommand` and asserts in debug — a manifest naming a command that
/// is missing from @ref PrefabCommands must fail loudly at registration rather than
/// silently thinning the suite.
void registerBindings(
    std::span<const DefaultBinding> bindings, const BindingOverrides &overrides = {}
);

/// Returns a short human-readable label for @p name (e.g. "ZOOM IN").
/// Used by the help overlay. Out-of-range values (a cast from a bad Lua
/// integer) return "UNKNOWN"; every declared
/// enum value has a real label by the static_asserts above.
inline std::string commandNameToString(CommandNames name) {
    const int index = static_cast<int>(name);
    if (index < 0 || index >= kCommandNameCount) {
        return "UNKNOWN";
    }
    return kCommandInfo[index].displayName_;
}

/// Returns the help-overlay description for @p name, or an empty string
/// for a value with no description (and for out-of-range values).
inline std::string commandDescription(CommandNames name) {
    const int index = static_cast<int>(name);
    if (index < 0 || index >= kCommandNameCount) {
        return "";
    }
    return kCommandInfo[index].description_;
}

/// Returns a short display name for a @ref IRInput::KeyMouseButtons value
/// (e.g. "A", "ENTER", "MOUSE L"). Used in the debug help overlay.
inline std::string keyButtonToString(int button) {
    using namespace IRInput;
    switch (button) {
    case kKeyButtonA:
        return "A";
    case kKeyButtonB:
        return "B";
    case kKeyButtonC:
        return "C";
    case kKeyButtonD:
        return "D";
    case kKeyButtonE:
        return "E";
    case kKeyButtonF:
        return "F";
    case kKeyButtonG:
        return "G";
    case kKeyButtonH:
        return "H";
    case kKeyButtonI:
        return "I";
    case kKeyButtonJ:
        return "J";
    case kKeyButtonK:
        return "K";
    case kKeyButtonL:
        return "L";
    case kKeyButtonM:
        return "M";
    case kKeyButtonN:
        return "N";
    case kKeyButtonO:
        return "O";
    case kKeyButtonP:
        return "P";
    case kKeyButtonQ:
        return "Q";
    case kKeyButtonR:
        return "R";
    case kKeyButtonS:
        return "S";
    case kKeyButtonT:
        return "T";
    case kKeyButtonU:
        return "U";
    case kKeyButtonV:
        return "V";
    case kKeyButtonW:
        return "W";
    case kKeyButtonX:
        return "X";
    case kKeyButtonY:
        return "Y";
    case kKeyButtonZ:
        return "Z";
    case kKeyButton0:
        return "0";
    case kKeyButton1:
        return "1";
    case kKeyButton2:
        return "2";
    case kKeyButton3:
        return "3";
    case kKeyButton4:
        return "4";
    case kKeyButton5:
        return "5";
    case kKeyButton6:
        return "6";
    case kKeyButton7:
        return "7";
    case kKeyButton8:
        return "8";
    case kKeyButton9:
        return "9";
    case kKeyButtonF1:
        return "F1";
    case kKeyButtonF2:
        return "F2";
    case kKeyButtonF3:
        return "F3";
    case kKeyButtonF4:
        return "F4";
    case kKeyButtonF5:
        return "F5";
    case kKeyButtonF6:
        return "F6";
    case kKeyButtonF7:
        return "F7";
    case kKeyButtonF8:
        return "F8";
    case kKeyButtonF9:
        return "F9";
    case kKeyButtonF10:
        return "F10";
    case kKeyButtonF11:
        return "F11";
    case kKeyButtonF12:
        return "F12";
    case kKeyButtonSpace:
        return "SPACE";
    case kKeyButtonEnter:
        return "ENTER";
    case kKeyButtonTab:
        return "TAB";
    case kKeyButtonEscape:
        return "ESC";
    case kKeyButtonBackspace:
        return "BACKSPACE";
    case kKeyButtonMinus:
        return "-";
    case kKeyButtonEqual:
        return "=";
    case kKeyButtonGraveAccent:
        return "~";
    case kKeyButtonLeftShift:
        return "LSHIFT";
    case kKeyButtonRightShift:
        return "RSHIFT";
    case kKeyButtonLeftControl:
        return "LCTRL";
    case kKeyButtonRightControl:
        return "RCTRL";
    case kKeyButtonLeftAlt:
        return "LALT";
    case kKeyButtonRightAlt:
        return "RALT";
    case kKeyButtonUp:
        return "UP";
    case kKeyButtonDown:
        return "DOWN";
    case kKeyButtonLeft:
        return "LEFT";
    case kKeyButtonRight:
        return "RIGHT";
    case kKeyButtonComma:
        return ",";
    case kKeyButtonPeriod:
        return ".";
    case kKeyButtonSlash:
        return "/";
    case kKeyButtonSemicolon:
        return ";";
    case kKeyButtonApostrophe:
        return "'";
    case kKeyButtonLeftBracket:
        return "[";
    case kKeyButtonRightBracket:
        return "]";
    case kKeyButtonBackslash:
        return "\\";
    case kKeyButtonDelete:
        return "DEL";
    case kKeyButtonInsert:
        return "INS";
    case kKeyButtonHome:
        return "HOME";
    case kKeyButtonEnd:
        return "END";
    case kKeyButtonPageUp:
        return "PGUP";
    case kKeyButtonPageDown:
        return "PGDN";
    case kKeyButtonKPAdd:
        return "KP+";
    case kKeyButtonKPSubtract:
        return "KP-";
    case kKeyButtonKPMultiply:
        return "KP*";
    case kKeyButtonKPDivide:
        return "KP/";
    case kKeyButtonKPEnter:
        return "KPENTER";
    case kMouseButtonLeft:
        return "MOUSE L";
    case kMouseButtonRight:
        return "MOUSE R";
    case kMouseButtonMiddle:
        return "MOUSE M";
    default:
        return "?";
    }
}

/// Formats an @ref IRInput::KeyModifierMask as a prefix string (e.g. "SHIFT+CTRL+").
/// Empty string if no modifiers are set.
inline std::string modifierString(IRInput::KeyModifierMask mods) {
    std::string result;
    if (mods & IRInput::kModifierShift)
        result += "SHIFT+";
    if (mods & IRInput::kModifierControl)
        result += "CTRL+";
    if (mods & IRInput::kModifierAlt)
        result += IRPlatform::kIsMacOS ? "OPTION+" : "ALT+";
    if (mods & IRInput::kModifierSuper)
        result += IRPlatform::kIsMacOS ? "CMD+" : "SUPER+";
    return result;
}

/// Registers an ad-hoc command from a callable (lambda or functor).
/// @param inputType    Device class (KEY_MOUSE / GAMEPAD / MIDI_NOTE / MIDI_CC).
/// @param triggerStatus Button state that fires the command (PRESSED, HELD, …).
/// @param button       Raw button/key/note identifier.
/// @param command      The callable to invoke on trigger; `void()` signature.
/// @param requiredModifiers Modifier bits that must be active (KEY_MOUSE only).
/// @param blockedModifiers  Modifier bits that must be inactive (KEY_MOUSE only).
/// @param name        Display label for the help overlay. Empty (the default)
///                    keeps the binding out of the registry entirely — the
///                    pre-existing behavior for every ad-hoc lambda binding.
/// @param description Short clause describing the effect, shown beside the
///                    label in the help overlay.
/// @return A `CommandId` handle for the binding.
template <typename Function>
CommandId createCommand(
    IRInput::InputTypes inputType,
    IRInput::ButtonStatuses triggerStatus,
    int button,
    Function command,
    IRInput::KeyModifierMask requiredModifiers = IRInput::kModifierNone,
    IRInput::KeyModifierMask blockedModifiers = IRInput::kModifierNone,
    std::string name = "",
    std::string description = ""
) {
    return getCommandManager().createCommand(
        inputType,
        triggerStatus,
        button,
        command,
        requiredModifiers,
        blockedModifiers,
        std::move(name),
        std::move(description)
    );
}

/// Registers a named engine command using its `Command<NAME>::create()` factory.
/// The enum value doubles as the identifier; the display name and description
/// both come from @ref kCommandInfo, so every prefab command appears in the
/// help overlay fully described with no per-creation wiring.
template <CommandNames commandName>
CommandId createCommand(
    IRInput::InputTypes inputType,
    IRInput::ButtonStatuses triggerStatus,
    int button,
    IRInput::KeyModifierMask requiredModifiers = IRInput::kModifierNone,
    IRInput::KeyModifierMask blockedModifiers = IRInput::kModifierNone
) {
    return getCommandManager().createCommand(
        inputType,
        triggerStatus,
        button,
        Command<commandName>::create(),
        requiredModifiers,
        blockedModifiers,
        commandNameToString(commandName),
        commandDescription(commandName)
    );
}

} // namespace IRCommand

#endif /* IR_COMMAND_H */
