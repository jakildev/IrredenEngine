# Collision broad phase: a tiered collider index and one contact buffer

**Status:** design as decided. The repository owner decided its questions on
2026-12-09 (the table below). The later [collision sleep](collision-sleep.md)
and [cadence classes](cadence-classes.md) designs, with their readings in
[collider scaling](../perf/collider-scaling.md), complete its slices.

The engine has two systems that test colliders against colliders: one visits
every pair each tick, the other every solid for every moving body. This
document designs what replaces both scans in large persistent worlds with
offscreen simulation: an index that does not visit a collider that cannot
move, a buffer that holds every contact of a tick, and the one-PR slices that
get there.

Basis for every number: master `30cdb0855`, read on 2026-12-09. Line
citations were checked at `9a2d420d2`; the two commits after it touch only
`creations/demos/canvas_stress/` and `creations/demos/fog_demo/`. Nothing was
built or run: every cost figure is a target, and every statement about what a
running build does that no test asserts is marked **unverified**. Open pull
requests and issues are as of the same date.

Paths starting `update/`, `spatial/`, `input/`, `audio/`, `render/`, `voxel/`,
`world/` or `common/` are under `engine/prefabs/irreden/`. **NP** is
`update/systems/system_collision_note_platform.hpp`, **CR** is
`update/systems/system_collision_response.hpp` and **SR** is
`docs/design/static-residents.md`, so `NP:175` is line 175 of the first;
`main_lua.cpp` and `main.lua` are in `creations/demos/collision_overlap_demo/`.

## What the owner decided on 2026-12-09 and 2026-12-10

