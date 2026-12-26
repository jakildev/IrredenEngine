#ifndef LUA_SCRIPT_H
#define LUA_SCRIPT_H

#define SOL_ALL_SAFETIES_ON 1
#include <sol/sol.hpp>
#include <stdexcept>

#include <irreden/ir_math.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/script/ir_script_types.hpp>
#include <irreden/script/lua_archetype_view.hpp>
#include <irreden/script/lua_binding_traits.hpp>
#include <irreden/script/lua_component_data.hpp>
#include <irreden/script/path_grants.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace IRWindow {
struct FileDialogRequest;
struct FileDialogResult;
} // namespace IRWindow

namespace IRScript {

struct LuaTypedComponentField {
    std::string name_;
    LuaFieldType type_;
    int count_ = 1; // elements per row; above 1 for an inline array
};

// One `IRComponent.register`ed component. Holds no sol objects: LuaScript
// closes its state before its other members destruct.
struct LuaTypedComponentInfo {
    std::string name_;
    IREntity::ComponentId componentId_;
    std::vector<LuaTypedComponentField> fields_;
};

class LuaScript {
  public:
    LuaScript();
    LuaScript(const char *filename);

    ~LuaScript();

    inline sol::state &lua() {
        return m_lua;
    }

    sol::table getTable(const char *name);
    std::expected<void, std::string> scriptFile(const char *filename);

    // Bind the Lua-driven ECS surface — IRComponent.{register,bindField},
    // IREntity.{addLuaComponent,getLuaComponent,removeLuaComponent,
    // hasLuaComponent}, and IRSystem.registerSystem with archetype-batched
    // dispatch. Idempotent; safe to call multiple times.
    // Required for any creation that registers Lua-defined components
    // or Lua-defined systems. See docs/design/lua-driven-ecs.md and
    // engine/script/CLAUDE.md.
    void bindLuaDrivenEcs();

    // Bind IRText.Size, IRText.VoxelFacing, IRText.measure (free text) and
    // IRText.measureCaption (widget text), extending an existing IRText table
    // (a non-table IRText raises). Idempotent;
    // bindLuaDrivenEcs() calls it, so a creation that replaces IRText
    // afterwards must call it again.
    void bindLuaText();

    // Bind the input + command surface — IRCommand.{bindPrefab,
    // createCommand, fire, fireByName, CommandName}, IRInput.{InputType,
    // ButtonStatus, Key, Modifier, GamepadButton, GamepadAxis}, and the
    // entity hover/click handlers IRInput.{onEntityHovered, onEntityUnhovered,
    // onEntityClicked, onRightClick, removeEntityHandler, MouseButton}, and cursor
    // readers IRInput.{mouseWorldPosAt, mouseIsoScreen}, and the file-drop poll
    // IRInput.droppedFiles, which grants the paths it returns to this script's
    // confined readers. Idempotent (each detail
    // bind helper guards on its own bound-table key). Required
    // for any creation that wants to declare commands or bind input from
    // Lua. See docs/design/lua-input-commands.md and engine/script/CLAUDE.md
    // for the surface contract.
    void bindLuaCommands();

    // Bind only the integer-backed IRInput enum tables shared with
    // bindLuaCommands(). This leaves IRCommand and entity-event registration
    // unavailable to hosts that need key constants but not command creation.
    void bindLuaInputEnums();

    // Bind the opt-in fog service. Extends an existing IRFog table, replaces
    // engine-owned keys, preserves custom keys, and rejects a non-table
    // collision. See engine/script/CLAUDE.md "Engine service bindings".
    void bindLuaFog();

    // Bind the opt-in world-scoped undo service. The history singleton owns
    // protected Lua closures and is destroyed while this VM is still alive.
    void bindLuaUndo();

    // Bind the opt-in scene state machine and create its INPUT apply system.
    // State systems are created by the host and only their pipeline lists are swapped.
    void bindLuaScene();

    // Bind the opt-in world-scoped live settings registry. Lua registrations
    // share the same rows and callbacks used by the C++ settings menu.
    void bindLuaSettings();

    // Bind the contextual hover-help calls onto IRGui without requiring the
    // rest of the widget surface.
    void bindLuaHoverHelp();

