# engine/script/ — LuaJIT 2.1 via sol2

Rationale: [`script-lua-binding-surface.md`](../../docs/design/script-lua-binding-surface.md)
and [`lua-driven-ecs.md`](../../docs/design/lua-driven-ecs.md).

## Lua runtime: LuaJIT 2.1

Lua 5.1 plus `bit` and `jit` (`ffi` is closed to scripts). No `goto`, `<const>`/`<close>`, `bit32` (use
`bit`), `math.type`, or integer subtype: a whole-number float default
(`x = 0.0`) infers as `int32`, so write `x = { type = "float", default = 0 }`.
Keep `SOL_EXCEPTIONS_ALWAYS_UNSAFE` on `IrredenEngineScripting`, or a C++ exception reaches Lua as a bare `"C++ exception"`.
`SOL_ALL_SAFETIES_ON` comes from the `sol2` target, never from a source file; it makes `sol::function` protected, so check its result.

## The binding-trait pattern

A C++ component is Lua-visible only through a sibling `component_<name>_lua.hpp`
specializing `kHasLuaBinding<C_Foo>` and defining `bindLuaType<C_Foo>`. A
creation lists its types in `lua_component_pack.hpp`; unlisted types are hidden.

- The `registerType` name is the literal class name and the `IRComponent.C_Foo`
  handle key. Call `bindLuaDrivenEcs()` first, or the handle is never written, then
  `registerStandardBindings(script)`.
- **C++-component field writes:** bind scalars as member pointers; math fields
  (`{x,y,z[,w]}` via `*FromLua`, ref `C_LocalTransform`) and range-limited enums (a
  throwing setter, ref `C_VoxelSetNew.lodMin`) as `sol::property`. `setAt` writes rows.
- **Usertype ownership:** never re-register `LuaEntity` or `_IRLuaCppColumnView`/
  `_IRLuaTypedColumnView` (`bindLuaDrivenEcs` owns them). A second `new_usertype<T>` (pinned
  sol2) strips `T`'s `__index` at the next GC: `registerType` warns and refuses; raw won't.

## Lua-defined components (`IRComponent.register`)

`IRComponent.register("Hp", { current = 100, max = { type = "float", default = 100 } })`
declares native per-field columns in the C++ `ComponentId` space.

- **Type inference:** integer → `int32`, fractional → `float`, string, bool,
  function. Tags: `int32`, `float`, `bool`, `string`, `table` (opaque
  opt-in), `vec3`, `ivec3`, `vec4` (`quat`/`quaternion` alias it). `count = K`
  (1..64) makes an `int32`/`float` array. A nested short-form table raises.
- A duplicate name raises; a C++-bound one returns its handle unless
  `setCodegenCoexistence(false)`. `IRComponent.list()` lists the Lua-typed rest.
- Scalar `int32`/`float`/`bool` fields expose `C.fields.<f>.bindingId` for
  `IRModifier`; others get `kInvalidFieldId`.
- In a system tick use `deferredCreate`/`deferredDestroy`/`deferredDestroyTree`,
  `deferredSetComponent`, or `deferredRemoveComponent`; wrap builders, rebuilds,
  and the `setParent` family in `deferredCall(fn)`, which runs at the next
  main-thread flush. The binding contract is in
  [`lua_script.cpp`](src/lua_script.cpp); callback errors are logged, not raised.

### Packed vector fields

Reads allocate `{x,y,z[,w]}` tables; writes take a table or IRMath userdata.
`vec4` defaults to identity; `vec2` is unsupported. CODEGEN reads
`.x/.y/.z[/.w]` and writes `vec3.new(...)` (`ivec3`, `vec4`).

### Two-tier accessor contract

`addLuaComponent(e, C, overrides)` and `getLuaComponent` build string-keyed
tables: setup and inspection. Per tick, resolve `C.fields.f.index` once and
call `getLuaField(e, C, idx)` / `setLuaField(e, C, idx, v)`.

### Which view do I get, and what can I call on it?

