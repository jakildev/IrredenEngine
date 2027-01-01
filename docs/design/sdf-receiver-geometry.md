# SDF receiver geometry through the trixel pipeline

The smooth SDF receiver cannot recover its exact surface from the existing
integer depth and display slot alone. The display slot is not an analytical
surface normal. This matters for shadow comparisons and for geometric shadow
boundaries within a displayed trixel.

## Executable evidence

Run `python3 scripts/tests/test_render_sdf_surface_contract.py`. It extracts
`boxSurfaceIntervalYaw`, `boxSlabIntersectYaw`, `slabFromLinear`, `stableCeilToInt` and
`encodeDepthWithFace` from the actual GLSL and Metal sources and executes them
as scalar C++. An independent double-precision world-ray/slab intersection
checks hit/miss, entry/exit, signed entry normal, and whether the entry lies on the finite box.
The shared interval helper accepts continuous iso coordinates; the integer
producer forwards to it without changing its cell expansion or quantization.
Explicit corner controls require deterministic X, then Y, then Z tie ownership.

Each backend covers 480,000 rays: a full turn in 11.25° steps, offsets of
±0.00001 radians around each pose, positive/negative integer and fractional screen coordinates, and
densities 1, 2, 4 and 8. Both report 268,926 hits and 211,074 misses, with maximum
entry/exit depth error about 0.0000116. Both X/Y normal polarities and negative
Z are observed. Camera yaw alone does not expose positive Z; full object
rotation, curved surfaces, hollow shapes and GPU execution remain outside
this scalar test. There is no new image tolerance.

Positive controls reverse yaw polarity or a normal, round the continuous entry
depth or fragment coordinates, or accept an out-of-bounds parallel slab. Each altered shader fails the oracle.

A second test executes the box route of `findSurfaceDepth` at the four exact
cardinals, for solid and hollow boxes, against an oracle in integers. There a
silhouette ray enters and leaves a scaled box at the same depth, so the solver
must keep a tie: the divisions in `boxSurfaceIntervalYaw` round some ties to a
miss, and the exact cardinals therefore use `boxDepthIntersect`, with X and Y
extents exchanged on the odd quarter turns.

The suite is discovered by the render-harness CI runner. Shader-only edits
trigger that workflow, which requires a C++ compiler and an unskipped SDF
suite. This validates the intersection helpers, not production shadow or
presentation correctness.

## Why the stored value is insufficient

For screen coordinates `(i,j)` and view depth `d`, the view ray is

```
p(d) = (-i/2 - j/6, i/2 - j/6, j/3) + d * (1,1,1)/3
world(d) = Rz(yaw) * p(d)
```

The box interval solver retains continuous entry/exit depths. The producer's
subsequent integer depth loses the fractional entry. In the test, at screen
origin and yaw zero, two slab boxes have half extents

```
A = (density + 0.1, 5*density, 6*density)
B = (5*density, density + 0.2, 6*density)
```

Their entries are `-3*density - 0.3` and `-3*density - 0.6`, on negative X and
negative Y respectively. Both quantize to `-3*density`. For any common display
slot, the production encoder returns the same value. The test checks this at
all four densities. These extents are inputs to the slab helper; they are not
a proposal to change the SDF producer's existing half-cell boundary convention.

The alias is already present at the source sample, before the six-slot emission
spreads a common base depth over neighboring storage locations. A slot-derived
normal, a constant position offset, or a different shadow filter cannot invert
this many-to-one mapping. Additional winning-surface information is required
for exact analytical recovery. The
[receiver/query factorial](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/sdf-receiver-factorial/README.md)
shows why changing receiver or sampler independently is insufficient in the
rendered floor fixture.

## Implementation sequence and constraints

1. Preserve surface provenance with the selected visible winner. Smooth SDF
   samples need a continuous surface description; voxelized SDF samples need
   their selected cell faces. Do not turn legitimate voxel steps into analytical
   surfaces. A descriptor reference can recover analytical geometry, while a
   planar surface can use a plane equation; the storage choice is still open.
2. Publish geometry from the same elected owner as color and identity. Opaque
   ownership is implemented below; independently raced normal/depth stores would
   still permit geometry from different winners to mix.
3. Retain receiver data until its last consumer. Shape descriptor uploads now
   belong to their canvas together with the producer's projection snapshot.
   The retained elected sample key addresses the retained tile lookup, whose
   shape index identifies its descriptor. Later overpainting conservatively invalidates the whole canvas;
   per-texel validity remains pending. Prefer storage tied
   to visible canvas winners over allocation proportional to world population,
   and never scan every shape per fragment.