    // Bind the opt-in secondary-viewport service onto IRRender
    // (createViewport, setViewportRect/Camera/Focus/Visible/Subject,
    // getViewportSubject, destroyViewport). Extends an existing IRRender
    // table and rejects a non-table collision. See engine/script/CLAUDE.md
    // "Engine service bindings".
    void bindLuaViewport();

    // Bind the opt-in canvas draw service as the `IRCanvas` table: text,
    // voxel text, rectangles, borders and images queued onto any named canvas
    // at a composite depth, plus `createLayer`. Needs `CANVAS_DRAW` in RENDER
    // to show anything (`framebufferImage`, which draws into the main
    // framebuffer, needs `IMAGE_TO_FRAMEBUFFER`). Extends an existing IRCanvas
    // table and rejects a non-table collision. `IRCanvas.loadImage` reads only
    // under the image base; the no-arg form uses the run directory. See
    // engine/script/CLAUDE.md "Engine service bindings".
    void bindLuaCanvasDraw();
    void bindLuaCanvasDraw(const std::filesystem::path &imageBase);

    // Bind root-relative text file access. Paths that resolve outside the
    // root are rejected; an absolute path is readable (never writable) only
    // when pathGrants() holds it. The no-arg form uses the run directory.
    void bindLuaFiles();
    void bindLuaFiles(const std::filesystem::path &root);

    // Bind the opt-in native open panel as the `IRDialog` table: `open{...}`,
    // `Mode`, `Status`. Extends an existing IRDialog table and rejects a
    // non-table collision. Every path the user picks is granted to this
    // script's confined readers. See engine/script/CLAUDE.md "Engine service
    // bindings" and docs/design/native-file-dialog.md.
    void bindLuaFileDialog();

    // What `IRDialog.open` calls to show the panel. `World` installs the
    // engine's; without one the call returns UNSUPPORTED.
    using FileDialogInvoker =
        std::function<IRWindow::FileDialogResult(const IRWindow::FileDialogRequest &)>;
    void setFileDialogInvoker(FileDialogInvoker invoker) {
        m_fileDialogInvoker = std::move(invoker);
    }
    const FileDialogInvoker &fileDialogInvoker() const {
        return m_fileDialogInvoker;
    }

    // The absolute paths this script's confined readers accept. Only C++
    // adds to it; `IRDialog.open` does so for what the user picked and
    // `IRInput.droppedFiles` for what the user dropped on the window.
    PathGrants &pathGrants() {
        return m_pathGrants;
    }

    // Bind creation and asset discovery under a trusted checkout root.
    // Lua paths are relative to this root and cannot escape it.
    void bindLuaCatalog(const std::filesystem::path &toolRoot);

    // Rebind IRSave so its stores live under @p directory instead of the
    // per-user data dir bindLuaDrivenEcs() uses.
    void bindLuaSave(const std::filesystem::path &directory);

    // Bind the synthetic-input surface — IRInput.KeyMouseButtons,
    // IRInput.ButtonStatuses, and IRInput.{beginSyntheticInput,
    // isSyntheticInputActive, injectButton, injectMouseMove, injectScroll,
    // injectFileDrop}, plus IRInput.droppedFiles.
    // Idempotent. Extends the IRInput table without displacing the short-name
    // tables populated by bindLuaCommands(). Used by behavior-smoke tests and
    // headless harnesses: a script holding it can act as the user, an injected
    // file drop's path grant included, so a creation that runs scripts it does
    // not trust leaves it unbound. See engine/input/CLAUDE.md "Synthetic input".
    void bindLuaInput();

    // Writes the C++-bound Lua surface as deterministic JSON for the LuaLS
    // definition generator. The baseline captured before engine bindings is
    // excluded, while keys added later to a baseline table remain visible.
    void writeApiDump(const std::filesystem::path &path);

    // Set the creation-default mode used by
    // `IRSystem.registerSystem({...})` when the call has no explicit
    // `mode = "..."` field. Mirrors the build-time
    // `IR_LUA_ECS_DEFAULT_MODE` CMake cache var; creations using the
    // codegen pipeline call this with
    // `IRScript::CodegenRegistry::kDefaultEcsMode` after
    // `registerCodegenComponents()` so runtime dispatch matches
    // build-time dispatch. Default is `EVAL` so creations that don't
    // touch the codegen pipeline keep working without ceremony. Can be
    // changed before any `IRSystem.registerSystem` call fires; later
    // calls observe the new value.
    void setEcsDefaultMode(EcsMode mode) {
        m_ecsDefaultMode = mode;
    }
    EcsMode ecsDefaultMode() const {
        return m_ecsDefaultMode;
    }

