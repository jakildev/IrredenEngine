# Collision broad phase: one box grid for the engine's collision systems

**Status:** design, awaiting the repository owner's decision. Nothing here is
implemented.

The engine has two systems that test colliders against colliders. One visits
every pair of colliders each tick; the other visits every solid for every
moving body. A world-space spatial index sits beside them and neither uses
it. This document lists the collision and overlap tests on master, says what
one broad phase for them would be and what the existing index lacks, and
orders the work as one-PR slices behind the measurement that decides it.

Basis for every number: master `8b80fec18`, 2026-12-09. The audit that raised
the question read `e94ff3913` on 2026-12-08; between the two commits no
collision or spatial file changed except `system_rhythmic_launch.hpp` and
`system_action_animation.hpp`, whose function-local caches became system
members. Counts are read from the tree or are arithmetic on constants in it.
Nothing was built or run, so every statement about time, or about what a
running build does that no test asserts, is marked **unverified**. Open pull
requests and issues are as of the same date.

Paths starting `update/`, `spatial/`, `input/`, `audio/`, `render/`, `voxel/`
or `common/` are under `engine/prefabs/irreden/`. **NP** is
`update/systems/system_collision_note_platform.hpp` and **CR** is
`update/systems/system_collision_response.hpp`, so `NP:175` is line 175 of the
first; `main_lua.cpp` and `main.lua` are in `creations/demos/collision_overlap_demo/`.

## Recommendation

1. **Measure before building anything.** No tracked creation or test puts
   more than four colliders under the all-pairs system (`main.lua:29-36`); the
   one stress scene runs 2,000 bodies on 40 solids (`main_lua.cpp:55-58`). The
   first slice is a collider-count sweep, sequenced after issue #5389, and the
   rest waits for its table.
2. **If the reading crosses the bar, build one broad-phase type that each
   collision system fills itself.** It is a box grid in `spatial/`, on the
   cell key `SpatialGrid` already has. `COLLISION_RESPONSE` fills one over its
   solids and `COLLISION_NOTE_PLATFORM` one over its event colliders, each in
   its own `beginTick`. No system, singleton or pipeline rule is added.
