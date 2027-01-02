# engine/prefabs/irreden/voxel/
Voxel pools, owned spans, SDF shapes, rotation, and skeletal binding. Headers own
API contracts; this file owns cross-header and pipeline constraints.

## Pool and voxel-set contracts

- A `C_VoxelPool` belongs only on a canvas entity, one pool per canvas; each `C_VoxelSetNew` owns one
  contiguous span and captures its target canvas at construction. Detached entity canvases, absent
  from the named-canvas map, use the entity-keyed `IRPrefab::VoxelPool` facade; its by-name forms own the
  named-canvas pool work. Set mutators reach
  the pool only through that facade keyed by `canvasEntity_`: the "span handle into an owner
  resource" exception in [`../../CLAUDE.md`](../../CLAUDE.md) § "Documented exceptions".
- The 80-byte set borrows one stable array view per pool. Its four accessors expose only
  authored-length slices of the current raster. Reacquire them after growth or detach.
  Moving a canvas carries the view with its vectors. Copying a pool binds independent arrays.
- `canAllocateVoxels` is a non-mutating query following the exact freed-span-or-tail policy (a larger
  freed span does not satisfy a smaller request); Lua sizes user data via `IRRender.canAllocateVoxels`.
- `C_Voxel` is a 12-byte std430 GPU record. Its alpha defines activity, and
  its face-occlusion and `reserved_` bits are shader-visible encodings. When
  assigning a `reserved_` bit, update the layout comment and every shader
  mirror in the same change; the compiler cannot detect a collision.
- STAGE_1 uploads only queued record and mask ranges. Pool mask mutators and set mutators queue; a raw
  `getColors()` / `voxels()` writer calls `markRecordsChanged(start, count)` / `markPoolRecordsChanged`,
  and a `PARALLEL_FOR` writer stages its range and queues it in `endTick` (`stampBodyCarrierStaged`).
- The pool active mask must mirror voxel alpha. Use the set's bulk mutators
  or `editVoxels` / `carve`; they restore the rotation-source mirror, active
  mask, and face occupancy in that order. For a multi-pass raw-span edit,
  write everything and call `resyncAfterRawEdits()` once; never hand-roll the
  pair. `syncActiveMask()` remains only for existing low-level raw-loop sites. Authored local-canvas editing uses `mutableAuthoredRecords()` + `resyncAfterAuthoredEdits()` so rotated raster output cannot overwrite source geometry.
- Every set mutator tells a static owner through `IRPrefab::Static::noteChanged(ownerEntityId_)` (routed by `ownerStatic_`, which only the static-resident drain writes); a new record mutator exits through `markPoolRecordsChanged` or `notifyRecordsChanged`, a band change through `setLodBand`, owner registration through `IRPrefab::Voxel::adoptOwner`.
- `visible_`, `ghostHeld_`, and `lodCulled_` are transient whole-set gates.
  Pose writers read `renders()` and stay frozen for ghosts;
  mask writers read `masksActive()` so held ghosts retain alpha; closing both clears the mask.
  BODY carrier bits 3/11:4 and the silhouette-riser survive the rotation-source snapshot.
- Color mutations made while GRID rotation is active must also reach
  `rotationSourceVoxels()`; the identity frame restores that source span and
  frees the snapshot. Direct raw-span writes are safe only before the first
  rotated frame unless they use the encapsulated edit API.
- An owner-private detached pool may carry a uniform fog-carrier policy.
  Allocation, `seedIntoPool`, and GRID rebuild writes apply it; records
  re-staged from a managed pool leave with FIELD carriers. Shared world pools
  stay unmanaged because their sets can mix FIELD, BODY, and EXEMPT classes.
- `C_VoxelSetNew` reserves its span during construction when a canvas is
  active; a temporary made only to inspect dense data leaks because cleanup is
  `onDestroy()`, not a destructor. Attach it to an entity or use
  `DenseVoxel::toVoxels`; destroy entities through `IREntity::destroyEntity`.