    // On (the default), `IRComponent.register` for a name a C++ component
    // binds returns that component's handle — the codegen coexistence path,
    // where the build-time tool and the runtime read the same `.lua` file.
    // Off, the call raises instead. A host whose scripts the codegen never
    // consumes turns it off so a script cannot silently adopt an engine
    // component under its own schema.
    void setCodegenCoexistence(bool enabled) {
        m_codegenCoexistence = enabled;
    }

    // Register a prefab system NAME so the Lua side's
    // `IRSystem.systemId(SystemName.NAME)` can return its SystemId.
    // Returns the id the `SystemManager` registry already holds for NAME,
    // else calls `IRSystem::createSystem<NAME>()` once. Re-calling for the
    // same NAME is therefore a no-op (it returns the registered id), so a
    // creation may safely call it from multiple binding sites — only the
    // first actually creates the system. Mirrors the `registerType` /
    // `registerTypesFromTraits` shape.
    template <IRSystem::SystemName N> IRSystem::SystemId registerPrefabSystem() {
        const IRSystem::SystemId existing = IRSystem::findSystem(N);
        if (existing != IRSystem::kNullSystemId) {
            return existing;
        }
        return IRSystem::createSystem<N>();
    }

    template <IRSystem::SystemName... Ns> void registerPrefabSystems() {
        (registerPrefabSystem<Ns>(), ...);
    }

    // True when the C++ component type registered with `luaName`
    // (typically the binding's `registerType<T>("C_Foo")`) was already
    // recorded by a prior `registerType` call. Used by Lua systems to
    // resolve component names against the lua_component_pack the
    // creation has bound.
    bool hasComponentLuaName(const std::string &luaName) const {
        return m_componentByLuaName.find(luaName) != m_componentByLuaName.end();
    }

    // Returns the `ComponentId` recorded for `luaName`, or
    // `IREntity::kNullComponent` if no C++ component type with that
    // Lua name has been registered.
    IREntity::ComponentId componentIdByLuaName(const std::string &luaName) const {
        auto it = m_componentByLuaName.find(luaName);
        if (it == m_componentByLuaName.end()) {
            return IREntity::kNullComponent;
        }
        return it->second;
    }

    // Every component `IRComponent.register` created on this state, in
    // registration order — the C++ side of `IRComponent.list()`. C++-typed
    // components, including a codegen'd name the register call hands back,
    // are absent.
    const std::vector<LuaTypedComponentInfo> &luaTypedComponents() const {
        return m_luaTypedComponents;
    }

    // `entity`'s row of an `IRComponent.register`ed component as a
    // field-name-keyed table — the C++ side of `IREntity.getLuaComponent`.
    // Nil when the entity lacks it or `componentId` is not Lua-typed.
    sol::object readLuaTypedComponent(IREntity::EntityId entity, IREntity::ComponentId componentId);

    // Default-construct a C++-typed component, apply the optional
    // Lua overrides table field-by-field, and attach it via the templated
    // `IREntity::setComponent<T>`. The entity core deliberately refuses to
    // default-row a C++-typed component through `addComponentDynamic` (some
    // have deleted default ctors), so this is how a codegen'd component
    // becomes reachable from `IREntity.addLuaComponent` / `deferredCreate`.
    using ComponentAttachFn =
        std::function<void(IREntity::EntityId, const sol::optional<sol::table> &)>;

    // Record the attach factory for `componentId`. Called once per
    // codegen'd component from the emitted `registerCodegenComponents()`;
    // a hand-written `*_lua.hpp` component may opt in the same way.
    // Per-`LuaScript` (World lifetime) because ComponentIds are per-World
    // runtime allocations — a process-static registry would key stale ids
    // across World re-creation.
    void registerComponentAttachFactory(IREntity::ComponentId componentId, ComponentAttachFn fn) {
        m_componentAttachFactories[componentId] = std::move(fn);
    }