4. Evaluate the receiver at the fragment's actual projected position. Carry
   finite shadow boundaries through presentation; one visibility value per
   trixel cannot express an edge that crosses its interior. Keep the selected
   caster representation and exact receiver geometry consistent.
5. Validate mixed modes, overlaps and depth ties, transformed canvases, all yaw
   quadrants, density changes, shadows disabled and resource reuse. Compare
   exact-ray controls with the unchanged strict image gates on both backends;
   measure visible-sample memory and GPU time before expanding the path.

Future geometry work must preserve the SDF fog whole-body carrier from
`SHAPE_FLAG_FOG_WHOLE_BODY_EXEMPT` through `encodeEntityIdFogWholeBody`.
This is a correctness prerequisite, not a claim that the remaining floor
regression or finite shadow-map coverage is fixed.

## Opaque sample ownership

The SDF producer resolves depth, then elects the lowest submitted sample key
among samples at that depth, then publishes color and identity from that one
sample. Keys include tile, local invocation, face and half-face; changing GPU
scheduling cannot choose a different writer for an unchanged submission.
Descriptor reordering may change the chosen tie winner. Each shape canvas retains its owner buffer and the submitted tile lookup.
The owner buffer is cleared before that canvas’s election and costs four bytes
per pixel of its largest submitted size; aggregate storage is the sum over
shape canvases, not only the largest canvas. It does not grow directly with
the world entity population. Buffer-update and
shader-storage barriers separate clear, election and publication.

The elected sample key, tile lookup and descriptor array now survive other
canvas submissions. This retains the SDF pass winner, not final surface validity
after another producer overpaints the canvas. The existing occluded X-ray color overlay remains outside the
opaque ownership guarantee. Its read/modify/write blending is a separate
ordering problem. Native controls and validation live in the
[ownership evidence](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/sdf-winner-ownership/README.md).

## Fragment lighting composition

The continuous interval helper does not by itself provide a fragment receiver.
A finite descriptor-backed query is required at box corners; extrapolating one
sample's infinite plane can cross onto the wrong face. Retained per-canvas
descriptors must reproduce the producer's rounded projected origin, density and
cell expansion. Canvas-owned descriptor storage now survives other canvas uploads;
elected sample references survive too, but per-texel final-winner validity remains pending. The diagnostic fragment consumer
below uses the same conservative whole-canvas eligibility as compute. The compute-shadow consumer below uses the
conservative whole-canvas validity contract.
Voxelized/lattice SDF receivers retain cell-union geometry rather than one smooth
analytical box.

Lighting must provide linear ambient/indirect terms and an unlambertized material
sun coefficient, either retained or recomputed from the selected descriptor and
lighting resources. The fragment derives Lambert and visibility from its actual
surface before composition and tone mapping; the existing RGBA8 lit color cannot
be inverted to recover these terms. Normal-dependent sky lighting must follow
the same normal. Fog, AO and local-light semantics must remain explicit.

Winner metadata needs a lifecycle covering empty-SDF frames, canvas clears,
unsupported winners and later same-depth overwrites. A failed finite query must
not silently discard the producer's splatted coverage or change depth. Eligible
presentation fragments recover a nearby finite-box surface point from an inset
interior anchor; strict compute-shadow queries and unsupported geometry preserve
the sampled-cell receiver. The lifecycle is guarded conservatively by
whole-canvas invalidation below; finite per-fragment queries also feed eligible
analytical-box beauty lighting as described below. The shared helper and scalar
checks do not accept floor edges.

## Canvas-owned descriptor uploads

`CanvasShapeGeometry` retains the exact descriptor array submitted to a canvas
and its `GPUShapesFrameData` snapshot, including camera offset, density, yaw,
lattice mode and deformation. Submission uses that same buffer for depth,
election, publication and casting. Allocation grows to the next power of two
of the submitted count and is reused until growth or canvas destruction.
Canvases without a submitted tile allocate nothing. `SHAPES_TO_TRIXEL::beginTick`
resets active counts even if no shapes match; retained allocation is not a live
submission when its count is zero.