## Entity anchors

`C_VoxelSetNew::anchor_` is baked into local voxel positions, so raster,
render, culling, occupancy, and picking need no anchor branch:

| Anchor | Local origin | Contract |
|---|---|---|
| `CORNER` | `(0,0,0)` | Translation is the minimum corner; legacy default. |
| `CENTER` | `-(size-1)*0.5` | Solid is centered on its entity origin. |
| `GROUND` | centered XY, `-(size.z-0.5)` in Z | Discrete entity position is footprint center at body bottom. |

New discrete-entity prefabs use `GROUND`: at `translation.z == floorSurfaceZ` they stand
flush at every size. Content changes anchor only by deliberate migration. Body-center code
calls `anchorLocalCenter(anchor_, size_)`. Colliders, SDF shapes, and entity canvases ignore it.

An entity turns about its translation in every rotation mode, so a set that rotates is
[`CENTER`](../../../../docs/design/prefab-part-anchor.md). A `.vxs` stores integer bounds and cannot carry a non-CORNER origin: a prefab
part's `anchor` field records it, and every `DenseVoxel::toComponent` caller passes it on.
Detached revoxelization requires one centered set per private pool: before seeding the
static cull bound, its rebuild tick asserts symmetric composed locals. Half-cell-anchor
uniformity does not prove a centered pivot. Keep the guard where both set and pool are held.

Lua exposes integer anchor enums. Constructors take `(size, color, anchor[, targetCanvas])`;
the fourth argument supports headless/detached canvases. There is no boolean arm.

