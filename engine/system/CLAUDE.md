# engine/system/ — pipeline scheduler

A system is a `SystemManager` record, keyed by `SystemId`, whose tick handlers
run against matching archetypes. The built-in pipelines execute `INPUT` →
`UPDATE` → `RENDER`; singleton-group pipelines run systems in declaration order.

Cross-cutting ECS rules: [`CLAUDE-BASELINE.md`](../../docs/agents/CLAUDE-BASELINE.md).
System-state rules and their register: [`cpp-systems.md`](../../.claude/rules/cpp-systems.md).

## Build and test

```bash
fleet-build --target IrredenEngineTest
fleet-run IrredenEngineTest --gtest_filter='*System*:*Pipeline*'
```

The validation index is [`VALIDATION.md`](../../docs/agents/VALIDATION.md).

## Registration and tick forms

Prefer `registerSystem<N, Components...>` for named C++ systems. It owns one
`System<N>` instance in the system's params slot and detects the required
`tick` plus optional `beginTick`, `endTick`, and `relationTick` members.
`Components...` may contain `Exclude<...>` and access-policy tags.

### Three valid TICK function signatures

`createSystem<Components...>` and `registerSystem<N, Components...>` accept:

```cpp
void tick(C_A &a, const C_B &b);                        // per component
void tick(EntityId id, C_A &a, const C_B &b);           // entity id + components
void tick(const Archetype &, std::vector<EntityId> &,   // whole archetype
          std::vector<C_A> &, std::vector<C_B> &);
```

Use the component form by default, the id form only when the id is required,
and the archetype form for genuine batch work. `const` component types declare
reads to `SystemAccess`; mutable component types declare writes. A `const C`
in the pack is matched and stored as `C`; only the tick sees the const.

### Static residents: the matching policy

[`docs/design/static-residents.md`](../../docs/design/static-residents.md) is the contract. Every lane (`createSystem`, `registerSystem`, `createSystemDynamic`, `executeQuery`, `executeQueryDynamic`) runs `detail::applyStaticExclusion` (`static_exclusion.hpp`) over its declared write set:

- a write to a pose input (`kStaticGuard` `INPUT`) excludes `C_Static`;
- a write to derived pose (`DERIVED`) does too, unless the system is a **deriving system**: it excludes `C_Settled` or carries `GatesSettled`. A deriving system that writes a pose input is a registration assert.
- A runtime-typed system or query counts every included component as written, minus the `readOnly` archetype of `createSystemDynamic` / `executeQueryDynamic`.
- A one-shot query is never deriving: it joins no round, so one that writes derived pose visits no static row even with `Exclude<C_Settled>`, and `GatesSettled` in its pack is a compile error. Thaw the entity first, or change its inputs through a mutator.

So declare a pose component `const` when the tick only reads it. A `GatesSettled` system, or one with `static constexpr bool kWholeNodeTick`, registers its per-archetype `tick` even beside a row-form overload and decides once per node whether to walk a settled node.
`roundsOpened()` / `roundsCompleted()` count complete dispatches of every deriving group in INPUT, UPDATE, RENDER order; any change to pipeline or exclude membership abandons the open round. A whole-node tick reports the rows it iterated with `reportRowsWalked`, the profile report's `Walked`.

### Begin, end, and relation ticks

- `beginTick()` and `endTick()` take no arguments and run once per dispatch
  (per class for a classed system), even when no entities match.
- `relationTick(RelComps &...)` requires matching `RelationParams<RelComps...>`
  and runs once per parent relation group.
- Structural edits from any tick use the deferred entity API; pipeline group
  boundaries flush them.

### Frame systems

`createFrameSystem(name, beginTick, endTick = {})` registers a per-pass hook
with no component pack: it matches no archetype node, so the hooks run once
per pass in list position, entities or not. Use it instead of an empty-tick
system filtered on a component it never reads. It declares no access and runs
`MAIN_THREAD`; `validateAllPipelineGroups` rejects it in a multi-system group
and `replaceSystemBody` rejects it outright. Static-resident policy treats it
as a non-deriving system with no writes.

### Runtime-typed systems and one-shot queries

`createSystemDynamic` accepts resolved include/exclude archetypes and invokes a
`void(ArchetypeNode *)` body once per matching node. The body owns row iteration;
its optional `beginTick` hook runs once before those nodes each dispatch.
Dynamic systems have no `SystemName` registry entry and cannot use
`Concurrency::PARALLEL_FOR` because they have no ranged row binder.

`executeQuery<Components...>` runs the same three tick forms immediately without
registering a system. `executeQueryDynamic` is its whole-node core. Queries are
serial and main-thread-only, do not flush structural changes, and silently do
nothing when no archetype matches. Cadence never gates direct queries.

### Hot reload and lookup

`replaceSystemBody` replaces only a whole-node system's non-empty body. It keeps
the id, filters, params, cadence, concurrency, and pipeline membership unchanged;
row-iterating systems cannot use it.

`findSystem(SystemName)` returns the enum-registered system id;
`findSystemByName(string_view)` returns an id only for one exact record-name match.
Both return `kNullSystemId` on a miss. Treat `0` as a valid id and use only
`kNullSystemId` as the missing sentinel. Registering one enum name to different ids
is a debug assertion failure.

