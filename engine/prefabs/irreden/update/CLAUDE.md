# engine/prefabs/irreden/update/ — physics, animation, particles

Everything that mutates per UPDATE tick: velocity, gravity, drag,
animation, particles, lifetimes, idle/oscillation. Systems here all run
in the `UPDATE` pipeline unless explicitly noted.

## Key components

- `C_Velocity3D` — vec3 in **blocks per second**, not pixels.
- `C_VelocityDrag` — configurable drag, hover damping, post-hover reset (`test/update/velocity_drag_test.cpp`).
- `C_Gravity3D` — direction + magnitude (`test/update/gravity_test.cpp`).
- `C_AnimationClip` — an array of animation phases.
- `C_ActionAnimation` — playback state for the above.
- `C_PeriodicIdle` — sine/easing position offset for drift.
- `C_Lifetime` — integer countdown; destroyed when ≤ 0.
- `C_RotationTarget` — drives local rotation from a normalized control input
  (axis + min/max angle + input value/range + optional easing curve). The
  rotation sibling of `C_GotoEasing3D` (which eases local *position*):
  input-driven, not time-driven — a creation updates `input_` each frame from
  a CC, slider, or any [0,1] signal, and the entity holds the last mapped
  angle when the input is unchanged. Owns the entity's local rotation (writes
  it absolutely); don't pair with `C_AutoSpin` on the same entity. Lua-bindable
  via `component_rotation_target_lua.hpp` — the scalar fields (`input_`,
  `minAngle_`/`maxAngle_`, `inputMin_`/`inputMax_`) are read-write member
  pointers, so a Lua automation lane drives `input_` straight through the
  column view; `axis_` + easing stay constructor-only config.
- `C_AngularVelocity` — a spin that decays to rest (axis + radians-per-frame +
  damping-per-frame). `impulse(axis, rate)` adds to the current spin as an
  angular-velocity vector; the header documents the time to rest (`ticksToRest`, -1 when it never decays or outlasts `kMaxTicksToRest`). Lua-bound
  (`component_angular_velocity_lua.hpp`): `radiansPerFrame` / `dampingPerFrame`
  / `axis` read-write, plus `spin:impulse({x,y,z}, rate)`. Stacks with
  `C_AutoSpin` (Lua-bound via `common/components/component_auto_spin_lua.hpp`,
  which also registers its prefab factory: `components = { C_AutoSpin =
  { axis = { 0, 0, 1 }, radiansPerFrame = r } }`, an omitted field keeping its
  default) on one entity: the steady spin keeps turning while the impulse decays.
- `C_ContactBuffer` — singleton holding every contact of an update, sorted by
  listener, time, then other entity. `C_ContactEvent` names its range and the
  earliest record as its primary; Lua reads the range through
  `IRCollision.contacts(event)`.
- `C_CollisionResponse` — marks a moving body for `COLLISION_RESPONSE`:
  restitution and friction (clamped to [0, 1] by the constructors), `restSpeed_`
  (default 2.0 blocks/s), an optional floor plane `floorZ_` (solid side +z,
  so the box bottom never ends a tick below it) and the output `resting_`.
  Lua: `C_CollisionResponse.new(r, f, restOnSupport[, floorZ])`, `restSpeed`
  (setter clamps to ≥ 0) and read-only `resting`; restitution and friction
  are constructor-only.
- `C_BodyContactResponse` — empty tag: two bodies that both carry it, with
  masks that select each other, stop, push and rest on each other
  ([design](../../../../docs/design/collision-body-response.md)). Saved; Lua `C_BodyContactResponse.new()`.
- `C_PrefabParts` — on a schema-v2 composite prefab root: the parsed parts
  manifest plus one slot per part (live entity, band, resident flag) and the
  tier-settle state. Written by `Prefab.spawn` and `PREFAB_LOD_PARTS` only.

## Key systems (all UPDATE pipeline)

- `PREFAB_LOD_PARTS` — spawns and destroys composite prefab parts as the
  root's resolved tier enters and leaves their bands; `MAIN_THREAD`, after
  `LOD_UPDATE`. Contract: `docs/design/lod-strategy.md` §"Phase 2 — prefab-manifest composition".
- `VELOCITY_3D` — applies velocity over its class's interval. It and both
  collision scans are [cadence-classed](../../../../docs/design/cadence-classes.md).
- `GRAVITY_3D` — accumulates gravity into velocity.
- `VELOCITY_DRAG` — applies drag, hover damping, post-hover reset.
- `ANIMATION_COLOR` — plays an `AnimationClip` on a voxel set via HSV blending.
- `ACTION_ANIMATION` — starts and advances `C_ActionAnimation` clips.
  `beginTick` resolves every live clip into a `ClipComponentTable`, so `tick`
  allocates nothing for a clip lookup (`test/update/action_animation_test.cpp`).
