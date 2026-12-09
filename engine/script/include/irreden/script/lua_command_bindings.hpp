#ifndef LUA_COMMAND_BINDINGS_H
#define LUA_COMMAND_BINDINGS_H

// Lua bindings for the IRCommand / IRInput surface — declare prefab + ad-hoc
// command bindings and fire them from Lua. The locked design lives at
// `docs/design/lua-input-commands.md`.
//
// Five idempotent bind helpers, each populating a slice of the Lua
// namespace. The public `LuaScript::bindLuaCommands()` calls all five.
// Each guard checks for the bound-table key it owns so a second call is a
// no-op (matching the `bindIRTimeEvents` / `bindSystemNameEnum` pattern).
//
// The `IR_BIND_*` macros mirror `IR_BIND_SYS` / `IR_BIND_TIME` in
// `lua_pipeline_bindings.hpp` — the C++ enum name doubles as the Lua key
// via stringization, so a typo on either side is a clear nil-access
// error rather than a silent miss.

#define SOL_ALL_SAFETIES_ON 1
#include <sol/sol.hpp>

#include <irreden/common/command_suite_registry.hpp>
#include <irreden/ir_command.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/input/components/component_entity_event_handlers.hpp>
#include <irreden/script/ir_script_utils.hpp>
#include <irreden/script/lua_script.hpp>

#include <string>
#include <tuple>
#include <utility>