    // Returns the column accessor pair registered for the C++ component
    // with `componentId`, or nullptr if the component does not have a
    // Lua binding (Lua-defined components go through
    // `LuaTypedColumnView` instead and do not appear in this map).
    const LuaCppColumnAccessor *cppColumnAccessor(IREntity::ComponentId componentId) const {
        auto it = m_cppColumnAccessors.find(componentId);
        if (it == m_cppColumnAccessors.end()) {
            return nullptr;
        }
        return &it->second;
    }

    template <typename T> void registerTypeFromTraits() {
        static_assert(kHasLuaBinding<T>, "Lua binding specialization missing for this type.");
        bindLuaType<T>(*this);
    }

    template <typename... Types> void registerTypesFromTraits() {
        (registerTypeFromTraits<Types>(), ...);
    }

    template <typename Enum>
    void registerEnum(
        const char *name, std::initializer_list<std::pair<std::string_view, Enum>> values
    ) {

        m_lua.new_enum<Enum>(name, values);
    }

    // Records a usertype registered through raw sol2 new_usertype. Prefer
    // registerType for normal bindings; this is the metadata bridge for the
    // few registrations whose construction shape cannot use that helper.
    template <typename T> void recordUsertypeMetadata(const std::string &name) {
        IR_ASSERT(hasUsertypeStorage<T>(), "Lua usertype '{}' must be registered first", name);
        m_usertypeLuaNames.try_emplace(std::type_index{typeid(T)}, name);
        m_usertypeMemberEnumerators.insert_or_assign(name, [](lua_State *state) {
            const int top = lua_gettop(state);
            std::vector<std::string> members;
            auto storage = sol::u_detail::maybe_get_usertype_storage<T>(state);
            if (storage) {
                members.reserve(storage->string_keys.size());
                for (const auto &[key, unused] : storage->string_keys) {
                    (void)unused;
                    members.emplace_back(key.data(), key.size());
                }
            }
            lua_settop(state, top);
            return members;
        });
    }

    // Registers `T` as a Lua usertype. A repeat for an already-registered `T`
    // (under any name) is refused with a warning: the requested members are
    // not applied, and the returned handle is the existing registration.
    // Letting it through would strip `T`'s metatables at the next GC cycle
    // — see engine/script/CLAUDE.md "Usertype ownership". A `T` registered
    // through raw `lua().new_usertype` asserts here unless its metadata was recorded.
    template <typename T, typename... Constructors, typename... KeyValuePairs>
    sol::usertype<T> registerType(const std::string &name, KeyValuePairs... keyValuePairs) {
        IR_ASSERT(sizeof...(Constructors) > 0, "At least one constructor must be specified");

        if (hasUsertypeStorage<T>()) {
            auto existing = m_usertypeLuaNames.find(std::type_index{typeid(T)});
            IR_ASSERT(
                existing != m_usertypeLuaNames.end(),
                "registerType(\"{}\"): the C++ type is already registered through raw "
                "new_usertype; register it through registerType only",
                name
            );
            if (existing != m_usertypeLuaNames.end()) {
                IRE_LOG_WARN(
                    "registerType(\"{}\"): the C++ type is already registered as \"{}\"; keeping "
                    "that registration (a second new_usertype strips its metatables at the next "
                    "GC)",
                    name,
                    existing->second
                );
                return m_lua[existing->second];
            }
        }

        IR_LOG_INFO("Registering lua type {}", name);
        auto usertype =
            m_lua.new_usertype<T>(name, sol::constructors<Constructors...>(), keyValuePairs...);
        recordUsertypeMetadata<T>(name);

        // Components that have a Lua binding (`*_lua.hpp` specializing
        // `kHasLuaBinding<T> = true`) get their Lua-visible name +
        // column-row accessors recorded so dynamic systems can resolve
        // them by name and expose their columns to a Lua tick body.
        if constexpr (kHasLuaBinding<T>) {
            recordComponentLuaName<T>(name, keyValuePairs...);
        }

        return usertype;
    }
    // template <typename T, typename... Args, typename... KeyValuePairs>
    // void registerType(
    //     const std::string& name,
    //     KeyValuePairs... keyValuePairs
    // ) {
    //     IR_LOG_INFO("Registering lua type {}", name);
    //     IR_ASSERT(sizeof...(Args) > 0, "Arguments for type constructor cannot be empty");