| Question | Answer |
|---|---|
| Scale | Design for 100,000 colliders on screen, in a fully populated large world whose offscreen regions keep simulating at reduced tick rates, and say what happens beyond it. Systems must not iterate every possible collider |
| Bar | 1.0 ms per collision system per update, with one fixed update per rendered frame as the stated condition at this scale. It is a soft target, and its reading may be taken on either fleet host |
| Sleep | Its own engine-owned tag, with the matching policy the static tag has. The static contract is untouched |
| Region cadence | The creation assigns a cadence class per world chunk through an engine API; the engine honours it and does not infer it |
| Hits and static pairs | Any collider can be hit without carrying `C_ContactEvent`, and two colliders that cannot move are never tested against each other. Both accepted |
| Response contacts | `COLLISION_RESPONSE` appends the contacts it resolves to the shared buffer |
| Contacts | Several per entity per tick, in one shared buffer sorted by entity and then by time of impact. An entity's primary contact is the earliest. Existing consumers read the primary; C++ and Lua can read all of them |
| Lua callback order | Defined |
| Depth helper | `pos3DtoDistance(vec3)` will return the float sum and callers will round explicitly (issue #5550). Issue #5545 still fixes the collision pre-reject locally |
| Point index | `SpatialGrid`, `C_SpatialIndex`, `BUILD_SPATIAL_INDEX` and `IRSpatial.queryRadius` stay. They have consumers outside this tree, so they are not removal candidates, and this design does not change them |

## Recommendation

**What the bar buys.** On this design's own targets, 1.0 ms per system per
update holds at 100,000 colliders only while at most about 12,500 of them are
awake movers in that update, on a host with seven or eight hardware threads
(about 8,800 on four, 3,600 on one). If all 100,000 move it does not hold, and
no CPU structure reaches it: 10 ns a collider is less than one query. Until
sleep exists, every collider not declared static counts as awake. All of
these figures are **unverified** targets.

**What a frame pays.** The bar is per update, and by decision the design
point is one fixed update per rendered frame, which the million-entity
objective targets. At 10,000 awake movers the build, the detection and the
response target 1.76 ms an update together; with all four collision systems
at their bars it is 4 ms. A frame that runs more updates pays for each: at
the three per frame recorded for a million entities today
(`docs/design/objectives/million-entity-render.md:35-37`) that is 5.3 to 12 ms
of a 16.67 ms frame, and lag can raise the count to eight
(`engine/time/CLAUDE.md:81-85`). The bar is met at this scale only once the
update count is.

1. **Index colliders by whether they can move.** A collider its owner
   declared static (`C_Static`, promoted to `C_Settled`) is filed when it
   settles, is not visited again while it stays settled and is never the
   source of a query. Only awake movers are re-binned and queried.
2. **One shared index, partitioned by world chunk, built at one pipeline
   slot.** `BUILD_COLLIDER_INDEX` runs after `PROPAGATE_TRANSFORM`, and
   `COLLISION_NOTE_PLATFORM` and `COLLISION_RESPONSE` query it. The structure
   is a dense sorted grid per 32-voxel chunk with fixed levels; a dynamic
   bounding-volume tree is the runner-up.
3. **Contacts go to one buffer.** Queries run across workers and append to
   per-worker queues; nothing writes another row. Each listener's
   `C_ContactEvent` carries its primary contact and its range, and the
   primary changes from the last one written to the earliest.
4. **Sleep and cadence classes are what keep the mover count down.** Their
   shape is decided: sleep is its own engine-owned tag, and a creation
   assigns a cadence class per world chunk. Each still needs a short design
   before it is built, behind the index (slices 9 and 10).
5. **Start now on what the decisions already fix:** the trace test, the swept
   test's time of impact, the contact buffer on today's scan and the grid
   type. The index slices wait for the measurement slice.
6. **A GPU broad phase is the step after this one,** because contacts are
   consumed on the CPU in the same update.

## The budget

The bar applies per system per dispatch. With M movers due, a parallel cost p
and a serial cost s per mover, and a speedup S over one thread, a dispatch
costs M x (p / S + s).

| System | Work per mover | p (ns) | s (ns) | At M = 10,000, S = 5 | M at 1.0 ms: S = 5 | S = 3 | S = 1 |
|---|---|---:|---:|---:|---:|---:|---:|
| `BUILD_COLLIDER_INDEX` | Read the row, write a record, sort it into its cells | 30 | 20 | 0.26 ms | 38,000 | 33,000 | 20,000 |
| `COLLISION_NOTE_PLATFORM` | Probe cells, test candidates, append contacts; then group them by entity and write the row's event | 250 | 30 | 0.80 ms | 12,500 | 8,800 | 3,600 |
| `COLLISION_RESPONSE` | Probe cells, resolve the body | 300 | 10 | 0.70 ms | 14,000 | 9,100 | 3,200 |

Every p, s and S is a target, **unverified**; the measurement slice and the
conversion slices replace them with readings. The job system's automatic
count is hardware threads minus two workers, capped to the performance cores
on macOS, plus the main thread (`engine/job/src/job_manager.cpp:87-108`), so
S = 5 needs about seven or eight hardware threads and a four-thread host has
three executors. `DISPATCH_LUA_OVERLAP` adds a sort and a merge of the tick's
pairs and one Lua call per enter or exit; about a thousand calls in one tick
reach its bar at a microsecond each (**unverified**).

**Beyond 100,000.** A static collider costs memory, about 64 bytes with its
cell entries (64 MB at a million; an estimate), and work only when its
chunk's set changes. The bar depends on M alone, so 300,000 colliders with
10,000 awake and due are meant to cost what 100,000 do; keep rule 3 tests it.
Past 12,500 the cost grows linearly, about 2 ms at 25,000, and the levers are
sleep, cadence classes and then the GPU step.

## The tiers

| Tier | Members | Signal | In the index | Source of queries | Cost per dispatch |
|---|---|---|---|---|---|
| Static | Colliders their owner declared static, once settled | `C_Static` and `C_Settled` | Filed in their chunk's static partition | Never | None |
| Settling | Declared static, not yet promoted | `C_Static` alone | Upserted every dispatch until promoted | Never | One record each, for a round or more; promotion is capped at 8,192 a round (`common/components/component_static_settings.hpp:15`) |
| Asleep | A dynamic body that has rested for a set number of ticks | An engine-owned sleep tag, by decision; its design is slice 9a | As static, flagged as a sleeper | Never; a mover that hits it wakes it | None |
| Awake | Every other collider of a region that ticks every update | None; it is the default | Re-binned every dispatch | Every dispatch | p / S + s each |
| Awake, cadence k | Colliders of a region that ticks every kth update | A class tag taken from the collider's chunk; by decision the creation assigns a chunk's class, and nothing on master does yet | Re-binned when its class is due | When due | 1 / k of the awake work on average; [measured times](../perf/collider-scaling.md#the-timed-readings) |
| No collision | Regions that skip collision | A class with no collision dispatch | Statics stay filed, or their partitions are dropped; movers are absent | Never | None |

### Static colliders

The static tier is shipped code: issue #5009 is closed, and the design note's
status line (`SR:3-4`) is stale. The index is one more deriving system on it:
its adopt match names rows without `C_Settled`.

| Shipped piece | Where | What the index takes from it |
|---|---|---|
| `C_Static`, the owner's declaration, and `C_Settled`, the engine's promotion | `engine/system/include/irreden/system/components/component_static.hpp:35`, `:65` | The signal for the static tier |
| `freeze`, `thaw`, `resettle` and the promoting drain | `common/static_residents.hpp:201-253`, `:374` | The transitions that adopt and evict follow |
| A system that only maintains state derived from pose excludes `C_Settled` | `common/CLAUDE.md:86-88`; `update/systems/system_propagate_transform.hpp:308` | Adopt's match. A settled entity's world transform "did not change since the previous update, so the swept displacement is zero" (`SR:970`) |
| `C_Settled` does not survive an archetype move that does not name it | `component_static.hpp:71` | The membership is attached while the row is still settling, so it costs no round. A later attachment by any system returns the collider to settling, and adopt upserts it until it is promoted again |
| A typed overwrite of an input resettles the entity; a raw write is stored and not derived until someone calls `resettle` | `component_static.hpp:73`, `SR:712-730`; `common/CLAUDE.md:80-83` | The box and the layer become inputs of the entry |
| Eligibility does not need a voxel set | `common/static_residents.hpp:95-130` | A bare collider can be declared static |
| `C_Settled` is not saved | `engine/world/include/irreden/world/save_component_inventory.hpp:294-298` | A load restores a static collider as settling, and adopt files it again |

| Step | Matches | Does |
|---|---|---|
| Adopt | Collider rows with `C_Static` and without `C_Settled` | Upserts the entry in its chunk's partition on every dispatch, as a deriving system must (`SR:890-892`), and on the first one attaches a membership component, `C_ColliderIndexed`, holding the entry's chunk and slot. Promotion then removes the row from the match. A resettle returns it (`common/static_residents.hpp:240-253`) |
| Evict | Rows with `C_ColliderIndexed` that are no longer static colliders: thawed (`:222-232`), or stripped of the collider | Removes the entry and detaches the membership. The matched set is empty except on the dispatch after such a change |
| Destroy | A pre-destroy hook, the documented sweep for keyed state (`engine/entity/CLAUDE.md:100-108`) | Reads the dying entity's `C_ColliderIndexed` and removes the entry, through `singletonOrNull`: one optional lookup per destroyed entity. Hooks do not fire during `destroyAllEntities`, where the index dies with the world |

### Sleeping bodies and regions at a reduced cadence

Both are unbuilt. The owner decided their shape on 2026-12-09; this fixes
what each must provide, and slices 9a and 10a design the rest.

**Sleep.** A body that `COLLISION_RESPONSE` has rested (`resting_`,
`CR:96-102`) still costs a mover every tick: gravity adds velocity and the
response cancels it. Sleep must take it out of the awake tier until a mover's
query hits its box, an entry it touches leaves, or code wakes it. By decision
it is a tag of its own, which the engine adds and removes, with the matching
policy the static tag has. `C_Static` is not reused: its contract says "The
engine never infers it" (`SR:15-16`), and a frozen body is still matched by
`ACCELERATION_3D`, which writes only velocity
(`update/systems/system_acceleration.hpp:17`, `SR:958-964`), so the sleep
policy must also exclude velocity writers. Slice 9a settles who may wake a
sleeper, the full list of systems that exclude one, and whether sleep is
saved.

| Cadence | At cadence k |
|---|---|
| What master has | Cadence per system, not per region: `setSystemCadence` or a `kCadence` member skips the whole dispatch on off ticks, and `accumulatedDeltaTime` tells a throttled system how much time it covers (`engine/system/include/irreden/ir_system.hpp:766-810`). No tracked prefab system or creation sets one, and the integrators and the response read the fixed step (`update/systems/system_velocity.hpp:27`, `CR:267`) |
| What a region class needs | By decision the creation sets a class per world chunk through an engine API and the engine does not infer one, which keeps simulation rate separate from render visibility. An entity takes its chunk's class as archetype membership, and each system in the motion chain gets one dispatch per class. The scheduler cannot express that: it keeps one id per `SystemName` and rejects a system added to a pipeline twice (`engine/system/CLAUDE.md:83-86`, `:135-138`) |
| The event sweep | Stays correct: it measures a collider's displacement since that collider was last swept (`NP:123-130`), so it covers k updates as one straight segment |
| The response sweep | Must read the same interval as its integrator. It recovers its start from `velocity * dt` with the fixed step (`CR:141`, `:267`); both read `accumulatedDeltaTime`, or both keep the fixed step |
| Time of impact | Is recorded in updates before the end of the dispatch, not as a fraction: a contact at fraction f of a class-k sweep has time -k(1 - f). Times of different classes are then comparable, and "earliest" is the smallest |
| Contacts between classes | Each class has its own mover partition, rebuilt when it is due and stamped with that tick. A fast mover meets a slow one at its last sampled box, so the error is the slow body's travel over its interval; that this is acceptable is **unverified** |
| A class that skips collision | Has no build and no collision dispatch. Its movers are in no partition, so nothing can hit them, and its listeners keep the event they last had |

### Chunks

The index is partitioned with the helpers the world already has: 32-voxel
cubic chunks (`engine/common/include/irreden/ir_constants.hpp:20`),
`worldToChunk` and a packed 64-bit `ChunkKey` (`world/chunk_coord.hpp:26`,
`:54-60`, `:82-86`). `worldToChunk` takes integers, so a box corner is floored
first, as `world/systems/system_propagate_chunk_membership.hpp:95-100` floors
a translation. The index needs neither `C_ChunkMembership` nor the
creation-supplied `ChunkResidencyManager` (`:66-70`).

| Question | Answer |
|---|---|
| Is the index per chunk? | Yes. A static partition holds one chunk's entries sorted by cell and is re-sorted only when its set changes. Entries added since the last sort sit in a short unsorted tail that queries scan, and the build re-sorts a bounded number of partitions per dispatch. A mover partition is rebuilt each dispatch, which clears its 521 cell counters. Partitions are pooled and kept when empty, so a mover crossing chunks allocates nothing; `dropChunk(key)` releases one |
| A collider that straddles cells or chunks | Is filed at the finest level whose cell is at least as long as its box, in every cell of that level it overlaps: at most eight. A box longer than 16 goes on the chunk list of every chunk it overlaps, so a floor slab costs one reference per chunk it covers and a query reads only its own chunks' lists. No list is world-wide. A pair seen in several cells is reported in the one holding the minimum corner of the two boxes' intersection |
| A chunk becomes resident | Its colliders are created or loaded, settle and are adopted. Until promoted they cost one record each per dispatch |
| A chunk leaves | On master, eviction saves voxels and frees the pool slice and does not touch the chunk's entities (`engine/world/src/chunk_residency.cpp:364-384`). The index follows entity lifetime: entries leave as entities are destroyed |
| A collider on a prefab part | LOD decides which parts exist (`docs/design/lod-strategy.md:447-454`). A collider on a part that zoom destroys would make contacts depend on zoom, so colliders belong on the root or on a `resident` part (`:427`) |

## The structure

| | Dense sorted grid per chunk, fixed levels | Single-level uniform grid | Incremental sweep-and-prune | Dynamic bounding-volume tree |
|---|---|---|---|---|
| Build for M movers | Counting sort over an array: O(M), contiguous, no per-cell allocation | The same | Endpoint lists persist; movers swap past neighbours | Refit or reinsert, O(M log N) at worst; fat boxes skip slow movers |
| Static majority | A partition sorted once per change | The same | Static endpoints stay, but every mover sorts against all of them on three world-wide axes | A static tree built once |
| Mixed box sizes | A box goes to the level that fits it | Large boxes fall to a list every query scans | Handled | Handled best |
| Chunk streaming | Add or drop a partition | The same | Bulk insertion and removal in world-wide lists | Per-chunk trees, or bulk node churn |
| Stacks on one axis | Unaffected | Unaffected | Swap storms when many boxes share an axis range, as columns of bodies under gravity do | Unaffected |
| Queries from workers | Read-only arrays, contiguous | The same | A pair set is maintained, not queried; hard to split across workers | Read-only, pointer chasing |
| Determinism | Query results do not depend on build history | The same | State depends on history, so save, load and replay must rebuild it | Shape depends on insertion history |

**Chosen: the dense sorted grid per chunk, with fixed levels.** Boxes are
axis-aligned in world space, the world is already cut into 32-voxel chunks
with integer helpers, and most colliders never move: a partition sorted once
per change does the static work and an O(M) counting sort does the movers'.
The levels are cells of edge 4 (512 a chunk), cells of edge 16 (8 a chunk)
and the chunk list; the edges are placeholders. A static record is the entity
id, the box, the layer, the mask and flags, 48 bytes; a mover record adds its
displacement, 56 bytes. A partition's sorted statics are those records alone,
ordered by cell, beside an offset table of one `uint32` start per cell plus an
end: a query reads a cell's range from the table and does no search. A static
is filed with no displacement, so the cell it sits in is the canonical cell
the query compares against, with no stored key. The table is rebuilt wherever
the sorted set changes: the bounded re-sort, a removal and a dropped chunk.
Statics filed since the last re-sort wait in an unsorted tail that queries
scan, and mover entries keep their cell key and are found by binary search.
In each partition it overlaps, a query reads the
cells under its box at both levels and the chunk list: three ranges at best,
24 at worst, and about four on average for a unit box placed uniformly
((1 + 1/4)^3 + (1 + 1/16)^3 + 1). It does so in the static partition and in
each class's mover partition, with one `ChunkKey` lookup per chunk, since
movers are sorted by chunk. Whether that fits 250 ns is **unverified**.

**Runner-up: the dynamic bounding-volume tree.** It wins if box sizes spread
further than the levels cover, or if movers are few and slow enough that fat
boxes skip most updates. It loses here on memory locality, on a shape that
depends on insertion history, and on bulk churn when chunks stream.

**Where a mover's sweep start lives.** Master keeps it on `C_ContactEvent`
(`update/components/component_contact_event.hpp:19-23`), so only listeners
are swept. Here any collider can be hit, and a mover tested without its
displacement could pass through a thin listener, against the guarantee at
`NP:145-154`. The build therefore attaches `C_ColliderMover` to every awake
collider on first sight, as a deferred change because the build walks nodes
itself: the previous translation, the row's record index and the tick that
index is valid for, about 20 bytes. As on master, a first dispatch is unswept
and only a node with `C_Velocity3D` is swept; a collider that returns to the
awake tier after a thaw counts as first seen, so it is not swept from a stale
start. The mover record carries the displacement, and its box is grown back
along it for filing. The dispatch after many awake colliders first appear
pays one archetype move each, a one-time cost that is **unverified**.

**Across workers.** Queries only read the index, so they fan out:

| Concern | Design |
|---|---|
| Dispatch | The build fills mover records with `IRJob::parallelChunks`, and the detection system runs its queries with `IRJob::parallelForAutoGrain` from `beginTick`. Both run one serial pass when there is no job manager (`engine/job/include/irreden/ir_job.hpp:63-75`, `:77-99`), which every collision suite but `test/update/collision_response_test.cpp` lacks; the raw `parallelFor` asserts there (`engine/job/src/ir_job.cpp:36-44`) |
| Placement | With a pool both helpers dispatch from the main thread only, so both systems are registered main-thread, and a main-thread system cannot share a pipeline group (`engine/system/CLAUDE.md:117-123`) |
| Writes | A task appends contacts to a per-worker queue (`engine/job/include/irreden/job/worker_block_queue.hpp:22`) and writes no component. That removes the reason the event system is serial today: its tick writes the other row's event (`NP:271-275`) |
| Pair rule | A pair is emitted by one side only: by the mover when the other record is not a query source, and by the lower entity id when both are. The test always takes the lower id as its first box, so the two records of a pair agree bit for bit |
| Merge | The queues are merged and ordered by entity, time and other id. With the pair rule the buffer is meant to be a function of the colliders, not of the worker count or the archetype order; slice 8's zero-worker run checks it |

**Where a GPU broad phase becomes the answer.** When the awake, due movers of
one dispatch exceed what the workers finish in 1.0 ms and sleep and cadence
cannot reduce them, a counting-sort grid in compute handles an order of
magnitude more (**unverified**). It is not the first step: contacts are
consumed on the CPU in the same dispatch, so the result needs a synchronous
read-back inside UPDATE or arrives a tick late; buffers would have to match
bit for bit across OpenGL, Metal and the CPU; and unit tests and GPU-less CI
hosts (`docs/agents/VALIDATION.md:28`) need the CPU path regardless.

## The contact buffer

| Field | Meaning |
|---|---|
| `self_`, `other_` | The listener and what it touched. A pair of listeners appears twice, once under each |
| `time_` | Updates before the end of the dispatch at first touch, from -k to 0 for a class at cadence k; the start of the interval when the boxes already overlapped |
| `axis_`, `sign_` | The face of first touch: the axis whose entry came last and the direction of relative motion on it. None when the boxes already overlapped |
| `selfLayer_`, `otherLayer_` | Both layers, so the dispatcher routes without a lookup, as `ContactPair` does (`update/components/component_overlap_contact_batch.hpp:26-32`) |

`IRMath::sweptAabbOverlap` computes the entry fraction, as the maximum over
axes, discards it and does not track the axis
(`engine/math/include/irreden/math/physics.hpp:56-80`). Slice 3 adds a
sibling that returns both; the boolean form stays.

**The response writes to it too.** By decision `COLLISION_RESPONSE` appends
the contact it resolves, with the face it stopped on (`CR:210-230`), so a
listener sees what it rests on without a second detector testing the same
pair. The response runs after the contact consumers, so its records join the
buffer of the next update and a listener reads them one update after the
stop. How a pair that both systems report is merged is for slice 7's plan.

**Where it lives.** A singleton component, `C_ContactBuffer`: world-scoped
state belongs in a singleton (`.claude/rules/cpp-globals.md:39`), resolved
once in `beginTick` (`.claude/rules/cpp-ecs-smells.md:31-37`).
`C_ContactEvent` on the listener's own row gains `first_`, `count_` and the
tick they are valid for, beside the primary's `otherEntity_` and `time_`, so
a consumer with `C_ContactEvent` in its archetype, as every consumer on
master has, reads its range with no lookup. Who writes the event:

| Listener | Written by |
|---|---|
| Awake, with `C_ColliderMover` | The detection system's row tick, from the row's record index when that index carries this tick. Any other tick reads as no contacts |
| Static, in a class that is not due, or first seen this dispatch | `endTick`, by entity id with `getComponentOptional`, once per touched listener; listeners written that way last tick and untouched now are cleared the same way. This is a stated deviation from the once-per-batch form of `.claude/rules/cpp-ecs.md:27-36`, bounded by the listeners touched this tick and last, because a registration over static listeners would walk them all |

**The primary.** The first record of the group: the earliest `time_`, ties to
the lower `other_`. `otherEntity_`, `entered_`, `stayed_` and `touching_`
keep their meaning for it, so the five contact consumers of the inventory
compile unchanged and behave as before whenever a listener touches one
collider. When it touches two, they see the earliest contact where master
gives the last one written in archetype order (item 1 below). That is the
behaviour change, and slice 4's trace cases pin the new rule. Slice 8 brings
three more, each pinned by a named case; the owner accepted the first two on
2026-12-09:

| Change | Consequence that needs a case |
|---|---|
| A collider no longer needs `C_ContactEvent` to be hit; the component becomes the listener's opt-in. Master tests only colliders that carry one (`NP:157-161`, `:178-184`), which at 100,000 static colliders is 100,000 events nobody reads | `RHYTHMIC_LAUNCH` grounds on whatever its primary names (`update/systems/system_rhythmic_launch.hpp:89-95`), so a wall in an accepting layer becomes its platform; and a Lua enter handler fires for a pair with one listener. Layers remain the author's control. Slice 8 has a case for each |
| Two colliders that cannot move are never tested against each other | A static trigger volume needs an awake mover to enter it |
| The detection system ages the events it writes | `COLLISION_EVENT_CLEAR` visits every `C_ContactEvent` each tick (`update/systems/system_collision_event_clear.hpp:12-27`) and becomes a no-op, below |

**Surface this retires or adds.** The engine API removal rule needs the
owner's sign-off to remove an engine component or system
(`docs/agents/CLAUDE-BASELINE.md:179-185`), so each retired piece is
deprecated with the markers of `docs/agents/CODE-CONVENTIONS.md:140-150` and
stays:

| Surface | Slice | What it becomes |
|---|---|---|
| `C_OverlapContactBatch` and `ContactPair` | 4 | Deprecated and unused; its save row stays (`engine/world/include/irreden/world/save_component_inventory.hpp:267`, `:608`) |
| `C_ContactEvent::normal_` | 4 | Kept, and set from the primary's face instead of a constant; zero when the boxes already overlapped. Issue #5467 leaves the field in place for the same reason |
| `C_ContactEvent::previousTranslation_`, `hasPreviousTranslation_` | 8 | Deprecated and unused; the sweep start moves to `C_ColliderMover` |
| `COLLISION_EVENT_CLEAR` | 8 | A deprecated no-op that keeps its `SystemName` and Lua binding (`engine/system/include/irreden/system/ir_system_types.hpp:93`, `engine/script/include/irreden/script/lua_pipeline_bindings.hpp:121`), as the render module keeps its retired setters (`render/CLAUDE.md:194-200`). A pipeline that still registers it beside the detection system therefore ages nothing twice |
| New: `C_ContactBuffer`, `C_ColliderIndexed`, `C_ColliderMover`, the index singleton | 4, 6 | A save-inventory row each, all opted out: they are derived, and a load rebuilds them |

| Lua surface | Change |
|---|---|
| `C_ContactEvent`'s binding, constructors only today (`update/components/component_contact_event_lua.hpp:12-15`) | Gains read-only `other`, `time`, `entered`, `touching`, `first` and `count`, read through the column view a Lua system gets for hand-bound components (`engine/script/CLAUDE.md:62-66`) |
| `IRCollision.contacts(event)`, new | Returns that row's records as an array of `{other, time, axis, sign, layer}`, built as `IRSpatial.queryRadius` builds its result (`engine/script/include/irreden/script/lua_spatial_bindings.hpp:35-55`) |
| `IRCollision.onOverlapEnter`, `onOverlapExit` | Signatures unchanged. `DISPATCH_LUA_OVERLAP` maps every record to the ordered pair of its ids, sorts, drops adjacent duplicates and merges the list with last tick's. All enters fire and then all exits, as on master (`update/systems/system_dispatch_lua_overlap.hpp:112-123`), each in ascending pair order, with no hash map and no allocation after warm-up |

## Ordering and correctness

**Pipeline order.** `PROPAGATE_TRANSFORM`, `BUILD_COLLIDER_INDEX`,
`COLLISION_NOTE_PLATFORM`, `DISPATCH_LUA_OVERLAP`, the contact consumers,
`COLLISION_RESPONSE`. Index records are copies keyed by entity id, so nothing
in the index points at a row.

**The rule that keeps a record true.** Between the build and the last
collision consumer of an update, nothing may write a collider's
`C_WorldTransform`, box or layer, except `COLLISION_RESPONSE` moving its own
bodies after detection. Master already holds to it: none of the five contact
consumers registers `C_WorldTransform`. A Lua overlap handler is bound by the
same rule. The tick stamp proves only that the build ran in this update, so
the row ticks check the rule in assert builds: a listener in the detection
system and a body in the response each compare their own row's box and layer
with their own record. A mover that neither listens nor responds is not
covered.

**When there is no build for the tick.** The build is one function over node
queries, the form `NP:178-184` uses, because it has three matches and a
system has one; `BUILD_COLLIDER_INDEX` calls it. A consumer that finds its
class partition without this tick calls that function itself, in every build
type, and continues; both consumers' `beginTick` run on the main thread. A
pipeline that registers a collision system and no build system therefore
keeps working unedited, as the demo (`main.lua:55-61`), the existing suites
and any creation outside this tree do today. The build is a no-op when its
stamp already carries this tick unless a queued wake requires the index to be
rebuilt. That rebuild keeps every sweep sampled earlier in the update. Without
a queued wake, an assert build fails an assertion there because the repeated
call means the build system is registered after a consumer;
a release build cannot report it, since `IR_ASSERT` and the log macros expand
to nothing (`engine/profile/CLAUDE.md:37-38`, `:47-48`). A consumer never
skips the dispatch: that would leave last tick's `entered_` set, since
nothing else ages events, and bodies inside solids. Under cadence classes a
partition is valid while its tick is within its class's cadence.

| An entity that is, during the tick | Result |
|---|---|
| created before the build | Indexed this tick; at the world origin if created after `PROPAGATE_TRANSFORM` (item 4 below) |
| created after the build | Neither a candidate nor a source until the next dispatch; its row carries no record index for this tick, so it reads no contacts. Master tests it the same tick: a one-tick change, pinned by a case |
| marked with `IREntity::destroyEntity` | Still present this tick, as on master (`engine/world/src/world.cpp:641-644`) |
| destroyed eagerly after the build | Its mover record stays for the dispatch, so its id can appear as `other_`; consumers already guard a dead id (`update/systems/system_rhythmic_launch.hpp:54`; item 5). A destroyed static listener is skipped by the by-id write, which is why that write is optional |
| a static collider, thawed or destroyed | Its entry leaves at the next build, or at once through the pre-destroy hook |

## The measurement slice (one PR, after issue #5389)

Issue #5389 deletes the demo's own `--auto-profile` block, which today counts
UPDATE ticks and prints the scene summary (`main_lua.cpp:147-162`);
afterwards the flag closes a run after a number of RENDER frames, and the
slice is specified for that state. `IRCollisionOverlapDemo` gains a scale
scene, built in C++ as `spawnStressBoxes` is (`main_lua.cpp:82-95`) and run
by a new `scale_stress.lua` added to the demo's `irreden_bundle_assets` call
(`creations/demos/collision_overlap_demo/CMakeLists.txt:7`). Unit colliders
sit on a lattice at 400 a chunk, so 100,000 fill 250 chunks. Each carries
`C_Velocity3D`, zero for non-movers, so that the static readings below mean
something. A mover drifts at 0.5 blocks a second into a neighbour 0.25 blocks
away, and every tenth mover sits between two, so some listeners touch two.

| Axis | Values |
|---|---|
| Colliders N | 1,000; 10,000; 100,000; 300,000 |
| Moving share | 0%, 1%, 10%, 100%; at 300,000 also 3.3%, which is 10,000 movers |
| Non-movers | declared `C_Static`, and undeclared |
| Mode | events with every collider a listener; events with only movers listening; response (movers are bodies over a floor and the non-movers are solids) |
| Workers | `--worker-threads 0` and the automatic count |

Slice 1 also gives the two scans two counters each, held in the system's
params and reset each dispatch, with one slot per worker for the response,
which ticks across workers, summed in `endTick`; the build gets the same pair
in slice 6.
`rows` is each component row or index record the dispatch touches, in any of
its hooks, other than as the far side of a pair test; `pairs` is each
candidate pair it tests. `Walked` cannot serve: it is the matched row count
unless a whole-node tick reports otherwise
(`engine/system/src/system_manager.cpp:851-854`), so it never sees work done
in `beginTick`, where master's response snapshots every solid (`CR:265-289`)
and the converted systems run their queries. A scene system reads the
counters with `getSystemParams` (`engine/system/CLAUDE.md:92-94`) and prints,
at UPDATE tick 100,
`SCALE_STRESS colliders=<n> movers=<m> touching=<t> resting=<r> hash=<h>`
with `rows=` and `pairs=` per counted system; h hashes the listeners' contact
state. It also times its first two updates, and if one exceeds 250 ms it
prints the same line with `over_cap ms=<x>` and closes the window.

`scripts/perf/collider_controls.py` runs a named subset of the grid through
`repeat_profile.py` (one new `TARGETS` row,
`scripts/perf/repeat_profile.py:37-39`), five repeats in alternating order,
in a release build under `fleet-run --timeout` and the benchmark lease
`--auto-profile` already takes (`engine/tools/bin/ir-run:464`). Its table is
committed as `docs/perf/collider-scaling.md`, and a `Collider scaling` row
joins `docs/agents/VALIDATION.md`.

| The script | How |
|---|---|
| Counts a cell | `--auto-profile 600`; the cell counts only if its system row's `Calls` reaches 300. Updates per frame are not read: the engine-owned flag may pace one update per frame (`engine/time/CLAUDE.md:90-95`; **unverified** which it does) |
| Records a cell as over the cap | When the marker appears, with its `pairs=`. Master's event scan makes L(L-1) pair visits a tick for L listeners: 999,000 at 1,000; 99,990,000 at 10,000, which is also 100,000 colliders with a tenth listening; about 10^10 at 100,000 |
| Reads | `Avg(ms)`, `Max(ms)`, `Calls` and `Entities` of the `Velocity3D`, `PropagateTransform`, `CollisionNotePlatform`, `DispatchLuaOverlap` and `CollisionResponse` rows (`engine/profile/src/profile_report.cpp:363-398`). `Avg(ms)` is per dispatch and covers `beginTick` (`engine/system/src/system_manager.cpp:746-754`, `:837-845`); `Entities` is a run total, read over `Calls` |
| Bounds | The one-sided 95% upper bound of each row's mean, computed by the script with `upper_bound_95` (`scripts/perf/repeat_profile.py:111`), which `repeat_profile.py` applies only to frame and GPU metrics (`:1187-1231`) |

| Target | Reading on master that checks it | Later reading |
|---|---|---|
| S of at least 5 | `CollisionResponse`, a `PARALLEL_FOR` system that does query work (`CR:255`), at rule 1's control cell: `Avg(ms)` with no workers over `Avg(ms)` with the automatic count. `Velocity3D` is read too, but it is a memory-bound loop and bounds the ratio from above only | The same ratio for each converted system |
| A row can be touched inside p | `Velocity3D` `Avg(ms)` over its `Entities`: the floor for reading a row and writing a field | The build's `Avg(ms)` over its `rows=` |
| Static rows cost nothing | With non-movers declared, `Entities` over `Calls` of `Velocity3D` equals the movers (a pose writer matches no static row, `engine/system/CLAUDE.md:48`), and that of `PropagateTransform` exceeds them only by the settling rounds | `rows=` of the build, the detection and the response, under keep rule 1 |

**Keep rules for every conversion slice.** Rules 1, 3, 4 and 5 are readings
that can fail the slice. Rule 2 is the soft target, by decision: its reading
is recorded with the host it was taken on, and when it is over 1.0 ms the
largest cell under it is recorded as the supported awake-mover count. The
levers are then a smaller moving share, the cadence classes and the GPU step.

| # | Cell | The slice is kept only if |
|---|---|---|
| 1 | 100,000 colliders, 10% moving, non-movers declared | The system's `rows=` is at most the movers plus the settling rows plus the static listeners touched, and its `pairs=` is at most 64 times the movers (a placeholder). The positive control is master's `COLLISION_RESPONSE` at 10,000 colliders with 10% moving (9 x 10^6 rejects a dispatch, against 9 x 10^8 at 100,000): it must fail, reading 10,000 rows for 1,000 movers, and slice 1 records that failing line |
| 2 | The same cell | Recorded, not gating: the upper bound of its `Avg(ms)` against the 1.0 ms soft target, with the automatic worker count, on the host the reading names |
| 3 | 300,000 colliders, 10,000 moving | Its row is within 1.25 times the reading of rule 2. A row that grows with the static count fails |
| 4 | Events: 1,000 colliders, all moving, all listening. Response: the demo's 2,000 bodies on 40 undeclared solids, with `BUILD_COLLIDER_INDEX` registered (`main_lua.cpp:12-13`) | The mean of its row's `Min(ms)` is at most 1.10 times the mean of master's at the same cell, for the response cell and for the detection cell. For response, two Release trees run on one host in one session for 40 alternating rounds, reversing the order each round and guarding every run; the master arm is the last master tree before any index slice. A run's value is the response row's `Min(ms)`, and there is no spread check and no discarded session. A failing session is repeated once in full; two failures reject the slice. The table includes every run with `Total(ms) / Calls` beside `Min(ms)` for both arms, the host slug, both binary SHA-256 values, and the index-build row beside the response row |
| 5 | Every cell | The `SCALE_STRESS` line, hash included, is identical with no workers and with the automatic count. Against the previous slice's recorded line it is identical, apart from `rows=` and `pairs=`, which rules 1 to 4 judge and which the conversion slices lower by design, except where that slice changes behaviour: slice 4 may move `hash=` only, in cells where a listener touches two colliders; slice 7 moves nothing; slice 8 may move `touching=` and `hash=` in cells where only movers listen, and must leave every all-listening cell identical to slice 4's |

| Validator | Reading that proves the slice |
|---|---|
| Build | `fleet-build --target IRCollisionOverlapDemo`, `fleet-build --release --target IRCollisionOverlapDemo` and `fleet-build --target IrredenEngineTest` green |
| Unit tests | `ctest -R 'SweptAabbOverlap\|CollisionSwept\|CollisionResponse\|LuaCollision\|RhythmicLaunchRest'` passes with no test edit (45 cases in source); the counters change no result |
| Collider scaling (new) | `ir-acquire benchmark -- python3 scripts/perf/collider_controls.py --release --output <dir>` writes a row per cell with the mean, min, max and upper bound, fills the "reading on master" column above and records rule 1's control as failing; a cell with no report, no marker and too few `Calls` is an error |
| Perf gate | its `Gate controls` step (`bash scripts/tests/run_all.sh scripts/perf`, `.github/workflows/perf-gate.yml:83`) reports `PASS  test_collider_controls.py` with a non-zero test count |
| Python lint, Format, Whitespace, Instruction size, Instruction refs, Fleet tool tests | clean on `scripts/` and the branch's changed lines; the index suite passes with the new row (`bash scripts/fleet/tests/run_all.sh --only validation_index`) |

## Evidence

### Inventory

Both systems read the same box: `C_WorldTransform.translation_` plus
`centerOffset_`, plus and minus `halfExtents_`
(`update/components/component_collider_iso3d_aabb.hpp:11-24`, `NP:25-34`,
`CR:63-73`). Rotation and scale are not applied, so every box is world-axis
aligned. Neither system has a broad phase in the usual sense:
`broadPhaseIsoDepthSwept` (`NP:70-83`) and the swept-box reject at
`CR:170-174` run once per pair, after the pair has been visited.

| Item | Detects | On contact | Tests per UPDATE tick |
|---|---|---|---|
| `COLLISION_NOTE_PLATFORM` (`NP:155-330`) | Swept overlap between any two entities carrying `C_WorldTransform`, `C_ColliderIso3DAABB`, `C_CollisionLayer` and `C_ContactEvent` (`NP:157-161`) whose layers accept each other both ways and are both solid (`NP:222-225`, `update/components/component_collision_layer.hpp:28-33`). A collider with `C_Velocity3D` is swept over its displacement since the last tick (`NP:123-130`, `:230-258`) | Writes `C_ContactEvent` on both colliders of each row's first overlap (`NP:264-276`). If the `C_OverlapContactBatch` singleton exists, appends every pair once (`NP:278-299`). Moves nothing | N rows against N candidates. With pair emission, N(N-1) pair visits, each unordered pair tested from both sides. Without it a row stops at its first overlap (`NP:300-304`), so N(N-1) is the no-contact worst case. Each row also makes four `getComponentData` hash lookups per candidate node (`NP:209-214`, `engine/entity/include/irreden/entity/entity_manager.hpp:635-654`), 4 x N x M for M collider nodes; each matching node makes one node query and one singleton lookup (`NP:175-184`); the end hook walks all colliders once (`NP:311-327`) |
| `COLLISION_RESPONSE` (`CR:254-338`) | A body with `C_CollisionResponse` (`CR:329-336`) sweeping from `translation - velocity * dt` into solid colliders that carry no `C_CollisionResponse` (`CR:269-289`), and into its own floor plane. Only the body's mask is read (`CR:160`) | Stops the body on the nearest face per axis in the order z, x, y; reflects or rests it; writes velocity, both transforms and `resting_` (`CR:83-108`, `:186-234`, `:309-321`). Raises no event | B x S padded box rejects (`CR:159-174`), `PARALLEL_FOR` over bodies (`CR:255`), after one snapshot of the solids (`CR:265-289`). Bodies never test each other |
| `COLLISION_EVENT_CLEAR` (`update/systems/system_collision_event_clear.hpp:12-27`) | Nothing; it ages each `C_ContactEvent` | none | N |
| `DISPATCH_LUA_OVERLAP` (`update/systems/system_dispatch_lua_overlap.hpp:72-183`) | The difference between this tick's pair set and the last one's | Calls `IRCollision.onOverlapEnter` and `onOverlapExit` handlers keyed by layer pair (`:113-123`; binding `engine/script/include/irreden/script/lua_collision_bindings.hpp:69-113`) | P pairs: P hash inserts and about 2P finds |
| `IRMath::sweptAabbOverlap` (`engine/math/include/irreden/math/physics.hpp:55-82`) | The slab test the event system's sweep ends in (`NP:104-118`) | none | once per pair that survives the pre-reject |
| Lua bindings: the collider, layer and response components; `C_ContactEvent` as constructors only (`update/components/component_contact_event_lua.hpp:12-15`); the four system names (`engine/script/include/irreden/script/lua_pipeline_bindings.hpp:121-124`) | Nothing | none | none |
| Contact consumers: `SPRING_PLATFORM` (`update/systems/system_spring_platform.hpp:50-64`, `:125-141`), `RHYTHMIC_LAUNCH` (`update/systems/system_rhythmic_launch.hpp:89-112`), `ACTION_ANIMATION` (`update/systems/system_action_animation.hpp:54-75`), `VOXEL_SQUASH_STRETCH` (`voxel/systems/system_voxel_squash_stretch.hpp:82-88`), `CONTACT_MIDI_TRIGGER` (`audio/systems/system_contact_midi_trigger.hpp:25-30`) | Nothing; they read `entered_`, `touching_` and `otherEntity_` | Spring, launch, animation, squash, a MIDI note | one row each |

Issue #5467 deletes three uncalled static helpers (`NP:21`, `:54-66`,
`:85-101`). `CONTACT_NOTE_BURST`, `CONTACT_TRIGGER_GLOW` and
`REACTIVE_RETURN_3D` leave with issue #5495; they read `C_ContactEvent` and
detect nothing, so no collision system exists only to feed them. The engine's
other overlap tests are outside this design: the mouse hit tests are one
cursor point against every hit box
(`input/systems/system_hitbox_mouse_test.hpp:39-62`), `IsoSpatialHash` is an
iso-screen index for the culling minimap (`render/iso_spatial_hash.hpp:30-75`),
picking casts a ray against voxels (`render/picking.hpp:393-512`), and the
field placement kit answers where free space is
(`spatial/field_placement.hpp:321`).

### Behaviour on master that no test pins

| # | Behaviour | Evidence |
|---|---|---|
| 1 | **Which contact an entity keeps** depends on creation order, and no test has one collider overlapping two. The owner's decision replaces this rule with "the earliest" | `markContact` writes both colliders of a row's first overlap (`NP:264-276`), so `otherEntity_` is whatever wrote it last in archetype-node then row order (`engine/entity/include/irreden/entity/archetype_graph.hpp:43`; rows swap on removal, `engine/entity/src/entity_manager.cpp:1261-1280`). `normal_` is a constant per role (`NP:269`, `:274`) |
| 2 | **Lua callback order** is a hash map's, and the map allocates in the tick. Whether the order differs between the standard libraries of the three presets is **unverified**. The owner's decision defines the order | Handlers fire in the iteration order of an `std::unordered_map` refilled each tick (`update/systems/system_dispatch_lua_overlap.hpp:107-123`). The map is node-based, so `clear()` frees and `emplace` allocates a node per pair every tick (`:107-110`), against `.claude/rules/cpp-ecs.md:140-144` |
| 3 | **The per-pair pre-reject can drop a real overlap** (computed in 32-bit floats; **unverified** in a running build). Issue #5545, in progress, rewrites these lines to sum the depth as a float; issue #5550 changes the helper | It compares depths from `pos3DtoDistance(vec3)` (`NP:44-45`), which truncates to an integer (`engine/math/include/irreden/ir_math.hpp:1219-1221`, `:1568-1570`), against unrounded extents (`NP:46-51`). Boxes with half extents (0.5, 0.5, 0.25) centred at (0.3, 0.3, 0.3) and (1.26, 1.26, 0.78) overlap on all three axes; their depths truncate to 0 and 3, the summed extent is 2.5, and the pair is rejected before the slab test |
| 4 | **A collider created after `PROPAGATE_TRANSFORM` is tested at the world origin that tick, and a mover is swept from the origin to its real position on the next** (**unverified**) | `createEntity` attaches a default `C_WorldTransform` when the caller supplies none (`engine/entity/include/irreden/ir_entity.hpp:159-176`, `common/components/component_world_transform.hpp:19-22`). The end hook stores that origin as the next sweep's start (`NP:319-325`, `:123-130`), and a `COLLISION_RESPONSE` body corrected at the origin carries the correction into its local transform (`CR:321`) |
| 5 | **An exit handler can receive a destroyed id** | A pair missing this tick is routed from last tick's copy (`update/systems/system_dispatch_lua_overlap.hpp:119-123`) |

## Options compared

| | (a) Do nothing | (b) A grid each system rebuilds per tick | (c) Colliders in `C_SpatialIndex` | (d) The tiered shared index |
|---|---|---|---|---|
| Work per dispatch at 100,000 colliders | 10^10 pair visits if all listen | Every collider re-binned: at least 100,000 records | Every tagged entity re-inserted, plus a foreign read per hit | Awake movers only |
| Meets 1.0 ms at 100,000 | no | no: 10 ns a row is the whole allowance | no | at up to 12,500 movers, on the targets (**unverified**) |
| Added pipeline entries | none | none | a tag and a build system on every creation | one build system |
| Created or destroyed mid-tick | as today | as today | stale until the build slot | one-tick delay for an entity created after the build |
| A third consumer (a Lua box query, a ray cast) | no | no | partly | yes |

Option (b) is what the first version of this document recommended, for counts
near the tracked scenes; the scale decision rules it out. Option (c) cannot
serve as built: `queryAabb` returns entities whose origin lies in the box
(`spatial/spatial_grid.hpp:119-123`), a hit carries only an id and a point
(`:34-37`), so the narrow phase would read the other entity once per
candidate, which `.claude/rules/cpp-ecs.md:27-36` rules out, and the build
re-inserts every tagged entity each tick
(`spatial/systems/system_build_spatial_index.hpp:26-37`). Option (d) costs a
build slot and the ordering rule above.

## Migration path

Each row is one PR. Sizes are estimates. Slices 2 to 5 can start before the
measurement, because the owner's decisions already fix them; slices 6 to 8
wait for slice 1's table, which their keep rules compare against. Each slice
updates `spatial/CLAUDE.md` or `update/CLAUDE.md` with what it changes.

| # | Slice | Size | Waits for | Validators and reading |
|---|---|---|---|---|
| 1 | Measurement: the scale scene, the two counters (`COLLISION_NOTE_PLATFORM` is registered through `createSystem` with no params object, `NP:156-157`, and gains one), the summary and over-cap lines, the controls script and the recorded table | L, about 950 lines | issue #5389, itself behind #5388 (in progress) and #5385 | [§ The measurement slice](#the-measurement-slice-one-pr-after-issue-5389) |
| 2 | Contact trace test, `test/update/collision_contact_trace_test.cpp`: a seeded lattice of 64 event colliders, half moving, for 120 ticks, asserting each listener's `touching_` and `entered_` and the set of pairs each tick against a reference in the test. The reference visits all pairs and calls the system's own per-pair functions (`NP:70-83`, `:104-118`, `:123-130`), as `test/update/collision_response_test.cpp:595-626` calls `resolveCollisionBody`, so it pins which pairs are found and needs no edit when issue #5545 lands. Named cases record master for: one collider overlapping two; three simultaneous Lua enters, as a set; a collider destroyed while touching; a mover created after `PROPAGATE_TRANSFORM` | M, about 300 lines | nothing; open PR #5280 holds `test/CMakeLists.txt` | Unit tests: `ctest -R CollisionContactTrace` passes on master with no engine change. The PR states the `otherEntity_` master yields in the two-overlap case |
| 3 | `IRMath::sweptAabbHit`: the slab test returns the entry fraction and its axis; `sweptAabbOverlap` calls it | S, about 120 lines | nothing | Unit tests: `ctest -R SweptAabb` passes the four existing cases unedited and adds fraction and axis cases, including zero motion and overlap at the start |
| 4 | The contact buffer on today's scan: `C_ContactBuffer` and its save row; `C_ContactEvent` gains its range and time; the scan no longer stops at a row's first overlap (the cost master already pays when pairs are emitted, `NP:300-304`), and the primary becomes the earliest; `normal_` is set from the face; `DISPATCH_LUA_OVERLAP` derives enter and exit from sorted pairs; `IRCollision.contacts` and the read-only event fields; `C_OverlapContactBatch` is deprecated | L, about 650 lines | 2, 3, and issues #5467 and #5545 (same file) | Unit tests: the trace's pair set and `entered_` are unchanged; its two-overlap case is edited to assert the earliest contact, and the PR names that as the behaviour change; new cases for time order, ties, and the order of three simultaneous Lua enters; `ctest -R 'LuaCollision\|Save'` passes with no existing case edited. Rules sweep: `fleet-rules-sweep --pattern 'C_OverlapContactBatch' --glob 'system_*.hpp' engine` exits 1. Instruction refs pass with the `## Deprecated` section `update/CLAUDE.md` gains |
| 5 | The grid type: `IRPrefab::Spatial::ColliderGrid`, pooled partitions, levels, tail and chunk lists, sharing the cell key with `SpatialGrid` | M, about 450 lines | nothing | Unit tests: `ctest -R 'SpatialGrid\|SpatialIndexSystem'` 12 of 12 with no test edit; new cases equal a brute-force scan over 10,000 seeded boxes across chunk borders, with exact-touch, negative, oversize and straddling boxes, before and after a re-sort, each pair reported once; a repeated build and query grow no capacity. Header conventions clean |
| 6 | `BUILD_COLLIDER_INDEX`: the index singleton, adopt, evict, the pre-destroy hook, `C_ColliderIndexed` and `C_ColliderMover` with their save rows, mover partitions, the tick stamps; no consumer yet | L, about 750 lines | 1, 5 | Unit tests: a collider is filed when it settles, leaves on thaw and on destroy, and is re-filed on resettle and after a later attachment; a mover's second dispatch carries its displacement; a second build in one update is a no-op and fails the registered-after-a-consumer assertion. Collider scaling: keep rules 1 to 3 for the build row. `ctest -R Save` passes with the new rows |
| 7 | `COLLISION_RESPONSE` takes its solids from the index and appends the contacts it resolves to the buffer. A dispatch with at most 64 response solids resolves against a bounded record list maintained by the index; larger dispatches query the grid. The suite may lower the limit to zero to force the grid path. Both paths build the same narrow-phase record, and `pairs_` counts every tested solid. Contacts are collected, and each body's index record looked up, only while some indexed collider listens | M, about 400 lines | 4, 6 | Unit tests: `ctest -R CollisionResponse` passes with no existing case edited and no build system registered (the response builds the index itself), with solids declared static and undeclared, with the grid forced, with direct and grid results and appended contacts bit-identical, and with exact pair counts at the limit and one solid over it. A 256-solid scene with non-zero center offsets equals `resolveCollisionBody` bit for bit and reads fewer than 256 pairs. A listening body reads the resolved contact and face on the following update. Collider scaling: keep rules 1 to 5 for the response row, including the alternating two-tree reading defined above |
| 8 | `COLLISION_NOTE_PLATFORM` queries the index across workers, groups contacts and writes each row's event; any collider can be hit; `COLLISION_EVENT_CLEAR` and the sweep fields on `C_ContactEvent` are deprecated | L, about 750 lines | 4, 6 | Unit tests: the trace passes with no job manager and with two workers; the three suites that still register `COLLISION_EVENT_CLEAR` pass unedited, and since none registers `BUILD_COLLIDER_INDEX` they also cover the self-build path; new cases for a launch body grounding on a collider without `C_ContactEvent`, a Lua enter for a pair with one listener, a fast non-listener meeting a thin listener, two static colliders not meeting, and an entity created after the build. The PR body lists the three behaviour changes. Collider scaling: keep rules 1 to 5 for the detection row, and 2, 3 and 5 for the dispatch row, which reads contact records and not colliders |
| 9a | Sleep design note: the tag, who may wake a sleeper, every system that must exclude one (velocity writers among them), and whether sleep is saved | S | nothing | The note is merged with its validators named; Instruction refs pass |
| 9b | Sleep | M or L | 7, 9a | Unit tests: a body rests, sleeps, and wakes on a hit, on its support leaving and on a wake call; a sleeper gains no velocity. Collider scaling: a pile of 10,000 resting bodies reads `rows=0` after it sleeps |
| 10a | Scheduler: one dispatch of a system per cadence class. Either several instances of one `SystemName`, which the name registry and the pipeline reject today, or a dispatcher that skips the archetype nodes of a class that is not due and reports that class's accumulated time | M, about 350 lines | a short design note that picks one of the two shapes and fixes the API by which a creation sets a chunk's class | Unit tests: `ctest -R SystemCadence` passes unedited; new cases dispatch a class at cadence 4 on every fourth update, with four steps of accumulated time, beside a class at cadence 1 of the same system |
| 10b | Cadence classes in collision: the class tag, per-class mover partitions and stamps, the response and its integrator on `accumulatedDeltaTime` | M, about 450 lines | 8, 10a | Unit tests: a body at cadence 4 lands on the face it lands on at cadence 1; a fast mover meets a slow one, and the earlier of their contacts is the primary. Collider scaling: a class at cadence 4 is called, and its movers are visited, about a quarter as often as at cadence 1. The time is recorded in [`collider-scaling.md`](../perf/collider-scaling.md#the-timed-readings) with no pass mark |
| 11 | Docs: the status of `docs/design/lua-world-space-neighbour-query.md:3-4` (says proposed; it shipped), of `docs/design/lua-physics-bindings.md:88-93` (names a retired component) and of `SR:3-4`; `engine/input/CLAUDE.md:121-124`, which says hover detection tests `C_HitboxRect` and `C_HitboxCircle` and no system reads them | S | issue #5467 (same design note) | Instruction size, Instruction refs |

### Tests that pin today's behaviour

No reference set pins any of it: the demo has no committed reference image or
expected output, and no script reads its summary lines. The pins are 45
collision cases, those below and the 4 of `LuaCollisionResponseTest` for the
Lua binding of `C_CollisionResponse`, and the 12 point-index cases of
`test/ecs/spatial_grid_test.cpp`.

| Suite | Cases | Pins | Does not pin |
|---|---|---|---|
| `SweptAabbOverlap`, `CollisionSweptTest` (`test/ecs/collision_swept_test.cpp`) | 4 + 5 | The slab test; a swept landing and its `otherEntity_` (`:150-164`); touching counts (`:175-186`); the sweep under a rotated, scaled parent (`:188-222`); no sweep on a first tick (`:224-237`) | One collider overlapping two; pair emission |
| `RhythmicLaunchRestTest` (`test/update/rhythmic_launch_rest_test.cpp`) | 6 | Born-touching, landing and spring catch through the full pipeline (`:72-80`) | Two platforms under one block |
| `LuaCollisionBindingsTest` and its unregistered case (`test/script/lua_collision_bindings_test.cpp`) | 6 + 1 | Enter once, exit once, layer-pair routing, argument order | Callback order: the two-enter case accepts either (`:147-165`) |
| `CollisionResponse*` (`test/update/collision_response_test.cpp`) | 19 | Bounce, friction, seams, layer mask, floor, tunnelling; bit-identical rest (`:491`); per-worker scratch capacity (`:547-560`); the narrow phase's signature (`:595-626`) | More than 64 solids |

## What is not worth doing

| Not worth doing | Why |
|---|---|
| Inferring that a collider is static by comparing its transform between ticks | A snapshot compare still reads every row, and the engine has a declared signal |
| Putting mouse hit tests, picking or `IsoSpatialHash` on the index | One query point or one ray is already linear |
| Fixing the consumers' reads of another entity here. `SPRING_PLATFORM` is a listed deviation (`.claude/rules/cpp-ecs.md:162-166`); `RHYTHMIC_LAUNCH` and `ACTION_ANIMATION` do the same (`update/systems/system_rhythmic_launch.hpp:57-61`, `:120`; `update/systems/system_action_animation.hpp:62`), and `VOXEL_SQUASH_STRETCH` reads its launch partner at `voxel/systems/system_voxel_squash_stretch.hpp:108` | The buffer gives them the other entity's id and layer, not its velocity or timer; that payload is a different change |
| Renaming `COLLISION_NOTE_PLATFORM` (`docs/design/lua-physics-bindings.md:109-113`) | Independent of scale |
| Deciding here how bodies respond to each other | Independent of scale; [`collision-body-response.md`](collision-body-response.md) owns it, and takes its pairs from the same grid structure |
| Putting non-box shapes in the index | The AABB index remains the broad phase for every collider. Voxel-shaped and round colliders refine a pair after the index returns it; [`collision-shapes.md`](collision-shapes.md) owns that refinement |

## Risks

| Risk | What limits it |
|---|---|
| A target is wrong: a query costs more than 250 ns, or the speedup is under 5 (**unverified** until measured) | Slice 1 reads the speedup and the row floor on master before any index slice starts; keep rule 2 records a miss with the supported count, and rule 3 still fails a row that grows with the static count |
| The mover count is not what bounds the cost: creations leave non-movers undeclared, so they are awake, and until slice 9 so is every resting body | Keep rule 1 reads `rows=`; the scale scene has declared and undeclared cells, so the cost of not declaring is on the table |
| The index and the world disagree: an entry outlives a thaw, a raw write moves a settled collider, or something writes a transform between the build and a consumer | Adopt, evict and the hook are archetype-driven; the static audit asserts on a raw write nobody resettled (`common/CLAUDE.md:80-83`); the row check in assert builds; slice 6's cases |
| Behaviour changes reach consumers silently: the primary, hits on colliders without events, no static-against-static contact, the one-tick delay | Each has a named trace case, and slices 4 and 8 list them in the PR body |
| The sweep is misread: a debug build or a loaded host; or `repeat_profile.py`, written for three targets, refuses the demo. It rejects a run with no GPU measurement unless `--allow-unsupported-gpu-frame` is passed (`scripts/perf/repeat_profile.py:968`, `:1135-1142`), and whether the demo's three-stage RENDER pipeline yields one is **unverified** | Release tree and benchmark lease in the script, as in the other `scripts/perf/*_controls.py`; the script passes the flag where a report shows `supported=0`; slice 1's suite covers the target row |
| A streaming burst settles tens of thousands of colliders at once and the settling tier walks them all | The promotion cap bounds how long (8,192 a round); the tail and the bounded re-sort bound the build; slice 6 reads a burst cell |
| Open work: #5388 and #5389 change what closes the demo; issues #5467 and #5545 edit NP; open PR #5542 edits `engine/system/src/system_manager.cpp` and `docs/agents/VALIDATION.md`; PR #5280 edits `test/CMakeLists.txt`; issue #5495, held, removes three contact consumers | Slice 1 waits for #5389; slice 4 waits for #5467 and #5545; the dispatcher lines cited here are those of `9a2d420d2` and may move with #5542; the rest are textual overlaps |

## Open questions

| Question for the owner | What bears on it |
|---|---|
| **Sleep, in detail.** Who may wake a sleeper, and is a sleeper saved? | Answered by [collision sleep](collision-sleep.md). |
| **How exact must a contact between cadence classes be?** Answered on 2026-12-20: within k × v × dt, the slow body's travel over its interval ([`cadence-classes.md`](cadence-classes.md#the-owners-answer)) | Who assigns a class is decided: the creation, per chunk. A fast mover meets a slow one at its last sampled box, so the error is the slow body's travel over its interval. Contact times of different classes compare only in the absolute form defined above |
| **Removing the deprecated surface.** `C_OverlapContactBatch`, the sweep fields on `C_ContactEvent`, and `COLLISION_EVENT_CLEAR` | Each stays as a deprecated no-op until approved. `COLLISION_EVENT_CLEAR` is registered by the demo and three suites (`main.lua:58`) |