Storage is 80 bytes per descriptor capacity, bounded by the existing 8192-shape
submission cap per canvas. It replaces the shared fixed 655,360-byte upload,
not an additional copy. Multiple canvases can collectively exceed that former
fixed allocation; the tradeoff is stable per-canvas lifetime. No full-resolution
surface texture, GPU readback or extra dispatch is introduced. The 128-byte CPU
projection snapshot is retained per canvas, not per entity or trixel.

`scripts/tests/test_render_canvas_shape_geometry.py` executes the production
resource owner against checked in-memory resource operations. It tests two
independent canvases, snapshot retention, growth, reuse, empty uploads, invalid
counts and release; mutations must expose stale counts, lost snapshots and
leaked growth allocations. It does not substitute for native GPU validation.

These descriptors are producer inputs, not winning surface metadata. Canvas
clears, later same-depth overpainting, unsupported shapes and X-ray blending
still need explicit validity handling when winner references are added. The diagnostic fragment consumer below reads this storage; no final visual
shadow-edge fix is claimed.


## Retained elected sample references

For an occupied SDF owner texel, the existing election key encodes

```
key = ((tileIndex * 64 + localInvocation) * 3 + face) * 2 + halfFace
halfFace = key % 2
face = (key / 2) % 3
localInvocation = (key / 6) % 64
tileIndex = key / 384
shapeIndex = tiles[tileIndex].shapeIndex
```

`0xffffffff` means no elected shape sample. `localInvocation` is row-major
in the 8×8 tile. Tile iso origin plus that local offset identifies the producer
query; the displayed face slot is not an analytical surface normal. A padded
dispatch tile has `shapeIndex == -1` and cannot elect a sample.

`CanvasShapeGeometry` owns descriptors, padded tile descriptors and the owner
buffer. The same owner buffer feeds election and publication; there is no
additional copy, shader store, dispatch or readback. Owner extent and tile count
reset with the frame snapshot even on an empty frame. Reusing an equal-area
canvas with a different aspect ratio updates the owner stride and clears its
active bytes. Capacity remains resident until growth or canvas destruction.

The tile allocation is 16 bytes times its power-of-two padded-count capacity,
replacing the shared fixed 4 MiB tile upload. Owner storage changes from one
largest-canvas scratch buffer to the sum of per-shape-canvas high-water sizes.
For example, a 2560×1440 *trixel canvas* retains about 14.1 MiB of owner data;
framebuffer resolution alone does not determine this cost. Voxel-only canvases
allocate none. This is a lifetime tradeoff, not a performance improvement.

The retained reference is valid for the SDF submission only. Later canvas clears,
voxel/text/widget/particle writes, same-depth overwrites and X-ray color mixing
must be accounted for before a shadow or lighting consumer uses it. An entity-ID
or quantized-depth equality test alone is insufficient to certify a same-entity,
same-depth overwrite. The compute-shadow consumer below performs a finite box query. Diagnostic and eligible analytical-box beauty fragment queries are implemented below; broader linear lighting payload
remains pending and retention alone does not improve shadow edges.


## Conservative final-write validity

`CanvasShapeGeometry::samplesValid()` is false until the SDF producer publishes
its completed submission. Uploads, owner preparation and frame reset invalidate
it first. Publication with any X-ray descriptor leaves it false, because mixed
color cannot be attributed to the elected opaque surface alone. The publication
assert checks populated submission fields; pipeline ordering, not that assert,
establishes that the GPU publication dispatch has been encoded.

Engine geometry writers acquire color through
`C_TriangleCanvasTextures::getTextureColorsForGeometryWrite()`. This invalidates
retained sample references before geometry/depth replacement, including a
same-entity, same-depth overwrite. CPU trixel/rectangle/mask painting, text and
widget glyphs, voxel rasterization, both particle paths and canvas clears use
this contract. A background-throttled clear still invalidates when depth clears.
Lighting and fog preserve geometric ownership and keep the ordinary getter.
Foreign GUI canvas writers declare their CPU canvas writes in system metadata.

Invalidation is whole-canvas and costs a boolean store, with no GPU dispatch,
readback, upload or additional per-texel allocation. Buffers remain resident for
reuse and diagnosis. Const canvas clear APIs can mutate GPU content, so the
matching derived validity bit is mutable as well. Re-validating requires a new
trusted SDF publication; readers must not infer validity from nonempty retained
buffers or matching entity IDs/depth alone.