    //     m_lua.new_usertype<T>(name,
    //         sol::constructors<T(Args...)>(),
    //         keyValuePairs...
    //     );
    // }

    template <typename... Components> void registerCreateEntityFunction(const char *funcName) {
        if (!m_lua["IREntity"].valid()) {
            m_lua["IREntity"] = m_lua.create_table();
        }
        m_lua["IREntity"][funcName] = [](Components... components) {
            IREntity::EntityId entity = IREntity::createEntity(components...);
            return IRScript::LuaEntity{entity};
        };
    }

    template <typename... UserComponents, typename... TagComponents>
    void registerCreateEntityFunctionWithTags(const char *funcName, TagComponents... tags) {
        if (!m_lua["IREntity"].valid()) {
            m_lua["IREntity"] = m_lua.create_table();
        }
        m_lua["IREntity"][funcName] = [tags...](UserComponents... components) {
            IREntity::EntityId entity = IREntity::createEntity(components..., tags...);
            return IRScript::LuaEntity{entity};
        };
    }

    template <typename... Components> void registerCreateEntityBatchFunction(const char *funcName) {
        static_assert(
            sizeof...(Components) > 0,
            "LuaScript::registerCreateEntityBatchFunction requires at least one component"
        );
        if (!m_lua["IREntity"].valid()) {
            m_lua["IREntity"] = m_lua.create_table();
        }
        auto wrappedFunction = wrapCreateEntityBatchWithFunctions<Components...>();
        m_lua["IREntity"][funcName] = wrappedFunction;
    }

  private: //----------------------------------------------------------------
    // Lua-name → ComponentId for C++ components that have a Lua
    // binding (populated by `registerType` when `kHasLuaBinding<T>`).
    // Lua-defined components go through `EntityManager`'s
    // `m_pureComponentTypes` directly; this map only covers C++ types.
    std::unordered_map<std::string, IREntity::ComponentId> m_componentByLuaName;
    // ComponentId → Lua-visible name, for both C++-bound and Lua-typed
    // components. Diagnostics only — the attach / accessor error paths name
    // the offending component instead of printing a bare numeric id. Kept
    // separate from `m_componentByLuaName` (C++ types only), which the
    // coexistence carve-out in `IRComponent.register` keys off.
    std::unordered_map<IREntity::ComponentId, std::string> m_componentLuaName;

    // ComponentIds registered through `IRComponent.register` — i.e.
    // backed by an `IComponentDataLuaTyped` impl. The `IREntity.*Lua*`
    // accessors `static_cast` `IComponentData*` to that type, which is UB
    // for any other impl, so every such cast is gated on membership here.
    // Excludes the coexistence carve-out's early-return (that path returns
    // an existing C++-typed handle and registers no Lua-typed impl).
    std::unordered_set<IREntity::ComponentId> m_luaTypedComponentIds;

    bool m_codegenCoexistence = true;

    // Ordered record of the same components, with their field schemas.
    std::vector<LuaTypedComponentInfo> m_luaTypedComponents;

    // Prefab component factories registered for those components; the
    // process-wide factory registry outlives this script, so the destructor
    // unregisters them.
    std::vector<std::string> m_prefabFactoryNames;

    // ComponentId → attach factory for C++-typed components,
    // populated by the codegen-emitted `registerCodegenComponents()`.
    std::unordered_map<IREntity::ComponentId, ComponentAttachFn> m_componentAttachFactories;

    // Per-C++-component-id row accessor pair (read + replace) used by
    // `LuaCppColumnView` so a Lua system tick can read or overwrite a
    // typed column row without templating the column view on T.
    // Pointers into this map are handed to view objects on a per-tick
    // basis; std::unordered_map references are stable across rehash,
    // so this is safe.
    std::unordered_map<IREntity::ComponentId, LuaCppColumnAccessor> m_cppColumnAccessors;

    // Shared by every EVAL system, so all of them run one copy of the compiled
    // accessors. Holds Lua references: released before `m_lua` closes.
    LuaCppColumnViews m_cppColumnViews;