namespace IRScript::detail {

// Populate `IRCommand.CommandName.X` as an integer table, hand-listed
// against `IRCommand::CommandNames` in
// `engine/command/include/irreden/command/ir_command_types.hpp`. Adding a
// new prefab command requires appending an `IR_BIND_CMD` line here in
// addition to the enum entry + `Command<NAME>::create()` specialization;
// missing it means `IRCommand.CommandName.NEW_NAME` resolves to nil in
// Lua and `IRCommand.bindPrefab` raises an "unknown command name" error.
inline void bindCommandNameEnum(LuaScript &script) {
    sol::state &lua = script.lua();
    if (!lua["IRCommand"].valid()) {
        lua["IRCommand"] = lua.create_table();
    }
    if (lua["IRCommand"]["CommandName"].valid()) {
        return;
    }
    sol::table t = lua.create_table();
#define IR_BIND_CMD(name) t[#name] = static_cast<lua_Integer>(IRCommand::name)
    IR_BIND_CMD(NULL_COMMAND);
    IR_BIND_CMD(EXAMPLE);
    IR_BIND_CMD(ZOOM_IN);
    IR_BIND_CMD(ZOOM_OUT);
    IR_BIND_CMD(BACKGROUND_ZOOM_IN);
    IR_BIND_CMD(BACKGROUND_ZOOM_OUT);
    IR_BIND_CMD(CLOSE_WINDOW);
    IR_BIND_CMD(MOVE_CAMERA_LEFT_START);
    IR_BIND_CMD(MOVE_CAMERA_RIGHT_START);
    IR_BIND_CMD(MOVE_CAMERA_UP_START);
    IR_BIND_CMD(MOVE_CAMERA_DOWN_START);
    IR_BIND_CMD(MOVE_CAMERA_LEFT_END);
    IR_BIND_CMD(MOVE_CAMERA_RIGHT_END);
    IR_BIND_CMD(MOVE_CAMERA_UP_END);
    IR_BIND_CMD(MOVE_CAMERA_DOWN_END);
    IR_BIND_CMD(SCREENSHOT);
    IR_BIND_CMD(SCREENSHOT_CANVAS);
    IR_BIND_CMD(RECORD_START);
    IR_BIND_CMD(RECORD_STOP);
    IR_BIND_CMD(RECORD_TOGGLE);
    IR_BIND_CMD(STOP_VELOCITY);
    IR_BIND_CMD(RESHAPE_SPHERE);
    IR_BIND_CMD(RESHAPE_RECTANGULAR_PRISM);
    IR_BIND_CMD(RANDOMIZE_VOXELS);
    IR_BIND_CMD(LOCK_VOXEL_SCALE);
    IR_BIND_CMD(UNLOCK_VOXEL_SCALE);
    IR_BIND_CMD(SPAWN_PARTICLE_MOUSE_POSITION);
    IR_BIND_CMD(SET_TRIXEL_COLOR);
    IR_BIND_CMD(TOGGLE_PERIODIC_IDLE_PAUSE);
    IR_BIND_CMD(GUI_ZOOM_IN);
    IR_BIND_CMD(GUI_ZOOM_OUT);
    IR_BIND_CMD(TOGGLE_CULLING_FREEZE);
    IR_BIND_CMD(TOGGLE_CULLING_MINIMAP);
    IR_BIND_CMD(TOGGLE_HELP_OVERLAY);
    IR_BIND_CMD(TOGGLE_SETTINGS_MENU);
    IR_BIND_CMD(TOGGLE_PERF_HUD);
#undef IR_BIND_CMD
    lua["IRCommand"]["CommandName"] = t;

    // `IRCommand.Suite.X` — which engine-shipped default-binding manifest to
    // enumerate or register. An integer table, never a string suite name, per
    // `.claude/rules/cpp-lua-enums.md`.
    sol::table suite = lua.create_table();
#define IR_BIND_SUITE(name) suite[#name] = static_cast<lua_Integer>(IRCommand::Suite::name)
    IR_BIND_SUITE(CAMERA);
    IR_BIND_SUITE(CAPTURE);
#undef IR_BIND_SUITE
    lua["IRCommand"]["Suite"] = suite;
}

// Validates a Lua-supplied `IRCommand.Suite` integer. Out-of-range values log
// and report failure rather than throwing — same "log and keep the VM running"
// contract as `bindPrefab` / `fireByName`.
inline bool toSuite(lua_Integer value, IRCommand::Suite &out) {
    switch (static_cast<IRCommand::Suite>(value)) {
    case IRCommand::Suite::CAMERA:
    case IRCommand::Suite::CAPTURE:
        out = static_cast<IRCommand::Suite>(value);
        return true;
    }
    IRE_LOG_ERROR(
        "IRCommand suite binding: {} is not a valid IRCommand.Suite value",
        static_cast<int>(value)
    );
    return false;
}

// Reads a Lua `{omit = {CommandName, ...}, remap = {{from, to}, ...}}` table
// into a `BindingOverrides`. A missing or nil table yields the zero-override
// default; malformed rows are logged and skipped.
inline IRCommand::BindingOverrides toBindingOverrides(const sol::optional<sol::table> &table) {
    IRCommand::BindingOverrides overrides;
    if (!table) {
        return overrides;
    }
    if (sol::optional<sol::table> omit = (*table)["omit"]) {
        for (const auto &[key, value] : *omit) {
            if (!value.is<lua_Integer>()) {
                IRE_LOG_ERROR(
                    "IRCommand.registerSuite: omit entries must be IRCommand.CommandName "
                    "integers"
                );
                continue;
            }
            overrides.omit_.push_back(
                static_cast<IRCommand::CommandNames>(value.as<lua_Integer>())
            );
        }
    }
    if (sol::optional<sol::table> remap = (*table)["remap"]) {
        constexpr const char *kRemapShapeError =
            "IRCommand.registerSuite: remap entries must be {from, to} pairs of IRInput.Key "
            "integers";
        for (const auto &[key, value] : *remap) {
            sol::optional<sol::table> pair = value.as<sol::optional<sol::table>>();
            if (!pair) {
                IRE_LOG_ERROR("{}", kRemapShapeError);
                continue;
            }
            sol::optional<lua_Integer> from = (*pair)[1];
            sol::optional<lua_Integer> to = (*pair)[2];
            if (!from || !to) {
                IRE_LOG_ERROR("{}", kRemapShapeError);
                continue;
            }
            overrides.remap_.emplace_back(static_cast<int>(*from), static_cast<int>(*to));
        }
    }
    return overrides;
}

// Populate `IRInput.{InputType, ButtonStatus, Key, Modifier,
// GamepadButton, GamepadAxis}` as integer tables. Key names come from
// `kKeyMouseButtonInfo`; the other tables remain hand-listed against their
// enums. Modifier values are exposed as raw integers so a Lua caller can
// compose masks with LuaJIT's native `bit.bor` (see the design doc's Q6).
inline void bindInputEnums(LuaScript &script) {
    sol::state &lua = script.lua();
    if (!lua["IRInput"].valid()) {
        lua["IRInput"] = lua.create_table();
    }
    if (lua["IRInput"]["InputType"].valid()) {
        return;
    }

    sol::table inputType = lua.create_table();
#define IR_BIND_INPUT_TYPE(name) inputType[#name] = static_cast<lua_Integer>(IRInput::name)
    IR_BIND_INPUT_TYPE(KEY_MOUSE);
    IR_BIND_INPUT_TYPE(GAMEPAD);
    IR_BIND_INPUT_TYPE(MIDI_NOTE);
    IR_BIND_INPUT_TYPE(MIDI_CC);
#undef IR_BIND_INPUT_TYPE
    lua["IRInput"]["InputType"] = inputType;

    sol::table buttonStatus = lua.create_table();
#define IR_BIND_BTN_STATUS(name) buttonStatus[#name] = static_cast<lua_Integer>(IRInput::name)
    IR_BIND_BTN_STATUS(NOT_HELD);
    IR_BIND_BTN_STATUS(PRESSED);
    IR_BIND_BTN_STATUS(HELD);
    IR_BIND_BTN_STATUS(RELEASED);
    IR_BIND_BTN_STATUS(PRESSED_AND_RELEASED);
#undef IR_BIND_BTN_STATUS
    lua["IRInput"]["ButtonStatus"] = buttonStatus;

    sol::table modifier = lua.create_table();
    modifier["NONE"] = static_cast<lua_Integer>(IRInput::kModifierNone);
    modifier["SHIFT"] = static_cast<lua_Integer>(IRInput::kModifierShift);
    modifier["CONTROL"] = static_cast<lua_Integer>(IRInput::kModifierControl);
    modifier["ALT"] = static_cast<lua_Integer>(IRInput::kModifierAlt);
    modifier["SUPER"] = static_cast<lua_Integer>(IRInput::kModifierSuper);
    lua["IRInput"]["Modifier"] = modifier;

    sol::table key = lua.create_table();
    for (const IRInput::KeyMouseButtonInfo &info : IRInput::kKeyMouseButtonInfo) {
        if (info.luaName_ != nullptr) {
            key[info.luaName_] = static_cast<lua_Integer>(info.button_);
        }
    }
    lua["IRInput"]["Key"] = key;

    sol::table gamepadButton = lua.create_table();
#define IR_BIND_GP_BTN(luaName, enumName)                                                          \
    gamepadButton[#luaName] = static_cast<lua_Integer>(IRInput::enumName)
    IR_BIND_GP_BTN(A, kGamepadButtonA);
    IR_BIND_GP_BTN(B, kGamepadButtonB);
    IR_BIND_GP_BTN(X, kGamepadButtonX);
    IR_BIND_GP_BTN(Y, kGamepadButtonY);
    IR_BIND_GP_BTN(LEFT_BUMPER, kGamepadButtonLeftBumper);
    IR_BIND_GP_BTN(RIGHT_BUMPER, kGamepadButtonRightBumper);
    IR_BIND_GP_BTN(BACK, kGamepadButtonBack);
    IR_BIND_GP_BTN(START, kGamepadButtonStart);
    IR_BIND_GP_BTN(GUIDE, kGamepadButtonGuide);
    IR_BIND_GP_BTN(LEFT_THUMB, kGamepadButtonLeftThumb);
    IR_BIND_GP_BTN(RIGHT_THUMB, kGamepadButtonRightThumb);
    IR_BIND_GP_BTN(D_PAD_UP, kGamepadButtonDPadUp);
    IR_BIND_GP_BTN(D_PAD_RIGHT, kGamepadButtonDPadRight);
    IR_BIND_GP_BTN(D_PAD_DOWN, kGamepadButtonDPadDown);
    IR_BIND_GP_BTN(D_PAD_LEFT, kGamepadButtonDPadLeft);
#undef IR_BIND_GP_BTN
    lua["IRInput"]["GamepadButton"] = gamepadButton;

    sol::table gamepadAxis = lua.create_table();
#define IR_BIND_GP_AXIS(luaName, enumName)                                                         \
    gamepadAxis[#luaName] = static_cast<lua_Integer>(IRInput::enumName)
    IR_BIND_GP_AXIS(LEFT_X, kGamepadAxisLeftX);
    IR_BIND_GP_AXIS(LEFT_Y, kGamepadAxisLeftY);
    IR_BIND_GP_AXIS(RIGHT_X, kGamepadAxisRightX);
    IR_BIND_GP_AXIS(RIGHT_Y, kGamepadAxisRightY);
    IR_BIND_GP_AXIS(LEFT_TRIGGER, kGamepadAxisLeftTrigger);
    IR_BIND_GP_AXIS(RIGHT_TRIGGER, kGamepadAxisRightTrigger);
#undef IR_BIND_GP_AXIS
    lua["IRInput"]["GamepadAxis"] = gamepadAxis;
}

// Expose `IRCommand.{bindPrefab, createCommand, fire, fireByName}` as
// Lua functions. `IRCommand.bindPrefab` forwards to
// `IRCommand::bindPrefabCommand` (one switch in ir_command.cpp).
// `IRCommand.createCommand` captures the Lua closure into a
// protected_function and registers a wrapper that traps errors
// in-VM so a Lua-body error doesn't propagate up the dispatch loop
// (lifetime contract: see design doc § "Lifetime contract").
inline void bindCommandFunctions(LuaScript &script) {
    sol::state &lua = script.lua();
    if (!lua["IRCommand"].valid()) {
        lua["IRCommand"] = lua.create_table();
    }
    if (lua["IRCommand"]["bindPrefab"].valid()) {
        return;
    }

    lua["IRCommand"]["bindPrefab"] = [](lua_Integer commandName,
                                        lua_Integer inputType,
                                        lua_Integer triggerStatus,
                                        lua_Integer button,
                                        sol::optional<lua_Integer> requiredMods,
                                        sol::optional<lua_Integer> blockedMods) -> lua_Integer {
        const auto required =
            static_cast<IRInput::KeyModifierMask>(requiredMods.value_or(IRInput::kModifierNone));
        const auto blocked =
            static_cast<IRInput::KeyModifierMask>(blockedMods.value_or(IRInput::kModifierNone));
        const IRCommand::CommandId id = IRCommand::bindPrefabCommand(
            static_cast<IRCommand::CommandNames>(commandName),
            static_cast<IRInput::InputTypes>(inputType),
            static_cast<IRInput::ButtonStatuses>(triggerStatus),
            static_cast<int>(button),
            required,
            blocked
        );
        return static_cast<lua_Integer>(id);
    };

    // The trailing `name` / `description` strings are what make a Lua-defined
    // command visible in the help overlay: the registry only records named
    // PRESSED bindings, so without them every Lua command body is invisible
    // there (`bindPrefab` routes through the enum path and is already named).
    // Both optional — omitting them preserves the pre-existing behavior.
    lua["IRCommand"]["createCommand"] = [](lua_Integer inputType,
                                           lua_Integer triggerStatus,
                                           lua_Integer button,
                                           sol::protected_function fn,
                                           sol::optional<lua_Integer> requiredMods,
                                           sol::optional<lua_Integer> blockedMods,
                                           sol::optional<std::string> name,
                                           sol::optional<std::string> description) -> lua_Integer {
        // Capture the protected_function by value into the lambda; the
        // CommandManager stores the wrapper as std::function<void()>, which
        // owns the protected_function for the manager's lifetime. World
        // teardown destroys CommandManager before sol::state (see design
        // doc § "Lifetime contract"), so by the time these wrappers are
        // destructed the protected_function still holds a live ref into
        // the open sol::state.
        auto body = [fn = std::move(fn)]() {
            sol::protected_function_result r = fn();
            if (!r.valid()) {
                sol::error e = r;
                IRE_LOG_ERROR("Lua command body error: {}", e.what());
            }
        };
        const auto required =
            static_cast<IRInput::KeyModifierMask>(requiredMods.value_or(IRInput::kModifierNone));
        const auto blocked =
            static_cast<IRInput::KeyModifierMask>(blockedMods.value_or(IRInput::kModifierNone));
        const IRCommand::CommandId id = IRCommand::getCommandManager().createCommand(
            static_cast<IRInput::InputTypes>(inputType),
            static_cast<IRInput::ButtonStatuses>(triggerStatus),
            static_cast<int>(button),
            std::move(body),
            required,
            blocked,
            name.value_or(std::string{}),
            description.value_or(std::string{})
        );
        return static_cast<lua_Integer>(id);
    };

    // What the engine binds BY DEFAULT for a suite — not what is bound right
    // now. Returns an array of `{command, inputType, status, button,
    // modifiers}` rows in registration order, including the RELEASED
    // `MOVE_CAMERA_*_END` rows that the live registration map never sees.
    lua["IRCommand"]["suiteDefaults"] = [](sol::this_state L,
                                           lua_Integer suiteValue) -> sol::table {
        sol::state_view lua_view(L);
        sol::table rows = lua_view.create_table();
        IRCommand::Suite suite{};
        if (!toSuite(suiteValue, suite)) {
            return rows;
        }
        for (const IRCommand::DefaultBinding &binding : IRCommand::suiteDefaults(suite)) {
            sol::table row = lua_view.create_table();
            row["command"] = static_cast<lua_Integer>(binding.command_);
            row["inputType"] = static_cast<lua_Integer>(binding.inputType_);
            row["status"] = static_cast<lua_Integer>(binding.status_);
            row["button"] = static_cast<lua_Integer>(binding.button_);
            row["modifiers"] = static_cast<lua_Integer>(binding.requiredModifiers_);
            rows.add(row);
        }
        return rows;
    };

    // Sugar over the same `registerBindings` primitive the C++ suites use, so
    // a Lua-driven creation gets omit / remap without re-declaring the suite:
    //   IRCommand.registerSuite(IRCommand.Suite.CAMERA,
    //                           {omit = {IRCommand.CommandName.CLOSE_WINDOW}})
    lua["IRCommand"]["registerSuite"] = [](lua_Integer suiteValue,
                                           sol::optional<sol::table> overrides) {
        IRCommand::Suite suite{};
        if (!toSuite(suiteValue, suite)) {
            return;
        }
        IRCommand::registerBindings(IRCommand::suiteDefaults(suite), toBindingOverrides(overrides));
    };

    // What is bound RIGHT NOW — the counterpart to `suiteDefaults` above,
    // which reports what the engine *would* bind. Scans the live user-command
    // list, so the RELEASED `MOVE_CAMERA_*_END` rows and unnamed ad-hoc
    // bindings are both visible. Lets a creation guard its own key binds
    // against the engine's registrations instead of mirroring them in a
    // hand-maintained "reserved keys" list.
    lua["IRCommand"]["isButtonBound"] =
        [](lua_Integer inputType, lua_Integer triggerStatus, lua_Integer button) -> bool {
        return IRCommand::isButtonBound(
            static_cast<IRInput::InputTypes>(inputType),
            static_cast<IRInput::ButtonStatuses>(triggerStatus),
            static_cast<int>(button)
        );
    };

    // The help overlay's rows, for Lua. Named PRESSED bindings only, so this
    // is the narrower view; `isButtonBound` above is the one that sees every
    // binding.
    //
    // The mask field is spelled `requiredModifiers`, matching
    // `CommandRegistration`'s own member: it carries the *required* mask only,
    // and a bare `modifiers` would read as "the row's modifier state" when
    // there is no blocked mask on this surface to report. The two row shapes
    // do differ on the spelling — `suiteDefaults` says `modifiers` for the
    // same required mask — so don't infer one from the other.
    lua["IRCommand"]["getRegisteredBindings"] = [](sol::this_state L) -> sol::table {
        sol::state_view lua_view(L);
        sol::table rows = lua_view.create_table();
        for (const IRCommand::CommandRegistration &registration :
             IRCommand::getCommandManager().getCommandRegistrations()) {
            sol::table row = lua_view.create_table();
            row["name"] = registration.name;
            row["description"] = registration.description;
            row["button"] = static_cast<lua_Integer>(registration.button);
            row["status"] = static_cast<lua_Integer>(registration.triggerStatus);
            row["requiredModifiers"] = static_cast<lua_Integer>(registration.requiredModifiers);
            rows.add(row);
        }
        return rows;
    };

    lua["IRCommand"]["fire"] = [](lua_Integer commandId) {
        IRCommand::fire(static_cast<IRCommand::CommandId>(commandId));
    };

    lua["IRCommand"]["fireByName"] = [](lua_Integer commandName) {
        IRCommand::fireByName(static_cast<IRCommand::CommandNames>(commandName));
    };
}

// `IRCommand` action surface: stable-id actions with runtime-assignable chords
// (`engine/command/include/irreden/command/action_registry.hpp`). Chords travel
// as `chordToken` strings (`"ctrl+shift+K"`), the same spelling the keymap file
// stores. Lua callables live as long as the action does; `CommandManager`
// destructs before `sol::state`, as for `createCommand` bodies.
inline sol::table actionInfoTable(sol::state_view lua, const IRCommand::ActionInfo &info) {
    sol::table row = lua.create_table();
    row["id"] = info.id_;
    row["label"] = info.label_;
    row["section"] = info.section_;
    row["description"] = info.description_;
    row["context"] = info.context_;
    row["available"] = info.available_;
    row["customized"] = info.customized_;
    sol::table keys = lua.create_table();
    for (const IRCommand::KeyChord &chord : info.chords_) {
        keys.add(IRCommand::chordToken(chord));
    }
    row["keys"] = keys;
    return row;
}

inline auto wrapLuaCallable(sol::protected_function fn, std::string what) {
    return [fn = std::move(fn), what = std::move(what)]() {
        sol::protected_function_result r = fn();
        if (!r.valid()) {
            sol::error e = r;
            IRE_LOG_ERROR("Lua action {} error: {}", what, e.what());
        }
    };
}

inline std::tuple<bool, lua_Integer, sol::table>
bindResultTuple(sol::state_view lua, const IRCommand::BindResult &result) {
    sol::table conflicts = lua.create_table();
    for (const IRCommand::ActionConflict &conflict : result.conflicts_) {
        conflicts.add(conflict.actionId_);
    }
    return {result.ok(), static_cast<lua_Integer>(result.status_), conflicts};
}

inline void bindActionFunctions(LuaScript &script) {
    auto &lua = script.lua();
    if (!lua["IRCommand"].valid()) {
        lua["IRCommand"] = lua.create_table();
    }
    if (lua["IRCommand"]["registerAction"].valid()) {
        return;
    }

    sol::table status = lua.create_table();
    status["BOUND"] = static_cast<lua_Integer>(IRCommand::BindStatus::BOUND);
    status["ALREADY_BOUND"] = static_cast<lua_Integer>(IRCommand::BindStatus::ALREADY_BOUND);
    status["CONFLICT"] = static_cast<lua_Integer>(IRCommand::BindStatus::CONFLICT);
    status["INVALID_CHORD"] = static_cast<lua_Integer>(IRCommand::BindStatus::INVALID_CHORD);
    status["UNKNOWN_ACTION"] = static_cast<lua_Integer>(IRCommand::BindStatus::UNKNOWN_ACTION);
    status["NOT_BOUND"] = static_cast<lua_Integer>(IRCommand::BindStatus::NOT_BOUND);
    lua["IRCommand"]["BindStatus"] = status;

    // `{ id, label?, section?, description?, context?, keys? = { "ctrl+K" },
    //    run, release?, available? }`. Returns false for a missing id or `run`
    // or for a key token that does not parse.
    lua["IRCommand"]["registerAction"] = [](sol::table desc) -> bool {
        IRCommand::ActionSpec spec;
        const auto text = [&desc](const char *key, std::string fallback) {
            sol::optional<std::string> value = desc[key];
            return value ? *value : std::move(fallback);
        };
        spec.id_ = text("id", "");
        spec.label_ = text("label", "");
        spec.section_ = text("section", "");
        spec.description_ = text("description", "");
        spec.context_ = text("context", std::string(IRCommand::kGlobalActionContext));
        if (sol::optional<sol::table> keys = desc["keys"]; keys) {
            for (std::size_t i = 1; i <= keys->size(); ++i) {
                const std::optional<IRCommand::KeyChord> chord =
                    IRCommand::parseChordToken(keys->get<std::string>(i));
                if (!chord) {
                    IRE_LOG_ERROR(
                        "IRCommand.registerAction '{}': bad key '{}'",
                        spec.id_,
                        keys->get<std::string>(i)
                    );
                    return false;
                }
                spec.defaultChords_.push_back(*chord);
            }
        }
        sol::optional<sol::protected_function> run = desc["run"];
        if (!run) {
            return false;
        }
        spec.invoke_ = wrapLuaCallable(std::move(*run), spec.id_ + " run");
        if (sol::optional<sol::protected_function> release = desc["release"]; release) {
            spec.release_ = wrapLuaCallable(std::move(*release), spec.id_ + " release");
        }
        if (sol::optional<sol::protected_function> available = desc["available"]; available) {
            spec.available_ = [fn = std::move(*available)]() {
                sol::protected_function_result r = fn();
                return r.valid() && r.get<bool>();
            };
        }
        return IRCommand::registerAction(std::move(spec));
    };

    lua["IRCommand"]["unregisterAction"] = [](const std::string &id) {
        IRCommand::actions().unregisterAction(id);
    };
    lua["IRCommand"]["invokeAction"] = [](const std::string &id) -> bool {
        return IRCommand::invokeAction(id);
    };

    // Mutators return `ok, status, conflicts`: `status` is an
    // `IRCommand.BindStatus` value and `conflicts` the ids already holding the
    // chord (`""` for a plain command row). `replace = true` takes the chord
    // from conflicting actions instead of rejecting.
    lua["IRCommand"]["addActionKey"] = [](sol::this_state L,
                                          const std::string &id,
                                          const std::string &token,
                                          sol::optional<bool> replace) {
        const std::optional<IRCommand::KeyChord> chord = IRCommand::parseChordToken(token);
        const IRCommand::BindResult result =
            chord ? IRCommand::actions().addChord(
                        id,
                        *chord,
                        replace.value_or(false) ? IRCommand::ConflictPolicy::REPLACE
                                                : IRCommand::ConflictPolicy::REJECT
                    )
                  : IRCommand::BindResult{IRCommand::BindStatus::INVALID_CHORD, {}};
        return bindResultTuple(L, result);
    };
    lua["IRCommand"]["replaceActionKey"] = [](sol::this_state L,
                                              const std::string &id,
                                              const std::string &previous,
                                              const std::string &token,
                                              sol::optional<bool> replace) {
        const std::optional<IRCommand::KeyChord> from = IRCommand::parseChordToken(previous);
        const std::optional<IRCommand::KeyChord> to = IRCommand::parseChordToken(token);
        const IRCommand::BindResult result =
            from && to ? IRCommand::actions().replaceChord(
                             id,
                             *from,
                             *to,
                             replace.value_or(false) ? IRCommand::ConflictPolicy::REPLACE
                                                     : IRCommand::ConflictPolicy::REJECT
                         )
                       : IRCommand::BindResult{IRCommand::BindStatus::INVALID_CHORD, {}};
        return bindResultTuple(L, result);
    };
    lua["IRCommand"]["removeActionKey"] =
        [](sol::this_state L, const std::string &id, const std::string &token) {
            const std::optional<IRCommand::KeyChord> chord = IRCommand::parseChordToken(token);
            const IRCommand::BindResult result =
                chord ? IRCommand::actions().removeChord(id, *chord)
                      : IRCommand::BindResult{IRCommand::BindStatus::INVALID_CHORD, {}};
            return bindResultTuple(L, result);
        };
    lua["IRCommand"]["clearActionKeys"] = [](sol::this_state L, const std::string &id) {
        return bindResultTuple(L, IRCommand::actions().clearChords(id));
    };
    lua["IRCommand"]["restoreActionDefaults"] = [](sol::this_state L, const std::string &id) {
        return bindResultTuple(L, IRCommand::actions().restoreDefaults(id));
    };

    lua["IRCommand"]["actionKeys"] = [](sol::this_state L, const std::string &id) -> sol::table {
        sol::state_view lua_view(L);
        sol::table keys = lua_view.create_table();
        if (const std::optional<IRCommand::ActionInfo> info = IRCommand::actions().findAction(id)) {
            for (const IRCommand::KeyChord &chord : info->chords_) {
                keys.add(IRCommand::chordToken(chord));
            }
        }
        return keys;
    };
    lua["IRCommand"]["findAction"] = [](sol::this_state L, const std::string &id) -> sol::object {
        sol::state_view lua_view(L);
        if (const std::optional<IRCommand::ActionInfo> info = IRCommand::actions().findAction(id)) {
            return actionInfoTable(lua_view, *info);
        }
        return sol::make_object(lua_view, sol::lua_nil);
    };
    lua["IRCommand"]["searchActions"] = [](sol::this_state L,
                                           sol::optional<std::string> query) -> sol::table {
        sol::state_view lua_view(L);
        sol::table rows = lua_view.create_table();
        for (const IRCommand::ActionInfo &info :
             IRCommand::actions().searchActions(query.value_or(std::string{}))) {
            rows.add(actionInfoTable(lua_view, info));
        }
        return rows;
    };
    lua["IRCommand"]["findActionConflicts"] = [](sol::this_state L,
                                                 const std::string &token,
                                                 sol::optional<std::string> context) -> sol::table {
        sol::state_view lua_view(L);
        sol::table ids = lua_view.create_table();
        if (const std::optional<IRCommand::KeyChord> chord = IRCommand::parseChordToken(token)) {
            for (const IRCommand::ActionConflict &conflict : IRCommand::actions().findConflicts(
                     *chord,
                     context.value_or(std::string(IRCommand::kGlobalActionContext))
                 )) {
                ids.add(conflict.actionId_);
            }
        }
        return ids;
    };
    lua["IRCommand"]["setActionContextActive"] = [](const std::string &context, bool active) {
        IRCommand::actions().setContextActive(context, active);
    };
}

// Expose `IRInput.{onEntityHovered, onEntityUnhovered, onEntityClicked,
// onRightClick, removeEntityHandler}` over the world's
// `C_EntityEventHandlers` registry, which `ENTITY_HOVER_DETECT` dispatches, plus
// `IRInput.MouseButton` — the values an `onEntityClicked` handler's `button`
// argument compares against. Handler signatures: hovered / unhovered
// `fn(entityId)`, clicked `fn(entityId, button)`, right-click `fn()` (fires on
// every right press, hovered or not). Each registrar returns the handler id
// `removeEntityHandler` takes.
//
// Register from the main script state only — the registry keeps the function
// as a `sol::protected_function` ref for the world's lifetime, and a function
// captured on a coroutine thread would later be called through that thread.
//
// Binds only the keys still unset, each on its own: a creation that sets any
// of them — before or after this call — keeps its copy, and a re-run is a
// no-op.
inline void bindEntityEvents(LuaScript &script) {
    sol::state &lua = script.lua();
    if (!lua["IRInput"].valid()) {
        lua["IRInput"] = lua.create_table();
    }
    sol::table input = lua["IRInput"];

    if (!input["MouseButton"].valid()) {
        sol::table mouseButton = lua.create_table();
#define IR_BIND_CLICK_BTN(name)                                                                    \
    mouseButton[#name] = static_cast<lua_Integer>(IRComponents::EntityClickButton::name)
        IR_BIND_CLICK_BTN(LEFT);
        IR_BIND_CLICK_BTN(RIGHT);
#undef IR_BIND_CLICK_BTN
        input["MouseButton"] = mouseButton;
    }

    const auto bindUnlessSet = [&input](const char *key, auto fn) {
        if (!input[key].valid()) {
            input[key] = std::move(fn);
        }
    };
    using IRComponents::C_EntityEventHandlers;
    bindUnlessSet("onEntityHovered", [](sol::protected_function fn) -> lua_Integer {
        return IREntity::singleton<C_EntityEventHandlers>().addOnHovered(std::move(fn));
    });
    bindUnlessSet("onEntityUnhovered", [](sol::protected_function fn) -> lua_Integer {
        return IREntity::singleton<C_EntityEventHandlers>().addOnUnhovered(std::move(fn));
    });
    bindUnlessSet("onEntityClicked", [](sol::protected_function fn) -> lua_Integer {
        return IREntity::singleton<C_EntityEventHandlers>().addOnClicked(std::move(fn));
    });
    bindUnlessSet("onRightClick", [](sol::protected_function fn) -> lua_Integer {
        return IREntity::singleton<C_EntityEventHandlers>().addOnRightClick(std::move(fn));
    });
    bindUnlessSet("removeEntityHandler", [](lua_Integer handlerId) {
        IREntity::singleton<C_EntityEventHandlers>().removeHandler(static_cast<int>(handlerId));
    });
}

inline void bindCursorPosition(LuaScript &script) {
    sol::state &lua = script.lua();
    if (!lua["IRInput"].valid()) {
        lua["IRInput"] = lua.create_table();
    }
    sol::table input = lua["IRInput"];
    if (input["mouseWorldPosAt"].valid()) {
        return;
    }

    input["mouseWorldPosAt"] = [](const sol::object &reference) {
        const IRMath::vec3 worldReference =
            requireVec3(reference, "IRInput.mouseWorldPosAt: 'ref'");
        const IRMath::vec3 worldPosition =
            IRRender::mouseWorldPos3DAtIsoDepth(IRRender::canvasIsoDepthOfWorldPos(worldReference));
        return std::make_tuple(worldPosition.x, worldPosition.y, worldPosition.z);
    };
    input["mouseIsoScreen"] = []() {
        const IRMath::vec2 screenPosition = IRRender::mousePosition2DIsoScreenRender();
        return std::make_tuple(screenPosition.x, screenPosition.y);
    };
    input["scrollDelta"] = []() { return IRInput::scrollDelta(); };
    input["scrollOffset"] = []() {
        const IRMath::vec2 offset = IRInput::scrollOffset();
        return std::make_tuple(offset.x, offset.y);
    };
}

} // namespace IRScript::detail

#endif /* LUA_COMMAND_BINDINGS_H */