Lua voxel authoring uses `setVoxel`, `voxelColor`, `clearVoxel`, `fillSdf`, and `carveSdf` on
`C_VoxelSetNew`. Wrap multi-cell recipes in `set:batch(fn)` to resync rotation,
masks, bounds, and occupancy once. Coordinates are set-local integer cells;
out-of-range writes are errors. Use `sdf_fill.hpp` for in-place fills and
`sdf_bake.hpp` for DENSE assets; their [parameter conventions differ](../../../../docs/design/voxel-and-sdf-rendering.md#sdf-authoring-with-voxel-runtime-geometry).

## Transform and revoxelization pipeline

- `UPDATE_VOXEL_SET_CHILDREN` copies only the composed `C_WorldTransform.translation_` to pool globals, after every transform writer, modifier resolver and `PROPAGATE_TRANSFORM`. It runs in UPDATE, or in RENDER ahead of the first pool-position reader (once per rendered frame; the GRID rebuild and seed systems ordered against it move too; `test/ecs/voxel_set_children_render_placement_test.cpp`). Visible sets of dynamic and settling entities upload every tick; only the shared shadow-feeder cull gate skips work. A settled static entity's sets are written and queued once when it settles (`docs/design/static-residents.md`). Its parallel workers write disjoint spans and merge queued-position ranges in `endTick`.
- `REBUILD_GRID_VOXELS` runs after that baseline update for explicit GRID entities, inverse-mapping dest cells into source occupancy (forward scatter leaves holes); aliasing is first-wins. It emits every exposed dest cell; interior cells fill what remains. `allocatedVoxels_` (resident slots) can exceed `numVoxels_` (authored records): the rebuild grows it to a bounded 3/2 high-water mark, the output-only tail is inactive at identity, and masks, owner ids, cull ranges and frees span the allocation while edits and saves use the authored count. An unadmitted pose fails closed (header contract). Rotated output carries `VoxelReserved::kRotatedEmit` for the silhouette-riser face rule.
- `REBUILD_GRID_VOXELS_IMPLICIT` handles entities with no `C_RotationMode` (absence means GRID everywhere else); register it right after the explicit system. Their archetypes are disjoint; the twin delegates to the same code.
- Creations using GRID entities register both rebuild arms after `UPDATE_VOXEL_SET_CHILDREN`. On-screen rotation of a dynamic entity re-rasterizes every frame; transform comparison is a forbidden dirty flag. A settled static entity is rasterized once when it settles. Extend `test/ecs/grid_rotation_test.cpp` whenever adding public grid-rotation math.
- DETACHED entities bypass GRID rebuild and rotate through their canvas TRS. `REBUILD_DETACHED_VOXELS`, after `PROPAGATE_CANVAS_ROTATION`, only seeds the pool's rotation-independent static cull bound once; the GPU compute owns per-frame revoxelization with the same round-half-up inverse mapping as CPU GRID rotation. A pool resamples one CENTER set, or the cell groups `PROPAGATE_CANVAS_PARTS` posts for its hosted parts, each about its own origin ([design](../../../../docs/design/composite-entity-canvases.md)).
- Temporal spin flicker is an accepted lattice-resampling limitation: occupied cells change discontinuously at half-integer crossings. Do not add sticky cells or hysteresis, which cache last-frame state as a dirty flag.

Any system that writes `pool.getPositionGlobals()` must cull with
`IRPrefab::SunShadow::shadowFeederCullViewport`, not the narrower render
viewport. The shadow bake reads the widened area; using the render viewport
freezes off-screen casters' pool positions and therefore their shadows.

## Cull-bounds invalidation

`C_VoxelPool` derives a cardinal iso/depth cache and a yaw-independent world
AABB cache from the allocated prefix, voxel alpha, and voxel global position.
Both caches share one range evictor:

```cpp
pool.markCullBoundsDirty(startIndex, count);
IRPrefab::VoxelPool::markCullBoundsDirty(startIndex, count, canvasEntity);
```

Call it after any in-place alpha or position rewrite of an owned span.
Invalidation is per voxel chunk; overlapping ranges coalesce and a zero count
is a no-op. Each call also advances `getOccupancyRevision()`, which the AO occlusion grid
is reused against, so an unmarked write leaves stale contact shading. The world cache also feeds light-occlusion chunk admission; independent
pending bits let either cache consumer run without consuming the other's work.
A large batch rebuilds on the job workers and joins before the cache is read; a small
one, or one reached off the main thread or inside a dispatch body, runs in place. The
per-chunk reducers stay free of shared writes; the caller owns bits, queues and counters.

Allocation, deallocation, queued-position uploads, active-mask mutations, and
the voxel-set mutators already invalidate. A set-level alpha mutator must
invalidate even while `visible_ == false`: visibility suppresses the mask,
whereas bounds derive from authored alpha.

Detached GPU revoxelization is exempt as a producer: its static bound does not
read the stale CPU mirror. The static-bound and continuous-yaw branches are still
cardinal-cache consumers and clear its pending bits, or `isRangeVisible` admits their
ranges forever: a branch answering a cache query owns that cache's pending state
even when it derives the answer elsewhere.

UPDATE movers run before render rebuilds these caches, so a pending range is admitted
for one tick. Stored bounds sit where a set was last written, so the pose writers' gate
(`set_cull_gate.hpp`) also admits a set whose transform is in view
(`isVoxelSetDestinationVisible`; squash-stretch offsets unmodelled). Validate with
`chunk_bounds_eviction_test`, `voxel_update_cull_gate_test` and
`IRShapeDebug --auto-screenshot --cull-evict-test`.

## Prefab.spawn voxel_ref → ECS components

- Primary entities use DENSE `.vxs` data. SHAPES are effects-only SDF
  entities, and HYBRID is backward-compatible load-only. Shape records become
  parented children whose local transforms are composed by
  `PROPAGATE_TRANSFORM`; fields with no renderer consumer remain unattached.
- `C_ShapeDescriptor` renders directly on the GPU and allocates no voxels. It
  snapshots the active canvas with the nullable accessor so headless prefab
  construction remains valid. Fog owns `SHAPE_FLAG_FOG_HIDDEN` independently
  of the author-owned visibility bit and folds `fogBodyFactor_` into GPU flags.

## C_VoxelSetNew headless / staged mode

- The dense-data constructor stages records when no canvas exists
  (`numVoxels_ == 0`, `canvasEntity_ == kNullEntity`); a staged set neither
  writes nor deallocates a pool span. `SEED_STAGED_VOXELS`, registered before
  `UPDATE_VOXEL_SET_CHILDREN`, calls `attachToCanvas` until that state clears.
- Attach resolution is explicit canvas, then the set's saved canvas, then the
  active canvas; a successful attach queues positions for the first render
  frame. Allocation mismatch becomes a clean nonresident no-render state; do
  not retain pending data for a futile per-frame retry that could later seed
  uninitialized slots.
- Destroying a canvas re-stages every set resident in its pool instead of
  stranding it: an `EntityManager`-scoped pre-destroy hook
  (`voxel_pool_teardown.hpp`), armed by attaching a `C_VoxelPool` — a new
  pool-creation site must arm it too — returns each set's records and origin
  to the staged state and frees its span while the pool is still alive, so the
  seed pass re-homes it. Re-targeting is never an option because span indices
  are pool-relative. The seed rebuilds span-derived state rather than carrying
  it: priority-tier counts, the GPU transform slot (a freed span resets to
  static), and bone slots.
- `destroyEntity` only marks, so the re-stage lands at the
  `destroyMarkedEntities` drain; a test that destroys a canvas must drain first.
- Runtime rotation-mode switches are staged structural operations. Entering a
  detached mode creates a private voxel-pool canvas sized from the set extent,
  re-stages the entity's single `C_VoxelSetNew`, and seeds it into that pool.
  Leaving the detached family synchronously re-homes every set on the private
  canvas (the owner's and its parts') before destroying it; the teardown hook
  then finds no resident set to recover.
  `DETACHED` ↔ `DETACHED_REVOXELIZE` retains the existing private pool.

## Entity-based joints

`C_Skeleton::joints_` is the canonical ordered bone-id space: a voxel's
`bone_id` is the vector index. Each `C_Joint` is an entity with a local
transform and `CHILD_OF` relation, so ordinary transform propagation composes
the bone tree and joints may carry gameplay components. Voxel skinning maps
each bone to its per-voxel entity-transform slot.

Indices stay stable across saves and eventual severance. Severing (designed,
not yet implemented) must orphan the joint subtree, bake affected voxels into
a free-flying set, and replace the skeleton slots with `kNullEntity` rather
than splice the vector.

`bindPose_` is parallel to `joints_` and stores rest transforms in rig-root
local space, from the rig joint chain rather than the asset BIND chunk; BIND
holds named attachment points surfaced through `C_BindPoints`. Bind-point name
lookup and `Skeleton::skinMatrix`'s entity-reading overload are one-time
spawn/editor/interaction operations, never per-tick queries. `C_JointName` is
an optional editor/animation key; vector order remains authoritative.

## Deprecated

- Replace `C_JointHierarchy` with `C_Skeleton` plus joint entities.
<!-- lint: ref-ok C_VoxelPool::getPositionGlobalsBasePtr() -- Removed API kept as a one-release migration note. --> <!-- lint: ref-ok markChunkWorldBoundsDirty() -- Removed API kept as a one-release migration note. --> <!-- lint: ref-ok markChunkBoundsDirty() -- Removed API kept as a one-release migration note. -->
- For one release after #3293's grace period, `C_VoxelPool::getPositionGlobalsBasePtr()` is removed in favor of capturing `VoxelPoolAllocation::startIndex_` at `allocateVoxels` time; `markChunkWorldBoundsDirty()` and `markChunkBoundsDirty()` are removed in favor of `markCullBoundsDirty(start, count)`.
