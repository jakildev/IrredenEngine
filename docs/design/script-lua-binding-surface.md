# Lua binding surface — rationale

Why `engine/script/`'s binding surface is shaped the way it is. The rules
themselves live in [`engine/script/CLAUDE.md`](../../engine/script/CLAUDE.md);
the Lua-driven ECS design (CODEGEN vs EVAL, the DSL, the perf-parity gate) is
[`lua-driven-ecs.md`](lua-driven-ecs.md); the command/input surface is
[`lua-input-commands.md`](lua-input-commands.md). This document holds only
rationale that is still true of the code.

## Runtime and exceptions

The VM is LuaJIT 2.1 in Lua 5.1 mode. Per-archetype Lua ticks are stable inner
loops, which is the shape the trace compiler handles well; the perf story is
the "Retrospective" section of `lua-driven-ecs.md`. sol2 detects LuaJIT through
`LUAJIT_VERSION`, so bindings need no runtime-specific code.

sol2's default for LuaJIT lets a C++ exception unwind through the VM with the
platform unwinder, and the message is lost on the way: `sol::error::what()`
reports `"C++ exception"`. `SOL_EXCEPTIONS_ALWAYS_UNSAFE` makes sol2's
trampoline catch `std::exception` in-process and forward `what()` through
`lua_error`, so a `protected_function` result carries the real message. The
"unsafe" name is sol2's; here it is the safer setting. LuaJIT is built with
`LUAJIT_UNWIND_EXTERNAL` independently, so a binding that wants propagation can
flip the sol2 macro without rebuilding LuaJIT.

sol2 compiles its type checks on Lua values only when `SOL_ALL_SAFETIES_ON` is
set, and it reads the macro at its first include. A `#define` in a header
therefore depends on include order: a source file that reached sol2 another way
first would compile every binding unchecked, and a `nil` written to a `vec3`
member would be read through a null userdata pointer. The macro also selects
the bodies of inline templates, so two source files that disagree break the
one-definition rule. The `sol2` CMake target carries it for that reason, which
also covers `ir_lua_codegen`, a consumer that does not link the script library.
With it on, `sol::function` is `sol::protected_function`. One call shape differs
from the unchecked type: several return values are requested as `call<A, B>()`,
because `call<std::tuple<A, B>>()` asks Lua for a single value.

What leaving sol2 for an engine-owned layer would cost, with a tested
prototype and the measured compile-time share, is in
[`sol2-exit-cost.md`](sol2-exit-cost.md).

## Three component declaration kinds

A Lua-typed component (runtime `IRComponent.register`) is one
`IComponentDataLuaTyped` with a native vector per field, so a field read is a
typed index, never a per-frame `sol::table` lookup. A codegen'd component and a
hand-written C++ component are ordinary C++ types. The `IREntity.*Lua*` field
accessors cast to `IComponentDataLuaTyped`; unchecked, that cast on a C++-typed
impl is undefined behavior, so the accessors check and raise with a message
naming the supported path instead.

Both column views answer `:getField`/`:setField`, so a tick body written with
them, the shape the codegen DSL lowers, runs under CODEGEN and under EVAL.
`LuaTypedColumnView` reads its named native columns. `LuaCppColumnView` takes
the row layout from the member pointers `registerType` receives and loads or
stores a `float`, `int32` or `bool` field through a LuaJIT FFI view of the
column; any other field goes through its usertype property and is read as a
copy. `:setField` checks the value itself, against the member type or against
the Lua type the property reads as, because a `*FromLua` setter would store a
default for a wrong type; a property write through `:at(i)` keeps that default.
Only a property that then reads as `nil`, such as `C_TextStyle.font`, takes `nil`.
The array element accessors remain on the Lua-typed view only: a codegen'd
array field has no property, so a body that uses `:getElem` or `:setElem` on it
runs under CODEGEN alone.

Attaching a C++-typed component from Lua needs a factory because the entity
core will not append a default row for one (some engine components delete
their default constructor). A codegen'd component's `bindLuaType` registers a
`default-construct → apply overrides → setComponent<T>` factory; unknown keys
and mismatched values are ignored, matching the EVAL path's row writer. A
hand-written component opts in explicitly.

