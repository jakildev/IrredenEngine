# engine/

Core engine static libraries. Everything here is shared by every creation.
Before editing code here, read [`docs/agents/CODE-CONVENTIONS.md`](../docs/agents/CODE-CONVENTIONS.md).

## Module include discipline

- `engine/include/irreden/ir_engine.hpp` is the **single top-level entry
  point** for creations. It constructs the `World` and drives init.
- Each module also exposes its own `ir_*.hpp` header at
  `engine/<module>/include/irreden/ir_<module>.hpp`.
- Creation-side includes follow the canonical
  [`creations/CLAUDE.md` Gotchas](../creations/CLAUDE.md#gotchas): prefer module
  entry points and keep the documented public-header exceptions narrow.
  Private engine implementation headers remain off limits to creations.
- Dependency direction is the six layers of `engine/layers.json`, lowest
  first: foundation, kernel, service, prefab, composition, app. An include
  targets its own layer or a lower one, and inside an ordered layer only a
  module listed before it; `scripts/lint_include_layering.py` ratchets it
  ([design](../docs/design/module-layering.md)).
- **A module below the prefab layer includes no prefab header**, in
  `include/` or in `src/`; a `.cpp` is not exempt. A break takes one of the
  design's five remedies (§"The rule for a prefab include"): move the type
  down, move the code up, invert through a hook, split the header, or drop.

## CLI args go through `IRArgs`, never a hand-rolled `strcmp` loop

`engine/include/irreden/ir_args.hpp` is the declarative argument framework, and
the engine **owns the parse**: `IREngine::args()` is a process-global
`IRArgs::Parser` pre-loaded with the engine-common args (`--auto-screenshot`,
`--auto-record`, `--auto-record-realtime`, `--exit-after-frames`,
`--auto-profile`, `--config-preset`, `--worker-threads`, `--window-mode`,
`--subdivision-mode`, `--base-subdivisions`) plus a free `--help` /
`-h`. `IREngine::init(argc, argv)`
calls `args().parse(argc, argv)` as its **first action**, before any window /
GL / Metal init, so `--help` is instant and headless-safe.

- **No custom flags?** Just call `IREngine::init(argc, argv)` — the target gets
working `--help` / `--auto-screenshot` / `--auto-record` / `--auto-record-realtime` / `--config-preset` /
  `--exit-after-frames` / `--worker-threads` / `--window-mode` / `--subdivision-mode` /
  `--base-subdivisions` with no parser code at all, read back via
  `IREngine::args().autoScreenshotWarmupFrames()` / `.autoRecordFrames()` / `.autoRecordRealTime()` /
  `.exitAfterFrames()` / `.configPreset()` / `.workerThreads()` / `.windowMode()` /
  `.subdivisionMode()` / `.baseSubdivisions()`. The four config overrides need no read-back in
  the target: `init` applies them to `WorldConfig` itself (`--worker-threads`: `-1` auto, `0`
  inline-serial, `N` workers; absent = `IRArgs::kWorkerThreadsUnset`, config
  value stands; `--window-mode` falls back to the `IR_WINDOW_MODE` env var that
  `ir-run` exports for unattended runs — `engine/window/CLAUDE.md` "Window
  modes"; subdivision names are `none|position|position_only|full`, with both middle spellings
  mapping to `POSITION_ONLY`; `--base-subdivisions` below 1 is ignored; a target setter after
  `init` wins).
- **`--auto-profile [N]`** (bare = 300, `.autoProfileFrames()`,
  `.autoProfileBare()` distinguishes the bare form):
  `IREngine::gameLoop()` enables frame timing and closes after N render frames,
  which writes `save_files/profile_report.txt`. A creation can hold that count
  with `IREngine::holdAutoProfileWindow()` and start it from the next frame
  with `IREngine::restartAutoProfileWindow()`; a held window never closes the
  run by itself, so its creation owns the timeout. `--exit-after-frames` remains
  an independent cap. It is the one **shadowable** arg: a target's
  own declaration of that name replaces the engine's whole (`.isShadowed(...)`),
  `.autoProfileFrames()` reads 0 and the target owns timing and exit. Any other
  duplicate name still asserts.
- **Capture wire-up:** `IREngine::appendCaptureSystems(renderPipeline, kShots)` appends
  the `--auto-screenshot` cycler and the `--auto-record` clip from the parsed
  counts, before `registerPipeline`; `engine/video/CLAUDE.md` covers the
  multi-table and Lua-callback cases that keep the `IRVideo` calls.
- **Custom flags?** Register them on `IREngine::args()` (`.flag` / `.integer` /
  `.number` / `.string` / `.optionalInt` / `.numbers` for a fixed-count float
  list like `--sweep-yaw <from> <to> <n>` / `.enumValue` for a value validated
  against a fixed allowed set like `--debug-overlay <none|ao|shadow>`) **before**
  `IREngine::init(argc, argv)`, then read them back via
  `IREngine::args().getFlag(...)` / `.getFloats(...)` / `.getEnum(...)` etc. The single engine parse covers common + custom flags,
  so `--help` aggregates everything.
- **Standalone tool (no engine loop)?** Construct your own
  `IRArgs::Parser(desc, IRArgs::Common::NONE)` — that drops the engine-common
  args (so `--help` advertises only the tool's flags, and `--worker-threads`
  is an unknown-arg error there) and lets you declare
  ordered positionals with `.positional(name, help)` / `.variadic(name, help,
  minCount)`, read back via `getPositional(...)` / `positionalArgs()`. The
  parser has no engine dependencies, so the tool compiles `engine/ir_args.cpp`
  directly and stays standalone (`tools/img_diff`, `tools/jitter_probe`,
  `cmake/lua_codegen`).

Value-taking args accept both `--name value` and `--name=value`. `--help`
prints the auto-generated usage and `exit(0)`; an unknown arg or bad positional
count prints an error + usage and `exit(2)`. `--describe-args` (every parser,
`--help` wins over it) prints the JSON launch descriptor and `exit(0)`;
`irreden_args_descriptor(<target>)` writes it beside the exe at build time
(`docs/design/engine-launcher.md` "Launch descriptor"). `creations/demos/fog_demo/main.cpp`
is the reference adoption.

Do **not** add a new `for (i…) std::strcmp(argv[i], "--foo")` parse loop to a
target — every engine arg goes through `IRArgs`.

## `SystemName` enum is authoritative

Every prefab system that uses the `System<NAME>::create()` template pattern
must have its `NAME` added to `IR_SYSTEM_NAMES` in
`engine/system/include/irreden/system/ir_system_types.hpp`. If you add a new prefab
system under `engine/prefabs/**/systems/` and the enum value doesn't exist,
the specialization won't link. Add the name **first**.

## System-owned state lives on `System<N>` itself

Prefer the **member-on-`System<N>`** form for system-owned state — declare
the params as fields on the `System<N>` specialization, hooks (`tick`,
`beginTick`, `endTick`, `relationTick`) as named member functions, and
register via `IRSystem::registerSystem<N, Components...>("Name")`. The
explicit `Params` + `setSystemParams` form remains supported as an escape
hatch. See [`engine/system/CLAUDE.md`](system/CLAUDE.md) "Per-system
parameters" for both shapes and the migration story.

## Lua-driven ECS uses build-time codegen by default

CODEGEN is the production runtime for Lua-defined components and systems
— the build-time tool at `cmake/lua_codegen/` emits typed C++ struct +
`IRSystem::createSystem<...>` specialisations from `.lua` schemas, so
per-row work runs at native speed. EVAL (LuaJIT-backed sol2 dispatch via
`bindLuaDrivenEcs()`) is the dev-iteration opt-out: per-system via
`mode = "eval"` in the Lua source, or per-creation via
`-DIR_LUA_ECS_DEFAULT_MODE=EVAL` for a hot-reloadable build flavor. See
`engine/script/CLAUDE.md` "Per-system mode override + CODEGEN/EVAL
coexistence" for the DSL subset, the per-system override, the
CMake flag, and the hot-reload-only-in-EVAL contract.

## `createEntity` auto-attaches transform components

`IREntity::createEntity(...)` implicitly adds `C_LocalTransform` and
`C_WorldTransform` to every entity, whether you asked for them or
not. The free function detects when the caller supplies one of these
types explicitly and skips the matching default so the caller-
provided value lands cleanly. Consumers read `C_WorldTransform`
(updated by `PROPAGATE_TRANSFORM` from `C_LocalTransform` composed
with the parent chain — see
`engine/prefabs/irreden/common/CLAUDE.md` "SQT transform pair +
propagation"). The legacy `C_Position3D` / `C_PositionGlobal3D` /
`C_Rotation` channel and its `SYSTEM_GLOBAL_POSITION_3D` writer were
retired in T-302; use `C_LocalTransform` + `C_WorldTransform`.

Per-frame additive offsets (idle bob, gizmo nudges, future per-frame
perturbations) travel through the modifier framework's vec3 fields:
`TRANSFORM_TRANSLATION` / `TRANSFORM_SCALE` (folded into
`C_WorldTransform` by `PROPAGATE_TRANSFORM`). Entities that don't
push such offsets don't need `C_Modifiers`. The legacy
`POSITION_OFFSET_3D` / `APPLY_POSITION_OFFSET` channel was retired in
T-300 Phase 2.

## Manager globals

Each manager (`EntityManager`, `SystemManager`, `RenderManager`, etc.) is
stored as a global pointer (`g_entityManager`, `g_systemManager`, ...). The
manager's own constructor stamps it (`g_entityManager = this;`) and its
destructor clears it if still pointing at itself; `World` assigns nothing —
it owns every manager as a member in dependency order, so member order IS
the deterministic set/clear order. The `ir_<module>.hpp`
entry points wrap access via free functions (`IREntity::getEntityManager()`).
**Do not hold references or raw pointers to managers across frames outside
of World's lifetime.**

**Managers are torn down when `gameLoop()` returns.** `IREngine::gameLoop()`
resets `g_world` as soon as `World::gameLoop()` exits (#2528), so every manager
destructor runs there — deterministically, with `main` still on the stack and
the graphics driver still loaded — instead of at process-exit static
destruction (#2031). The practical contract for a creation: **engine access
after `IREngine::gameLoop()` returns is unsupported.** `main` should read only
its own state (exit codes, file-scope counters) past that point; every
`get*Manager()` accessor and `IREngine::getWorld()` asserts on the cleared
global in debug builds, and is undefined in release.

Full global-state pattern catalog + the header-global ban:
[`.claude/rules/cpp-globals.md`](../.claude/rules/cpp-globals.md).