## Per-system parameters

State belongs to the system and has the system's lifetime:

- Preferred: fields on `System<N>`, registered with
  `registerSystem<N, Components...>` and retrieved with
  `getSystemParams<System<N>>(id)`.
- Escape hatch: allocate a `Params` object, capture its raw pointer in the
  `createSystem` callbacks, then transfer ownership with
  `setSystemParams(id, std::move(owner))`.

Use the escape hatch only for an existing system already shaped that way, custom
ownership, or multiple independently owned params objects. Never retain a raw
params pointer across system recreation.

### Don't use function-local `static` for system state

Use a params form above; only constants and reset-on-entry `static thread_local`
scratch are exempt ([`cpp-systems.md`](../../.claude/rules/cpp-systems.md)).

## Pipelines and groups

`registerPipeline(event, systems)` replaces the event's pipeline and gives every
system its own group. `registerPipelineGroups(event, groups)` also replaces it;
groups run sequentially while members of a multi-system group co-execute. Every
group boundary flushes deferred structural changes.

`validateAllPipelineGroups()` runs after registration and rejects a multi-system
group when:

- any member is `MAIN_THREAD`;
- any member is itself `PARALLEL_FOR`;
- two members write the same component; or
- one member writes a component another reads.

`Spawns` and `Destroys` do not conflict by themselves: worker-private deferred
mutation buffers are drained on the main thread at the group boundary. Declare
all extra access with `AlsoReads<...>` / `AlsoWrites<...>` so validation sees it.

Multi-system groups skip `TickObserver` callbacks. A system that needs observer
brackets belongs in a singleton group. With no job manager, a multi-system group
falls back to serial declaration-order dispatch.

### Live pipeline composition

`appendToPipeline`, `insertIntoPipelineBefore`, and
`insertIntoPipelineAfter` add a system as its own singleton group. The insert
forms require a live anchor; adding the same system twice is a debug assertion
failure. Clear the system's old event pipeline before joining it to a different
event, because its cadence state is bound to one event clock.

`clearPipeline(event)` is equivalent to registering an empty pipeline. Pair a
scene-transition clear with the entity-side gameplay reset at a frame boundary;
removing a system from a pipeline makes it inert but does not destroy it.
`executingEvent()` names the active pass, restores nested outer passes, and guards pipeline-replacing services.

## Concurrency and access policy

`Concurrency` is `SERIAL` by default. `MAIN_THREAD` documents a required main
thread. `PARALLEL_FOR` chunks each matched node by `kGrainSize`; the main thread
resolves component columns before workers receive range closures. Archetype
iteration plus begin/end hooks remain serial. Opt in with `kConcurrency` /
`kGrainSize` on `System<N>` or the trailing `createSystem` arguments.

A `PARALLEL_FOR` registration is invalid when it is batch-form, relation-form,
`MainThread`-tagged, or entity-id-form without an explicit `ParallelSafe` tag.
The tag is an audit claim: it does not make manager lookups thread-safe.
If release mode bypasses pipeline-group validation and such a system reaches
`executeSystem` from a worker, dispatch falls back to serial to avoid nested
worker-pool fan-out.

Use `IR_ASSERT_MAIN_THREAD()` at manager-entry APIs that mutate or traverse
non-thread-safe global managers and may be reached from a worker tick. It is a
debug-only assertion and treats a missing job manager as main-thread execution.

## Per-system cadence

Cadence is a pipeline scheduling throttle. `cadence == 1` runs every event tick;
`0` normalizes to `1`. An offset staggers the first run and is normalized into
the cadence range. Declare `kCadence` / `kCadenceOffset` on `System<N>`, pass the
trailing values to `createSystem`, or use the runtime setters.

An off-cadence system skips its entire dispatch: observers, begin/end hooks,
archetype lookup, and row iteration. Group-boundary structural flushes still run.
`executeSystem` and `executeQuery` are ungated.

Use `getAccumulatedTicks(id)` to scale work over skipped event ticks.
`accumulatedDeltaTime(id)` is only for fixed-step `UPDATE`; variable-rate phases
use the tick count directly. Changing cadence re-phases from the last run;
changing offset and re-registering a pipeline re-phase from that system's event
clock.

`getEventTickCount(event)` reads that clock. It advances once at the top of a
pass and holds until the event's next pass, so it is the frame identity for
state one stage publishes and a later stage reads; it never advances for an
event with no registered pipeline.

### Cadence classes

Contract: [`cadence-classes.md`](../../docs/design/cadence-classes.md).
`kCadenceClassed` (or `setSystemCadenceClassed`) dispatches a system, hooks
included, once per due class over its rows tagged `C_CadenceClass<c>`; untagged
rows are class 0, every pass; a class above 0 with no matched row is skipped.
`setCadenceClass(c, cadence, offset)` sets classes 1 to 3 on a per-event clock
every system shares (`cadenceClassDue` / `cadenceClassTicks`); a dispatch reports
its class's `getAccumulatedTicks`. A classed system keeps cadence 1, is not
deriving, relation-form, frame or grouped (asserted), and reports `Name[c]` rows.

## Gotchas

- Every enum-named system needs a `SystemName` entry; missing entries usually
  surface as linker failures.
- Relation callbacks need `RelationParams`; pipeline registration replaces.