This is conservative: a particle dispatch that changes no visible samples,
one overwritten corner, or an X-ray descriptor that never becomes visible
still disables the whole canvas’s exact-SDF eligibility. Per-texel invalidation
is pending. Custom renderers using raw texture handles must invalidate before
replacing geometry; the public raw resource API cannot enforce this automatically.
The compute-shadow pass consumes this state for eligible main-canvas boxes.
Diagnostic presentation consumes it; beauty presentation and linear lighting
payload remain unimplemented.

The resource-owner test executes validity transitions and mutations that accept
X-ray publication or skip invalidation. Writer coverage is additionally pinned
in source; it does not execute every producer or prove GPU completion.


## Finite box receivers in the compute-shadow pass

`COMPUTE_SUN_SHADOW` binds the main canvas's valid descriptors, elected owners,
tile lookup and projection snapshot. The elected key selects one tile and one
descriptor; no shape scan is performed. `shapeBoxReceiver` queries that finite
box at the current canvas sample coordinate, retaining continuous surface depth
and its signed world normal for the existing shadow sampler's bias calculation.
It reproduces producer center rounding, effective density and half-cell expansion.
Its inverse projection uses `isoPositionToPos3D`, shared with the other render paths.

Eligibility excludes hollow and entity-rotated boxes, other primitive types,
lattice rasterization, and residual-only face deformation. Private/model-space
canvases and per-axis voxel canvases keep their existing reconstruction. A miss
retains the original sampled receiver: finite geometry never discards existing
splat coverage or changes stored color, depth or entity identity. Invalidated
canvases also retain the original route. Actual fragment coordinates and curved/rotated analytical receivers remain pending.

The CPU selects a compile-time specialized kernel for eligible canvases. The
ordinary kernel and all per-axis dispatches exclude the receiver query and its
buffer declarations entirely; they do not pay for a disabled uniform branch.
Both kernels compile from one shared body. Preprocessing controls prove the
ordinary GLSL and Metal variants omit receiver code, with inverted wrapper
macros as positive controls.

This adds a 128-byte per-system projection upload for eligible canvases and an
80-byte durable dummy binding allocation. The existing per-canvas buffers are read directly without
copying, a new image, a readback or an additional GPU pass. Borrowed animation and
shape-frame slots are restored; canvas-owned descriptor/tile bindings are replaced
with the durable dummy before a canvas can be destroyed. GPU cost has not yet
been profiled; this is a correctness change, not a performance claim.

`test_render_shape_receiver.py` executes the actual query on both backends against
an independent double-precision ray oracle: 377,920 finite hits and 235,392 misses
per backend, all yaw quadrants, fractional centers/camera offsets and densities
1/2/4/8. It also executes the compute shader's selected-owner block with checked
buffer adapters, testing nonzero tiles/descriptors, no owner, disabled/per-axis
routes and finite misses. Mutations break density, cell expansion, fractional
queries, lattice rejection, tile decoding, sentinel and fallback controls.
Layout checks compare producer and receiver declarations. These scalar adapters
do not replace native backend execution or certify final displayed shadow edges.

Native evidence and exact shadows-disabled controls are in
[the finite receiver captures](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/sdf-box-shadow-receiver/README.md).
The one-value-per-trixel output still cannot express a shadow boundary within
one displayed triangle. The captured outlines remain jagged; this is not acceptance
of the final sharp-shadow objective and no blur was added.

## Exact box normals in lighting

The shadow texture remains RGBA8: R holds visibility, A holds `(FaceId + 1) / 255`
for the six signed world-axis normals, and A=0 selects the legacy receiver.
Successful finite box queries write a face code. A strict query miss can also
retain the emitted world face for a solid, unrotated smooth-yaw BOX outside the
lattice walk. Its emitter and face selector use the same slab intersection;
a missing emitter slab writes no owner. Thus the stored slot belongs to the
cardinal world-face triplet, even where the receiving query misses the finite
surface. This fallback preserves the sampled receiver position and corrects
only the normal used for bias and lighting. Other finite misses, empty pixels
and unsupported shapes retain the legacy normal convention.

The specialized producer computes this code
even with shadows disabled, keeping Lambert/sky lighting independent of the shadow toggle.
This exact encoding is restricted to axis-aligned analytical boxes; general curved
or rotated normals need a different representation.

The main canvas lighting variant decodes the retained face before normal debug,
Lambert and sky terms. CPU validity selects the variant each canvas tick, and the
ordinary program is restored before per-axis dispatch. Both variants share a body;
ordinary kernels exclude the carrier read and helper at preprocessing time.
No additional texture, dispatch or allocation is introduced. Position-dependent
local lights still use the legacy reconstructed position.