3. **Not one shared index instance, and not `C_SpatialIndex`**, for the
   reasons under options (d) and (c) in [§ Options compared](#options-compared).
4. **The narrow phases do not change.** `COLLISION_NOTE_PLATFORM` meets its
   candidates in master's scan order and `COLLISION_RESPONSE`'s result does
   not depend on order, so contact events, pair lists and resolved positions
   are meant to stay byte-identical; slice 2's trace test and the response
   suite prove it.
5. **Worth doing whatever the reading says:** that trace test, because
   [§ Behaviour on master that no test pins](#behaviour-on-master-that-no-test-pins)
   lists what nothing holds, and a defined order for Lua overlap callbacks
   (slice 6), which is the owner's call because handlers would see a new order.

### The first slice (one PR, after issue #5389)

Issue #5389 deletes the demo's own `--auto-profile` block, which today counts
UPDATE ticks and prints the scene summary (`main_lua.cpp:147-162`); afterwards
the flag closes a run after a number of RENDER frames. Slice 1 is specified
for that state. `IRCollisionOverlapDemo` gains three scenes:

| Scene | Layout |
|---|---|
| Response: `--response-stress --stress-bodies <B> --stress-solids <S>` (both counts are `constexpr` today, `main_lua.cpp:55-58`) | Solids keep the 8-block pitch (`main_lua.cpp:86-89`) on 8 x 5, 16 x 10, 32 x 20 and 64 x 40 grids; bodies are spread evenly over the same footprint at the present heights |
| Contact, `--contact-stress <N> --contact-layout sparse` | N unit colliders with `C_ContactEvent`, half with `C_Velocity3D`, at pitch 4. Movers and statics sit on alternate z layers and every mover has the same velocity along x, so no pair ever touches. `DISPATCH_LUA_OVERLAP` is not registered: this reads the path without pair emission |
| Contact, `--contact-layout touching` | Rows at pitch 0.75, so each collider overlaps its two row neighbours; velocities are zero. `DISPATCH_LUA_OVERLAP` is registered with one enter handler: this reads the path with pair emission |

The contact scenes are built in C++, as `spawnStressBoxes` is
(`main_lua.cpp:82-95`), and run a new `contact_stress.lua` added to the demo's
`irreden_bundle_assets` call
(`creations/demos/collision_overlap_demo/CMakeLists.txt:7`). A scene system
prints, at UPDATE tick 100, `RESPONSE_STRESS bodies=<b> solids=<s> resting=<n>`
or `CONTACT_STRESS colliders=<n> touching=<t> enters=<k>` (k is the handler's
call count), so the line does not depend on what closes the run.
`scripts/perf/collider_controls.py` runs the cells below through
`repeat_profile.py` (one new `TARGETS` row,
`scripts/perf/repeat_profile.py:37-39`), five repeats in alternating order,
and reads the per-system rows `parse_report` parses
(`scripts/perf/compare_perf_runs.py:434-484`). Its table is committed as
`docs/perf/collider-scaling.md`; a `Collider scaling` row joins `docs/agents/VALIDATION.md`.

| Cell | Counts | Tests per tick on master |
|---|---|---|
| Events, `sparse` and `touching` | N = 16, 64, 128, 256, 1,024, 4,096 | N(N-1): 240; 4,032; 16,256; 65,280; 1,047,552; 16,773,120 |
| Response | (B, S) = (2,000, 40), (2,000, 160), (2,000, 640), (2,000, 2,560), (250, 2,560) | B x S: 80,000; 320,000; 1,280,000; 5,120,000; 640,000 |

A cell is `--auto-profile 600` (120 at N = 4,096) in a release build under the
benchmark lease the flag already takes (`engine/tools/bin/ir-run:464`), and
counts only if its system row's `Calls`, the number of UPDATE dispatches, is
at least 300 (100 at N = 4,096). Read from each `profile_report.txt`:
`Avg(ms)`, `Max(ms)` and `Calls` of the `CollisionNotePlatform`,
`DispatchLuaOverlap` and `CollisionResponse` rows of the UPDATE block
(`engine/profile/src/profile_report.cpp:363-388`), the `Update ticks` line
(`:329-334`) and the summary line. `Avg(ms)` is per dispatch, `beginTick`
included (`engine/system/src/system_manager.cpp:746-754`, `:837-845`), so it
does not depend on how many ticks a frame ran.

| Validator | Reading that proves slice 1 |
|---|---|
| Build | `fleet-build --target IRCollisionOverlapDemo`, `fleet-build --release --target IRCollisionOverlapDemo` and `fleet-build --target IrredenEngineTest` green |
| Unit tests | `ctest -R 'SweptAabbOverlap\|CollisionSwept\|CollisionResponse\|LuaCollision\|RhythmicLaunchRest'` passes with no test edit (45 cases in source) |
| Collider scaling (new) | `ir-acquire benchmark -- python3 scripts/perf/collider_controls.py --release --output <dir>` writes a row for all 17 cells with the mean, min, max and one-sided 95% upper bound over the repeats, computed as `repeat_profile.py` does (`scripts/perf/README.md:368-371`); a cell with no report or under its `Calls` floor is an error; `fleet-run IRCollisionOverlapDemo --response-stress --auto-profile 300` prints `RESPONSE_STRESS bodies=2000 solids=40` |
| Perf gate | its `Gate controls` step (`bash scripts/tests/run_all.sh scripts/perf`, `.github/workflows/perf-gate.yml:83`) reports `PASS  test_collider_controls.py` with a non-zero test count |
| Python lint, Format, Whitespace | clean on `scripts/` and on the branch's changed lines |
| Instruction size, Instruction refs, Fleet tool tests | pass with the new row (`bash scripts/fleet/tests/run_all.sh --only validation_index`) |
| Open-PR overlap | `fleet-pr-overlap --base master` prints a clean `VERDICT:` |

### The reading that decides

The broad phase is **not worth doing** if, at the collider ceiling,
`CollisionNotePlatform` and `CollisionResponse` each read under the bar. The
owner sets both ([§ Open questions](#open-questions)). This document's
placeholders are a bar of 1.0 ms mean `Avg(ms)`, 6% of the 16.67 ms fixed step
(`engine/common/include/irreden/ir_constants.hpp:12`), and ceilings of 1,024
event colliders and 2,000 bodies on 2,560 solids; nothing on master states a
supported count. A ceiling between two cells is read at the cell above it. If
one row crosses and the other does not, only that system adopts the grid.

At the placeholder ceilings the event system stays under the bar only if a
pair visit averages under 0.95 ns, and the response system only if a reject
averages under 0.2 ns of wall time across its workers; at the tracked scenes
they make 12 visits and 80,000 rejects. The outcome is therefore likely to
turn on the ceiling rather than on timing precision (**unverified**).

A conversion slice is kept only if its row at the ceiling reads at most a
quarter of slice 1's and, at the first cell above the count threshold
(N = 128; 2,000 on 160), its mean is at or under slice 1's 95% upper bound.
The smallest cells (N = 16; 2,000 on 40) sit under the threshold and run
master's scan, so they are also read with the threshold forced to zero: the
grid's overhead at the tracked counts, recorded rather than gated, which sets
the threshold.

## Evidence

### Inventory: collider against collider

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

Decisions of 2026-12-09 are taken as given. Issue #5467 deletes the three
uncalled static helpers (`NP:21`, `:54-66`, `:85-101`). `CONTACT_NOTE_BURST`,
`CONTACT_TRIGGER_GLOW` and `REACTIVE_RETURN_3D` leave with issue #5495; they
read `C_ContactEvent` and detect nothing, so no collision system exists only
to feed them: the detector keeps the five consumers above and the dispatcher.

### Inventory: other overlap tests

| Item | Tests | Why it is outside this design |
|---|---|---|
| `SpatialGrid`, `C_SpatialIndex`, `BUILD_SPATIAL_INDEX`, `IRSpatial.queryRadius` (`spatial/spatial_grid.hpp:39-160`, `engine/script/include/irreden/script/lua_spatial_bindings.hpp:25-56`) | Which tagged entities have their origin within a radius or box | It is the candidate broad phase; see the next section |
| `HITBOX_MOUSE_TEST`, `HITBOX_MOUSE_TEST_GUI`, `ENTITY_HOVER_DETECT` (`input/systems/system_hitbox_mouse_test.hpp:39-62`, `input/systems/system_hitbox_mouse_test_gui.hpp:26-32`, `input/systems/system_entity_hover_detect.hpp:46-65`). Widgets and hit regions read the GUI test's flag (`render/widgets.hpp:246`, `render/systems/system_widget_input.hpp:454`) | One cursor point against every `C_HitBox2D` and `C_HitBox2DGui`, per INPUT tick | One query point makes the scan linear already; an index would cost a build of the same order |
| `IsoSpatialHash` (`render/iso_spatial_hash.hpp:30-75`) | Iso-screen rectangles against the view, for the culling minimap only (`render/systems/system_debug_culling_minimap.hpp:239`) | 2-D screen space, a debug overlay, and it allocates per query (`:51-66`) |
| `IRPrefab::Picking` ray casts (`render/picking.hpp:393-512`) | A cursor ray against shapes and voxel sets | Runs per pick, not per tick; reads voxels, not colliders |
| The field placement kit (`spatial/field_placement.hpp:321`, `spatial/chunked_field.hpp:54`) | Which cells of a 2-D field are free near a point | It answers where valid space is, not which entities are near (`spatial/CLAUDE.md:5-10`) |
| Render culls and layout clipping (`IsoBounds2D::overlapsAABB`, `engine/math/include/irreden/ir_math.hpp:1397`; `render/gui_rect.hpp:20`) | A rectangle against a view or a panel | Not entities against each other; not listed further |
| `C_HitboxRect`, `C_HitboxCircle`, `C_ActiveHitbox`, `C_WallBounce`, `C_WallDeath` | Nothing: no system, test or creation names them | `engine/input/CLAUDE.md:121-124` says hover detection tests the first two; it tests `C_HitBox2D` and `C_HitBox2DGui` |

### What the spatial index is today

`SpatialGrid` is a hash of 3-D cells holding `{id_, pos_}` records
(`spatial/spatial_grid.hpp:34-37`, `:132`). `BUILD_SPATIAL_INDEX` clears it and
inserts the translation of every entity tagged `C_SpatialQueryable`
(`spatial/systems/system_build_spatial_index.hpp:26-37`); a creation registers
that system itself (`spatial/CLAUDE.md:54-55`). Its design note names the
all-pairs scan as a future consumer through `queryAabb`
(`docs/design/lua-world-space-neighbour-query.md:128-130`). That route does
not work as built:

| Fact on master | Consequence for a collision query |
|---|---|
| `queryAabb` returns entities whose **origin** lies in the box (`spatial/spatial_grid.hpp:119-123`) | A solid is missed unless every query is grown by the largest half extent in the world |
| A hit carries no extents, layer, mask or displacement | The narrow phase would read the other entity's components once per candidate, the lookup `.claude/rules/cpp-ecs.md:27-36` rules out and `spatial/CLAUDE.md:25-30` exists to prevent |
| The singleton's grid is default-constructed with a cell edge of 64, and no API or configuration sets another (`spatial/spatial_grid.hpp:44`, `:131`; `spatial/components/component_spatial_index.hpp:14-16`) | The origins of the stress scene's 2,040 colliders span about 61 x 49 x 9 blocks (`main_lua.cpp:82-121`) and fall in four such cells |
| No tracked creation registers the build system, tags an entity or calls the query; `test/ecs/spatial_grid_test.cpp` is its only user, and `C_SpatialQueryable` has no Lua binding | Every creation with colliders would add the tag and the build system |

### Behaviour on master that no test pins

| # | Behaviour | Evidence |
|---|---|---|
| 1 | **Which contact an entity keeps** depends on creation order. `SPRING_PLATFORM`, `RHYTHMIC_LAUNCH` and `ACTION_ANIMATION` act on that id, and no test has one collider overlapping two | `markContact` writes both colliders of a row's first overlap (`NP:264-276`), so `otherEntity_` is whatever wrote it last in archetype-node then row order (`engine/entity/include/irreden/entity/archetype_graph.hpp:43`; rows swap on removal, `engine/entity/src/entity_manager.cpp:1261-1280`) |
| 2 | **`normal_` carries no geometry**, and nothing reads it | `(0, 0, 1)` for the scanning row and `(0, 0, -1)` for the other (`NP:269`, `:274`, `:294`) |
| 3 | **Lua callback order** is a hash map's, and the map allocates in the tick. Whether the order differs between the standard libraries of the three presets is **unverified** | Handlers fire in the iteration order of an `std::unordered_map` refilled each tick (`update/systems/system_dispatch_lua_overlap.hpp:107-123`). The map is node-based, so `clear()` frees and `emplace` allocates a node per pair every tick (`:107-110`), against `.claude/rules/cpp-ecs.md:140-144` |
| 4 | **The per-pair pre-reject can drop a real overlap** (computed in 32-bit floats; **unverified** in a running build). Issue #5545 fixes it in this system by summing the depth as a float; the helper it calls is a separate question ([§ Open questions](#open-questions)) | It compares depths from `pos3DtoDistance(vec3)` (`NP:44-45`), which truncates to an integer (`engine/math/include/irreden/ir_math.hpp:1219-1221`, `:1568-1570`), against unrounded extents (`NP:46-51`). Boxes with half extents (0.5, 0.5, 0.25) centred at (0.3, 0.3, 0.3) and (1.26, 1.26, 0.78) overlap on all three axes; their depths truncate to 0 and 3, the summed extent is 2.5, and the pair is rejected before the slab test |
| 5 | **A collider created after `PROPAGATE_TRANSFORM` is tested at the world origin that tick, and a mover is swept from the origin to its real position on the next** (**unverified**) | `createEntity` attaches a default `C_WorldTransform` when the caller supplies none (`engine/entity/include/irreden/ir_entity.hpp:159-176`, `common/components/component_world_transform.hpp:19-22`). The end hook stores that origin as the next sweep's start (`NP:319-325`, `:123-130`), and a `COLLISION_RESPONSE` body corrected at the origin carries the correction into its local transform (`CR:321`) |
| 6 | **An exit handler can receive a destroyed id** | A pair missing this tick is routed from last tick's copy (`update/systems/system_dispatch_lua_overlap.hpp:119-123`) |
| 7 | **The all-pairs tick looks up a singleton and allocates inside the tick** | `singletonOrNull` at `NP:175`, which `.claude/rules/cpp-ecs-smells.md:31-37` lists, and a node vector per matching archetype node (`engine/entity/include/irreden/entity/archetype_graph.hpp:41-42`) |

## The design

### One type, filled by each system

`IRPrefab::Spatial::BoxGrid` stores `{index, min, max}` entries, where the
index points into an array its owner keeps. `insert` files an entry under the
cell of the box's centre when the box is no longer than one cell on every
axis, and on a `large` list otherwise. `query(min, max, out)` appends the
index of every stored box that overlaps the closed query box: it tests the
entries of the cells touched by the query grown by half a cell, then the large
list. One cell per box means no per-query set to drop duplicates, which
`IsoSpatialHash` needs because it files a box under every cell it covers
(`render/iso_spatial_hash.hpp:39-66`). The grid shares `cellOf`, `cellKey` and
the clear-only-touched-cells discipline with `SpatialGrid` and allocates
nothing in a query after warm-up (`spatial/CLAUDE.md:76-86`). Bare line
numbers in the table's middle column are in `spatial/spatial_grid.hpp`.

| Question | `SpatialGrid` today | `BoxGrid` |
|---|---|---|
| Payload per hit | `{id_, pos_}` copied into the grid (`spatial/spatial_grid.hpp:34-37`) | An index into the owner's records, stored beside its box. The owner's record holds what its narrow phase reads |
| Extent | A point; the box query tests that point (`:65-74`, `:119-123`) | A box. Oversize boxes go on a list every query scans, so one floor slab cannot stretch every query |
| Cell size | 64; nothing sets another (`:44`, `:131`) | Fixed per grid, a power of two. 8 is a placeholder; the first conversion slice reads 4, 8 and 16. A box longer than a cell goes on the large list, so a wrong edge costs time and never a result. The edge is not derived from each tick's snapshot: a changing edge changes the key set, and with cells never erased the map would grow across sizes |
| 2-D or 3-D | 3-D key, 21 bits an axis (`:153-159`) | The same key. A cell-sized box query probes up to 27 cells in 3-D and 9 if the key ignored z; which is cheaper is **unverified** and the first conversion slice records both |
| Moving and static | No distinction; everything is reinserted each tick (`spatial/systems/system_build_spatial_index.hpp:26-37`) | The same. A moving event collider's box is grown back along its displacement so a swept pair cannot be missed |
| When rebuilt | Where the creation placed the build system | In each owner's `beginTick`, every UPDATE tick, unconditionally |
| Few colliders | Not applicable | Nothing when the system is unregistered. A threshold on the owner's record count (solids for `COLLISION_RESPONSE`, event colliders for `COLLISION_NOTE_PLATFORM`), held as a system member so a test can force it: under it the owner skips the cells and scans its array, which is master's cost shape. 64 is a placeholder; the conversion slices read the crossover |
| Population | Entities a creation tagged | The rows the owning system is about to visit |
| Memory | Cells are never erased (`:56-61`) | The same; bounded by the cells ever touched |

### What a narrow phase receives, and what stays in each system

`COLLISION_RESPONSE` already snapshots `CollisionSolid` records (`CR:39-44`,
`:265-289`) and resolves a body against a `std::span<const CollisionSolid>`
(`CR:126-136`). With the grid it queries the body's swept box (`CR:146-153`),
grown by the largest per-solid allowance (`CR:163-169`), gathers the hits into
per-worker scratch and passes that span; the per-solid reject and everything
after it are the lines master runs. Hits arrive in cell order, and the result
cannot depend on it: each axis takes the nearest qualifying face by comparison
(`CR:210-222`).

`COLLISION_NOTE_PLATFORM` gains a snapshot it lacks: one record per event
collider holding the entity id, the displacement and pointers to the row's
transform, collider, layer and event, appended in `queryArchetypeNodesSimple`
order. That is the order the dispatcher visits rows in
(`engine/system/src/system_manager.cpp:754-779`) and the order of master's
inner scan (`NP:178-184`, `:207-217`). For each row it queries the row's grown
box, sorts the hit indices ascending and runs master's per-pair code on the
same references, so a row meets its candidates in master's order, picks the
same first contact and appends the same pairs.

| Stays in `COLLISION_NOTE_PLATFORM` | Stays in `COLLISION_RESPONSE` |
|---|---|
| Mutual layer rule (`NP:222-225`); relative-motion sweep and the no-sweep first tick (`NP:123-130`); the per-pair pre-reject and slab test; first-contact marking; pair emission and its opt-in; `previousTranslation_` (`NP:311-327`) | One-way mask (`CR:160`); skip of a solid already overlapped at the sweep start (`CR:177-181`); the tolerance in ulps (`CR:32`); axis order; floor plane; rest, restitution and friction; the root-entity assumption (`update/CLAUDE.md:197-198`) |

Stored boxes are padded by a few ulps, so the grid can admit a pair for the
narrow phase to judge but never drop one at an exactly touching face. Touching
counts as contact and a test depends on it
(`test/ecs/collision_swept_test.cpp:175-186`); `CR:165-169` pads likewise.

### Ordering and correctness

**Where it runs.** Inside each consumer's `beginTick`, at the slot the
consumer already has after `PROPAGATE_TRANSFORM` (`update/CLAUDE.md:105-114`
for `COLLISION_RESPONSE`; `main.lua:55-61` and
`test/update/rhythmic_launch_rest_test.cpp:72-80` for the other). A dispatch
runs `beginTick`, the node query and the ticks, then `endTick`, and deferred
structural changes flush only after it
(`engine/system/src/system_manager.cpp:754-837`, `:730`). The snapshot is
therefore exactly the rows the ticks visit, and a pointer into a component
column stays valid until `endTick`.

**Determinism.** Cells, cell size and the small-count path change only which
candidates are skipped, so results are a function of the scene and not of the
grid. `COLLISION_NOTE_PLATFORM` stays serial because it writes the other
row's event, as today; `COLLISION_RESPONSE` stays `PARALLEL_FOR`, with the
grid read-only during its ticks and scratch per worker (`CR:260-263`).

**Entities created or destroyed during the tick.** Nothing changes from
master, because each system indexes the rows it is about to visit:

| Case | Master and this design |
|---|---|
| Created on the main thread earlier in the tick | Tested this tick; at the origin if created after `PROPAGATE_TRANSFORM` (item 5 above) |
| Created on a worker, or a deferred component change | Lands at the next group boundary (`engine/system/src/system_manager.cpp:730`), then as above |
| Marked with `IREntity::destroyEntity` | Still tested this tick; removed after the UPDATE pipeline (`engine/world/src/world.cpp:641-644`). Next tick its partner reads `exited_` and Lua gets the id (item 6) |

## Options compared

| | (a) Do nothing | (b) Fix only the all-pairs system | (c) Colliders in `C_SpatialIndex` | (d) Shared collider index, own build system | (e) One box grid type, built per system |
|---|---|---|---|---|---|
| Event system, tests per tick (k is the candidates a query returns; that it stays small is **unverified**) | N(N-1) | b1: N(N-1); b2: about N x k | about N x k, plus a foreign read per hit | about N x k | about N x k |
| Response system | B x S | B x S | B x S | about B x k | about B x k |
| Added pipeline entries | none | none | a tag and a build system on every creation | one system, one singleton, an ordering rule | none |
| Narrow phase receives | all rows | b2: its own records | `{id, pos}` | copies only; no row pointer survives to the consumer | its own records, with row pointers |
| Created or destroyed mid-tick | as today | as today | stale until the build slot | a window between build and use | as today |
| Contact events against master | identical | identical | identical only if every query is grown by the largest half extent | identical only with a write-back table | identical, to be proven by slice 2 |
| New code | none | b2: a private grid | a wider hit record | box grid, system, singleton, write-back table | box grid |
| A third consumer (a Lua box query, a ray cast) | no | no | partly | yes | needs (d) added then |

**(a) Do nothing.** Right if the ceiling is near the tracked scenes. Slice 1
alone then records the quadratic term so the question is not reopened blind.

**(b) Fix only the all-pairs system.** b1 is the audit's interim, member form
with a `beginTick` snapshot: it removes the per-row lookups, the per-node
query and the in-tick singleton lookup, and leaves N(N-1). b2 is a private
grid, which is (e) without the response system and the right outcome if only
the event row crosses the bar. Testing each unordered pair once would halve
the work but can change which contact an entity keeps (item 1).

**(c) Colliders in `C_SpatialIndex`.** Rejected for the reasons under
[§ What the spatial index is today](#what-the-spatial-index-is-today). The
index's tag is opt-in so that entities nobody queries pay nothing
(`spatial/CLAUDE.md:88-92`); colliders are needed by every collision tick,
with a payload the neighbour query does not carry.

**(d) Shared collider index.** One home for "which colliders are near this
box", which a Lua query such as the proposed `IRPhysics.aabbOverlapsEntity`
(`docs/design/lua-physics-bindings.md:261-265`) would need. Not chosen now.
The systems index different roles, event colliders against solids without a
response, so its build does the same insertions as (e) and saves only an
archetype walk. A row that moves between the build and its use is stale and
nothing can detect it: the entity manager's one revision counter tracks parent
links (`engine/entity/include/irreden/entity/entity_manager.hpp:791-793`).
With no row pointer it needs a table to write the other collider's event, and
it adds a singleton with no consumer, as `spatial/` has today. It can be built
later on the same type.

**(e) One box grid type, built per system.** Recommended if the bar is
crossed. A sort-and-sweep on one axis does the same job with no cell size,
but prunes on one axis only and degrades when colliders stack along it.

## Migration path

Each row is one PR. Sizes are estimates. Slices 3 to 5 wait for the owner's
reading of slice 1, and each updates `spatial/CLAUDE.md` or `update/CLAUDE.md`
with the behaviour it changes; slices 2 and 6 do not depend on the reading.

| # | Slice | Size | Waits for | Validators and reading |
|---|---|---|---|---|
| 1 | Collider sweep: scenes, summary lines, the controls script and its recorded table | L, about 700 lines | issue #5389, itself behind #5388 (in progress) and #5385 | [§ The first slice](#the-first-slice-one-pr-after-issue-5389) |
| 2 | Contact trace test, `test/update/collision_contact_trace_test.cpp`: a seeded lattice of 64 event colliders, half moving, for 120 ticks, asserting every `C_ContactEvent` and the `pairs_` vector each tick against a reference in the test. The reference visits all pairs in archetype order and calls the system's own per-pair functions (`NP:70-83`, `:104-118`, `:123-130`), as `test/update/collision_response_test.cpp:595-626` calls `resolveCollisionBody`. It therefore pins which pairs are visited, their order and the marking, not the pair predicate, and it needs no edit when issue #5545 lands. Named cases: one collider overlapping two; the set of Lua enters in a three-way overlap; a collider destroyed while touching; a mover created after `PROPAGATE_TRANSFORM` (item 5) | M, about 300 lines | nothing; open PR #5280 holds `test/CMakeLists.txt` | Unit tests: `ctest -R CollisionContactTrace` passes on master with no engine change. The PR states the `otherEntity_` master yields in the two-overlap case and what the item 5 case records |
| 3 | `BoxGrid` and the shared cell key; `SpatialGrid` uses the key | M, about 350 lines | slice 1 read as go | Unit tests: `ctest -R 'SpatialGrid\|SpatialIndexSystem'` 12 of 12 with no test edit; new `BoxGrid` cases equal a brute-force scan over 1,000 seeded boxes with exact-touch, negative, oversize and cell edges 1, 8 and 64, and a repeated query does not grow capacity. Header conventions clean. Instruction size and Instruction refs pass for `spatial/CLAUDE.md` |
| 4 | `COLLISION_RESPONSE` queries a `BoxGrid` over `solids_`, with the threshold as a system member | M, about 250 lines | 3 | Unit tests: `ctest -R CollisionResponse` passes with no existing case edited, and adds the fixture's scenes re-run with the threshold forced to zero and a 256-solid scene whose bodies' translations and velocities equal, bit for bit, `resolveCollisionBody` over all solids (`CR:126-136`), at the default threshold and at zero. The `RESPONSE_STRESS` line for 2,000 on 40 equals slice 1's at the default threshold and at zero. Collider scaling: the response cells meet the keep rule. Whichever of slices 4 and 5 lands first also records the cell-edge, z-key and threshold readings in `docs/perf/collider-scaling.md` |
| 5 | `COLLISION_NOTE_PLATFORM` in member form, with the snapshot and `BoxGrid` | M, about 300 lines | 2, 3, and issues #5467 and #5545 (same file) | Unit tests: `ctest -R 'SweptAabbOverlap\|CollisionSwept\|LuaCollision\|RhythmicLaunchRest\|CollisionContactTrace'` passes with no existing case edited, and adds the trace fixture re-run with the threshold forced to zero and to its maximum. Collider scaling: the event cells meet the keep rule, and the `CONTACT_STRESS` lines equal slice 1's |
| 6 | `DISPATCH_LUA_OVERLAP` keeps its two pair sets as sorted vectors, which removes the per-tick node allocation; handlers fire in ascending `(a_, b_)` order | S, about 100 lines | the owner's answer on callback order; 2 | Unit tests: `ctest -R LuaCollision` 11 of 11 plus one case asserting the order of three simultaneous enters |
| 7 | Docs: the status of `docs/design/lua-world-space-neighbour-query.md:3-4` (says proposed; it shipped) and of `docs/design/lua-physics-bindings.md:88-93` (names a retired component); `engine/input/CLAUDE.md:121-124` | S | issue #5467 (same design note) | Instruction size, Instruction refs |

### Tests that pin today's behaviour

No reference set pins any of it: the demo has no committed reference image or
expected output, and no script reads its `OVERLAP_DEMO` or `RESPONSE_STRESS`
lines. The pins are unit tests: 45 collision cases and 12 for the point index.

| Suite | Cases | Pins | Does not pin |
|---|---|---|---|
| `SweptAabbOverlap`, `CollisionSweptTest` (`test/ecs/collision_swept_test.cpp`) | 4 + 5 | The slab test; a swept landing and its `otherEntity_` (`:150-164`); touching counts (`:175-186`); the sweep under a rotated, scaled parent (`:188-222`); no sweep on a first tick (`:224-237`) | One collider overlapping two; pair emission |
| `RhythmicLaunchRestTest` (`test/update/rhythmic_launch_rest_test.cpp`) | 6 | Born-touching, landing and spring catch through the full pipeline (`:72-80`) | Two platforms under one block |
| `LuaCollisionBindingsTest` and its unregistered case (`test/script/lua_collision_bindings_test.cpp`) | 6 + 1 | Enter once, exit once, layer-pair routing, argument order | Callback order: the two-enter case accepts either (`:147-165`) |
| `CollisionResponse*` (`test/update/collision_response_test.cpp`) | 19 | Bounce, friction, seams, layer mask, floor, tunnelling; bit-identical rest (`:491`); per-worker scratch capacity (`:547-560`); the narrow phase's signature (`:595-626`) | More than 64 solids |
| `LuaCollisionResponseTest` (`test/script/lua_collision_response_test.cpp`) | 4 | The Lua binding of `C_CollisionResponse` | |
| `SpatialGridTest`, `SpatialIndexSystemTest` (`test/ecs/spatial_grid_test.cpp`) | 8 + 4 | The point index | |

## What is not worth doing

| Not worth doing | Why |
|---|---|
| Routing collisions through `C_SpatialIndex`, or widening its hit record to carry collider data | Its contract is points and inline positions; see option (c) |
| A shared collider index now | It has no third consumer; see option (d) |
| The interim conversion (b1) as its own PR | It leaves the quadratic term, and slice 5 rewrites the same lines |
| A static tier: `C_Settled` marks entities whose world transform no longer changes (`docs/design/static-residents.md:970`), so their boxes could persist across ticks | Worth a slice only if a reading shows insertion, not the narrow phase, dominating a converted system |
| A bounding-volume hierarchy or a persistent incremental structure | A grid rebuilt each tick is the simplest structure that removes the quadratic term; a persistent one must learn which colliders moved, which nothing publishes |
| Putting mouse hit tests, picking or `IsoSpatialHash` on the grid | See the second inventory table |
| Fixing the consumers' reads of another entity here. `SPRING_PLATFORM` is a listed deviation (`.claude/rules/cpp-ecs.md:162-166`); `RHYTHMIC_LAUNCH`, `ACTION_ANIMATION` and `VOXEL_SQUASH_STRETCH` do the same (`update/systems/system_rhythmic_launch.hpp:57-61`, `:120`; `update/systems/system_action_animation.hpp:62`; `voxel/systems/system_voxel_squash_stretch.hpp:108`) | That needs a contact payload, a different change from a broad phase |
| Renaming `COLLISION_NOTE_PLATFORM` (`docs/design/lua-physics-bindings.md:109-113`), body-against-body response, non-box shapes | Independent of the pair count |

## Risks

| Risk | What limits it |
|---|---|
| The grid drops a pair master finds, through rounding at a touching face or a box grown the wrong way | Padded boxes; slice 2's trace; slice 3's brute-force cases with exact-touch boxes; slice 4's 256-solid case |
| The grid is slower at the counts that exist: a query probes up to 27 hashed cells where the demo makes 12 pair visits a tick (**unverified**) | The count threshold; the forced-zero reading of the smallest cells; the keep rule's check at the first cell above the threshold |
| The cell edge suits one scene and not another | Results do not depend on it; the first conversion slice records three settings |
| The sweep is misread: a debug build or a loaded host; or `repeat_profile.py`, written for three targets, refuses the demo. It rejects a run with no GPU measurement unless `--allow-unsupported-gpu-frame` is passed (`scripts/perf/repeat_profile.py:968`, `:1135-1142`), and whether the demo's three-stage RENDER pipeline yields one is **unverified** | Release tree and benchmark lease in the script, as in the other `scripts/perf/*_controls.py`; the script passes the flag where a report shows `supported=0`; slice 1's suite covers the target row |
| Slice 2 pins behaviour that is a defect (items 1 and 5) and makes it harder to fix | Those cases are named for what they record, and each fix edits its case in the same PR |
| `CollisionResponseScratchTest` reads `candidatesByWorker_` and `solidCount()` (`test/update/collision_response_test.cpp:532-542`) | Slice 4 keeps both members; a body's candidates are still a subset of the solids |
| Open work: #5388 and #5389 change what closes the demo and delete the block that prints its summary; issues #5467 and #5545 edit NP; open PR #5542 edits `engine/system/src/system_manager.cpp` and `docs/agents/VALIDATION.md`; PR #5280 edits `test/CMakeLists.txt`; issue #5495, held, removes three contact consumers and an `update/CLAUDE.md` bullet | Slice 1 waits for #5389 and prints its summaries from a scene system; slice 5 waits for #5467 and #5545; the dispatcher lines cited here are those of `8b80fec18` and may move with #5542; the rest are textual overlaps |

## Open questions

| Question for the owner | What bears on it |
|---|---|
| **The collider ceiling.** How many event colliders, bodies and solids must the engine carry at 60 updates a second? Placeholder here: 1,024, and 2,000 on 2,560 | Nothing on master states one, and the arithmetic under [§ The reading that decides](#the-reading-that-decides) says the answer decides the outcome |
| **The bar.** What share of the fixed step may one collision system take? Placeholder here: 1.0 ms, 6% | The same arithmetic; a lower bar moves the decision towards smaller ceilings |
| **Which contact an entity keeps.** Keep master's rule, the last writer in archetype order, or adopt a canonical one (the lowest entity id, or each collider marking only itself)? | Slice 2 records master's rule. A canonical rule would not depend on creation order and would remove the write to another row, but changes what `SPRING_PLATFORM` and `RHYTHMIC_LAUNCH` see when a body touches two colliders. No tracked test or creation has a collider touching two |
| **Lua callback order.** Should slice 6 define it? | Handlers that see enters in hash order today would see them in id order |
| **The depth helper.** Issue #5545 fixes the collision system only. Should `pos3DtoDistance(vec3)` itself stop truncating? | Undecided; the evidence is recorded on issue #1923. Four other CPU callers order sprites, key chunk bounds and place depth by the truncated value (`render/systems/system_sprites_to_screen.hpp:87`, `voxel/components/component_voxel_pool.hpp:1435`, `render/depth_tested_primitives.hpp:111`, `engine/render/src/ir_render.cpp:366`). This design does not depend on the answer |
| **A shared index later.** | If a Lua box query or a collider ray cast is wanted, option (d) is built on `BoxGrid` then. The point index has no tracked consumer today; whether it stays is a question for the API removal rule, not for this document |
| **The reference host.** Is a macOS reading also required before slices 4 and 5? | The readings assume the fleet's Linux host and its release preset |