    // Per-Lua-system shared sol::protected_function reference. The
    // dynamic-system body lambda captures the shared_ptr; replacing the
    // pointed-to function via `*it->second = newFn` rebinds every future
    // invocation of the same SystemId — no re-create, no archetype change,
    // no entity migration. Only Lua-defined systems (registered via
    // `IRSystem.registerSystem`) have an entry; C++ systems and prefab
    // systems are absent, so `IRSystem.replaceSystemBody` rejects their
    // ids with a Lua error rather than silently no-oping.
    std::unordered_map<IRSystem::SystemId, std::shared_ptr<sol::protected_function>>
        m_luaSystemTicks;

    // Creation-default ECS mode (CODEGEN vs EVAL). Read by
    // `IRSystem.registerSystem({...})` when the call has no explicit
    // `mode` field. EVAL by default so creations that don't use the
    // codegen pipeline keep working without ceremony. Codegen-using
    // creations call
    // `setEcsDefaultMode(IRScript::CodegenRegistry::kDefaultEcsMode)`
    // after `registerCodegenComponents()` so the runtime mirrors the
    // build-time default driven by `IR_LUA_ECS_DEFAULT_MODE`.
    EcsMode m_ecsDefaultMode = EcsMode::EVAL;

    // Per-system one-shot dedupe of the
    // "PARALLEL_FOR requested under EVAL — forced to MAIN_THREAD"
    // warning. Specs that re-register on hot-reload would otherwise
    // log every call; one log per system name is enough to surface
    // the misuse.
    std::unordered_set<std::string> m_warnedParallelForEvalSystems;

    // Tracked so a second registration raises rather than silently shadowing the prior table.
    std::unordered_set<std::string> m_luaEnumNames;

    // C++ type → Lua name of every usertype `registerType` registered, so a
    // refused repeat can hand back the existing registration.
    std::unordered_map<std::type_index, std::string> m_usertypeLuaNames;

    // Lua path keys present before the first engine binding and live sol2
    // storage readers for every registered usertype.
    std::unordered_set<std::string> m_luaApiBaselinePaths;
    std::map<std::string, std::function<std::vector<std::string>(lua_State *)>>
        m_usertypeMemberEnumerators;

    PathGrants m_pathGrants;
    FileDialogInvoker m_fileDialogInvoker;

    // Declared last so it destructs first: lua_close() runs before any
    // closure-captured state is gone. Mirrors the
    // invariant in world.hpp where m_lua leads so EntityManager outlives
    // Lua — here the direction is flipped because the constraint is
    // "lua_close before captured-map destruction" inside LuaScript itself.
    sol::state m_lua;

    // Wires `IRSystem.registerSystem` and the column-view usertypes into
    // the Lua state while keeping Lua-driven ECS initialization singular.
    void bindLuaDrivenSystems();
    void captureApiBaseline();

    // Attach `componentId` to `entity`, routing on how the component
    // is stored — attach factory (C++-typed / codegen'd) first, then the
    // `addComponentDynamic` + `writeRowFromTable` path (Lua-typed). Raises a
    // `sol::error` naming the supported paths when neither applies, so the
    // engine-side `appendDefaultRow` assertion is unreachable from Lua.
    // Shared by `IREntity.addLuaComponent` and `deferredCreate`'s flush.
    void attachComponentFromLua(
        IREntity::EntityId entity,
        IREntity::ComponentId componentId,
        const sol::optional<sol::table> &overrides
    );

    // Attach-or-replace: `entity`'s row ends as the schema defaults overlaid
    // with `overrides`, whether or not it already had the component, where
    // `attachComponentFromLua` keeps an existing Lua-typed row's unnamed
    // fields. No-op when `entity` is dead or unplaced.
    void replaceComponentFromLua(
        IREntity::EntityId entity,
        IREntity::ComponentId componentId,
        const sol::optional<sol::table> &overrides
    );

    // True when `componentId` can be attached from Lua by id — i.e.
    // `attachComponentFromLua` will not raise.
    bool isLuaAttachable(IREntity::ComponentId componentId) const {
        return m_componentAttachFactories.find(componentId) != m_componentAttachFactories.end() ||
               m_luaTypedComponentIds.find(componentId) != m_luaTypedComponentIds.end();
    }