The receiver tests execute production producer/consumer assignments and UNORM8
roundtrips, with dropped carrier, consumer and sentinel mutations. Native evidence:
[box lighting normals](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/sdf-box-lighting-normal/README.md).

## Field normals through cardinal yaw

A curved surface can change its winning face slot as the camera turns. Using
that slot for lighting at an exact cardinal gives the surface three bands for
one frame. The main canvas uses the same field gradient at rest and in motion
for spheres, cylinders, ellipsoids, curved panels, wedges, tapered boxes, cones
and tori.

Lighting requires valid retained samples, a positive shape count, a nonempty
owner key and an in-range shape index from its tile. Source faces, detached
canvases, per-axis storage and spatial views are excluded. The yaw must match
the store. Each inverse also defines the world direction of increasing depth
used to orient hollow walls.

- At zero residual yaw with cardinal storage, `cardinalShapeReceiverDepth`
  removes the lattice offset once for a subdivided smooth-mode sample with
  finite coverage. All other eligible samples use raw depth. Finite coverage
  controls only that correction. With canvas-depth casters (including
  particle scenes), the normal follows the same raw depth as AO and local
  light. This retains the storage offset along the view ray on subdivided
  samples, so the gradient can differ from the unoffset surface gradient.
  `trixelCanvasPixelToWorld3D` uses the raster
  quarter turn, frame offsets and raster density. The gradient uses the
  rendered centre. Rotate the descriptor position into the raster frame,
  round half up there, then rotate back. Rounding in world space would
  choose the wrong cell at half-integer ties on reversed axes.
- With nonzero residual yaw and smooth storage,
  `trixelCanvasPixelToWorld3DSmoothYaw` uses raw depth and the full visual yaw.
  Keeping the two gradient calls separate preserves smooth-yaw rounding on Metal.