| Declared as | Tick column view | `*LuaField`, `getLuaComponent` | Attach from Lua | `bindingId` |
|---|---|---|---|---|
| Codegen'd (`register` in an `irreden_lua_codegen` source) | `LuaCppColumnView`: `:getField`/`:setField(i, "f")`, `:at(i)`, `:setAt(i, C.new(...))` | raise | ✓ | ✗ |
| Lua-typed (`register` at runtime) | `LuaTypedColumnView`: `:getField`/`:setField(i, "f")`, `:getElem`/`:setElem(i, "f", k)`, `:getRow`/`:setRow` | ✓ | ✓ | scalars |
| Hand-written `*_lua.hpp` | `LuaCppColumnView` | raise | via `registerComponentAttachFactory` | ✗ |

`removeLuaComponent`, `hasLuaComponent`, `IREntity.singleton` work for all three. On a C++ column in EVAL,
`:getField`/`:setField` on a `float`, `int32` or `bool` member pointer is an inline load or store that relies on
LuaJIT's compiler; other fields take the property and read as copies. A bad row, field or value raises.
`:*Elem` there needs `mode = "codegen"`.

## Lua-defined enums (`IREnum.register`)

`IREnum.register("DeviceType", { "EFFECT", "SYNTH" })` returns a 0-based table
at `IREnum.DeviceType`. Invalid/duplicate input raises; a typo reads `nil`
([`cpp-lua-enums.md`](../../.claude/rules/cpp-lua-enums.md)). CODEGEN ticks cannot use members.

## Build-time codegen of Lua-defined components (CODEGEN mode)

`irreden_lua_codegen(...)` emits each component and its binding, plus `registerCodegenComponents`, `registerCodegenSystems`, and `kDefaultEcsMode`.

- **Field types:** `int32`, `float`, `bool`, `string`, `vec3`, `ivec3`, `vec4`; others
  fail codegen. **Field order is alphabetical** (struct and `C.new`, which omits arrays).
- The registry is `IRScript::CodegenRegistry::<run id>` (default: output
  stem). Qualify when including two runs; override invalid/duplicate ids.
- `C_Foo_declared_by_more_than_one…` at link: rename one.

### CODEGEN system bodies

A codegen source's `IRSystem.registerSystem` lowers to a per-row lambda. All else is a build error:

- One top-level `for i = 0, arch.length - 1 do`. Inside, `for k = <int>, <int or math.min(int32 expr, <int>)>` (max 1024 trips) may `break`; no other loop or jump.
- Lua-defined rows, by handle or literal: `:at`/`:setAt`/`:getField`/`:setField`,
  `:getElem`/`:setElem` (dynamic index asserts), `C.new`, arithmetic (no `^`; int32 `%` literal), comparisons, `if`, single-target `local`.
- Numbers are int32 or float: an integer literal must fit int32, int32 `+` wraps, mixed
  `min`/`max`/`clamp` arguments become float. Bools and numbers never mix, `==` included; conditions and `and`/`or`/`not` operands must be bool.
- `kIntrinsicRegistry`: value calls in expressions; `isStatement_` setters as statements.
- `arch.entityAt(i)` only feeds `IREntity.deferredSetComponent(e, C, { f = expr }?)` and
  `deferredRemoveComponent(e, C)`; this run declares `C`.
- C++-bound access needs a `kEngineComponentRegistry` row: `:getField`/`:setField`
  on the whitelist above; read-only rows go under `reads`. Upvalues,
  metatables, `require`, varargs, `nil`, and string operations need EVAL.

### Per-system mode override + CODEGEN/EVAL coexistence

`mode = "eval"`/`"codegen"` overrides the default; other values raise. Build default: `DEFAULT_MODE`, else `-DIR_LUA_ECS_DEFAULT_MODE` (`CODEGEN`). Runtime default: `LuaScript::setEcsDefaultMode` (`EVAL`). With codegen, initialize `bindLuaDrivenEcs()`, `registerCodegenComponents(lua)`, `setEcsDefaultMode(kDefaultEcsMode)`, `registerCodegenSystems()`, then `scriptFile`, or systems register twice. `registerSystem` returns the generated id only after that registration; a missing or duplicate name returns 0, which can also be the first host-created system's real id.

### Lua-only creation host and navigation

