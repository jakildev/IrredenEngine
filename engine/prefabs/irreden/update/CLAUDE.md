# engine/prefabs/irreden/update/ — physics, animation, particles

Everything that mutates per UPDATE tick: velocity, gravity, drag,
animation, particles, lifetimes, idle/oscillation. Systems here all run
in the `UPDATE` pipeline unless explicitly noted.

## Key components

- `C_Velocity3D` — vec3 in **blocks per second**, not pixels.
- `C_VelocityDrag` — configurable drag, hover damping, post-hover reset.
- `C_Gravity3D` — direction + magnitude.
- `C_AnimationClip` — an array of animation phases.
- `C_ActionAnimation` — playback state for the above.
- `C_ParticleBurst` — one-shot particle spawn config (direction override,
  face bias, gravity mode).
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
- `C_OverlapContactBatch` (#1817) — **singleton** component holding this
  frame's confirmed overlap pairs (`std::vector<ContactPair>`, each with both
  entity ids + both collision layers + a normal). `COLLISION_NOTE_PLATFORM`
  appends; `DISPATCH_LUA_OVERLAP` reads then clears. It is the producer's
  **opt-in switch**: emission only happens when the singleton exists, and it is
  created by `DISPATCH_LUA_OVERLAP::create()` — so creations that only
  want the per-entity `C_ContactEvent` never pay for pair emission. Reached
  anywhere via `IREntity::singleton<C_OverlapContactBatch>()` /
  `singletonOrNull<...>()`, which is how the producer and consumer share the
  vector without a cross-system SystemId handoff. `ContactPair` is co-located in
  `component_overlap_contact_batch.hpp`.
- `C_CollisionResponse` — marks a moving body for `COLLISION_RESPONSE`:
  restitution and friction (clamped to [0, 1] by the constructors), `restSpeed_`
  (default 2.0 blocks/s), an optional floor plane `floorZ_` (solid side +z,
  so the box bottom never ends a tick below it) and the output `resting_`.
  Lua: `C_CollisionResponse.new(r, f, restOnSupport[, floorZ])`, `restSpeed`
  (setter clamps to ≥ 0) and read-only `resting`; restitution and friction
  are constructor-only.
- `C_PrefabParts` — on a schema-v2 composite prefab root: the parsed parts
  manifest plus one slot per part (live entity, band, resident flag) and the
  tier-settle state. Written by `Prefab.spawn` and `PREFAB_LOD_PARTS` only.

## Key systems (all UPDATE pipeline)

- `PREFAB_LOD_PARTS` — spawns and destroys composite prefab parts as the
  root's resolved tier enters and leaves their bands; `MAIN_THREAD`, after
  `LOD_UPDATE`. Contract: `docs/design/lod-strategy.md` §"Phase 2 — prefab-manifest composition".
- `VELOCITY_3D` — applies `velocity * deltaTime(UPDATE)` to position.
- `GRAVITY_3D` — accumulates gravity into velocity.
- `VELOCITY_DRAG` — applies drag, hover damping, post-hover reset.
- `ANIMATION_COLOR` — plays an `AnimationClip` on a voxel set via HSV blending.
- `PARTICLE_SPAWNER` — spawns particles at configured rate via the voxel
  particle entity builder.
- `LIFETIME` — decrements `C_Lifetime`; destroys entities at zero.
- `COLLISION_NOTE_PLATFORM` (collision domain) — broad+narrow-phase AABB
  overlap detector. Marks per-entity `C_ContactEvent` (single contact) AND,
  when the `C_OverlapContactBatch` singleton exists, appends every overlapping
  pair (canonical `a_ < b_`, both layers stamped) to it. The pair scan drops
  the first-contact `break` so all overlaps are emitted (D3); the
  `C_ContactEvent` write stays first-contact-only, so existing consumers are
  byte-identical and non-opted-in creations keep the fast break path.
  Contacts are swept: a collider with `C_Velocity3D` is tested over its
  `C_WorldTransform` displacement since the system's previous tick (stored on
  `C_ContactEvent` by its `endTick`) relative to the other box, so a fast body
  never tunnels through a thin one, under any parent transform; a collider's
  first tick is not swept. A collider built inside another is born touching
  (`C_ContactEvent{true}`, Lua `C_ContactEvent.new(true)`): its first overlap
  is a stay, never an enter, so nothing keyed on `entered_` fires at the build.
- `RHYTHMIC_LAUNCH` — launches a grounded `C_RhythmicLaunch` body by its
  impulse every period and lands it on the platform its contact names. A
  grounded body rides the platform it touches, adopting one it was built on
  (grounded from the start, born touching) without a landing, so gravity
  never carries a rest-built block through its platform. The platform under
  such a body is born locked too (`C_SpringPlatform`'s trailing
  `startLocked`): its built pose is its locked pose, so it neither catches
  nor springs at the build (`test/update/rhythmic_launch_rest_test.cpp`).