In codegen coexistence the runtime `IRComponent.register` call for a name the
codegen registry already registered returns the existing handle. Registering
it again would create a parallel `IComponentDataLuaTyped` under the same name
and split archetype storage. The C++-side registration does not populate the
modifier field registry, which is why codegen'd fields have no `bindingId`.

## Packed vector fields

A packed `vec3`/`ivec3` column is byte-identical to a hand-written C++ `vec3`
field, so Lua-defined and C++ components round-trip math fields through the
same `{x, y, z}` table convention. A quaternion is a `vec4` engine-wide
(`.w` is the scalar), so `quat` and `quaternion` are tag aliases rather than a
second storage type. The `vec4` default is the identity quaternion because
rotation is the primary consumer; a plain 4-vector author passes an explicit
default. The friendly table read allocates, which is why hot paths use scalar
fields.

For a C++ component, a bare `&C_Foo::vec_` member pointer compiles but is dead
from Lua: `IRMath::vec3`/`vec4` are not registered usertypes, so Lua can
neither build a value to assign nor read the userdata it gets back. The
`sol::property` getter/setter over tables is the working shape.

## Codegen emission

**Alphabetical fields.** Lua hash iteration order is unspecified, so the tool
sorts fields by name to keep the generated header reproducible.

**Per-run registry namespaces.** Every run once emitted
`registerCodegenComponents` under one name. Distinct definitions survived only
while each stayed small enough to inline at its call site; once one was emitted
out of line, `linkonce_odr` merging kept an arbitrary winner and callers ran
another run's components. Putting each run's registry in its own namespace
makes the names distinct, so correctness no longer depends on the optimizer.
The using-directive keeps existing call sites resolving because qualified
lookup unions using-directed namespaces when the enclosing namespace declares
no such name. A keyword-shaped run id is rejected by the tool because otherwise
the error surfaces inside the generated header, pointing away from the call
that named it.

**Link-time name claims.** `IRComponents::C_X`, `bindLuaType<C_X>`, and its
attach factory are keyed by the authored component name, which namespacing
cannot separate. Each run therefore defines one external-linkage
`C_X_declared_by_more_than_one_codegen_run_in_this_binary` constant, so two runs
declaring the same component fail at link time with the cause in the symbol
name. The definition lives in the run's companion `<stem>_claims.cpp`, not the
header, so including a header from several TUs contributes one definition and
the diagnostic keeps a single meaning. `test/script/lua_component_codegen_second_tu.cpp`
locks the multi-TU case.

**Per-row tick lambdas.** The codegen tick drops the canonical outer loop and
lowers column ops to per-row references, producing the engine's default
per-component tick signature — the only one compatible with `PARALLEL_FOR`. A
body that does not fit that shape is rejected rather than lowered to a batch
form the concurrency validator would refuse. A `local a = arch.C:at(i)` that is
only read, and never read after a write to the same column, lowers to a
`const auto&` alias instead of a copy; any binding the emitter cannot prove
read-only stays by value, which is safe because the DSL forbids `a.field = v`.

**Statement bindings.** A small set of void engine setters is callable as a
bare statement so a system that computes a render parameter under CODEGEN can
also apply it, instead of stranding the application step in EVAL or a C++
bridge. Each entry names its header, emitted only when a body uses it.

**Unimplemented, by design until needed.** Codegen systems register by string
name through `IRSystem::createSystem<...>` rather than a generated `SystemName`
partial; the id lives in the same space and works with pipelines. The emitted
`kEvalSystemNames[]` is a prepared hook for a startup check that every declared
EVAL system actually registered; nothing reads it yet. `vec2`, string formatting,
and enum-member folding in tick bodies are open DSL gaps.

## EVAL concurrency

An EVAL tick is a `sol::protected_function` call into LuaJIT, and both sol2 and
LuaJIT's GC are single-threaded, so running one on a worker thread is unsound.
The runtime shim downgrades `PARALLEL_FOR` to `MAIN_THREAD` and logs once per
system so the request is visible. CODEGEN bodies are native and go through the
same template-time validator as hand-written systems.