`irreden_lua_creation(<target> SCRIPTS ...)` hosts a creation with no C++; use
`IRPipeline` and `IRCapture` as documented in
[`lua_creation_host.hpp`](include/irreden/script/lua_creation_host.hpp). Setup may
use `IRNav` and `IRSpatial.setQueryable`; a CODEGEN body may call
`IRNav.flowX`/`flowY`/`distance`, `IRSpatial.gather`, and `hitX`/`hitY`/`hitZ`.
The full contracts are [`lua_nav_bindings.hpp`](include/irreden/script/lua_nav_bindings.hpp)
and, for `gather`, ["Query surface (Lua)"](../../docs/design/lua-world-space-neighbour-query.md).

## Lua-defined systems (`IRSystem.registerSystem`)

`registerSystem({ name, components, reads?, excludes?, tick, concurrency?, mode? })` returns a `SystemId` for any pipeline.

- Name components by handle (`IRComponent.<name>`, or what
  `IRComponent.register` returned) or string. An unknown string raises at registration; an unset `IRComponent.<name>` is `nil` and drops out (codegen errors). A listed one is written unless under `reads` (`:at` copies, writes raise); pose writers never match a [static resident](../../docs/design/static-residents.md); registering `C_Static` installs `IRStatic` (`freeze`, `thaw`, `resettle`, `isStatic`, `isSettled`, `stats`).
- `tick` runs once per matched archetype over `arch.length`, `arch.entityAt(i)`,
  and the column views.
- `arch.entityAt(i)` is a number for deferred calls; wrap it with
  `LuaEntity.new(id)` for `hasLuaComponent`, `getLuaComponent`,
  `addLuaComponent`, `removeLuaComponent`, `getLuaField`, or `setLuaField`.
- `concurrency` takes `IRSystem.Concurrency.*`; EVAL runs `PARALLEL_FOR` as
  `MAIN_THREAD`. No begin/end ticks yet.
- `IRSystem.replaceSystemBody(id, fn)` swaps an EVAL Lua system's tick; other
  ids raise. The component filter is fixed at registration.

## Pipeline composition (`IRSystem.registerPipeline`, `IRSystem.SystemName`)

`IRSystem.systemId(IRSystem.SystemName.X)` and `IRSystem.findSystem` both read the `SystemManager` registry, so either finds any `createSystem<X>` stage.
`systemId` raises on a miss; `findSystem` returns nil on a miss and raises on a typo.