    // The error to throw, prefixed with `context`, when `componentId` is not
    // `isLuaAttachable`. The deferred verbs check when called: a raise inside
    // the flush drain would have no Lua frame to land in.
    sol::error
    notLuaAttachableError(IREntity::ComponentId componentId, const std::string &context) const;

    // Raises unless `componentId` is Lua-typed. The `IREntity.*Lua*`
    // read/write accessors cast to `IComponentDataLuaTyped`; a C++-typed
    // component reaching that cast is undefined behavior.
    void requireLuaTypedComponent(IREntity::ComponentId componentId, const char *accessor) const;

    // Lua-visible name recorded for `componentId`, or `component id <N>`
    // when none was recorded. Diagnostics only.
    std::string componentDisplayName(IREntity::ComponentId componentId) const;

    // True once `new_usertype<T>` has run on this state. Keys on sol2's
    // usertype storage, which only registration creates; the registry
    // metatable name is not a usable signal, because pushing a
    // not-yet-registered `T` creates a bare one.
    template <typename T> bool hasUsertypeStorage() {
        lua_State *state = m_lua.lua_state();
        const int top = lua_gettop(state);
        // The miss path of maybe_get_usertype_storage leaves its probe on the stack.
        const bool registered = sol::u_detail::maybe_get_usertype_storage<T>(state).has_value();
        lua_settop(state, top);
        return registered;
    }

    template <typename Member> static constexpr LuaColumnScalar columnScalarOf() {
        if constexpr (std::is_same_v<Member, float>) {
            return LuaColumnScalar::FLOAT;
        } else if constexpr (std::is_same_v<Member, std::int32_t>) {
            return LuaColumnScalar::INT32;
        } else if constexpr (std::is_same_v<Member, bool>) {
            return LuaColumnScalar::BOOL;
        } else {
            return LuaColumnScalar::NONE;
        }
    }

    template <typename Member> static bool columnFieldHolds(const sol::object &value) {
        if constexpr (std::is_integral_v<Member> && !std::is_same_v<Member, bool>) {
            if (value.get_type() != sol::type::number) {
                return false;
            }
            const double number = value.as<double>();
            return number >= static_cast<double>(std::numeric_limits<Member>::min()) &&
                   number < static_cast<double>(std::numeric_limits<Member>::max()) + 1.0 &&
                   number == IRMath::floor(number);
        } else {
            return value.is<Member>();
        }
    }

    template <typename T, typename Member>
    static LuaColumnField makeColumnField(Member T::*member) {
        LuaColumnField field{.scalar_ = columnScalarOf<Member>()};
        field.holds_ = &columnFieldHolds<std::remove_cv_t<Member>>;
        if constexpr (columnScalarOf<Member>() != LuaColumnScalar::NONE) {
            field.address_ = [member](IREntity::IComponentData *data, int row) -> void * {
                auto *typed = IREntity::castComponentDataPointer<T>(data);
                return std::addressof(typed->dataVector[row].*member);
            };
        }
        field.copy_ =
            [member](sol::state_view lua, IREntity::IComponentData *data, int row) -> sol::object {
            auto *typed = IREntity::castComponentDataPointer<T>(data);
            return sol::make_object(lua, std::remove_cv_t<Member>{typed->dataVector[row].*member});
        };
        return field;
    }

    // Walks the (name, binding) pairs of a `registerType` call and records the
    // member pointers among them. Other bindings are reached as properties.
    template <typename T, typename Key, typename Binding, typename... Rest>
    static void recordColumnFields(
        LuaCppColumnAccessor &accessor, const Key &key, const Binding &binding, const Rest &...rest
    ) {
        if constexpr (
            std::is_member_object_pointer_v<Binding> &&
            std::is_convertible_v<const Key &, std::string>
        ) {
            using Member = std::remove_reference_t<decltype(std::declval<T &>().*binding)>;
            if constexpr (std::is_copy_constructible_v<Member>) {
                accessor.fields_[key] = makeColumnField<T, Member>(binding);
            }
        }
        if constexpr (sizeof...(Rest) >= 2) {
            recordColumnFields<T>(accessor, rest...);
        }
    }