## Hot-reload

`IRSystem.replaceSystemBody` on a Lua system reseats the captured
`sol::protected_function` inside the existing body lambda through a shared
pointer, keeping the archetype view and column-view setup intact. The C++
`IRSystem::replaceSystemBody` replaces the system record's `tick_` directly; both go through
`SystemManager::replaceSystemBody`. Component schemas are fixed at
registration, so re-registering a name creates a new system id rather than
migrating archetypes.

## Mode strings

The `mode` field and the component `type` tags are strings read by both the
runtime and the build-time tool, which makes them schema. They are the two
recorded deviations in [`cpp-lua-enums.md`](../../.claude/rules/cpp-lua-enums.md).
Unknown values in either layer are errors because a silent fallback hides a
typo until the missing system is noticed much later.

## Engine service bindings

**Overlap events** are keyed by layer pair and held in `DISPATCH_LUA_OVERLAP`'s
state, so a destroyed entity simply stops producing contacts and no handler
refers to a dead entity. Enter and exit are derived per pair. The dispatcher
reads `C_ContactBuffer`, which `COLLISION_NOTE_PLATFORM` creates and fills
whether or not the dispatcher is registered.

**Sim clock** events are polled flags raised on the firing tick, matching the
events-as-components model; names are registry keys because a world has a
handful of cycles and timers.

**`IRSave`** values cross by `sol::type` inspection, not a Lua-spelled enum, so
`cpp-lua-enums` does not apply. Stores live in the per-user data directory so
they survive a bundle reinstall; the registry is captured in the binding
lambdas and dies with the `sol::state`.

**`IRPersist`** glue calls `IRWorld::saveWorld`/`loadWorld`, so Scripting links
`IrredenEngineWorld`, closing a static-library cycle with World. CMake repeats
both archives on the link line so single-pass linkers (GNU ld, mingw) rescan
World; Apple's multi-pass linker would otherwise hide a missing link. Snapshot
paths are raw because snapshots are tool artifacts. `loadWorld` does not reset
because the caller owns when the world is cleared.

**`IRDebug`** takes 0..1 colors to match the C++ overlay API argument for
argument, so overlay code ports line for line. `clear()` is not bound because
the flush owns clearing and a mid-frame clear would drop other systems' draws.
Vector arguments are type-checked per vector type before the `*FromLua` helper
runs, since the helpers default silently. A circle ring always closes: counts
that divide the cos/sin table use it and others evaluate the angle directly.

**Widgets.** A Lua `onClick` lives in `WIDGET_LUA_DISPATCH`'s session state keyed
by widget id, not in a component, and fires the frame `fireAction_` pulses — the
same lifetime contract as overlap handlers. `makePanel`'s `zOrder` is script
data, so it is clamped with a warning rather than asserted; the clamp is plain
code and holds in release builds.

**Render glue** tables are created behind a validity check so a creation's own
`IRRender` entries survive. The GUI draws rasterize through `subImage2D`, which
orders correctly against the per-frame clear in Metal's command buffer.

## Prefab spawn

The schema is versioned from the first release so editor-emitted prefabs stay
loadable; unknown top-level keys are ignored so a newer field does not break an
older loader. `rotation_mode` takes the enum integer so the authoring surface
cannot drift from the C++ enum.

Spawn order: rig and voxel attachment, then declarative `components` factories,
then `setup`, so `setup` observes and may overwrite declaratively attached
components. A non-table `components` value is treated as absent. Any failure
destroys the partial entity and spawned children.

`bind_point_overrides` merges into the rig's bind points field by field; an
unknown name adds a bind point. Spawn converts the rig's BIND chunk into
`C_BindPoints` beside `C_JointHierarchy`. `IREntity.bindPoint` composes the
joint chain root first (quaternion multiply, translation rotated by the chain)
and applies the point's local transform; without a hierarchy it returns the
local transform. A per-tick consumer should cache the resolved transform in a
component.

How a `voxel_ref` becomes components (SHAPES children, the DENSE
`C_VoxelSetNew`, headless staging) is owned by
[`engine/prefabs/irreden/voxel/CLAUDE.md`](../../engine/prefabs/irreden/voxel/CLAUDE.md)
§"Prefab.spawn voxel_ref → ECS components". A malformed dense payload yields an
empty component and no attach, so an unreadable asset is recoverable.