- `registerPipeline` / `registerPipelineGroups` **replace** the event's list; extend one with
  `appendSystem` / `insertSystemBefore/After` ([pipeline docs](../system/CLAUDE.md#live-pipeline-composition)).
- Throttled systems use `setSystemCadence`, `getAccumulatedTicks`, and `accumulatedDeltaTime`.
- `IRSystem.SystemName` bindings derive from `IR_SYSTEM_NAMES`; bind new time events with `IR_BIND_TIME`.

## Engine service bindings

- [`IRUndo`](include/irreden/script/lua_undo_bindings.hpp) owns its Lua closures;
  [`IRSettings`](include/irreden/script/lua_settings_bindings.hpp) is also opt-in.
- **`IRRun`** ([binding](../world/src/run_verdict_lua.cpp), main thread): `fail`
  keeps the first reason, `finish` closes cleanly, `expect`/`pass` track checks, and
  unresolved checks fail at loop end. A vetoed close waits; pre-loop failure skips.
- **`IRScene`** ([binding](include/irreden/script/lua_scene_bindings.hpp)) `define`s
  already-registered system lists once; `request` records a target and `SCENE_APPLY`
  applies it in INPUT. Hooks cannot call `apply`, and `apply` never replaces the
  executing pipeline; errors log. Reset preserves singletons and `C_Persistent` entities.
- `IRAsset.loadVoxelSet` follows the [prefab part anchor rule](../../docs/design/prefab-part-anchor.md).
- [`IRFog`](include/irreden/script/lua_fog_bindings.hpp) setup/EVAL calls retain
  their documented thread, channel, visibility, and pipeline-order contracts. `setVision`, `addVision` and `clearVisions`: see [`setVisionCircle`/`addVisionCircle`](../prefabs/irreden/render/fog_of_war.hpp) (Lua names drop `Circle`).
- `IREngine.handOff` is main-thread blocking handoff under the
  [engine hand-off contract](../../docs/design/engine-hand-off.md).
- [`IRFile`](include/irreden/script/lua_file_bindings.hpp), [`IRCatalog`](include/irreden/script/lua_catalog_bindings.hpp), [`IRSave`](include/irreden/script/lua_persistence_bindings.hpp), and
  [`IRDialog`](include/irreden/script/lua_file_dialog_bindings.hpp) use contained
  roots; absolute paths enter only through the [native dialog](../../docs/design/native-file-dialog.md).
- [`IRModifier`](include/irreden/script/lua_modifier_bindings.hpp) resolved values
  require `registerResolverPipeline()` in UPDATE; cache binding ids in hot code.
- [`IRCollision`](include/irreden/script/lua_collision_bindings.hpp) callbacks need
  `DISPATCH_LUA_OVERLAP` after `COLLISION_NOTE_PLATFORM` in UPDATE.
- [`IRPersist`](include/irreden/script/lua_world_snapshot_bindings.hpp) saves/loads only
  at frame boundaries; call `IRWorld.resetGameplay()` immediately before loading.
- `IRGui.draw*` / [`IRDebug.draw*`](include/irreden/script/lua_debug_overlay_bindings.hpp)
  are immediate: re-issue after `TEXT_TO_TRIXEL` / before `DEBUG_OVERLAY` in RENDER.
- [Widgets](include/irreden/script/lua_widget_bindings.hpp) Lua handlers need `WIDGET_LUA_DISPATCH` after `WIDGET_INPUT`;
  [render](include/irreden/script/lua_render_bindings.hpp),
  [viewports](../../docs/design/secondary-viewport.md), and [audio](include/irreden/script/lua_audio_bindings.hpp) retain their pipeline ordering.
- [`IRCanvas`](include/irreden/script/lua_canvas_draw_bindings.hpp) queues draws for
  `CANVAS_DRAW`; re-issue every frame before it ([layers](../../docs/design/canvas-draw-layers.md)).

## Commands and input (`IRCommand.*`, `IRInput.*`)

`LuaScript::bindLuaCommands()`; [design](../../docs/design/lua-input-commands.md). It binds the action surface too: `IRCommand.registerAction{id, keys, run, ...}`, `invokeAction`, `*ActionKey(s)` mutators returning `ok, IRCommand.BindStatus, conflicts`, `searchActions`; `IRGui.bindAction` badges a control.
It also binds the `IRInput.onEntity*` hover/click handlers ([input prefabs](../prefabs/irreden/input/CLAUDE.md)).
Compose modifiers with `bit.bor`. A `createCommand` body appears in the F1 overlay only with `name`/`description`; `isButtonBound` is modifier-blind. Prefab command Lua keys come from
`IRCommand::kCommandInfo`; runtime binding and firing come from `IRCommand::PrefabCommands`.

## Prefab format (`Prefab.register`, `Prefab.spawn`)

A prefab has optional refs/rotation/canvas/components/setup and v2 `parts`
([schema](../../docs/design/lod-strategy.md), Phase 2); a `voxel_ref` part's [`anchor`](../../docs/design/prefab-part-anchor.md) is an `IRComponent.EntityAnchor.*` integer (absent = CORNER).
v3 adds [nested part parents](../../docs/design/prefab-part-hierarchy.md), while retaining v1/v2 loading.
An `IRComponent.register` name in `components` spawns only in a process that registered it. Contracts: [`prefab_api.hpp`](include/irreden/script/prefab_api.hpp).

## Script output

`LuaScript` binds `print` to `ScriptLog`: one timestamped line per call, arguments
tab-joined verbatim, ordered with engine/client logs, and flushed (load-bearing under redirected stdout and signal death). `io.write` and a bare `sol::state` stay buffered.

## Script resolution

`scriptFile(path)` passes the path to sol2 unchanged; relative paths resolve from cwd ([`BUILD.md`](../../docs/agents/BUILD.md) §"Running an executable").

## Gotchas

- `registerTypeFromTraits<T>()` without its `_lua.hpp` include is a link error.
- `IRScript::*FromLua` (`ir_script_utils.hpp`) default instead of raising, so
  check the type first; `sol::object::is<sol::table>()` is true for userdata.
- Batch-create factories must match C++ arity ([`cpp-ecs-smells.md`](../../.claude/rules/cpp-ecs-smells.md)).
- Destroying `LuaScript` invalidates every Lua handle.
- Bind a lambda whose captures need destruction through `detail::statefulLuaFunction`
  (`ir_script_utils.hpp`): sol2 keys `__gc` by type name, and GCC lambda names collide.
