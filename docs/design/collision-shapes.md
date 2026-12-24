# Collision shapes: voxel-shaped and round colliders beside the box

**Status:** proposed for the owner's merge. Merging this note accepts its
decisions and its slice list; the slices are filed afterwards. This page
implements nothing. Surfaces it names as new do not exist on its base.

Today every collider is a box. An L-shaped body collides as the box around
it, and the hole in a frame is solid. This note adds two optional shapes:

- **Voxels:** the collider is the entity's own filled cells, holes included.
- **Analytic:** the collider is an exact upright sphere, cylinder, cone or
  torus.

The box stays. Every shaped collider still has one, and the collider index
still files only boxes. The shape is looked at after the index has returned a
pair, so a creation that uses only boxes does the work it does today.

Shaped colliders arrive in this order: contact events, response against fixed
solids, response between bodies, then GRID rotation, then re-voxelized
detached rotation. The collision playground adopts them last.

This note extends [the broad-phase design](collision-broad-phase.md), which
owns the index, the contact buffer and the cost rules, and
[the sleep design](collision-sleep.md), which owns waking. What is true on
master is listed with its file and symbol in
[Evidence on master](#evidence-on-master).

## Shape sources

A new optional component, **`IRComponents::C_ColliderShape`**, says what the
collider is. It is plain data and lives in `common/components/`, because the
update and voxel domains both read it and may not include each other. It takes
nothing from rendering.

| Field | Meaning |
|---|---|
| `kind_` | `IRComponents::ColliderShapeKind`: `VOXELS` or `ANALYTIC`. No component means a box |
| `type_` | For `ANALYTIC`, an `IRMath::SDF::ShapeType` |
| `params_` | For `ANALYTIC`, a `vec4` in the math layer's convention for that type |

**Voxels** reads the `C_VoxelSetNew` on the same entity. A cell is filled when
its authored alpha is not zero. The producer is `authoredRecords()`, which
already hides whether the records are staged, resident in a pool or held as a
rotation source. The voxel domain copies the filled cells out of that view at a
defined moment ([The voxel bridge](#the-voxel-bridge)), so collision holds no
pointer into a pool. Nothing here reads GPU buffers, `C_ShapeDescriptor`, or
the set's visibility, ghost or LOD gates: a hidden or culled set collides as it
does when drawn, and a headless set works.

Squash-and-stretch offsets do not move the collider. They are a drawing
effect, and a support that wobbled under a resting body would end its rest.

**Analytic** takes four types, centred on the entity's translation plus the
box's `centerOffset_`:

| Type | Parameters | Axis |
|---|---|---|
| `SPHERE` | `x` radius | none |
| `CYLINDER` | `x` radius, `z` full height | z |
| `CONE` | `x` base radius, `z` full height | z, base at -z, apex at +z |
| `TORUS` | `x` ring radius, `y` tube radius | z; the ring lies in xy |

World +z points down, so a cone's apex hangs below its base.

The other types are refused when the shape is attached, with an error that
names the alternative. `BOX` is a collider without a shape. An ellipsoid,
wedge, tapered box or curved panel is authored with `fillSdf` and collides as
`VOXELS`, which also gives it rotation. Non-positive or non-finite parameters
are refused the same way.

**Both kinds share one interface and one contact result, not one
representation.** Turning solids into voxels would replace a round normal with
stair steps. Turning voxel groups into one distance field would lose cell
faces, and with them the exact stop. `IRMath::SDF::evaluate` is not used for
contacts at all: several of its types return an approximate distance, which
can neither bound a sweep nor give a stop.

### The voxel bridge

Collision lives in the update domain and cells live in the voxel domain. A
prefab header of one may not include the other, so cells cross as plain data
that both may include:

| Piece | Domain | Does |
|---|---|---|
| `C_ColliderShape` | `common/` | Says that an entity wants a voxel collider |
| **`IRComponents::C_ColliderCells`** | `common/` | One entity's filled cells in their [collision pose](#rotation): a bit per cell, the lattice's size and lower corner relative to the translation, the tight box, and whether the pose is admitted. Derived, never saved |
| **`IRPrefab::ColliderCells`** | `common/` | Two id lists: *edited*, pushed by whoever changes cells, and *changed*, pushed by the publisher |
| **`PUBLISH_COLLIDER_CELLS`** | `voxel/` | The only writer of `C_ColliderCells`. It alone reads `C_VoxelSetNew` and calls `IRPrefab::GridRotation` |
| `BUILD_COLLIDER_INDEX` | `update/` | Reads `C_ColliderCells`, merges the cells and files the box |
| `IRPrefab::ColliderShapes` | `update/` | The pair kernels, over the index's merged copy |

One update runs in this order, each system in its own pipeline group:

1. `PROPAGATE_TRANSFORM`.
2. `PUBLISH_COLLIDER_CELLS` derives the entities on the edited list, those with
   a `VOXELS` shape and no cells yet, and dynamic rotated ones. Where the
   filled cells differ from the published ones it replaces them and puts the
   entity on the changed list. It removes the cells of an entity that no longer
   has a `VOXELS` shape. A first attachment is deferred and lands at the flush
   that ends this group.
3. `BUILD_COLLIDER_INDEX` takes the changed list, replaces the merged copy of
   each entity on it, settled statics included, and files the new box.
4. The consumers query the index.

So cells published in an update are what that update collides with. The
changed list holds an entity once, so it stays bounded if no index is built.

A creation that uses `VOXELS` registers the publisher; one that does not pays
nothing for it. If the publisher is missing, or runs after the build, the build
finds a `VOXELS` shape without cells. That collider keeps its author's box,
counts as not admitted, and is reported once. An entity spawned between the
two systems does the same for one update.

`ANALYTIC` needs no bridge: the update domain derives it from
`C_ColliderShape` and the math layer.

**Proof that neither domain reaches the other.** Slice 1 adds three source
files to `IrredenEngineTest`, and slice 2 adds its new headers to them:

| File | Includes | Fails to compile when |
|---|---|---|
| Update side | `collider_index.hpp`, the collision systems, the kernels | `COMPONENT_VOXEL_SET_H` or `IRREDEN_VOXEL_GRID_ROTATION_H` is defined |
| Voxel side | The publisher, `component_voxel_set.hpp` | `COMPONENT_COLLIDER_ISO3D_AABB_H` or `IR_PREFAB_COLLIDER_INDEX_H` is defined |
| Control | Both sides | Any of those four is **not** defined, so a renamed guard cannot make the other two pass |

Include guards see indirect includes, which matters here:
`common/static_residents.hpp` includes the voxel set, so one include of it
would join the domains. The update-side file also runs: it writes
`C_ColliderCells` by hand and builds an index with no voxel set. The voxel-side
file publishes cells with no index. `prefab-header-compile` shows that each new
header compiles alone, and the existing `common/` include check that the bridge
itself includes neither domain.

**Rejected:** a voxel include in the update domain, as two colour systems have
today, because the rule forbids it and the list should not grow; a callback the
index build calls into the voxel domain, because the order of work would then
depend on who registered it; and deriving poses in `common/`, because the
rotation mapping belongs to the voxel domain.

## Broad phase boundary

`C_ColliderIso3DAABB` stays mandatory. For a shaped collider the engine owns
its values: the index build writes `halfExtents_` and `centerOffset_` from the
shape before it builds the record, so the index's one box formula keeps
working for every collider.

| Collider | Its box |
|---|---|
| Voxels | The tight box published with the cells, in their collision pose |
| Analytic | `IRMath::SDF::boundingHalf`; the author's `centerOffset_` is kept |
| Shape that is not admitted (see [Rotation](#rotation)) | The box of the rotated corners of the unrotated tight box |
| Voxels with no filled cell | Zero size, and no pair produces a contact |

**Order for one pair.** The index returns a candidate. The existing layer,
mask and box tests run unchanged. Only a pair that passes them, with at least
one shaped side, reaches a shape kernel.

**What a box-only creation pays.** One test of a word already in the record
per surviving pair, and one query over an archetype that does not exist per
build. No cell is read, no distance evaluated, nothing allocated and no other
entity looked up. The record gains no bytes; every static collider stores one.
How a shaped record reaches its shape data is the implementer's choice within
that limit.

The merged shape data lives with the collider index. Two entities with the same
shape each keep their own copy.

**Saving.** Every engine component needs a save decision, so both get a line in
`save_component_inventory.hpp`:

| Component | Decision | After a load |
|---|---|---|
| `C_ColliderShape` | `IR_SAVE_OPT_IN`, version 1 | Restored as authored |
| `C_ColliderCells` | `IR_SAVE_OPT_OUT`, beside `C_ColliderIndex` | Absent, so the first publish derives it from the restored voxel set |

The merged data is part of `C_ColliderIndex`, which is already opted out.

## Narrow phase

One module, `IRPrefab::ColliderShapes` in the update domain, owns the pair
kernels. It sees merged cell boxes and never a voxel set.
`COLLISION_NOTE_PLATFORM` and `COLLISION_RESPONSE` both call it and
neither has a kernel of its own. It returns:

| Result | Meaning |
|---|---|
| Fraction | When in the tick the shapes first touch, 0 to 1 |
| Normal | Unit vector from the other shape toward this one; zero when the pair already overlapped at the start |
| Stop axis and coordinate | The one coordinate the stop fixes, computed from the surface that was hit and not from the fraction |
| Flat | Whether the surface hit is perpendicular to an axis |
| Feature | A stable index of the box, face, edge or corner hit, used only to break ties |

### The pair matrix

The relation is symmetric: swapping the sides negates the normal.

| Pair | Overlap and sweep | What supplies the stop |
|---|---|---|
| box, box | Today's test, untouched: `sweptAabbHit` for events, `resolveCollisionBody` for response | The other box's face |
| box, voxel | The box against each cell box in its swept window, with the same two tests | The face of the cell box hit |
| voxel, voxel | Each cell box of one side inside the window, against the cell boxes of the other that it can reach | The face of the cell box hit, less the moving cell box's own extent |
| box, analytic | Separation sweep | The box's face on a flat contact; otherwise the round surface |
| voxel, analytic | Separation sweep against each exposed cell box in the window | The same, for the cell box hit |
| analytic, analytic | Separation sweep | The two surfaces, along the line between them |

### Voxel kernel

Filled cells are merged into **cell boxes**: from the lowest unused filled
cell, grow along x, then y, then z while every new cell is filled and unused.
The order is fixed, so the same cells always give the same boxes. Their union
is exactly the filled cells, so holes survive. A solid block is one cell box
and costs what a box costs; a checkerboard is one per cell and is the worst
case.

The shape also keeps a lattice from cell to cell box. A pair visits only the
cells inside the overlap of the two swept bounds, widened by one cell, and
tests each cell box it finds once. When both sides are voxels, the side with
fewer cell boxes in the window drives. The cost follows the overlap, not the
size of the set.

A cell box is an ordinary box, so each contact uses today's arithmetic.

A set may be at most 262,144 cells (64 on a side) and 32,768 cell boxes. A
larger one is not admitted: it collides as its box and is reported once. Split
terrain by chunk, as it is drawn.

### Analytic kernel

All four solids are round about the vertical axis, so a pair reduces to two
numbers: the horizontal distance from that axis and the height. In that plane
a box or a disc covers an interval of distance, a cone a triangle, a sphere a
disc, and a torus's tube a disc at the ring radius. The gap between two such
figures is an exact distance in closed form for every pair here, torus against
torus included (two level circles). Only addition, multiplication, division
and square root are needed.

An exact gap can never be larger than the motion needed to close it. The sweep
therefore steps forward by the gap over the travel that remains, until the gap
is within the contact tolerance, or the motion ends. It never steps past a
surface. It runs at most 64 steps; if that is not enough, the last position
proven clear is the result and no contact is reported for that tick. The next
tick continues from there.

A body can pass through a ring's hole, because the gap is measured to the tube
and not to the ring's box.

**Rejected:** a general convex solver (GJK). It would add tilted solids, but
its stop is the end of an iteration and not a surface formula, it cannot treat
a torus, and two starting points give two resting poses.

**Hidden edges.** A sphere rolling over a flat voxel floor must not catch on
the seams between cell boxes. A face counts only where the cell across it is
empty. An edge or corner counts only if all the faces meeting there are
exposed. The lattice answers that.

## Contacts and response

### Already overlapping at the start

Today a solid the body already overlaps when the tick begins is ignored for
that tick. For shapes this is judged **per cell box or per analytic solid,
never on the bound**. Otherwise a body inside a frame's hole would overlap the
frame's box and fall through its bars. For events, a pair whose shapes overlap
at the start is touching at time 0 with a zero normal, as today. A pair whose
bounds overlap and whose shapes do not is not a contact.

### Contact events

`ContactRecord` gains `normal_`. `time_`, `axis_` and `sign_` keep their
meaning; for a slanted contact they name the normal's largest component.
`C_ContactEvent::normal_` already holds a vector and receives the true normal.
Box contacts write the same values as today, so the extra cost is 12 bytes per
contact and none per collider. Several cell boxes touched in one pair make one
record, the earliest.

**Ties** resolve in this order: earlier fraction; flat before slanted; lowest
axis for events and z, x, y for response; lower entity id; lower feature
index. None of them depends on worker count or archetype order.

### Boxes and voxels only

When no analytic solid is among a body's sides, the response keeps today's
resolver. A voxel body or solid adds one candidate per cell-box pair to the
list the resolver already walks. The stop is still the face itself, with the
tolerance deciding only which faces count. Exact stops, flush seams and
bit-identical rest therefore carry over by construction rather than by a new
rule.

### With an analytic solid

When the body or any candidate is analytic, axis-by-axis resolution cannot
express a slanted normal. The body is resolved contact by contact instead, at
most four times a tick:

1. Find the earliest contact along the motion that remains. Boxes, cell boxes
   and the floor plane take part as flat surfaces.
2. Move to it. Then replace the coordinate on the **stop axis**, the normal's
   largest component (ties in the order z, x, y), with the surface's closed
   form at the other two coordinates. A flat surface uses the same face
   expression as the box resolver.
3. Split the velocity at the normal. Friction scales the tangential part as it
   does today. The part into the surface bounces with `restitution_`, or
   becomes zero when a slanted approach is slower than `restSpeed_`.
4. Continue with the remaining motion, less its part into every surface met
   this tick.

After four contacts the rest of the tick's motion is dropped.

**Rest is bit-identical because the stop does not depend on the path.** A body
whose other two coordinates did not change evaluates the same formula with the
same inputs and gets the same bits. Two cases set `resting_`, both under
`restOnSupport_` and slower than `restSpeed_`:

- **Flat support.** The contact is flat and faces up: a sphere on a floor, a
  cylinder on its end, a box on a cylinder's top.
- **Wedged.** Two or more contacts, at least one facing partly up, leave no
  motion larger than the tolerance: a ball in a notch. The translation returns
  to its exact value at the start of the tick and the velocity becomes zero.

On a single slanted contact a body is not resting. It slides, as it should.

The identity claim is for one build, at any worker count. Two builds may
contract floating-point operations differently.

| Test required in the response slice | Passes when |
|---|---|
| Sphere on a box, sphere on voxels, cylinder on a cylinder, voxel body on voxels | The translation has the same bits for 600 ticks after rest |
| Ball wedged in a one-cell notch | The same, with `resting_` true |
| A box resting on a box while an analytic solid enters and leaves its candidates | The same bits throughout, though the resolver changes |
| Sphere sliding over a flat voxel floor at 1.5 blocks a tick | Its z never changes and no contact normal is slanted |
| Ball dropped on a cone | It leaves the cone, and `resting_` is false while it is on it |
| One scene at no workers and at the automatic count | Identical translations and contact records |

### Body against body

[`collision-body-response.md`](collision-body-response.md) owns that rule: who
moves, how the bounces combine, the opt-in and the order. Shapes supply its
contacts and change none of it.

Contacts do not turn bodies. A ball slides rather than rolls, and a voxel body
on a ledge does not tip. See [owner question 2](#owner-questions).

## Rotation

A rotated voxel entity is drawn as whole cells that are re-chosen at each
angle, so its collider is too. Collision calls that set of cells the
**collision pose**.

| Entity | Collides as | Slice |
|---|---|---|
| GRID, no rotation or scale | Its authored cells at their unrounded positions, as drawn | 2 |
| GRID, rotated or scaled | The re-chosen cells | 5, the first supported rotation |
| `DETACHED_REVOXELIZE` | The re-chosen cells under the detached rounding | 6 |
| `DETACHED` | Its box only. The picture turns smoothly, and no set of upright cells matches it. **A stated limitation** | none |
| Analytic, turned about z | Itself; the four solids are round about z | 3 |
| Analytic, tilted or scaled | Itself, upright and unscaled. **A stated limitation**; author it as voxels if it must tilt | none |

Until its slice lands, a rotated voxel collider is *not admitted* and collides
as its box.

### The GRID collision pose

The pose uses the same mapping as `REBUILD_GRID_VOXELS`, through the same
`IRPrefab::GridRotation` functions. It does **not** read that system's output.
The output sits in a pool, stops updating off screen and may leave out
interior cells. Collision has to work in a headless run and behind the camera.

The mapping runs with the translation set to zero, and the translation is
added afterwards without rounding. This has three consequences:

- With a whole-number translation, which is how fixed terrain is placed, the
  collider is exactly the drawn cells.
- Otherwise the picture snaps to cells and the collider does not. They differ
  by at most half a cell on each axis. A body therefore moves smoothly instead
  of jumping a cell at a time.
- The pose depends on rotation and scale only, so a tilted body that merely
  moves keeps the same shape, and its rest stays exact.

`PUBLISH_COLLIDER_CELLS` derives the pose, so the mapping stays inside the
voxel domain. A dynamic voxel collider with a rotation is derived again at
every publish. There is no comparison with the last transform, which the engine's
rules forbid and which the GRID rebuild does not do either. A settled static
collider derives it once, when it settles. A sleeping one does not derive it.

### When the pose jumps

Turning is not swept. A new pose can place a cell inside something the body
was touching, and ignoring that overlap would let a spinning block sink. So
before the sweep, if either side's pose is rotated and a cell-box pair
overlaps by more than the tolerance, the body moves out along the shallowest
axis (ties z, x, y), by at most two cells. With an unchanged rotation there is
no such overlap, so a resting body is not touched.

### A pose that is not admitted

The shape **fails closed to its box**, never to nothing: a solid must not
vanish. This covers a scale with a zero or non-finite axis, a destination of
more than 2,000,000 cells (the GRID rebuild's own limit), a shape over the
limits in [Voxel kernel](#voxel-kernel), and a rotation whose slice has not
landed. The publisher marks what it can judge, and the index adds the limit on
cell boxes and shapes without cells. The index counts them all, and the scale
scene prints the count.

The set's own `unadmittedDestinationCells_` is not the signal. It depends on
pool space and on the camera.

### Detached re-voxelization

Its cells are chosen on the GPU each frame, and master has no copy the CPU can
read. Slice 6 defines the producer: the walk of slice 5 with the detached
rounding, which rotates anchored points, as `c_revoxelize_detached` does. A
GPU readback was rejected because it arrives frames late and not at all in a
headless run. Parts hosted on a shared canvas stay boxes.

`IRPrefab::RotationMode::setMode` puts the entity on the edited list.

## Edits

**Decision: the mutators push, and the next publish applies.** When a voxel
set's owner has a `VOXELS` collider, each record mutator appends the owner's id
to the edited list of [the voxel bridge](#the-voxel-bridge), beside the call
that already notes a static owner's change. A flag on the set says whether its
owner is such a collider, as `ownerStatic_` does for statics, so any other set
pays one branch. No component gets a "changed" flag.

The list uses per-worker staging like the static notes, but **its own lane**.
Those notes have one consumer, `IRPrefab::Static::drain`. It takes every note
at the end of a pipeline, which is after the index build.

`PUBLISH_COLLIDER_CELLS` makes the list unique and derives each entity again
from its authored records. Any number of edits in a tick costs one derivation.
An edit made before the publish counts in that tick, and a later one in the
next. The edited source is always the authored cells, including while the set
is rotated.

| Case | Rule |
|---|---|
| Only colours changed | The publisher compares the filled cells with the published ones. If they are equal, nothing else happens, so a body that flashes on a hit neither rebuilds nor wakes |
| Static owner | The index build applies the change from the changed list in the same tick, also when the bound moved. `IRPrefab::Static::noteChanged` still resettles the entity at the pipeline's end and finds its record current |
| Sleepers on the edited shape | The changed list reports a support change, and the index build wakes them through #5692's path |
| The edited shape is asleep | It wakes, the same way |
| Last cell removed | The collider stays, with no contacts, until cells return |
| `C_ColliderShape` replaced | `IRPrefab::Collision::setShape` puts the entity on the edited list |

Two gaps on master have to close in slice 2. A staged set's
`resyncAfterAuthoredEdits` notifies nobody, so an edit to a headless set would
be missed. And a set learns its owner only from `UPDATE_VOXEL_SET_CHILDREN` or
the static drain, so the publisher registers the owner when it first derives an
entity.

**Rejected:** deriving again every tick, whose cost grows with cells that did
not change; and patching only the edited range, because merged cell boxes cross
the range's edge. Slice 2 times one derivation at 32 cells on a side and
records it. The estimate is under 0.1 ms (**unverified**).

## Cost and measurement

**The bar does not move.** Each collision system still has 1.0 ms per update
in total, shapes included. `PUBLISH_COLLIDER_CELLS` is one of them; with no
edits and nothing rotated it visits no row. As in the broad-phase design, a reading over it
does not fail the slice: the largest mover count under it is recorded as what
is supported.

With `p` and `s` from that design's budget and `W` the shape work per mover, a
dispatch costs `M x ((p + W) / S + s)`.

| Pair | Work for one pair |
|---|---|
| box, voxel | 2 ns per lattice cell read, 5 ns per cell box tested |
| voxel, voxel | The same, for each driving cell box in the window |
| any analytic | 20 ns per sweep step, for each cell box or solid tested |

| Example, response, S = 5 | W per mover | Movers at 1.0 ms |
|---|---:|---:|
| Box body on one voxel solid: 18 cells, 8 cell boxes | 76 ns | 11,700 |
| Sphere body on two boxes: 8 steps each | 320 ns | 7,400 |
| Checkerboard body, 63 cell boxes, on another: 25 drive, 12 cells and 6 tests each | 1,350 ns | 2,900 |
| Sphere body on 12 exposed cell boxes: 8 steps each | 1,920 ns | 2,200 |

Every figure in both tables is a target, **unverified** until slice 7. They
say what to expect. The box's own limit in that budget is 14,000 movers. Simple
shapes stay near it, a ball on boxes reaches about half, and ragged shapes a
fifth to a sixth.

### The scale scene

`IRCollisionOverlapDemo --scale-stress` gains values of `--scale-mode`. No new
argument is added, because the creation-size check refuses one. Each is
`<consumer>-<pair>`, with a cell edge for voxels:

| `--scale-mode` value | Pair it dispatches |
|---|---|
| `events-box-voxel-<e>`, `response-box-voxel-<e>` | Box movers, voxel neighbours |
| `events-voxel-voxel-<e>`, `response-voxel-voxel-<e>` | Voxel movers and neighbours |
| `events-box-analytic`, `response-box-analytic` | Sphere movers, box neighbours |
| `events-voxel-analytic-<e>`, `response-voxel-analytic-<e>` | Sphere movers, voxel neighbours |
| `events-analytic-analytic`, `response-analytic-analytic` | Sphere movers; cylinder, cone and torus neighbours in turn |

`<e>` is 3, 5 or 9. The voxel fixture is a checkerboard with 14, 63 or 365
filled cells and as many cell boxes. A solid cube would merge into one box and
measure nothing. The lattice spacing scales with the shape.

Two sweeps, one variable each:

| Sweep | Varies | Held | Valid only if |
|---|---|---|---|
| Voxel count | `<e>` at 3, 5, 9 | 10,000 colliders, 1,000 movers | `pairs=` is equal in all three cells |
| Pair count | `--scale-movers` 1,000; 2,000; 5,000 | 10,000 colliders, `<e>` 5 | `cells=` over `shaped=` is within 5% across the three |

The response of each pair also runs at 100,000 colliders with 10,000 movers,
which is the cell the bar is read at.

`SCALE_STRESS` gains counters per scan beside `rows=` and `pairs=`:

| Counter | Counts | Proves |
|---|---|---|
| `shaped=` | Pairs that reached a shape kernel | Shapes were tested |
| `cells=` | Lattice cells read | The voxel kernel ran |
| `steps=` | Sweep steps of the analytic kernel | The analytic kernel ran |
| `unadmitted=` | Shapes colliding as their box | Must be 0 in every cell |

| Cell | Must read |
|---|---|
| Every existing box cell | `shaped=0 cells=0 steps=0`, and its recorded `SCALE_STRESS` line otherwise unchanged |
| box, voxel and voxel, voxel | `shaped` and `cells` above 0, `steps=0` |
| box, analytic and analytic, analytic | `shaped` and `steps` above 0, `cells=0` |
| voxel, analytic | All three above 0 |

A cell that does not read this is an error and not a timing.

The validator is the existing **`Collider scaling`** row of
`docs/agents/VALIDATION-PERF.md`, with a new subset:

```
python3 scripts/perf/collider_controls.py --release --output <dir> --subset shapes
```

Slice 7 extends that script's line and counter patterns and its test suite,
and adds the table to `docs/perf/collider-scaling.md`. Slices 1 to 6 do not
wait for it. Each shows that its box cells print an unchanged `SCALE_STRESS`
line, and each scan they touch passes the broad-phase design's keep rule 4
(at most 1.10 times the previous tree).

## Lua

The kind is an integer enum table, `IRCollision.ShapeKind`, and the solid is
the existing `IRShape` table. No string names a shape.

```lua
-- In a spawn bundle. The collider's extents are replaced by the engine.
C_ColliderIso3DAABB.new(0.5, 0.5, 0.5),
C_ColliderShape.new(IRCollision.ShapeKind.VOXELS),

-- A ball of radius 2.
C_ColliderShape.new(IRCollision.ShapeKind.ANALYTIC, IRShape.SPHERE, 2.0, 0.0, 0.0, 0.0),

-- On a live entity.
IRCollision.setShape(entity, C_ColliderShape.new(IRCollision.ShapeKind.VOXELS))
IRCollision.clearShape(entity) -- a plain box again, with the extents it has now
```

- `IRCollision.setShape` and `clearShape` bind the C++ functions of the same
  names in `IRPrefab::Collision`. They run on the main thread and take effect
  in the next update.
- An unknown kind, a refused type or bad parameters raise a Lua error at the
  call.
- A pipeline with `VOXELS` colliders lists
  `SystemName.PUBLISH_COLLIDER_CELLS` between `PROPAGATE_TRANSFORM` and
  `BUILD_COLLIDER_INDEX`.
- A shape is picked up in the first update that sees it. Assert builds report a
  `C_ColliderShape` without a `C_ColliderIso3DAABB`, and a `VOXELS` shape that
  has no cells, for want of a voxel set or of the publisher.
- `IRShape` needs no voxel binding: `bindPrefabApi` registers it for every
  Lua-driven creation.
- Records from `IRCollision.contacts(event)` gain `normal`. The existing
  fields and the overlap callbacks keep their signatures.

## Implementation slices

Filed with `file-epic` once this note is merged, in this order. Each public
name a slice adds has a caller in that slice, the test or demo in its
validator. All are `fleet:opus`. A validator written as `--gtest_filter=...`
runs under `fleet-run IrredenEngineTest`.

Between slices 2 and 4a a voxel collider reports contacts by its cells and is
still stopped by its box.

| # | Slice | Blocked by | Validator, and the reading that proves the path ran |
|---|---|---|---|
| 1 | **Shape data, the voxel bridge and Lua.** `C_ColliderShape` (saved), `C_ColliderCells` (opted out of saving), `PUBLISH_COLLIDER_CELLS` for entities without cells, the changed list, Lua attachment, `setShape` and `clearShape`, the engine-owned box, the cell-box merge and its limits. Contacts still use the box | #5690 | `fleet-run IrredenEngineTest --gtest_filter='ColliderShape*:LuaColliderShape*'`. An L's two cell boxes and a frame's hole are found, and the record's box equals the filled cells' tight box, in the update that first sees the shape. Without the publisher the same L reads `unadmitted` 1 and keeps its author's box. A world saved with that L loads with its `C_ColliderShape` and no `C_ColliderCells`, and the first publish gives the same cells as before the save. The three include-proof files of [The voxel bridge](#the-voxel-bridge) are in that build, and `fleet-build --target prefab-header-compile` and `cmake -DPROJECT_ROOT=$PWD -P cmake/run_header_checks_standalone.cmake` pass |
| 2 | **Voxel events and edits.** The box-voxel and voxel-voxel kernels in `COLLISION_NOTE_PLATFORM`, the counters, the edited list and its lane, the two gaps in [Edits](#edits) | 1, #5692 | `--gtest_filter='ColliderShapeVoxel*:ColliderShapeEdit*'`. A box passing through a frame's hole reads `shaped` and `cells` above 0 with no contact, and the same box against the bar gives one. A bar carved before the publish gives no contact in that tick, for a staged set too, and a sleeper on the bar wakes. A colour-only edit leaves the changed list empty and wakes nobody. The include-proof files cover the new headers and still compile |
| 3 | **Analytic kernels.** Sphere, cylinder, cone and torus, all mixed pairs, hidden edges, `ContactRecord::normal_` | 2 | `--gtest_filter='ColliderShapeAnalytic*'`. Each matrix row with an analytic side reads `steps` above 0 and matches a dense-sampled reference for time and normal. A ball through a torus makes no contact |
| 4a | **Response on fixed solids.** Both resolvers, and every test in the table under [Contacts and response](#contacts-and-response) | 3 | `--gtest_filter='CollisionResponse*'`, existing cases unedited. New cases read `shaped` above 0 and hold 600 bit-identical ticks |
| 4b | **Response between shaped bodies,** under #6114's rule | 4a, #6114 | `--gtest_filter='CollisionResponseShapedBodies*'`. An L stacked on a sphere-and-box pile ends every tick with no overlap, and the order test of #6114 passes with shapes |
| 5 | **GRID rotation.** The collision pose, the push-out, failing closed | 4a | `--gtest_filter='ColliderShapeRotation*'`. At whole-number translations the pose holds every cell `REBUILD_GRID_VOXELS` emits, and any extra cell is interior, at 24 angles. A block spinning on voxels for 600 ticks never sinks by more than the tolerance. A zero scale reads `unadmitted` 1 and still stops a body |
| 6 | **Detached re-voxelized rotation** | 5 | `--gtest_filter='ColliderShapeDetached*'`. The pose equals the CPU twin of the kernel's mapping at 24 rotations and `unadmitted` is 0. A plain `DETACHED` body reads `unadmitted` 1 |
| 7 | **Scale scene and readings** | 4a | `python3 scripts/perf/collider_controls.py --release --output <dir> --subset shapes` fills the table, with each cell's counters as listed above. `python3 scripts/perf/test_collider_controls.py` passes, including a case that rejects a shaped cell reading `shaped=0` |
| 8 | **The playground uses shapes.** Every irregular body gets `VOXELS` and every ball `SPHERE`. One fixed frame has a hole that bodies fall through | 4b, 5, 7, #6116, #6117 | `fleet-run --timeout 30 IRCollisionOverlapDemo` with the playground arguments. The `PLAYGROUND` line reads shaped hits above 0, passes through the hole above 0 and overlapping pairs 0. `python3 scripts/render-verify.py --target IRCollisionOverlapDemo` passes |

Slice 2 waits for #5692 because an edit that removes a support must wake what
sleeps on it, and slice 5 relies on sleepers not deriving a pose. Slice 6 is not
needed by the playground and can follow it.

## Owner questions

| # | Question | Recommendation |
|---|---|---|
| 1 | **How big is a round collider?** A voxel sphere of radius 2 is drawn with cells that reach half a block to a block past 2. The collider can match the number or the picture | The number. A ball of radius 2 stops 2 from its centre, and a creation that wants the drawn size writes a larger radius. The effect is that a drawn ball can sink slightly into a floor |
| 2 | **Is sliding without rolling good enough for now?** Contacts change where a body is and how fast it moves, not how it turns. A ball slides, and an L on a ledge does not tip | Yes for these slices. Turning from contacts needs mass and spin rules that the box response lacks too. It would be its own note after the playground is seen |
| 3 | **Which machine's reading counts for the 1.0 ms bar?** | The host of `docs/perf/collider-scaling.md` (Apple M4 Max), so shaped rows compare with the box rows. Other hosts are recorded and do not gate |

## Evidence on master

Read at `793ada75f`. Paths are from the repository root. #5690 (open as
PR #6118) replaces the body of `COLLISION_NOTE_PLATFORM` with index queries.
Nothing here relies on the part it removes. The prefab include rule is the
"Cross-domain includes" entry of `engine/prefabs/CLAUDE.md`.

| Fact | File | Symbol |
|---|---|---|
| A collider is half extents and a centre offset | `engine/prefabs/irreden/update/components/component_collider_iso3d_aabb.hpp` | `C_ColliderIso3DAABB` |
| The indexed box ignores rotation and scale | `engine/prefabs/irreden/update/collider_index.hpp` | `worldBox` |
| Records carry flags for solid, body and listener | `engine/prefabs/irreden/update/collider_index.hpp` | `RecordFlag` |
| A record holds id, box, layer, mask, flags and magnitude | `engine/prefabs/irreden/spatial/collider_grid.hpp` | `ColliderRecord` |
| The index is a singleton | `engine/prefabs/irreden/update/components/component_collider_index.hpp` | `C_ColliderIndex` |
| The event scan sorts contacts and writes each listener's primary | `engine/prefabs/irreden/update/systems/system_collision_note_platform.hpp` | `COLLISION_NOTE_PLATFORM` |
| Swept box test: fraction, axis, sign; ties go to the lowest axis | `engine/math/include/irreden/math/physics.hpp` | `sweptAabbHit` |
| Response resolves z, x, y, stops on the face, and ignores a solid overlapped at the start | `engine/prefabs/irreden/update/systems/system_collision_response.hpp` | `resolveCollisionBody` |
| Friction, bounce and the rest rule | `engine/prefabs/irreden/update/systems/system_collision_response.hpp` | `applyCollisionContact` |
| The tolerance is 8 units in the last place | `engine/prefabs/irreden/update/systems/system_collision_response.hpp` | `kCollisionContactTolUlps` |
| Response settings and the resting output | `engine/prefabs/irreden/update/components/component_collision_response.hpp` | `C_CollisionResponse` |
| A contact record has an axis and a sign, no normal | `engine/prefabs/irreden/update/components/component_contact_buffer.hpp` | `ContactRecord` |
| The event's normal is a vector | `engine/prefabs/irreden/update/components/component_contact_event.hpp` | `normal_` |
| Rest is pinned as bit-identical by a test | `test/update/collision_response_test.cpp` | `FlushBodyStaysBitIdenticalOnNonDyadicTops` |
| Solid types | `engine/math/include/irreden/math/sdf.hpp` | `ShapeType` |
| Their parameters and distances | `engine/math/include/irreden/math/sdf.hpp` | `evaluate` |
| Their bounds | `engine/math/include/irreden/math/sdf.hpp` | `boundingHalf` |
| A drawn cell may lie up to 0.5 outside the surface | `engine/math/include/irreden/math/sdf.hpp` | `kSurfaceThreshold` |
| The rendering shape snapshots the active canvas | `engine/prefabs/irreden/voxel/components/component_shape_descriptor.hpp` | `C_ShapeDescriptor` |
| Authored cells: staged, rotation source or pool | `engine/prefabs/irreden/voxel/components/component_voxel_set.hpp` | `authoredRecords` |
| The staged arm notifies nobody | `engine/prefabs/irreden/voxel/components/component_voxel_set.hpp` | `resyncAfterAuthoredEdits` |
| Record mutators note a static owner | `engine/prefabs/irreden/voxel/components/component_voxel_set.hpp` | `noteOwnerChanged` |
| Visibility, ghost and LOD gates | `engine/prefabs/irreden/voxel/components/component_voxel_set.hpp` | `renders` |
| A pose the pool cannot hold | `engine/prefabs/irreden/voxel/components/component_voxel_set.hpp` | `unadmittedDestinationCells_` |
| A set's owner is registered by one function | `engine/prefabs/irreden/voxel/voxel_owner.hpp` | `adoptOwner` |
| `UPDATE_VOXEL_SET_CHILDREN` calls it | `engine/prefabs/irreden/voxel/systems/system_update_voxel_set_children.hpp` | `adoptOwner` |
| The static drain calls it | `engine/prefabs/irreden/common/static_residents.hpp` | `adoptOwner` |
| Solids can be filled into a voxel set | `engine/prefabs/irreden/voxel/sdf_fill.hpp` | `fillSdf` |
| Worker-safe change notes | `engine/prefabs/irreden/common/static_notes.hpp` | `noteChanged` |
| Staged notes have one consumer | `engine/entity/include/irreden/entity/entity_manager.hpp` | `takeEntityNotes` |
| It is the static drain | `engine/prefabs/irreden/common/static_residents.hpp` | `applyNotes` |
| The world runs that drain after a pipeline | `engine/world/src/world.cpp` | `drain` |
| Deferred attachments land between pipeline groups | `engine/system/src/system_manager.cpp` | `executePipeline` |
| A set knows whether its owner is static | `engine/prefabs/irreden/voxel/components/component_voxel_set.hpp` | `ownerStatic_` |
| One `common/` header already includes the voxel set | `engine/prefabs/irreden/common/static_residents.hpp` | `C_VoxelSetNew` |
| Two update systems include the voxel set | `engine/prefabs/irreden/update/systems/system_spring_color.hpp`, `engine/prefabs/irreden/update/systems/system_animation_color.hpp` | `C_VoxelSetNew` |
| New includes of another domain from `common/` are refused | `cmake/run_common_cross_domain_include_check.cmake` | `common_domain_baseline` |
| The GRID mapping; an unrotated pose is not rounded | `engine/prefabs/irreden/voxel/grid_rotation.hpp` | `worldCellForGridVoxel` |
| Its inverse | `engine/prefabs/irreden/voxel/grid_rotation.hpp` | `sourceCellForWorldCell` |
| The detached rounding on the CPU | `engine/prefabs/irreden/voxel/grid_rotation.hpp` | `anchoredCellForDetachedVoxel` |
| The GRID rebuild writes pool records | `engine/prefabs/irreden/voxel/systems/system_rebuild_grid_voxels.hpp` | `REBUILD_GRID_VOXELS` |
| Its walk limit | `engine/prefabs/irreden/voxel/systems/system_rebuild_grid_voxels.hpp` | `kMaxDestWalkCells` |
| It stops off screen | `engine/prefabs/irreden/voxel/set_cull_gate.hpp` | `isVoxelSetCullVisible` |
| Detached cells are chosen on the GPU | `engine/render/src/shaders/c_revoxelize_detached.glsl` | `revoxSourceCellForDest` |
| The CPU side only seeds a bound | `engine/prefabs/irreden/voxel/systems/system_rebuild_detached_voxels.hpp` | `REBUILD_DETACHED_VOXELS` |
| Rotation modes | `engine/prefabs/irreden/common/components/component_rotation_mode.hpp` | `DETACHED_REVOXELIZE` |
| Mode changes go through one call | `engine/prefabs/irreden/common/rotation_mode.hpp` | `setMode` |
| Lua collision table and contact records | `engine/script/include/irreden/script/lua_collision_bindings.hpp` | `bindCollisionEvents` |
| `IRShape` is bound for every Lua-driven creation | `engine/script/src/lua_bindings_prefab.cpp` | `bindShapeTable` |
| Save decisions for collision components, in and out | `engine/world/include/irreden/world/save_component_inventory.hpp` | `C_CollisionResponse`, `C_ColliderIndex` |
| The scale scene's modes | `creations/demos/collision_overlap_demo/scale_stress.cpp` | `kModeNames` |
| Its line and counters as read by the script | `scripts/perf/collider_controls.py` | `COUNTER_RE` |
| The script's subsets | `scripts/perf/collider_controls.py` | `SUBSETS` |
| New creation arguments are refused | `scripts/lint_creation_size.py` | `FLAG_DECLARATION` |