## LuaLS definition generation

The engine commits LuaLS `---@meta` definitions for its runtime-bound Lua API
under `engine/script/lua_definitions/`. `.luarc.json` loads that directory, so
an editor gets completion for tables, enum members, usertypes, and constructors
without maintaining a parallel globals allowlist.

## Why the source is a runtime dump

Bindings are assembled through direct table assignments, macros, loops over
C++ registries, sol2 usertypes, and World-owned callbacks. A source scanner
cannot recover all of those names. `IRLuaApiDump` therefore constructs a real
World, installs the complete engine binding pack, and asks the live `LuaScript`
for a deterministic JSON description. The dump records names and stable enum
values only; function signatures and runtime-dependent values are deliberately
outside the format.

`LuaScript` snapshots the Lua standard-library surface before the first engine
binding. Dumping omits that baseline but retains keys that engine code later
adds to an existing baseline table. Usertype fields come from sol2's live
storage keys, including members attached after registration.

## Regenerate and check

Build and run the engine-owned dumper, then generate the committed files:

```bash
fleet-build --target IRLuaApiDump
fleet-run --env IR_LUA_API_DUMP=/tmp/irreden-lua-api.json IRLuaApiDump
python3 scripts/lua_api_definitions.py /tmp/irreden-lua-api.json \
  --out engine/script/lua_definitions
```

Check mode makes drift fail without writing files. It also verifies that
`.luarc.json` loads the output and no longer carries `diagnostics.globals`:

```bash
python3 scripts/lua_api_definitions.py /tmp/irreden-lua-api.json \
  --out engine/script/lua_definitions --check \
  --binder-source engine/script/src/lua_api_dump_main.cpp
```

The binder-source check is the inventory ratchet. A new top-level scripting
binder or prefab `*_lua.hpp` must be included and named by `IRLuaApiDump`.

The dump carries names, not contracts. A function whose signature leaves
something unsaid gets its prose in `FUNCTION_DOCS` in the generator, which emits
it above the definition; the same check fails when that function is unbound.

## Creation definitions

A creation that registers through `IREngine::registerLuaBindings` can use the
same hook without changing its executable. `IR_LUA_API_DUMP` must be an absolute
path because engine initialization changes the working directory before the
dump hook runs. Run that executable with the variable set, retain an engine-only
dump as the baseline, and generate
only the creation's additions into its own LuaLS library directory:

```bash
python3 scripts/lua_api_definitions.py /tmp/creation-lua-api.json \
  --baseline /tmp/irreden-lua-api.json --out path/to/creation/lua_definitions
```

Bindings installed after `IREngine::init` returns are too late for this dump;
register them through `IREngine::registerLuaBindings` when they belong in the
authoring surface.

## Checking creation Lua

`scripts/lua_api_check.py` runs LuaLS over every tracked creation script with
these definitions as its library and fails on an undefined global or an
undefined field of an API table or of an object its constructor returns. LuaLS
reports a field only on a value of a named class, which is why the generator
emits `---@class` above every table.

A name a creation binds from its own C++, or registers from Lua and reads back
as `IRComponent.<name>`, is not in the engine definitions. Declare it in a
tracked `lua_definitions/` directory inside that creation. A field added to an
engine table is one class line and one line per field:

```lua
---@meta

---@class IREntity
---@field spawnRock any
```

`scripts/lua_api_check_baseline.json` holds the names that had no such
declaration when the check landed. It only shrinks.

## Dump schema

Schema version 1 is a JSON object with `schema: 1` and a `globals` table node.
Every node has one kind:

- `table`, whose `members` map names to child nodes;
- `function`, `integer`, `number`, `string`, or `boolean`;
- `enum`, whose `members` map names to stable integer values;
- `usertype`, whose `members` list the live sol2 storage keys.

Keys and output files sort lexically. Dumps contain no checkout paths,
addresses, timestamps, or component ids. Only enum values are emitted as
literals; every other scalar is represented by its type.
