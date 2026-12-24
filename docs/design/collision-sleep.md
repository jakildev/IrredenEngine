# Collision sleep: frozen motion, explicit wake edges

**Status:** decided and in the tree (#5692). The owner's merge of this note
is the decision on who may wake a sleeper and whether sleep is saved.

A mover's query that moves into a sleeping box, the departure or invalidation
of a supporting entry, and a C++ or Lua wake call may wake it. Quiet face
contact does not. Sleep is **not saved**: loaded bodies start awake. These are
the answers to the remaining sleep questions in #5676.

The owner's fixed decision is a separate engine-owned tag with the static
tag's matching policy. `C_Static` remains an owner declaration; the engine
never infers it. This note extends [the broad-phase design](collision-broad-phase.md)
using #5676's complete plan and later owner answers, rather than its older
sleep row. The [static-resident contract](static-residents.md#the-matching-policy)
continues to govern static entities.

## State and ownership

Use the empty tag **`IRComponents::C_Sleeping`**, in the system layer beside
`C_Static`, because the matching policy must name it without depending on
prefabs. The transition implementation and transient bookkeeping live in
the update prefab domain beside the collider index. Names in this section
are new surfaces for #5692, not claims that they exist on this page's base.

| Surface | Contract |
|---|---|
| `IRPrefab::Collision::sleepRested(span<const EntityId>)` | Main-thread engine promotion call. Rechecks the eligibility and rest evidence below for every id at application, skips ineligible ids, returns the skipped count. It cannot force an arbitrary body asleep. |
| `IRPrefab::Collision::wake(EntityId)` | Main-thread, idempotent request. Cancels pending sleep as well as existing sleep; missing or already-awake ids are harmless. Applies at the next safe structural boundary, before the next affected collision dispatch. |
| `IRCollision.wake(entity)` | Lua binding of the same request, including calls from overlap handlers. |
| `IRPrefab::Collision::isSleeping(EntityId)` / `IRCollision.isSleeping(entity)` | Read committed tag membership. A queued wake is observable as awake after its boundary, not inside a running worker pass. |

`sleepRested` is the only attach authority. Extend the existing
`IREntity::EngineAttach`/`EngineAttachKey` lane with a keyed restricted-attach
request that carries two non-capturing callbacks: `canApply(EntityId)`, run
after every earlier staged structural change, and `didApply(EntityId)`, run
synchronously after a successful attach and before the flush returns. The
request also carries an internal `EngineAttachTransition`: for sleep it adds
`C_Sleeping`, adds or preserves `C_ColliderIndexed`, removes
`C_ColliderMover`, and supplies the final indexed value. Add the matching keyed
`cancelEngineComponentDeferred<C_Sleeping>(EntityId, key)`; cancellation is
idempotent and withdraws every still-pending sleep attach for that full entity
id. `C_Sleeping` uses a prefab-side key owner and `C_CollisionResponse` as the
required companion. Its `canApply` callback rechecks the complete eligibility
predicate and rejects an id with a queued wake, not merely one that lost the
companion. Its `didApply` callback performs only the non-structural index
re-file, touch-link and candidate-record work below. A failed or cancelled
attach calls no completion callback and changes no index membership.

`applyPendingEngineAttaches` applies that transition with one internal combined
archetype move. The destination type contains `C_Sleeping` and
`C_ColliderIndexed` and omits `C_ColliderMover`; the move's named set includes
the restricted tag, so foreign-cleared processing neither erases it nor emits
a tracked-change entry for this transition. The final indexed value is written
while the destination row is populated, never by `setComponent`. Only after
that row is complete does `didApply` run. It must not stage or perform another
ECS structural edit.

Those callbacks execute inside `applyPendingEngineAttaches`, on the main
thread, so no system or query can observe the tag between its attach and the
index edit. This is an extension of the restricted lane, not a second public
attach path. Forward declarations keep the system tag header independent of
prefab definitions. Typed generic attach is ill-formed; dynamic and snapshot
attachment is refused exactly as for `C_Settled`. There is no Lua constructor
for the tag. A main-thread `wake` first cancels the keyed pending attach and
records the wake before the next attach application, so wake wins even when a
Lua overlap handler and `sleepRested` act in the same update. Once
`applyPendingEngineAttaches` has moved its batch into the local applying list,
cancellation is no longer the guard for a later entry in that batch; the
queued-wake test in each entry's `canApply` is authoritative during application.

Removing the tag through a generic removal is safe and has the same index
notification as `wake`. Set `kClearedByForeignMove<C_Sleeping>` and
`kTracksInputChanges<C_Sleeping>`: an unrelated structural move, including
reparenting, cannot leave a sleeping entry behind. The sleep/index drain
consumes those notifications without stealing the static drain's copy of
the tracked-change log. All transient records use entity ids and copied
values, never component pointers retained across a move.

**Rejected:** reusing `C_Static`/`freeze` violates its ownership contract;
adding a public `sleep(entity)` that bypasses rest evidence permits moving
bodies to disappear from the mover set. A boolean checked in every tick
would retain the row cost sleep is meant to remove.

## Entering sleep

The threshold is **30 consecutive qualifying UPDATE response ticks**,
`kCollisionSleepRestTicks = 30`. Count completed response dispatches, never
render frames, elapsed seconds, repeated calls in the same update, or an
off tick. A body in a [cadence class](cadence-classes.md) counts the
dispatches of its own class.

The response keeps a transient candidate record for each awake body it
already visits. The record contains the last response update, consecutive
count, last resolved local/world pose, collider and response settings,
and the supporting entry identities/revisions (or the floor sentinel).
It belongs to the index's transient state, not to the serialized response
component. The final response result qualifies when all of these hold:

- The body is a live root with the response's normal component set, has
  no `C_Static` or `C_Sleeping`, and `restOnSupport_` and `resting_` are true.
  It has no `C_LambdaModifiers`: an opaque lambda can change derived pose
  from external state without a tracked input change. Such bodies stay
  awake rather than freezing an arbitrary callback's result.
- Every component of the final `C_Velocity3D::velocity_` is exactly zero
  and finite. A body sliding along a support does not qualify merely
  because `resting_` is true.
- Its resolved pose, collider, collision layer and response settings are
  unchanged from the previous qualifying result. The first qualifying
  result seeds count 1; a changed but otherwise resting result starts a
  new run at 1. A non-resting/nonzero/non-finite result resets to 0.
- It still touches a supporting solid accepted by the response, or its
  own enabled floor plane. A solid support must be an unchanged settled
  static entry for this run, or a body that is itself asleep and that the
  response resolved this body onto, which takes `C_BodyContactResponse` on
  both ([`collision-body-response.md`](collision-body-response.md)). An awake
  or settling support keeps the body awake. Changing the support set or
  skipping a response update restarts the run.

At result 29 the body is awake; at result 30 `COLLISION_RESPONSE`'s last
dispatch of the update merges worker candidates and requests `sleepRested`.
The main-thread drain revalidates against current rows and any queued
invalidation/wake before attaching the tag. A wake wins over sleep in the
same update and clears the count. Gravity's temporary velocity before the
response does not restart a run whose final result qualifies. No
sleep-specific positional epsilon or velocity clamp is added: the existing
response already clamps rest to a face and zero velocity.

Promotion is one boundary transaction. The restricted attach applies only
after its `canApply` callback passes. Its `EngineAttachTransition` makes the
single combined ECS move: the resulting body carries `C_Sleeping` and
`C_ColliderIndexed`, carries no `C_ColliderMover`, and produces no
tracked-change entry for its own promotion. The synchronous `didApply`
callback then files the final resolved box once in the static partition with
the reserved sleeper flag, establishes the touch links below and removes the
candidate record. It updates only index-owned data; it neither moves the
entity nor overwrites an ECS component. No consumer runs between those steps.
If the attach is dropped because a same-flush change added
`C_LambdaModifiers` or `C_Static`, reparented the body, removed its companion
or otherwise made it ineligible, neither the combined move nor any index edit
runs. Pending response contacts from #5689 still reach the next update's
buffer. The record keeps its solid, response-body, listener and layer flags;
filing in the static partition does **not** turn a response body into a
response solid. No later pass scans dormant rest counters. Rest evidence is
updated only for bodies the response visits.

**Rejected:** one quiet tick sleeps transient pauses; a speed tolerance
would erase slow sliding; counting wall time makes the threshold depend
on dispatch cadence. Thirty ticks bounds the delay without adding a
per-body tuning API. This number is a policy choice, not a measured optimum.

## Matching policy

Extend the central policy used by `createSystem`, `registerSystem`,
`createSystemDynamic`, `executeQuery` and `executeQueryDynamic`. Keep
`detail::applyStaticExclusion`'s result for `C_Static` unchanged, then add
`C_Sleeping` to the effective exclusions when the declared write set has:

1. a pose input (`kStaticGuard == INPUT`); or
2. derived pose (`DERIVED`) on a non-deriving system/query; or
3. a velocity write, declared through a new component trait
   `IREntity::kSleepVelocityWrite<T>`, true for `C_Velocity3D` and false
   by default.

The new trait lives in the entity layer and is specialized in the
velocity component's header. Its value is copied into the per-component
runtime metadata, reduced over non-const pack members and `AlsoWrites`,
and over the dynamic lane's includes minus `readOnly`. Keep this boolean
separate from `StaticGuard`: making velocity an `INPUT` would silently
change the static contract. A new system declaring a velocity write then
inherits exclusion without remembering an `Exclude<C_Sleeping>` annotation.

Store the extra policy input with the system, rebuild effective exclusions
from declared exclusions on filter changes, and preserve explicit excludes.
The existing assert against a deriving system writing pose inputs still
fires. `Exclude<C_Sleeping>` does not declare a deriving system; only the
existing `C_Settled`/`GatesSettled` rule does. One-shot queries remain
non-deriving. Const readers still match sleepers.

Here “the static tag's policy” means **`C_Static`**, not the separate
`C_Settled` promotion. Sleep does not attach `C_Settled`, invent a second
settle round, or stop ordinary deriving systems. `PROPAGATE_TRANSFORM`,
modifier resolution, voxel derivation, fog and LOD continue under their
existing rules. This lets them consume the response's final correction;
it also preserves presentation work with world-scoped inputs. The promised
zero-row saving is on the collider build and response, not every renderer
or unrelated timer. Later removal of that derivation cost is separate work.

The index builder has its own explicit exclusion: its mover walk excludes
`C_Sleeping`; sleep adoption/eviction is driven by transition queues. A
sleeper's record is a target, never a query source, in either collision
consumer. The pre-index detection fallback, if #5690 has not landed when
#5692 lands, must honor the same source/target distinction. Collision event
aging and callback dispatch still run under the held-contact contract below;
sleep creates no perpetual record and does not resubmit an old response
record every update.

**Rejected:** per-system handwritten exclusions miss the next velocity
writer; treating a sleeper as `C_Settled` would violate that tag's static
companion invariant and freeze derived state too early. A per-row sleep
branch keeps dispatch proportional to the sleeping population.

## Held contacts

Falling asleep or waking does not itself create an enter or exit in
`C_ContactEvent` or Lua. A contact ends only when an evaluation finds it gone
or one of its colliders leaves the index. `COLLISION_NOTE_PLATFORM` owns this
continuity; `DISPATCH_LUA_OVERLAP` consumes its pair set without reading sleep
state.

A contact becomes held on the first update that does not evaluate it while
both colliders still exist and are filed, neither has an awake record, and at
least one is asleep. A pair with an awake side is evaluated normally. Two
static colliders with no sleeper retain the ordinary static contract.

- Entering the held state fires no Lua callback. When a listener's last
  evaluated contact leaves and a held contact remains, its event is written
  once as a stay: `touching_` and `stayed_` are true, `entered_` and `exited_`
  are false, and `otherEntity_` is the lowest held counterpart id. The range
  is empty. If evaluated contacts remain, they continue to own the event.
- `C_ContactBuffer::records_` never contains a held contact, so
  `IRCollision.contacts(event)` omits it. A listener whose contacts are all
  held is touching with an empty list.
- When either collider becomes awake, the first detection carrying its awake
  record evaluates the pair. A pair still touching is a stay; a separated
  pair exits once. Destruction or loss of index filing exits once on the next
  detection without waking the surviving sleeper. A static collider that is
  re-filed with a changed box, layer, or solid flag wakes the linked sleeper,
  after which the same evaluated rule applies.
- Holding begins and ends with bounded transition work. Quiet updates write no
  event or contact record and do not walk the held set. The response's
  per-body path is unchanged, and sleeping build/response `rows=0` remains
  valid.

The held set is transient, unsaved state and is deterministic with inline or
parallel jobs. Freezing the only sleeper in a pair ends the hold when the
other side is static; if the other side is asleep, that sleeper continues to
hold the pair.

## Reproduced writer census

Base: **`1cf7a91ba09850ce3afe90243132ba31faf864c1`**. Scope is tracked
production C++ under `engine/` and `creations/`, with test fixtures excluded.
This command reads Git objects, so it also runs unchanged from the PR head.
It enumerates literal registration packs, not an inference from mutable
tick parameters; the raw-access and dynamic-lane audit follows it.

```bash
python3 - <<'PY'
import re
import subprocess

base = "1cf7a91ba09850ce3afe90243132ba31faf864c1"
pattern = r"C_Velocity3D|C_LocalTransform|C_Modifiers"
paths = subprocess.check_output(
    ["git", "grep", "-lE", pattern, base, "--", "*.hpp", "*.cpp", "*.h", "*.cc"],
    text=True,
).splitlines()
rows = []
for entry in paths:
    path = entry.split(":", 1)[1]
    if not path.startswith(("engine/", "creations/")) or "/test/" in path:
        continue
    source = subprocess.check_output(["git", "show", entry], text=True)
    source = re.sub(r"/\*.*?\*/|//[^\n]*", "", source, flags=re.S)
    for match in re.finditer(r"\b(?:registerSystem|createSystem)\s*<", source):
        start = end = match.end()
        depth = 1
        while depth:
            depth += (source[end] == "<") - (source[end] == ">")
            end += 1
        pack = source[start:end - 1]
        writes = []
        for token in re.finditer(r"\b(?:IRComponents::)?C_(?:Velocity3D|LocalTransform|Modifiers)\b", pack):
            if not re.search(r"\bconst\s*$", pack[:token.start()]):
                writes.append(token.group())
        if writes:
            rows.append((path, re.sub(r"\s+", " ", pack).strip()))
for path, pack in rows:
    print(path, ":", pack)
print("declared-writer registrations:", len(rows))
print("engine registrations:", sum(path.startswith("engine/") for path, _ in rows))
assert any("ACCELERATION_3D," in pack for _, pack in rows)
PY
```

Output: **23 declared-writer registrations: 18 engine, 5 demo**.
`ACCELERATION_3D` is the positive control. The following is the full engine
set the new matching rule excludes at that base, grouped by its declared writes
(`VOXEL_PICKING` has since been deleted, so the current set is one smaller):

| Declared writes | Systems |
|---|---|
| Velocity only among the census inputs | `ACCELERATION_3D`, `GRAVITY_3D`, `VELOCITY_DRAG`, `VOXEL_SQUASH_STRETCH` |
| Local transform and velocity | `COLLISION_RESPONSE`, `REACTIVE_RETURN_3D`, `RHYTHMIC_LAUNCH`, `SPRING_PLATFORM`, `VELOCITY_3D` |
| Local transform | `ACTION_ANIMATION`, `ANGULAR_VELOCITY_DAMPED`, `AUTO_SPIN_LOCAL_TRANSFORM`, `GOTO_3D`, `ROTATION_TARGET_LOCAL_TRANSFORM`, `VOXEL_PICKING`, `GIZMO_SCREEN_SPACE_SIZE` |
| Modifiers | `MODIFIER_DECAY`, `PERIODIC_IDLE_POSITION_OFFSET` |

`VELOCITY_3D` and `VOXEL_SQUASH_STRETCH` currently declare mutable velocity
even where their body only reads it. The policy follows that declaration;
const-correcting a reader is permissible in the build child, but must be
recorded and tested, not silently omitted from this base census.

The five demo registrations are `FogGhostPolicyElbow`, `FogGhostPolicyMove`
(`fog_demo/main.cpp`), `LuaWaveStateToOffset` (`lua_perf_grid/main_lua.cpp`),
`ModDemo_Consume` (`modifier_demo/main.cpp`) and `reposition_stress_column`
(`reposition_stress/main.cpp`), all below `creations/demos/`. They inherit
the policy without per-demo exclusion patches.

The complementary searches cover reads, indirect writes, relation changes
and Lua; review the hits rather than counting every mention as a writer:

```bash
git grep -nE 'C_Velocity3D|C_LocalTransform|C_Modifiers|CHILD_OF|setParent|clearParent|setRelation|detachChildren' 1cf7a91ba09850ce3afe90243132ba31faf864c1 -- 'engine/**' 'creations/**' ':!creations/**/test/**'
git grep -nE 'registerSystem|createSystemDynamic|executeQueryDynamic|AlsoWrites' 1cf7a91ba09850ce3afe90243132ba31faf864c1 -- '*.lua' '*.cpp' '*.hpp' ':!test/**' ':!creations/**/test/**'
```

| Additional path found | Required treatment |
|---|---|
| `GIZMO_DRAG::applyDrag` writes a foreign anchor's local transform | The handle's match cannot protect the anchor. Request wake for the target, apply at a safe boundary, then reacquire its row before writing. Do not retain a reference over that boundary. |
| `GIZMO_SCREEN_SPACE_SIZE::placeClearedHandles` writes modifier columns through its own node query | Exclude sleeping nodes from that query as well as the registered row tick. `beginTick` runs even when the row match is empty. |
| `reposition_stress_node` in `reposition_stress/main.cpp` | `createSystemDynamic` includes local transform with no `readOnly`; the same policy excludes sleepers from its node match. |
| `TickCounterLua` in `lua_pipeline_demo/main.lua` names local transform with no `readOnly` | The dynamic lane declares a write and therefore excludes sleep, although this fixture only reads the archetype length. Together with the dynamic C++ row above, this makes 25 explicit pose-input/velocity registrations across C++ and Lua. |
| `ModDemo_Seed` in `modifier_demo/main.cpp` writes only `C_ResolvedFields` | An additional non-deriving derived-pose writer: excluded by policy rule 2. `VOXEL_PICKING` and `COLLISION_RESPONSE` also write derived pose and are already in the 18-system table. |
| `PROPAGATE_TRANSFORM`, `MODIFIER_RESOLVE_GLOBAL`, `MODIFIER_RESOLVE_EXEMPT`; `SYNC_VIEWPORT_SUBJECTS`' foreign transform read | Pose-input readers, not additional pose-input writers. Preserve their read/derive behavior. |
| `RHYTHMIC_LAUNCH`/`SPRING_PLATFORM` foreign velocity reads; `COLLISION_NOTE_PLATFORM`'s velocity-column lookup | Reads, not additional writers. Sleeping velocity is zero; detection still treats the record as a hittable target. |
| `CONTACT_NOTE_BURST`, `PERIODIC_IDLE_NOTE_BURST` construct transforms/velocity on new entities | New entities start awake; construction is not a write to the emitter's sleeping row. |
| `CHILD_OF` mutation | No prefab `system_*.hpp` calls `setParent`, `clearParent`, `setRelation` or `detachChildren` on this base. Entity relation APIs and Lua setup calls are mutation boundaries, not missing row systems. A sleep candidate is a root; later reparenting clears sleep and notifies the index. |
| Creation callbacks, commands, script setters and helper calls using raw entity access | They are outside registration-pack enforcement, as with static residents. Any target mutation uses the wake protocol below. For example the lookup arm of `reposition_stress` is a once-per-pass driver over a pool, not a transform row match. |

This separates 25 pose-input/velocity registrations, one additional
derived-only registration, one additional foreign-writer system, and one
raw pre-pass in an already-counted system. It does not
claim a lexical search proves that an arbitrary C++ callback cannot write
through an alias. The build child's policy-lane tests and mutation tests
are required in addition to this inventory.

The derived-only cross-check uses the same registration search with
`C_WorldTransform|C_ResolvedFields`. Its engine hits beyond the table are
the three `MODIFIER_RESOLVE_*` systems and `PROPAGATE_TRANSFORM`, which
are deriving, and `FOG_LOS_BUILD`'s `AlsoReads`, which is read-only. No
additional engine row system requires exclusion. `MODIFIER_RESOLVE_LAMBDA`
cannot match an eligible sleeper because lambda-bearing bodies stay awake.

**Rejected:** listing only gravity and integration misses acceleration,
modifier and rotation writers, dynamic registrations and foreign-target
writes. The measured registration set and the complementary audit are both
part of the implementation contract.

## Wake events and index ordering

The index owns a **reverse support adjacency**, keyed by full entity id:
support entry id to sleeping ids, and sleeper id to its supporting entry ids.
At promotion, query the final closed AABB against nearby entries, test closed
box contact with the response's existing contact tolerance, filter by the
applicable collision layer acceptance, sort/deduplicate, and record every
accepted solid support, not just the primary one. Do not link two response
bodies merely because their boxes touch: one is support evidence for the other
only when the response resolved the pair and the lower one is asleep. The
floor is a separate sentinel tied to that body's response settings. No pointer
into grid storage or ECS rows is kept. Remove both sides of the links when an
entity wakes or dies. Stable ids/generations, not reusable grid slots,
identify the links.

| Wake source | Trigger and how the index learns |
|---|---|
| A mover hits the box | A mover's swept query reaches a sleeper and the pair passes the consumer's layer rule. The wake test then requires motion into the sleeper: reject zero displacement and tangential or separating motion at an exact face touch; accept a sweep whose first contact has a nonzero component into the contact normal, or a start box that already open-overlaps the sleeper. Thus the collision narrow test may retain closed boundaries without making quiet face adjacency a wake. A shared grid cell alone is insufficient. Both the response and detection paths collect wake ids even if the response-body flag excludes the sleeper from the response's solid span. Workers append ids to their own queues; the main thread merges, sorts and deduplicates at the consumer boundary. |
| A touching entry leaves or changes | Before eviction/destruction, thaw, resettle, re-filing with a changed box/layer/solid status, or chunk unload, traverse that entry's reverse links and enqueue every dependent sleeper. A mere storage relocation with unchanged identity and collision state is not a departure. Pre-destroy hooks and the build's eviction/change path feed the same queue. This covers support removal and any other recorded touching entry, across chunk boundaries. |
| Code requests wake | C++ `wake` and Lua `IRCollision.wake` enqueue the id directly. Generic sleep-tag removal and tracked mutations feed the same queue. A collider/pose/velocity/response-setting overwrite, a parent change, or an owner freeze must cancel sleep before the new state is published. |

Wake drains the affected reverse-support links to a fixed point. An id is
processed once per drain. Bodies that did not both opt in to
`C_BodyContactResponse` never form support links to one another, so waking one
in a packed pile does not cascade through face-touching neighbors; each wakes
only from its own approaching hit, support departure, mutation or explicit
request. Opted-in bodies do form them: waking a support wakes what sleeps on
it, and a body's hit or repair also wakes what the sleeper rests on. Work is
proportional to disturbed support contacts, not every sleeping entity. A
world-wide change can legitimately wake many bodies; that transition cost is
measured separately from idle.

At a wake boundary, remove `C_Sleeping`, unlink its adjacency, remove the
static sleeper entry, clear the rest count, clear `resting_`, and return
the collider to the awake tier as **first seen**. Its new sweep start is
its current pose, never its pre-sleep pose. A fresh record in the current
tick has zero displacement; subsequent integration establishes a new
sweep. Wake by itself supplies no impulse. Code may write an impulse after
the wake has applied and after reacquiring the row.

Index records remain immutable during worker queries. No worker changes
archetypes, erases grid records, or calls an entity manager per candidate.
The index drains lifecycle invalidations before the motion chain and
again before building/querying; consumer wake queues drain after workers
join. A newly awake record is patched into the next consumer's view even
when the build stamp already names this update; that stamp must not skip
transition queues. A response-only pipeline's self-build also drains them.
No additional user-registered sleep system is required.

A support departure wakes its sleepers **in the same update the entry
leaves**. If removal is known before gravity/integration, they participate
in that update's motion chain. A hit or eager removal after integration
removes the sleep tag at that collision boundary in the same update, but
does not rerun already-completed integrators or retroactively alter their
sweep. Motion starts at the next integration; it never waits an extra
build because of a stale stamp. Destruction during worker traversal is
staged to its join boundary. Ordinary deferred destruction retains its
existing effective-destruction timing.

External mutators are wake sources, not permission to write through the
tag. `kTracksInputChanges<C_Sleeping>` conservatively clears sleep on a
`setComponent` overwrite of **any** component on the tagged node; the pose,
collider, layer, velocity, acceleration and response-setting cases are the
required minimum, not a narrower filter for that trait. The corresponding
engine/Lua setters cancel sleep as well. An input added/removed structurally
clears the tag. Global
modifier or gravity/acceleration-setting changes wake affected sleepers
once at the change boundary; an unchanged gravity setting does not wake
them every dispatch. A global modifier change visits affected sleeping
archetypes on that event so deriving pose cannot move an entry held static.
Raw writes must explicitly request wake and wait for the boundary first;
an assert-build audit diagnoses unsignalled sleeping pose/box/velocity
changes. Audit work is not part of the release idle-row saving.

Timers and behaviors excluded by sleep do not wake themselves by running
on sleeping rows. A creation that wants a scheduled relaunch drives the
wake call from an awake controller/timer, then applies its launch. This is
an observable sleep behavior, not a hidden exception for `RHYTHMIC_LAUNCH`.
Freezing a sleeper converts it to the owner's ordinary static lifecycle
after waking it; waking an owner-static entity never thaws it. No sleep
path adds or removes `C_Static` or `C_Settled` on its own.

**Rejected:** scanning all sleepers for vanished supports defeats
`rows=0`; remembering only the primary support misses other touching
departures. Waking on every coarse cell candidate produces false wakes
in dense scenes. Mutating the index from workers creates races; waiting
unconditionally until the next build leaves a vanished support's sleeper
tag present for another update.

## Save and load

Sleep is transient simulation/index state. Add the following row, include
and inventory entry in `engine/world/include/irreden/world/save_component_inventory.hpp`:

```cpp
IR_SAVE_OPT_OUT(IRComponents::C_Sleeping)
```

The rest counter, pending wakes, support adjacency and sleeping entry flags
live in the collider index singleton, which the broad-phase build child opts
out of saving. They get no serialized fields or independent opt-in. Existing
pose, velocity and response settings keep their save contracts. A loaded body
is awake with zero consecutive rest evidence even if its saved `resting_` was true;
the response clears/recomputes that value normally. Rebuild its index as
first seen. Malformed snapshots cannot inject the restricted tag.
World teardown clears the queues/links with the index; it must not call
per-entity hooks after their owning world has gone away.

**Rejected:** saving the tag or adjacency restores proof about supports
and indexes that have not been reconstructed. Waking on load pays a bounded
rest warmup and avoids a save-format dependency on transient collision state.

## Validators required of the build child

The following are additions required of #5692, not checks run by this
docs PR. The existing [validation entry points](../agents/VALIDATION.md)
remain canonical. Unit commands run after `fleet-build --target IrredenEngineTest`;
build `IRCollisionOverlapDemo` for Collider scaling. Run the sleep cases
with no job manager and with two
workers, and assert identical final state and wake order.

| Validator / command | Required positive reading |
|---|---|
| Unit tests: `ctest --test-dir build -R CollisionSleep --output-on-failure` | A dropped root rests on a settled solid and separately on its floor. It lacks the tag at 29 qualifying results and carries it at 30. After promotion it also carries `C_ColliderIndexed`, carries no `C_ColliderMover`, and has no promotion-generated tracked-change entry. Sliding, non-finite velocity, a moving support, lambda modifiers, changed settings and an interrupted run do not promote. |
| Same sleep suite, hit cases | A swept mover wakes a sleeper with and without listeners, including when the target is flagged response body. Motion into an exact face wakes; stationary, tangential and separating face contact, a cell-only false positive and a mask-rejected pair do not. Multiple workers hitting it produce one wake. Two face-adjacent response bodies that finish their qualifying runs at least five updates apart both sleep and still carry the tag after 120 more updates. Waking one does not adjacency-wake the other. |
| Same sleep suite, departure cases | Destroy, thaw, resettle, move, re-layer and unload a touching support; sleeping ids wake in the same update. Test two supports, a non-primary solid support, cross-chunk links and recycled slots. Unrelated removal and departure of a merely face-touching response body leave them asleep. |
| Same sleep suite, API/order cases | C++ wake, Lua wake, typed overwrite, generic removal, parent change and global-input change all clear membership and the old entry. A wake while sleep is pending cancels the restricted attach. A same-flush ineligibility change makes `canApply` reject it and leaves the body in awake mover membership. Before-motion support loss integrates that update; an after-build hit patches the next consumer despite a current stamp. First-seen displacement is zero. Repeat with no registered build system. |
| Same sleep suite, quiet case | After sleeping, 120 gravity/acceleration updates leave velocity exactly zero and translation bit-identical. The engine registration exclusions and the gizmo raw paths cannot write a sleeper. A const reader still sees it. |
| Unit tests: `ctest --test-dir build -R 'Static|SleepPolicy' --output-on-failure` | Exercise typed, dynamic and query lanes, `AlsoWrites`, late filter changes, explicit excludes, and Lua EVAL/CODEGEN. A newly declared synthetic velocity writer is excluded without its own sleep annotation. Static-only behavior is unchanged; deriving-plus-pose-input registration still asserts. Ordinary deriving systems still consume a sleeping body's final corrected pose. |
| Unit tests: `ctest --test-dir build -R Save --output-on-failure` | `SaveTrait.InventoryIsComplete` includes the opt-out. Round-trip a sleeper: pose/settings survive, sleep/tag/links/count do not, and first index displacement is zero. Restricted typed/dynamic/forged-snapshot attaches cannot manufacture sleep. |
| Unit tests: `ctest --test-dir build -R 'CollisionResponse|CollisionContactTrace|CollisionSwept|LuaCollision|RhythmicLaunchRest' --output-on-failure` | Existing cases pass unedited. Pending response contacts survive promotion for their intended next update; sleeping targets remain hittable. Listening sleepers on a settled box, inside a settled zone, and beside another sleeper keep one contact across promotion, 120 quiet updates, wake and re-promotion without a fabricated edge. Destruction, support loss and typed movement end the held pair once; held-plus-evaluated contacts keep the held primary without hiding the evaluated pair's Lua exit. Results and wake order match inline and two-worker runs. |
| Collider scaling: resting-pile cell in `scripts/perf/collider_controls.py` (planned by the broad-phase/perf children; run after that path lands) | 10,000 resting response bodies on floor/static support geometry: nonzero build/response `rows=` before sleep, then `rows=0` for **both** after all promotions drain. This does not add body-against-body stacking. Release measurement includes transition bookkeeping, with no sleeper scan hidden outside the counters. |
| Collider scaling: wake and worker controls | Disturb one support and record the affected bodies/rows; no unaffected sleeper is walked. Record a mass wake separately. Every `SCALE_STRESS` result including `hash=` agrees at `--worker-threads 0` and automatic workers. |
| Perf gate: `bash scripts/tests/run_all.sh scripts/perf` (the planned `test_collider_controls.py` is not present until the broad-phase/perf children land) | `PASS  test_collider_controls.py` covers before/after sleeping rows and rejects a fabricated nonzero idle row. Record host via `ir-host-probe --slug` for every real scaling row. |
| Instruction refs / size and Whitespace | `python3 scripts/lint_instruction_refs.py --against origin/master`, `python3 scripts/lint_instruction_size.py --against origin/master`, and `git diff --check origin/master...HEAD` introduce no regression; the update module instructions do not grow. |

Timings beside the row counts are measurements, not proof of appearance or
of the zero-row property. Per the owner's later answer on #5676, either
fleet host can record the soft 1.0 ms target. A slower reading is reported
with the largest measured cell under that target; it does not fail this
slice. The host-independent zero-row, wake and correctness gates still do.