    // Builds the row and field accessors for C++ component types with
    // Lua bindings and records them under the type's `ComponentId`.
    template <typename T, typename... KeyValuePairs>
    void recordComponentLuaName(const std::string &name, const KeyValuePairs &...keyValuePairs) {
        auto &em = IREntity::getEntityManager();
        IREntity::ComponentId componentId = em.getComponentType<T>();
        m_componentByLuaName.emplace(name, componentId);
        m_componentLuaName.emplace(componentId, name);

        LuaCppColumnAccessor accessor;
        accessor.reader_ =
            [](sol::state_view lua, IREntity::IComponentData *data, int row) -> sol::object {
            auto *typed = IREntity::castComponentDataPointer<T>(data);
            return sol::make_object(lua, std::ref(typed->dataVector[row]));
        };
        accessor.copyReader_ =
            [](sol::state_view lua, IREntity::IComponentData *data, int row) -> sol::object {
            if constexpr (std::is_copy_constructible_v<T>) {
                auto *typed = IREntity::castComponentDataPointer<T>(data);
                return sol::make_object(lua, T{typed->dataVector[row]});
            } else {
                throw sol::error{"the component cannot be copied, so neither 'at' on a 'reads' "
                                 "column nor 'getField' can return a value that owns its data"};
            }
        };
        accessor.replacer_ =
            [](sol::state_view, IREntity::IComponentData *data, int row, const sol::object &value) {
                auto *typed = IREntity::castComponentDataPointer<T>(data);
                if (auto opt = value.as<sol::optional<T>>()) {
                    typed->dataVector[row] = *opt;
                }
            };
        accessor.storage_ = [](IREntity::IComponentData *data) {
            auto &rows = IREntity::castComponentDataPointer<T>(data)->dataVector;
            LuaColumnStorage storage{.stride_ = sizeof(T)};
            if (rows.empty()) {
                return storage;
            }
            storage.firstRow_ = rows.data();
            void *firstWord = nullptr;
            static_assert(sizeof(rows) >= sizeof(firstWord));
            std::memcpy(&firstWord, static_cast<const void *>(&rows), sizeof(firstWord));
            if (firstWord == storage.firstRow_) {
                storage.firstRowSlot_ = &rows;
            }
            return storage;
        };
        accessor.hasMember_ = [](lua_State *state, const std::string &member) {
            const int top = lua_gettop(state);
            auto storage = sol::u_detail::maybe_get_usertype_storage<T>(state);
            const bool found = storage && storage->string_keys.contains(member);
            lua_settop(state, top);
            return found;
        };
        if constexpr (sizeof...(KeyValuePairs) >= 2) {
            recordColumnFields<T>(accessor, keyValuePairs...);
        }
        m_cppColumnAccessors[componentId] = std::move(accessor);

        // Only if bindLuaDrivenEcs() ran first — that table is the gate.
        if (m_lua["IRComponent"].valid()) {
            sol::table handle = m_lua.create_table();
            handle["typeName"] = name;
            handle["componentId"] = static_cast<lua_Integer>(componentId);
            m_lua["IRComponent"][name] = handle;
        }
    }

    template <typename Component>
    ComponentFunction<Component> wrapLuaFunction(sol::protected_function function) {
        return [function](IREntity::CreateEntityCallbackParams params) {
            sol::protected_function_result result = function(params);

            if (!result.valid()) {
                sol::error err = result;
                IRE_LOG_ERROR("Error in protected_function_result: {}", err.what());
                throw std::runtime_error(err.what());
            }

            Component component = result;
            return component;
        };
    }

    template <typename> using ProtectedFunctionFor = sol::protected_function;

    template <typename... Components> auto wrapCreateEntityBatchWithFunctions() {
        IR_LOG_INFO("Creating entity batch with {} components", sizeof...(Components));
        return [this](IRMath::ivec3 partitions, ProtectedFunctionFor<Components>... functions) {
            std::vector<IREntity::EntityId> entities = IREntity::createEntityBatchWithFunctions_Ext(
                partitions,
                {},
                wrapLuaFunction<Components>(functions)...
            );
            std::vector<IRScript::LuaEntity> luaEntities;
            luaEntities.resize(entities.size());
            for (std::size_t i = 0; i < entities.size(); ++i) {
                luaEntities[i].entity = entities[i];
            }
            return luaEntities;
        };
    }
};
} // namespace IRScript

#endif /* LUA_SCRIPT_H */