- `LIFETIME` — decrements `C_Lifetime`; destroys entities at zero.
- `COLLISION_NOTE_PLATFORM` (collision domain) — every awake collider queries
  the collider index across workers; each contact lands in `C_ContactBuffer`,
  and a listener's `C_ContactEvent` names its earliest (ties to the lower other
  id). Any solid collider that accepts the listener can be hit; two `C_Static`
  ones never meet. A collider with `C_Velocity3D` is swept over its
  displacement since its class's last build, so it never tunnels; its first
  tick is not swept. A collider built inside another is born touching
  (`C_ContactEvent{true}`): its first overlap is a stay, never an enter.
- `RHYTHMIC_LAUNCH` — launches a grounded `C_RhythmicLaunch` body by its
  impulse every period and lands it on the platform its contact names. A
  grounded body rides the platform it touches, adopting one it was built on
  (grounded from the start, born touching) without a landing, so gravity
  never carries a rest-built block through its platform. The platform under
  such a body is born locked too (`C_SpringPlatform`'s trailing
  `startLocked`): its built pose is its locked pose, so it neither catches
  nor springs at the build (`test/update/rhythmic_launch_rest_test.cpp`).
- `DISPATCH_LUA_OVERLAP` (#1817) — derives sorted, unique pairs from
  `C_ContactBuffer` for Lua `IRCollision.onOverlapEnter/onOverlapExit`
  callbacks. All enters precede all exits; both groups use ascending pair
  order. Holds the `sol::protected_function` handler
  registry keyed by layer pair (session lifetime, freed before the sol::state
  per `world.hpp`'s manager-block ordering). **Register after
  `COLLISION_NOTE_PLATFORM`** in the pipeline; it consumes + clears the batch
  in its own tick (the `IRCollision.*` Lua surface lives in
  `engine/script/CLAUDE.md`; the runnable proof is
  `creations/demos/collision_overlap_demo`).
- `COLLISION_RESPONSE` — bounces, slides and rests bodies on solid AABBs and
  their floor plane. Body: `C_LocalTransform`, `C_WorldTransform`,
  `C_Velocity3D`, `C_ColliderIso3DAABB`, `C_CollisionLayer`,
  `C_CollisionResponse`, no `C_ContactEvent` needed. Solids are indexed solid colliders without `C_CollisionResponse`; only the body's mask is read.
  Up to 64, a bounded index-record list feeds the dispatch; above it, bodies query the grid (tests may set the limit to zero). Slot: after `VELOCITY_3D`,
  `PROPAGATE_TRANSFORM`, and `COLLISION_NOTE_PLATFORM` when present, with **no
  `C_Velocity3D` writer between** — the sweep start is `world − v·dt`.
  Resolves z, x, y, each axis stopping exactly on the nearest face; an
  upward contact slower than `restSpeed_` rests, so rest needs
  `g·dt < restSpeed_`. `C_BodyContactResponse` bodies meet once an update, on
  `BodyContactSolver` (`body_contact_solver.hpp`); `bodyContacts()` counts that work. Resolved listener contacts join the next batch without duplication; `contactTolUlps_` (8) only classifies contacts.
- `BUILD_COLLIDER_INDEX` (collision domain) — keeps the `C_ColliderIndex`
  singleton through `IRPrefab::ColliderIndex::build` (`collider_index.hpp`,
  [design](../../../../docs/design/collision-broad-phase.md)). A `C_Static`
  collider is filed while it settles (`C_ColliderIndexed` holds the record
  it was filed from) and not visited once settled. Every other collider is an
  awake mover, re-binned when its class is due; `setClassCollides` takes a class
  out. `C_ColliderMover` holds its sweep start and record. Slot: right after `PROPAGATE_TRANSFORM`;
  a second build in one update is normally a no-op, and the system asserts on
  that pipeline-order error. A queued wake instead requires a rebuild; movers
  sampled earlier in the update keep their existing sweeps.
- The collision scans and the build count one dispatch's work in `rows_` and
  `pairs_` (read with `getSystemParams`; the response sums per-worker slots in
  `endTick`). The direct path counts its list once in `rows_` and every test in
  `pairs_`; `scripts/perf/collider_controls.py` reads both.
- `PERIODIC_IDLE` — advances per-entity `C_PeriodicIdle` timer.
- `PERIODIC_IDLE_POSITION_OFFSET` — upserts the resolved bob value as a
  vec3 ADD modifier on the entity's `C_Modifiers` each tick via
  `upsertBySourceInPlace` (under the `TRANSFORM_TRANSLATION` field).
  Slot key is `(kNullEntity, TRANSFORM_TRANSLATION, ADD)` — one entry per
  bob-eligible entity, updated in place. No `ticksRemaining_` countdown;
  no `MODIFIER_DECAY` dependency. `PROPAGATE_TRANSFORM` later folds the
  resolved value into `C_WorldTransform.translation_` per the SQT
  formula.
- `AUTO_SPIN_LOCAL_TRANSFORM` — composes `quatAxisAngle(axis, rate)` on
  the left of `C_LocalTransform.rotation_` each tick for entities carrying
  `C_AutoSpin` (axis + radians-per-frame). Place before
  `PROPAGATE_TRANSFORM` so the new rotation propagates to `C_WorldTransform`
  in the same tick — and, for GRID-mode entities, drives
  `REBUILD_GRID_VOXELS` re-rasterization downstream.
- `ANGULAR_VELOCITY_DAMPED` — rotates by `C_AngularVelocity`'s current rate
  (left-composed, like `AUTO_SPIN_LOCAL_TRANSFORM`), then decays the rate and
  snaps it to 0 under `kAngularRestEpsilon`; a rate already under it, or
  non-finite, is zeroed without a turn (`effectiveRate()`). Order: `AUTO_SPIN_LOCAL_TRANSFORM`,
  then this, then `PROPAGATE_TRANSFORM`. `PARALLEL_FOR` — apply impulses from
  another system or a command handler, never from inside this tick.
- `ROTATION_TARGET_LOCAL_TRANSFORM` — maps each `C_RotationTarget`'s
  normalized `input_` (over `[inputMin_, inputMax_]`, through the easing
  curve) onto `[minAngle_, maxAngle_]` and writes it as an **absolute**
  `quatAxisAngle(axis, angle)` into `C_LocalTransform.rotation_`. The
  rotation sibling of `GOTO_3D` (eased local translation). Same ordering
  contract as `AUTO_SPIN_LOCAL_TRANSFORM`: place before `PROPAGATE_TRANSFORM`.
  A zero `axis_` is a no-op (guards the NaN quaternion).
- `PROPAGATE_TRANSFORM` — walks the `CHILD_OF` parent chain in
  topological order and writes `C_WorldTransform` from each entity's
  `C_LocalTransform` composed with the parent chain; modifier-resolved
  `TRANSFORM_TRANSLATION` / `TRANSFORM_SCALE` fold in per the SQT formula
  in `engine/prefabs/irreden/common/CLAUDE.md`. Place after the modifier
  resolver pipeline and before any consumer of `C_WorldTransform`. The
  per-depth partition is cached until the archetype graph changes; each
  level splits into row-range chunks through `IRJob::parallelChunks`,
  bit-identical to the serial path
  (`docs/perf-reports/threading_propagate_transform.md`).

## Commands

- `command_toggle_periodic_idle_pause.hpp` — pause/resume drift motion
  globally.

## Free functions

- `clip_component_table.hpp` — `IRPrefab::Animation::ClipComponentTable<C>`, the
  per-dispatch lookup of a shared clip component: `capture()` in `beginTick`,
  `find(clipEntity)` in `tick`; its pointers die at the next structural change.
- `prefab_part_runtime.hpp` — declarations for the part lifecycle operations
  used by `PREFAB_LOD_PARTS`; their definitions link from `engine/script`.

## Gotchas

- **Velocity is in blocks/second.** `system_velocity.hpp` multiplies by
  `deltaTime(UPDATE)`, the fixed `1/kFPS` step. Use sensible
  magnitudes or drift looks jittery.
- **World gravity is ECS-owned.** Configure the `C_Gravity3D` singleton;
  `GRAVITY_3D` snapshots it once per UPDATE dispatch.
- **Order matters between gravity, drag, velocity.** The canonical
  pipeline order is `GRAVITY_3D → VELOCITY_DRAG → VELOCITY_3D` so drag
  sees gravity contribution. If a creation inserts a custom system
  between these, check the order.
- **`C_VelocityDrag` hover state is fragile.** The "post-hover reset"
  field zeros velocity once per hover cycle. Don't poke it mid-flight or
  the entity twitches.
- **`COLLISION_RESPONSE` bodies are root entities.** Velocity and the
  translation delta are world-space; a parented body resolves wrongly.
- **Lifetime + ephemeral pattern.** The common idiom
  `createEntity({..., C_Lifetime{1}})` creates a one-frame entity,
  picked up by the next tick's systems, then destroyed. Use this for
  events like "MIDI note out" or "mouse scroll".

## Deprecated

- `System<GRAVITY_3D>::gravity()` — use the `C_Gravity3D` singleton;
  owner-approved removal is tracked by issue #5289.
- `System<ACTION_ANIMATION>::clipCache_` — use `ClipComponentTable`; it stays
  empty and no longer records tick lookups (marked by issue #7064).
