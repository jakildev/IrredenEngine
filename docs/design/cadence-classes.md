# Cadence classes: one dispatch per class, and a class per world chunk

**Status:** design note for slices 10a and 10b of
[`collision-broad-phase.md`](collision-broad-phase.md). The repository owner
decides it by merging this page: a merge accepts the scheduler shape, the
names and the rules below. The owner set the tolerance of a contact between
classes on 2026-12-20, in
[§ The owner's answer](#the-owners-answer). Both slices are in
the tree; [§ As built](#as-built-slice-10b) states what slice 10b settled that
the rules below leave open.

A region that ticks every kth update does 1/k of the awake work on average;
[`collider-scaling.md`](../perf/collider-scaling.md#the-timed-readings) has the
measured times.
The collision design names two ways to give one system a dispatch per cadence
class and does not choose, and it leaves open how a creation sets a chunk's
class. This page picks the scheduler shape, fixes the public names, fixes how
an entity takes and changes its chunk's class, and states the error of a
contact between two classes.

Basis: master `1cf7a91ba`, read on 2026-12-11. Line citations are to that
commit. The one measured number is from the run named in
[§ The cost reading](#the-cost-reading); every other statement about what a
running build does is read from source. **NP** is
`engine/prefabs/irreden/update/systems/system_collision_note_platform.hpp`,
**CR** is `system_collision_response.hpp` beside it, **SM** is
`engine/system/src/system_manager.cpp` and **SMH** is
`engine/system/include/irreden/system/system_manager.hpp`.

## What is already fixed, and what this page fixes

| Question | Answer | Fixed by |
|---|---|---|
| Who assigns a class | The creation, per world chunk, through an engine API. The engine honours it and does not infer one | the owner, 2026-12-09 |
| How an entity carries its class | As archetype membership | the collision design |
| Which scheduler shape | A dispatcher that walks one system's matched nodes one class at a time. Several instances of one `SystemName` is rejected | this page |
| Who owns a class's clock | The class, on each event's tick count. Not each system | this page |
| The scheduler's names | [§ The scheduler surface](#the-scheduler-surface-slice-10a) | this page |
| The per-chunk call, its default and the class-change rules | [§ The per-chunk API](#the-per-chunk-api-slice-10b) | this page |
| How exact a contact between classes must be | Within k × v × dt, the slow collider's travel over its interval. [§ The error of a contact between classes](#the-error-of-a-contact-between-classes) gives the numbers | the owner, 2026-12-20 |

## The two scheduler shapes

**Shape A, several instances of one `SystemName`.** `System<N>::create()` is
called once per class and each call returns a system id of its own, filtered
to one class tag. Each instance keeps the per-system cadence master already
has.

**Shape B, a class-aware dispatcher.** The system stays one id. When it is
dispatched, the scheduler sorts its matched archetype nodes by class tag and
runs the begin hook, the rows and the end hook once for each class that is
due, publishing that class's accumulated time for the length of its dispatch.

| | Shape A: instances | Shape B: dispatcher |
|---|---|---|
| Name registry | Breaks it. `recordEngineSystemId` asserts when one name is recorded under a second id (`SMH:396-407`), and `findSystem(SystemName)` returns one id (`engine/system/include/irreden/ir_system.hpp:512`). Tracked sources under `engine/`, `creations/` and `test/` call `findSystem(` 128 times in 56 files and `getSystemParams<` 166 times; every call that reaches a classed system would have to name a class. `RegisterSystemTest.FindSystemResolvesEachRegisteredName` (`test/system/register_system_test.cpp:270`) pins the lookup from a name to its one id | Unchanged: one name, one id |
| Pipeline | The creation lists every instance. A pipeline that names the system once, as `creations/demos/collision_overlap_demo/main.lua:55-61` does, runs one class. Lua's `IRSystem.systemId(SystemName.X)` has no class to name | Unchanged: the system is listed once, and `logPipelineListing` (`SM:708-719`) prints it once |
| Who owns a class's clock | Each instance: `m_lastRunTick` and `m_accumulatedTicks` are per system id (`SMH:588-592`), seeded when that id joins a pipeline (`stampCadenceJoin`, `SM:393-425`). The integrator's class-4 instance and the response's are in phase only while their cadence, offset and join tick agree. `setSystemCadence` on one of them, or an `appendToPipeline` of one mid-run, separates them with no error | The class, per event. Every classed system reads the same due set and the same accumulated ticks in an update, whenever it joined |
| System state | One `System<N>` object per instance, so the response's solid snapshot and per-worker scratch (`CR:258-262`) exist once per class | One object. State a system keeps per class is an array indexed by class id |
| A system whose work is in its hooks | An instance knows its class only as its own filter. The index build, which runs node queries from a hook and has no row match per class, needs one instance per class too | Asks the class clock which classes are due (`cadenceClassDue`), and stays one unclassed system |
| Profile report rows | One per instance, with no change | One per system and class: [§ Report rows, listing, observers and hot reload](#report-rows-listing-observers-and-hot-reload) |
| `replaceSystemBody` | Per id (`SM:458-476`): a hot reload replaces each instance | One body, every class |
| Static-resident rounds | Each instance of a deriving system is a deriving group, and a round waits for every one (`SM:763`) | A deriving system cannot be classed in slice 10a, so rounds are untouched |
| The 16 `SystemCadenceTest` cases | All pass unedited: instances are new ids on the existing gate | All pass unedited: [§ The existing cadence cases](#the-existing-cadence-cases) |

### The cost reading

What each shape pays for one classed system in one update, with K classes,
read from the dispatcher (`SM:721-954`):

| Per classed system, per update | Shape A | Shape B |
|---|---|---|
| Walks of the archetype graph. `queryArchetypeNodesSimple` visits every node of the graph and allocates a vector sized to it on every call (`engine/entity/include/irreden/entity/archetype_graph.hpp:37-74`, `:42-43`; called at `SM:850`) | one per due instance, K when all are due | 1 |
| Begin and end hook pairs (`SM:846`, `:930`) | one per due instance | one for class 0, and one for each other due class that has a matched row |
| Observer brackets (`SM:756-762`) | one per due instance | 1 |
| Structural flushes at a group boundary (`SM:822`), run whether or not the member was due | K | 1 |
| Gate compares on an update where a class is not due (`pollCadenceDue`, `SM:363-382`) | K | 1, plus one class-due test per class |
| Per matched node | nothing | a probe of the node's `type_` for each class tag, K - 1 at most |

**The measured part.** `fleet-run --release IRPerfGrid --auto-profile 300` on
master `1cf7a91ba`, host `darwin-arm64-m4-max-m4-max`, three runs. The report
header reads 262,346 entities in 61 archetypes. Ten UPDATE systems of that
run match no row (`Entities` 0), so `Total(ms)` over `Calls` of each is the
cost of one whole dispatch with no row work: the profile block, both hooks,
the graph walk and its allocation.

| Run | Zero-row UPDATE rows | Dispatches | Summed `Total(ms)` | Mean per dispatch | Lowest row | Highest row |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 10 | 1,590 | 1.87 | 1.18 µs | 0.44 µs | 3.08 µs |
| 2 | 10 | 1,560 | 1.81 | 1.16 µs | 0.45 µs | 3.40 µs |
| 3 | 10 | 1,580 | 1.88 | 1.19 µs | 0.44 µs | 3.29 µs |

The rows are `FogRevealEvalGhost`, `FogRevealEvalShapeGhost`,
`FogRevealEvalShape`, `FogRevealEvalCanvasGhost`, `FogSubjectAdoptShape`,
`FogSubjectExempt`, `FogSubjectExemptCanvas`, `FogRevealEvalCanvas`,
`FogSubjectExemptShape` and `FogSubjectAdoptCanvas`.

**What it says about the shapes.** Shape A adds K - 1 such dispatches per
classed system on an update where every class is due. With four classes that
is three per system: 3.5 µs at the mean and 10.2 µs at the highest row read,
against a bar of 1.0 ms per collision system. Slice 10b classes three systems,
so nine dispatches an update. Shape B adds none of them; what its class loop
and tag probes add was not measured, since neither shape exists. If the whole
reading were the graph walk it would be 19 ns a node, so shape A's extra cost
grows with K times the node count and shape B's does not; how much of the
reading is the walk was not measured.

**The cost does not decide it.** At this graph size shape A's extra dispatches
are 0.4% to 1.0% of one system's bar. Shape B avoids them, by an amount that
matters only in a graph far larger than this one.

### Why shape B

1. **The response must read the same interval as its integrator**
   (`CR:141` recovers the sweep start from `velocity * dt`). Under shape B
   that holds by construction, because the interval belongs to the class.
   Under shape A it holds only while two instances' private clocks happen to
   agree, and nothing reports it when they stop agreeing.
2. **Nothing a creation wrote has to change.** `findSystem`, the pipeline
   lists, the Lua system handles and `getSystemParams` keep one id per name.
   A pipeline that registers a collision system unedited keeps working, which
   the collision design requires.
3. **The index build needs a class clock either way.** Its work is node
   queries in a hook. Shape B gives it a clock to ask; shape A gives it only
   more instances.

Shape A is rejected for the first reason. Its one advantage, a report row and
a state object per class with no scheduler change, is small and shape B
supplies both.

## The scheduler surface (slice 10a)

Slice 10a (#5694) builds this section in `engine/system`. It names no prefab
type.

### Names

| Name | Where | Meaning |
|---|---|---|
| `IRSystem::CadenceClassId` | `engine/system/include/irreden/system/ir_system_types.hpp` | `std::uint8_t`. A class is a small integer |
| `IRSystem::kCadenceClassCount` | the same header | 4. Classes are 0 to 3 |
| `IRSystem::kDefaultCadenceClass` | the same header | 0. Its cadence is 1 and cannot be changed |
| `IRComponents::C_CadenceClass<N>` | `engine/system/include/irreden/system/components/component_cadence_class.hpp` | An empty tag for class N, one type per class. It lives in the system layer for the reason `C_Static` does: the scheduler applies the rule and has to name it (`engine/system/include/irreden/system/components/component_static.hpp:9-11`). A row with no class tag is in class 0 |
| `IRSystem::setCadenceClass(cls, cadence, offset = 0)` | `ir_system.hpp` | Sets the cadence of class 1, 2 or 3; class 0 asserts. A cadence of 0 normalizes to 1 and the offset into the cadence range, as the per-system setters do. A cadence change re-phases from the class's last due tick; an offset change re-phases from each event's tick count |
| `IRSystem::getCadenceClassCadence(cls)` | `ir_system.hpp` | The cadence set, 1 until one is |
| `IRSystem::cadenceClassDue(event, cls)` | `ir_system.hpp` | Whether `cls` is due in the current pass of `event`. Callable from any system's hook, classed or not |
| `IRSystem::cadenceClassTicks(event, cls)` | `ir_system.hpp` | The event ticks the class's current or most recent dispatch covers: its cadence in steady state |
| `static constexpr bool kCadenceClassed = true` on `System<N>`, or `IRSystem::setSystemCadenceClassed(system, bool)` | `ir_system.hpp` | Opts a system into one dispatch per class. Off by default |
| `IRSystem::dispatchClass(system)` | `ir_system.hpp` | The class whose dispatch is running; 0 for an unclassed system and outside a dispatch |
| `IRSystem::lastDispatchClass(system)` | `ir_system.hpp` | The class of the last dispatch `system` gets in the pass that is running, the same in each of them; 0 for an unclassed system and outside a dispatch. A system that settles its classes together does it in that dispatch's `endTick` |
| `IRSystem::setSystemClassEnabled(system, cls, bool)` | `ir_system.hpp` | Turns one class's dispatch of one system off: no hooks and no rows. On by default |

Every class's cadence is 1 until a creation sets it, so a tag changes nothing
by itself.
The proposed ladder is cadences 1, 2, 4 and 8 with offset 0. **Cadences that
divide one another and share a phase are the supported arrangement**: on an
update where a slow class is due, every faster class is due as well, which the
class-change rule and the cross-class contact both rely on. The setter accepts
other values; nothing below is stated for them.

### The dispatch rule

A system that is not classed is dispatched exactly as on master. It matches a
tagged row like any other row, every update. `executeSystem` and
`executeQuery` stay ungated.

A classed system passes its own gate first (`SM:755`), then:

1. Its matched nodes are queried once, as today.
2. For each class in ascending order that is due in this pass and enabled for
   the system, the scheduler publishes the class and its accumulated ticks,
   runs `beginTick`, walks the matched nodes of that class, and runs
   `endTick`. Class 0's nodes are those with `C_CadenceClass<0>` and those
   with no class tag.
3. Class 0 is always dispatched, rows or not, so a classed system in a world
   with no tagged row runs one begin and one end hook per update, as it does
   today. Another class is dispatched only when a matched node carries its
   tag.
4. During a class's dispatch `getAccumulatedTicks(system)` and
   `accumulatedDeltaTime(system)` return that class's values, so a system
   reads its interval once in `beginTick` exactly as a throttled system does
   on master. Afterwards they hold the last class dispatched.

A class's clock is a function of its event's tick count, its cadence and its
offset. The value a dispatch reports is the class's interval, not the time the
system has been in the pipeline: a system appended two updates before a
cadence-4 class is due reports four.

### What a classed system may not be

Each is a registration assertion in slice 10a.

| A classed system may not | Why |
|---|---|
| carry a per-system cadence other than 1 | Its classes are its cadence. Two gates on one system give an interval neither names |
| be a deriving system: exclude `C_Settled` or carry `GatesSettled` (`engine/system/include/irreden/system/static_exclusion.hpp:75`) | A round counts a complete dispatch of every deriving group. A dispatch that skipped a class is not complete. [§ What stays at cadence 1](#what-stays-at-cadence-1) says how this lifts |
| share a multi-system group | The published class and its ticks are written between class dispatches, and group members run on workers (`SM:786-810`). `MultiSystemGroupFiltersDueMembers` is therefore untouched |
| be a relation-form system or a frame system | A relation tick is keyed to the node order of one walk; a frame system matches no node |

### Report rows, listing, observers and hot reload

- **Profile report.** A classed system gets one timing accumulator per class
  that dispatched. Class 0's row keeps the system's name; class c's row is
  `Name[c]`. A run with no tagged row prints the report it prints today. A row
  of class c has `Calls` equal to that class's dispatches, so against an
  unclassed UPDATE row's `Calls` it shows the cadence directly.
- **Pipeline listing.** One entry per system, unchanged.
- **Tick observers** bracket the system once per update, around all of its
  class dispatches, so an observer keyed by system id sees what it sees today.
- **`replaceSystemBody`** keeps the classed flag and the per-class switches
  with the rest of what it keeps.

## The per-chunk API (slice 10b)

Slice 10b (#5695) builds this section. The scheduler is in the kernel layer
and chunk coordinates are a service above it
(`docs/design/module-layering.md` § "The layer order"), so the per-chunk call
cannot live in `engine/system`. It lives in the prefab `world` domain, next to
the one system that already derives a chunk from a translation.

### The call

`engine/prefabs/irreden/world/cadence_class.hpp`, namespace
`IRPrefab::CadenceClass`:

| Call | Arguments | Does |
|---|---|---|
| `setChunkClass(chunkCoord, cls)` | `IRMath::ivec3` chunk coordinate, as `IRWorld::Chunk::worldToChunk` returns it (`engine/world/include/irreden/world/chunk_coord.hpp:54`); `IRSystem::CadenceClassId` | Records the chunk's class and queues the chunk for the assign step. Setting class 0 erases the record |
| `chunkClass(chunkCoord)` | the same coordinate | The chunk's class |

**The default.** A chunk nobody set is class 0, cadence 1.

The table is a singleton component, `C_ChunkCadenceClasses`, keyed by
`ChunkKey` (`chunk_coord.hpp:26`). Neither the table nor the tags are saved:
the table is the creation's policy, which it sets again after a load, and the
tags are derived from it. `C_ChunkMembership` is saved already, so a loaded
entity is adopted again from the chunk it was saved in.

### How an entity takes its class

An entity takes a class only if it carries `C_ChunkMembership`, the existing
opt-in chunk component, kept current by `PROPAGATE_CHUNK_MEMBERSHIP`
(`engine/prefabs/irreden/world/systems/system_propagate_chunk_membership.hpp:89-113`).
An entity without it has no tag and is dispatched in class 0. A new system,
`ASSIGN_CADENCE_CLASS`, is the only writer of the tags.

| Step | Matches | Does |
|---|---|---|
| Adopt | Rows with `C_ChunkMembership`, no class tag and no `C_Static` | Attaches the tag of the row's chunk, `C_CadenceClass<0>` included: the tag is what removes the row from this match. The match is empty except while new entities wait for the update their class is due in |
| Cross | The migration records `PROPAGATE_CHUNK_MEMBERSHIP` wrote this update (`:60-64`, `:105-111`), read from its params | Looks up the class of the old and the new chunk, two lookups per entity that crossed, and swaps the tag when they differ |
| Chunk change | The chunks `setChunkClass` queued | Swaps the tag of every row of the old class whose `C_ChunkMembership` names the chunk and that has no `C_Static`. It walks the old class's rows once, and only on an update that has a queued chunk |
| Static | Rows with a class tag and `C_Static` | Removes the tag. A static row takes no class: no pose writer matches it, and a settled collider is in the static tier whatever its chunk's class. The removal is an archetype move that does not name `C_Settled`, so a row frozen while tagged settles one round later. A thawed row returns to the adopt match |

No step walks a settled row. `PROPAGATE_CHUNK_MEMBERSHIP` does today: its pack
has no `Exclude<C_Settled>` (`:127-132`), so in a world of declared static
colliders it visits every one that carries `C_ChunkMembership` each update.
Slice 10b adds the exclusion, which also makes it a deriving system and so one
that stays unclassed.

The tags carry no `EngineAttach` restriction: the restriction names a
companion component in the tag's own header, which is in the kernel, and
`C_ChunkMembership` is a prefab type. A tag
attached by hand is honoured by the scheduler and is not corrected on an
entity without `C_ChunkMembership`; that is a per-entity assignment the owner
did not ask for, and it is unsupported.

### When a class change takes effect, and what it costs

**A row keeps one class for the whole of an update.** `ASSIGN_CADENCE_CLASS`
is registered after the last classed system of the UPDATE pipeline, and its
tag changes land in the structural flush that ends its group. A row retagged
between the integrator and the response would be moved over one interval and
swept over another.

**A change is applied at the end of an update in which both the old class and
the new one are due.** Until then the row stays in its old class. The row has
then been integrated through that update by the old class, and the new
class's next dispatch covers exactly the updates after it, so no body is
integrated twice over the same updates and none skips any. With the supported
arrangement that update is the slower class's next due one: at most its
cadence minus one updates after the request, in either direction. A change
into class 0 still waits for the old class's next due update, because moving
the row earlier would skip the part of the old class's interval it has not
yet integrated. An adopted row was in class 0 and follows the same rule.

| Event | Cost | When it is paid |
|---|---|---|
| A chunk's class changes | Two archetype moves per entity of the chunk that carries a tag and is not static: the tag removal and the attach are separate batches of one flush (`engine/entity/src/entity_manager.cpp:473-554`), and each move carries every column of the row. Static entities are not moved. The scale scene's 400 colliders a chunk, with a tenth moving and the rest declared static, is 80 moves; with the rest undeclared it is 800. Plus one walk of the old class's rows | At the flush that ends `ASSIGN_CADENCE_CLASS`'s group, in the first update where both classes are due |
| An entity crosses a chunk border | Two table lookups; two moves only when the two chunks' classes differ | The same flush, under the same rule |
| An entity is adopted | One lookup and one move, once per entity | The same flush, under the same rule |

A creation that changes many chunks in one update pays for all of them in one
flush. The cost of one move was not measured; slice 10b reads it.

## Timing rules

These hold for every classed system of the motion chain. Slice 10b classes
`VELOCITY_3D`, `COLLISION_NOTE_PLATFORM` and `COLLISION_RESPONSE`.
`BUILD_COLLIDER_INDEX` is not classed: it rebuilds a class's mover partition
when `cadenceClassDue` says the class is due.

| Rule | Statement |
|---|---|
| One dispatch per class | Each classed system is dispatched once for each due class, with its hooks |
| The interval | A class's dispatch reports that class's accumulated time. `VELOCITY_3D` (`engine/prefabs/irreden/update/systems/system_velocity.hpp:27`) and `COLLISION_RESPONSE` (`CR:267`) both read `accumulatedDeltaTime` in place of the fixed step, so the response's sweep start (`CR:141`) is where the integrator left from |
| Velocity writers | A system that only adds to velocity, as `GRAVITY_3D` does (`engine/prefabs/irreden/update/systems/system_gravity.hpp:29`), may stay unclassed at the fixed step: k additions of one step equal one addition of k. No `C_Velocity3D` writer runs between the integrator and the response, as today |
| The event sweep | Unchanged. It measures a collider's displacement since that collider was last swept (`NP:88-95`), so a class-k collider's sweep covers k updates as one straight segment |
| Time of impact | In updates before the end of the dispatch. A contact at fraction f of a class-k sweep has time -k(1 - f). Times of different classes compare, and the earliest is the smallest |
| Partitions | One mover partition per class, rebuilt when the class is due and stamped with `getEventTickCount(UPDATE)`. A partition is valid while the current tick minus its stamp is less than the class's cadence. Static partitions are shared |
| A row that changes class | Is filed in its new class's partition by the next build, due or not, with zero displacement. Otherwise it is in no partition from the old class's next rebuild until the new class is next due |
| A class that skips collision | Has `setSystemClassEnabled` off for the two collision systems and no partition. Its movers are in no partition, nothing can hit them, and its listeners keep the event they last had. One call in the collision domain sets all of it, so a creation cannot disable half |

Two rules the collision design does not state, which a class makes necessary.
The contact consumers stay unclassed and read every listener's event on every
update, so an event must mean the same thing to them at any cadence.

| Rule | Statement |
|---|---|
| Edge flags stand for one update | A class-k listener's event is written when its class is due and is not written again for k updates. Its `entered_` and `exited_` flags are cleared in the following update, by entity id, by the detection system that set them; `touching_` stands until the row is next evaluated. Otherwise one enter fires a consumer k times. The cost is one write per edge, not per row |
| A contact is delivered in the update its pair is tested | To the faster collider through its row. To the slower one, if it listens, through the by-id write the detection system uses for a static listener, in that same update, although its class is not due |

Two consequences of the longer step, both inside one class:

- **Rest.** A resting body gains k steps of gravity between its dispatches, so
  rest needs `gravity * k * deltaTime(UPDATE) < restSpeed_`. At the default
  rest speed the ceiling of 120 blocks/s² at cadence 1
  (`engine/prefabs/irreden/update/components/component_collision_response.hpp:8-10`)
  becomes 60 at cadence 2, 30 at cadence 4 and 15 at cadence 8. The stop is
  still the face itself, so a body that rests does so at the translation it
  rests at under cadence 1.
- **The path.** Under a constant acceleration a, one step of k updates carries
  a body k(k - 1)/2 × a × dt² further than k single steps: a/600 blocks a
  dispatch at cadence 4, which is 0.05 blocks at 30 blocks/s².

### As built (slice 10b)

| Point | What the tree does |
|---|---|
| Who runs the detection | `COLLISION_NOTE_PLATFORM` tests every due class's pairs, merges the buffer and writes the by-id events in its class 0 dispatch. A class above 0 with no listener row has no dispatch, and its movers still need their pairs tested. Its `CollisionNotePlatform[c]` rows time the writes to that class's own listeners, so a class's cost is the sum over the system's rows |
| Who ends the response's update | `COLLISION_RESPONSE` resolves each class's rows in that class's dispatch. The update's last dispatch (`lastDispatchClass`) settles wakes, sleep and contacts for all of them, and resolves the `C_BodyContactResponse` bodies of every due class against each other ([`collision-body-response.md`](collision-body-response.md#bodies-of-several-cadence-classes)) |
| A contact no test covered this update | Stands. A contact records which class's test keeps it, for the detection and for the response apart, and leaves the buffer when that class tests the pair and does not find it, or when a collider leaves the index. `C_ContactBuffer::heldPairs_` carries it to the Lua dispatch, as it carries a sleeper's |
| Two classes due at the same cadence | Share a clock: both motions are swept and the lower id tests the pair, as inside one class |
| A row that changed class | The build finds it itself, by comparing the class in the row's record with its tag, so `ASSIGN_CADENCE_CLASS` notifies nobody. The change wakes a sleeper |
| A class out of collision | `IRPrefab::Collision::setClassCollides(cls, false)`. Its static and sleeping colliders stay filed and can still be hit |
| Sleep | Counts 30 dispatches of the body's own class, so a cadence-4 body sleeps after 120 updates at rest |

## The error of a contact between classes

**The pair rule.** In a pair of colliders from two classes, only the faster
collider's motion is swept. The slower one is a box at its last sample, with
zero motion, on every update, including the one in which it is sampled again.
The pair is tested when the faster class is due, and its time is on the faster
class's scale. This is the design's "a fast mover meets a slow one at its last
sampled box", made a rule for both sides of the pair. Two colliders of one
class are swept against each other over the same interval, as on master
(`NP:195-199`).

**The bound.** Against the same world simulated at cadence 1, the slow
collider is where it was at its last sample, so the contact's position is off
by at most the slow collider's travel over its interval, k × v × dt for a speed
v, and its time by at most k updates. A contact is missed outright only when
that travel exceeds the two boxes' combined extent along the motion: the slow
box is then on one side of the other collider at one sample and on the far
side at the next.

With dt = 1/60 s (`engine/common/include/irreden/ir_constants.hpp:12`), in
blocks:

| Slow collider's speed | Cadence 2 | Cadence 4 | Cadence 8 |
|---|---:|---:|---:|
| 0.5 blocks/s, the scale scene's drift | 0.017 | 0.033 | 0.067 |
| 2.0 blocks/s, the default rest speed | 0.067 | 0.133 | 0.267 |
| 8.0 blocks/s, the overlap demo's projectile (`creations/demos/collision_overlap_demo/main.lua:36`) | 0.267 | 0.533 | 1.067 |
| Speed above which two unit boxes can miss | 60 blocks/s | 30 blocks/s | 15 blocks/s |

**What a tighter contact would cost.** These are the levers, not a
recommendation.

| Lever | Error it leaves | Cost |
|---|---|---|
| The rule above | k × v × dt | none |
| Advance the slow box by its velocity for the updates since its stamp, in the faster collider's query | What the slow collider's velocity changed by over its interval: a × (k × dt)² / 2 under a constant acceleration, 0.067 blocks at cadence 4 and 30 blocks/s². A response still moves the slow body only when its class is due | A velocity in each mover record, 12 bytes, and one multiply-add per candidate from a slower class |
| The creation keeps a ring of chunks around its fast region at the fast class | The same per pair, with fewer pairs across a class border | More awake movers. The engine cannot do this for the creation: it does not infer a class |

## Validators

### Slice 10a, the scheduler (#5694)

| Validator | Reading that proves the slice |
|---|---|
| Build | `fleet-build --target IrredenEngineTest` green |
| Unit tests, existing | `ctest -R SystemCadence` passes its 16 cases, and `git diff origin/master -- test/system/system_cadence_test.cpp` shows additions only. `ctest -R 'RegisterSystem\|PipelineGroups\|FrameSystem\|StaticPolicy\|StaticRounds\|ParallelDispatch\|CollisionResponse\|CollisionContactTrace'` passes with no test edit |
| Unit tests, the class dispatch | Over 8 updates a class at cadence 4 of one system is dispatched on the fourth and the eighth, each reporting four accumulated ticks, while class 0 of the same system is dispatched 8 times with one each. Hooks run once per class dispatch. A class other than 0 with no matched row runs no hook |
| Unit tests, no class | A classed system in a world with no tagged row, and an unclassed system in a world with tagged rows, each count the dispatches and rows they count on master |
| Unit tests, the shared clock | Two classed systems of one pipeline report the same due classes and the same accumulated ticks in every update, one of them appended two updates before a cadence-4 class is due. This is the case shape A cannot pass |
| Unit tests, the clock query | `cadenceClassDue` and `cadenceClassTicks` answer the same from the hook of an unclassed system |
| Unit tests, the switch | With `setSystemClassEnabled` off, that class runs no hook and no row, and the other classes are unchanged |
| Unit tests, the assertions | Each row of [§ What a classed system may not be](#what-a-classed-system-may-not-be) throws, and so does `setCadenceClass` on class 0 |
| Unit tests, the report | A classed system's class-c dispatches accumulate under `Name[c]`, and class 0's under the system's name |
| The cost reading | [§ The cost reading](#the-cost-reading) re-run before and after on one host: the mean over the ten zero-row rows is recorded in the pull request. No system of that run is classed, so a rise is the cost the slice put on unclassed systems |
| Header conventions, Format, Comment refs, Whitespace | clean |
| Instruction size, Instruction refs | pass, with `engine/system/CLAUDE.md` no longer than its 210 lines |
| Perf gate | green |

### Slice 10b, cadence classes in collision (#5695)

| Validator | Reading that proves the slice |
|---|---|
| Build | `fleet-build --target IrredenEngineTest`, `fleet-build --target IRCollisionOverlapDemo`, the same with `--release`, and `fleet-build --target prefab-header-compile` green |
| Unit tests, existing | `ctest -R 'SystemCadence\|CollisionResponse\|CollisionContactTrace\|Save\|ChunkMembershipMigration'` passes with no existing case edited |
| Unit tests, one class | A body in a chunk set to cadence 4 lands on the same face, at the same resting translation, as the same body at cadence 1 |
| Unit tests, two classes | A fast mover in a class-0 chunk meets a slow one in a cadence-4 chunk. Both contacts are in the buffer with times in updates, the earlier is the primary, and the contact's position is within the tolerance the owner set on 2026-12-20: k × v × dt under the pair rule above |
| Unit tests, no collision | A chunk whose class skips collision yields no contact for its movers, and a listener there keeps its last event |
| Unit tests, events | A listener at cadence 4 that enters a contact reads `entered_` on one update and `touching_` on the four of its interval, and an unclassed consumer of it fires once. A slow listener hit by a fast mover on an update its class is not due reads that contact in that update |
| Unit tests, assignment | Adopt, cross, chunk change and static each tag the rows the table of [§ How an entity takes its class](#how-an-entity-takes-its-class) names and no others. A chunk change moves no static row. An entity without `C_ChunkMembership` is never tagged |
| Unit tests, the change rule | A body at a constant velocity whose chunk changes class mid-interval, in each direction, has travelled exactly 16 steps of that velocity after 16 updates: none integrated twice, none skipped. A row that changed class is a candidate of another mover's query on the next update |
| Unit tests, save | A saved and loaded world has the tags its table gives it after one update, and the save inventory lists the tags and the table as not saved |
| Collider scaling | A cadence-4 cell beside its cadence-1 twin: `Calls` of each `Name[c]` row is about a quarter of an unclassed UPDATE row's, and the movers are visited about a quarter as often as in the twin. [`collider-scaling.md`](../perf/collider-scaling.md#the-timed-readings) records the time of the detection, response and build rows beside the twin's; no ratio of times is a pass mark (the owner, 2026-12-23). A cell that changes one chunk's class records the flush it pays for. Every existing cell's `SCALE_STRESS` line is unchanged, under keep rule 5 |
| Rules sweep | `fleet-rules-sweep --pattern 'C_CadenceClass<' --glob '*.{hpp,cpp}' creations` exits 1 with non-zero coverage: no creation attaches a tag |
| Header conventions, Format, Comment refs, Whitespace, Tick singletons | clean, with the save inventory population check finding the new components |
| Instruction size, Instruction refs | pass, with `engine/prefabs/irreden/update/CLAUDE.md` no longer than before |
| Perf gate | green |

## The existing cadence cases

Shape B leaves all 16 `SystemCadenceTest` cases unedited, as the collision
design requires. No system in them is classed, and an unclassed system never
enters the class path: its gate, its join stamp and its counters are the code
of master.

| Cases | Why unedited |
|---|---|
| `RunsOneInNTicks`, `DefaultCadenceRunsEveryTick`, `OffCadenceTicksSkipIteration`, `AccumulatedTicksRephaseOnCadenceChange`, `CadenceDropToOneDoesNotUnderflow`, `RuntimeSettersNormalizeAndCadenceFromRate` | The per-system gate and its setters are unchanged |
| `OffsetStaggersSiblings`, `OffsetRephaseUsesOwnEventClock`, `EventTickCountAdvancesOncePerPassOfItsOwnEvent` | The class clock reads each event's tick count and writes nothing to it |
| `MultiSystemGroupFiltersDueMembers` | A classed system cannot join a multi-system group |
| `JoinToSecondEventWhileLiveInFirstAsserts`, `RejoinAfterClearingPriorPipelineIsSilent`, `FirstEverJoinToRenderIsSilent`, `FirstEverJoinToRenderIsSilentWhenUpdateHostsAnotherSystem` | The join stamp and its guard are unchanged |
| `SpecMemberCadenceDetectedAndDrivesGate`, `SpecWithoutCadenceMembersDefaultsToEveryTick` | `kCadenceClassed` is a third detected member, absent from both specs |

## What stays at cadence 1

| Not in slices 10a and 10b | Why, and what lifts it |
|---|---|
| `PROPAGATE_TRANSFORM` composes a class-k row every update | It is a deriving system and cannot be classed. Because a static row never carries a class tag, a classed deriving system would still visit every settling row on every update, so the rule can be lifted without changing how a round is counted, once the update between a tagged row's freeze and the static step is closed; that is a slice of its own |
| A class tag on a static entity | A static row costs nothing per update already |
| A Lua binding for `setChunkClass` and `setCadenceClass` | Slice 10b is the C++ API. A binding mirrors the two calls when a Lua creation needs them, with its own seam test |
| More than four classes | `kCadenceClassCount` is a constant; each class adds one tag probe per matched node of a classed system |
| Sleep | Slices 9a and 9b |

## The owner's answer

| Question for the owner | Answer, 2026-12-20 |
|---|---|
| **How exact must a contact between cadence classes be?** | Within k × v × dt, the bound of the pair rule as written. A contact agrees with where the slow body stands, and the creation chooses which chunks are slow. Under the pair rule the error is the slow collider's travel over its interval: 0.033 blocks at cadence 4 for a body drifting at 0.5 blocks/s, 0.53 blocks at 8 blocks/s, and a miss only above 30 blocks/s for unit boxes. [§ The error of a contact between classes](#the-error-of-a-contact-between-classes) lists the two levers that tighten it and what each costs; neither is adopted. Slice 10b's two-class case asserts this tolerance |