The normal feeds Lambert shading, sky lighting and the `normals` overlay.
Boxes, custom SDFs and unknown types keep the slot normal, and an exact box
face code takes precedence. Depth, slot, colour, owner, coverage, local-light
sampling and AO stay unchanged. The sun-shadow kernel still uses the displayed
slot normal for its [sun-facing test](voxel-and-sdf-rendering.md#retained-curved-shadow-receivers).

`shapeFieldNormal` in `ir_shape_field_normal.glsl` is the one implementation for
both backends. It takes the recovered position into the shape's frame (centre,
then inverse entity rotation), differences `evaluateSDF` at four tetrahedral taps
1/32 of a cell away, and rotates the gradient back to world space. The recovered
position can lie up to a cell off the drawn surface; the gradient of the field
there is still the direction of the nearest surface. At a sharp rim (a cylinder's
or a cone's cap edge) the nearest surface can be the adjoining face, so a line one
or two texels wide along the rim takes that face's tone. A hollow shape can show
either wall, so its normal is turned to face the viewer. A vanishing gradient
keeps the slot normal.

The lighting kernel's two shape-receiver variants bind the retained descriptors
at `kBufferIndex_ShapeDescriptors` beside the owner buffer and tile table they
already read. No texture, dispatch, pass or binding slot is added. Each eligible
own-field texel costs four field evaluations at any yaw.

`test_render_shape_field_normal.py` checks the [receiver and gradient](../agents/VALIDATION-RENDER-FEATURES.md)
on both backends. To measure the crossing, run
`fleet-run IRShapeDebug --spin-yaw --zoom 16 --auto-screenshot 720`, then
`python3 scripts/render-yaw-lone-frame-metric.py <screenshot-dir>`.
All eight yaws must pass at the default settings. The
[rotation jitter sweep](jitter-validation-harness.md#cause-of-the-curved-sdf-crawl)
measures sustained shimmer separately.

## Linear lighting composition contract

`ir_surface_lighting` is shared by canvas/overflow compute lighting and source-face
fragment composition. `surfaceSunFactor` attenuates only the directional term;
ambient survives zero sun visibility. `surfaceDisplayColor` applies exposure and
ACES only after linear contributions are composed (or clamps the non-HDR result).
Deferred source faces keep the untone-mapped base and direct-sun contribution until
the fragment samples visibility. The helpers add no new geometry or payload storage.

`test_render_source_face_lighting.py` executes both backend implementations with
11,979 ambient/intensity/Lambert/visibility combinations against a double-precision
oracle, plus deferred composition, HDR, debug and alpha checks. Mutations darken
ambient, tone-map before visibility, or overwrite alpha and must fail.

[Native equivalence captures](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/surface-lighting-contract/README.md)
cover boxes and mixed per-axis geometry; a source-face overlapping-caster probe
exercises native fragment composition. Analytical SDF fragment payloads remain pending.


### Sky hemisphere

`surfaceSkyLight` shares the sky response between canvas and overflow lighting
on both backends: `skyColor * intensity * max(-worldNormal.z, 0) * ao`.
World +Z points down. A top face has normal -Z; the underside +Z receives no
upper-hemisphere term. Yaw leaves that response unchanged, while object pitch
changes it continuously. Sky remains independent of direct sun visibility and
is composed in linear space before display mapping. This is an AO-modulated
hemisphere approximation, not geometry-traced sky visibility.

The finite SDF presentation follow-up must evaluate this term using its actual
fragment normal; storing only already-lit RGBA8 cannot recover that response.
See [native and deterministic controls](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/sky-hemisphere-normal/README.md).


### Stored owner versus continuous query

`selectedShapeBoxReceiver` owns the elected-key → tile → descriptor lookup in
both backends. Its integer `ownerPixel` and retained row width address the
visible winner. Its independent floating-point `queryPixel` addresses the
finite surface. Compute currently supplies the same pixel to both; presentation
must use the displayed sample for ownership and the actual fragment coordinate
for the query. Rounding that query back to the owner would retain the very
trixel-sized edge quantization that fragment integration is intended to remove.

The helper preserves incoming position and normal on an empty submission,
missing owner, unsupported descriptor or finite miss. GLSL uses `inout`, not
`out`, because an unwritten `out` argument does not preserve the caller's value.
Both backends query into temporary values before publishing a successful hit.
The existing whole-canvas validity and in-bounds owner preconditions still apply.

Executed selection controls exercise all 384 half-face keys of a nonzero tile,
a fractional query distinct from its owner, finite misses whose callee writes
partial outputs, and mutations that snap the query, lose the sentinel, choose
the wrong tile or overwrite fallback. Native output remains identical; this
extraction introduces no storage or passes and does not yet move lighting into
presentation. [Evidence](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/selected-surface-query/README.md).


## Fragment receiver diagnostic

The same overlay also supports attached per-axis regular and overflow faces;
their [geometry contract and controls](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/peraxis-surface-shadow-probe/README.md)
are separate from elected SDF ownership. Yellow denotes conservative margins
outside those finite voxel faces, where no surface shadow query is made.

`SURFACE_SHADOW` (`--debug-overlay surface_shadow`) evaluates eligible main-canvas
analytical boxes at the continuous presentation coordinate. Ownership comes from
the displayed, clamped sample texel; it is not re-elected from the query coordinate.
The shared selected-receiver helper performs a finite intersection and supplies
position, signed normal and continuous view depth to the shared finite surface sampler.
The diagnostic uses `worldShapeSurfaceSunShadowFactor` with the actual camera-to-world
quaternion and the canvas cascade depth described under fragment lighting below. Its initial sampled-caster control is retained in the linked evidence.

A successful opaque query writes only diagnostic RGB. Alpha, stored depth,
identity, hover and coverage remain unchanged. Eligible finite-box misses recover
from a nearby interior anchor; unsupported winners retain the existing SHADOW
output. Disabled shadows skip sampling. Whole-canvas
validity, sun-system presence and main-canvas eligibility guard the specialized
gather; ordinary variants preprocess out its resources. Compute and gather share
binding/restoration helpers for the retained buffers. No dense payload, additional
draw, dispatch or readback is introduced; eligible draws upload the existing
128-byte projection record. GPU cost is not yet measured.

[Eight-angle controls](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/fragment-receiver-probe/README.md)
show changed edge pixels but residual repeating jagged outlines. Receiver precision
alone is insufficient in this fixture. Finite caster indexing below resolves the
repeating teeth in this control; full beauty payload integration remains pending.
The diagnostic does not establish a final geometry oracle for those outlines.

Beauty integration must also preserve fog, which currently modifies lit RGBA8
after lighting. Saving linear inputs and later replacing that color would bypass
fog unless composition and validity are explicitly handled. Two full-resolution
vec4 payloads would cost 32 bytes per retained trixel (112.5 MiB at 2560×1440);
profile and consider compact storage before adopting that design.


## Shared finite caster footprints

Analytical box casters and voxel casters publish the same representation:
a light-space corner `C` and oriented edge vectors `U,V`. For a light ray at
`q`, solve `q - C.xy = a*U.xy + b*V.xy` with the signed 2×2 determinant.
The ray covers the face iff both coordinates lie in `[0,1]`; caster depth is
`C.z + a*U.z + b*V.z`. Negative determinant changes orientation, not coverage.
Transform corner and both edges together; do not infer a new face or triangle
parity from the destination texel. Legitimate voxel steps remain the union of
individual finite cell faces, while an analytical box contributes its box faces.

The shared `ir_sun_face_index` inserts at most three light-facing faces per box
using its full object quaternion, rendered center and producer density-dependent extent.
The rendered center is `shapeRenderedCenter` (`ir_shape_receiver`): the rasterizer's
view-frame `roundHalfUp` origin rotated back to world, or the unsnapped position under
smooth yaw off the lattice walk. The raw descriptor position can sit half a voxel
off the drawn box, and an exact receiver on that box then lies behind its own
indexed face and reads fully shadowed. `test_render_box_caster_center.py` executes
the bake's center against the rasterizer's origin prologue on both backends.
Only lane zero of depth-partition group zero inserts records. The original
ray-box depth raster remains in the indexed fallback layer. Complete candidate
lists use exact finite faces; incomplete lists preserve sampled fallback. Other
casters retain their independent primary layer. Ordinary sampled receivers merge
both layers as before. No buffer or dispatch is added, but record insertion and
tile atomics add real production GPU work.

Boxes and voxel faces share the [finite sun-face index capacity](sun-face-index-capacity.md):
65,536 records, 64 inline candidates per tile and a bounded spill pool extending
complete queries to 256 candidates. Large faces can touch many tiles. Tile,
record or spill-pool exhaustion still selects sampled fallback, so this is not
an arbitrary-density sharpness guarantee. Profile large overlapping boxes and
mixed dense voxel scenes, including spill traversal and memory, before claiming
scalability.

[Native comparisons](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/fragment-caster-footprint/README.md)
show straight boundaries in the fragment diagnostic and normal source-face floor
rendering. Sampled SDF beauty receivers still require linear lighting/fog
integration; curved and rotated analytical receiving remain separate work.

## Shared local-light query

`ir_surface_light_volume` provides the canvas and overflow lighting paths with
one world-position query on each backend. It subtracts the camera-anchored
volume origin, applies the half-cell texture offset, samples level zero, and
multiplies propagated RGB by residual strength. Spotlight shaping reads an
unfiltered winning ID only inside the volume and evaluates the cone at the
absolute world position. The caller retains sampler policy and material
multiplication; the helper returns incident light before display mapping.

This permits finite fragment lighting to reuse the same coordinate contract.
The retained descriptor already contains material color, so new dense linear
lighting textures are not yet justified. Integration must still bind eligible
lighting resources and compose fog explicitly after lighting; sampling or
inverting the existing tone-mapped RGBA8 cannot preserve those terms. No
fragment beauty integration or shadow-edge correction is claimed by this
query extraction.

`test_render_surface_light_volume.py` executes both shader bodies through checked
texture adapters: 594 cases per backend cover translated anchors, three axes,
boundaries, point/spot winners and disabled spotlight shaping. Five mutations
per backend prove detection of lost origin, half-cell offset, strength, spotlight
gating and absolute cone position. Native Metal spotlight captures at three yaw
angles and two zoom levels are RGB-identical to the parent; native GL execution
is still required. [Evidence](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/surface-light-volume-query/README.md).

## Finite analytical-box fragment lighting

Ordinary main-canvas presentation uses the finite box query at the actual
fragment coordinate when retained ownership is valid and the pipeline provides
lighting, AO, sun and local-volume resources. Material RGB comes from the
selected descriptor; AO is sampled from the selected owner texel. Lambert, sky
and local-light queries use the exact finite surface position/normal. Sun
visibility uses the same bounded finite-face query as the diagnostic.
The canvas coverage layer keeps the convention of the canvas cell receiver the
fragment replaces: the cascade is selected by `shapeCanvasIsoDepth` (view-frame
x+y+z at the canvas's subdivided resolution, matching the cell's raw depth), and
the bilinear splat taps are sampled at `kNormalBiasVoxels` along the normal. The
exact source-face and nearest-tap queries stay unbiased. World-unit depth picks
the coarser cascade near the split, where a nearby caster's coverage-splat dilation
reaches past the box's sun-side edge and darkens its lit face.
`test_render_shape_cascade_depth.py` executes the depth against the canvas inverse;
`test_render_shape_pcf_bias.py` executes each sun wrapper's query position and
checks that the fragment's splat taps land where the raster receiver's do. Ambient,
direct, local and sky contributions compose in linear space before exposure
and display mapping. Alpha, stored coverage, depth and hover ownership remain
unchanged.

The shader specialization adds no dense per-trixel payload and replaces the
existing gather draw. It borrows uniform slot 7 for the existing light-volume
frame and restores the voxel frame after drawing; retained geometry bindings
use the existing bind/restore lifecycle. Lighting-system resources are read
without re-authoring their frame. The canvas-specific normal options in that
frame are not consumed. CPU component and system pointers refresh in beginTick.

Eligibility is deliberately bounded: any registered fog pass keeps the sampled
lighting route, as do diagnostic overlays other than normals, depth-color mode, missing resources,
invalid owners and unrecoverable finite-query misses. Checkerboard/depth-color materials keep
their raster-generated color. The producer already invalidates any submission
containing X-ray blending. Hollow, rotated, lattice and non-box receivers retain
the finite-query fallback. Fog composition, procedural material reconstruction
and broader receiver geometry remain follow-ups; no fallback is certified as
sharp merely because it is preserved.

The `normals` overlay uses this same eligibility and finite query. For eligible
solid-color boxes it displays the final fragment normal as `normal * 0.5 + 0.5`
before any material, AO, shadow, local-light or display-mapping work. Unsupported
or procedural winners retain their compute normal colors, just as their beauty
path retains compute lighting. Fog pipelines retain compute diagnostics because
their beauty path also skips finite fragment lighting. This overlay changes
neither the selected owner nor coverage and does not claim a separate geometry
oracle; the signed-face tests establish that geometry independently.

[Native evidence](https://github.com/jakildev/IrredenEngine/blob/d99aba4ccd648fd3c336b5b55fef85dbb8a8aceb/docs/pr-screenshots/codex/finite-box-fragment-lighting/README.md)
shows eight camera angles and a straight floor-shadow boundary without blur.
The composition harness executes 3,456 cases per backend including back/side/
angled normals, AO, LUT, local light, shadow toggles, HDR and procedural fallback,
with seven broken variants rejected. Existing receiver oracles establish finite
hit geometry. Native OpenGL and crowded-query performance remain unverified.

### SDF-silhouette reference movers and confinement

A row moved by an SDF-silhouette change is a confined mover when its control
capture P and head capture Q come from the same host and build session. Every
changed pixel must lie within 3 px of a P edge pixel: a pixel with a 3x3
neighbour more than 24 levels away on some channel. Its new colour must lie,
per channel, within P's 11x11 neighbourhood range at that pixel, plus or
minus 2 levels. At most 1% of changed pixels may fall outside that local range,
and no outlier cluster may contain 4 or more adjacent pixels.

A change whose only intended effect is filling or removing raster samples uses
the [coverage re-bless clause](../agents/VALIDATION-RENDER-FEATURES.md#coverage-re-bless-clause)
instead; the confinement edge rule can reject a correct coverage change.

"New colour equals the adjacent lit face" is not what the recovery renders.
The recovered ring carries the face's lit shade at that point, including
sun-shadow, point-light and sky terms, so a soft lighting edge can produce
same-hue intermediate shades. On #4040, the four `shape_debug` rows read as
follows; every row passed locality on both backends. The local-colour check
passed all GL pixels and all but one Metal pixel, which is a single-pixel
outlier in 1,376 changed pixels.

| Row | `windows-debug` (GL) changed px | `macos-debug` (Metal) changed px |
|---|---:|---:|
| `zoom4_yaw180` | 62 / 62 local-colour | 276 / 276 local-colour |
| `zoom4_yaw270` | 122 / 122 local-colour | 504 / 503 local-colour |
| `zoom8_yaw180` | 74 / 74 local-colour | 316 / 316 local-colour |
| `zoom4_pan16_yaw180_pivot` | 60 / 60 local-colour | 280 / 280 local-colour |