- `DISPATCH_LUA_OVERLAP` (#1817) — turns `C_OverlapContactBatch` into
  Lua `IRCollision.onOverlapEnter/onOverlapExit` callbacks. Owns the
  pair-level enter/exit state machine (prev/cur pair maps, reused across
  frames) — accurate when one entity touches several others, unlike the
  per-entity `C_ContactEvent`. Holds the `sol::protected_function` handler
  registry keyed by layer pair (session lifetime, freed before the sol::state
  per `world.hpp`'s manager-block ordering). **Register after
  `COLLISION_NOTE_PLATFORM`** in the pipeline; it consumes + clears the batch
  in its own tick (the `IRCollision.*` Lua surface lives in
  `engine/script/CLAUDE.md`; the runnable proof is
  `creations/demos/collision_overlap_demo`).
- `COLLISION_RESPONSE` — bounces, slides and rests bodies on solid AABBs and
  their floor plane. Body: `C_LocalTransform`, `C_WorldTransform`,
  `C_Velocity3D`, `C_ColliderIso3DAABB`, `C_CollisionLayer`,
  `C_CollisionResponse`, no `C_ContactEvent` needed. Solid: any solid
  collider without `C_CollisionResponse`, snapshotted in `beginTick`; only
  the body's mask is read. Slot: after `VELOCITY_3D` and
  `PROPAGATE_TRANSFORM` (and `COLLISION_NOTE_PLATFORM`), with **no
  `C_Velocity3D` writer between** — the sweep start is `world − v·dt`.
  Resolves z, x, y, each axis stopping exactly on the nearest face; an
  upward contact slower than `restSpeed_` rests, so rest needs
  `g·dt < restSpeed_`. `contactTolUlps_` (8) only classifies contacts.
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
  `C_LocalTransform` composed with the parent chain. Modifier-resolved
  `TRANSFORM_TRANSLATION` / `TRANSFORM_SCALE` (vec3) fold into the
  world transform per the SQT formula in
  `engine/prefabs/irreden/common/CLAUDE.md` "SQT transform pair +
  propagation". Place after the modifier resolver pipeline and before
  any consumer (render, gizmo, physics) that reads
  `C_WorldTransform`. T-378 partitions the archetype set into
  per-depth levels (cached across frames; the partition rebuilds only
  on archetype-graph changes); within each level composition fans out
  to IRJob workers. #1804 made the per-level dispatch split by **row
  range**, not just by archetype: a level is flattened into row-chunks
  so a single dominant archetype (e.g. a 262K-entity grid in one node)
  splits across workers instead of composing serially on one. #1900
  hoisted that fan-out / chunk-sizing / serial-fallback policy out of
  the system and into `IRJob::parallelChunks` (tuned via
  `IRJob::ParallelTuning`, whose defaults *are* this system's original
  hand-tuned constants); the system now just mirrors each level's
  per-node row counts into a reused buffer and hands them to the
  planner. Output is bit-identical to the serial path (disjoint rows,
  each entity writes only its own `C_WorldTransform[i]`). Cost is O(N)
  total compose work with O(passes × archetypes) topology bookkeeping,
  where passes is bounded by the deepest parent chain. See
  `docs/perf-reports/threading_propagate_transform.md`.

## Commands

- `command_toggle_periodic_idle_pause.hpp` — pause/resume drift motion
  globally.

## Free functions

- None in this domain currently. The domain-root free-function pattern (a
  set of pure functions, not a component/system/command, living in the
  domain root) is exemplified by
  `engine/prefabs/irreden/spatial/spatial_query.hpp`.

## Gotchas

- **Velocity is in blocks/second.** `system_velocity.hpp` multiplies by
  `deltaTime(UPDATE)`, the fixed `1/kFPS` step. Use sensible
  magnitudes or drift looks jittery.
- **World gravity is ECS-owned.** Configure
  `IREntity::singleton<C_Gravity3D>()`; the singleton survives
  `IREntity::resetGameplay()` and is torn down with the world. `GRAVITY_3D`
  snapshots its vector once at the start of each UPDATE dispatch.
- **Order matters between gravity, drag, velocity.** The canonical
  pipeline order is `GRAVITY_3D → VELOCITY_DRAG → VELOCITY_3D` so drag
  sees gravity contribution. If a creation inserts a custom system
  between these, check the order.
- **`C_VelocityDrag` hover state is fragile.** The "post-hover reset"
  field zeros velocity once per hover cycle. Don't poke it mid-flight or
  the entity twitches.
- **Particle spawner allocates voxels.** `entity_voxel_particle` calls
  `allocateVoxels()` per spawn. At high spawn rates, the voxel pool
  can exhaust. Check pool capacity before cranking the rate.
- **`COLLISION_RESPONSE` bodies are root entities.** Velocity and the
  translation delta are world-space; a parented body resolves wrongly.
- **Lifetime + ephemeral pattern.** The common idiom
  `createEntity({..., C_Lifetime{1}})` creates a one-frame entity,
  picked up by the next tick's systems, then destroyed. Use this for
  events like "MIDI note out" or "mouse scroll".

## Deprecated

- `System<GRAVITY_3D>::gravity()` — use
  `IREntity::singleton<C_Gravity3D>()`; retained for source compatibility
  until its owner-approved removal after issue #5289.
