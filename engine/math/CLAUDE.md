# engine/math/ — IRMath

GLM aliases, isometric projection, layout, easing, color, ballistic physics, and random
utilities, all in `IRMath::`. Depends on GLM and, via `ir_platform.hpp`, `IRPlatform::kGfx`.

## GLM alias rule

`IRMath::` aliases only — never raw `glm::`. Full substitution table and rationale in `.claude/rules/cpp-math.md`.

## Isometric projection — the equations

```
pos3D → isoPos (vec3 → vec2):
    iso.x = -x + y
    iso.y = -x - y + 2z

depth (vec3 → float, ivec3 → Distance):
    distance = x + y + z          (higher = further from camera)
```

**World +z points DOWN on screen.** Increasing `z` increases `iso.y`, which
renders lower; "up" is `-z` (compare canvas_stress: its floor sits at a
LARGER z than the solids standing on it). Author voxel models accordingly —
a "head at +z" humanoid or an "apex at +z" pyramid renders upside-down.
Three independent demos have made exactly this mistake; check here first
when a model reads vertically inverted.

Helpers:

- `IRMath::pos3DtoPos2DIso(pos3D)` — the projection above.
- `IRMath::pos3DtoPos2DScreen(pos3D)` — scales the iso result and maps it to
  screen coordinates: it **unconditionally negates iso X** (`screen.x =
  -iso.x`, so increasing `iso.x` is screen-*left*; world `+x` → screen-right,
  world `+y` → screen-left) and applies the backend-dependent Y sign. The X
  negation is invisible in the equations above — never derive on-screen X
  direction from `pos3DtoPos2DIso` alone.
- `IRMath::pos3DtoDistance(pos3D)` — the exact component sum: `float` for
  floating-point positions and `Distance` for integer positions. Callers own
  any quantization through the domain-appropriate rounding helper.
- `IRMath::isoDepthShift(pos, d)` — returns `pos + (d, d, d)`, which shifts
  depth without affecting the 2D projection. Used for stacked depth layers
  at the same apparent position.
- `IRMath::isoDepthAxisModel(rotation)` / `IRMath::isoDepthAlongAxis(pos, axis)`
  — the entity-rotated generalization of the depth scalar. A DETACHED entity
  rasters in model space, so its per-voxel occlusion projects onto
  `R⁻¹·(1,1,1)` (the model-frame depth axis) rather than the fixed world
  (1,1,1); at identity the axis is exactly (1,1,1) so it collapses to
  `pos3DtoDistance`. GPU mirror `isoDepthAlongAxis` in `ir_iso_common.{glsl,metal}`.
  See the design doc's entity-rotation carve-out (#1462).
- `IRMath::pos3DtoPos2DIsoYawed(worldPos, visualYaw)` — continuous-rotation
  iso reposition: `iso(R_z(−yaw)·world)` (1-DOF, smooth camera Z-yaw, #1308).
  GPU mirror in `ir_iso_common.{glsl,metal}`, kept CPU↔GPU bit-identical. See
  [`docs/design/per-axis-trixel-canvas-rotation.md`](../../docs/design/per-axis-trixel-canvas-rotation.md).
- `IRMath::isoPixelToPos3DYawed(iso, yawedDepth, visualYaw)` — its inverse with
  `pos3DtoDistanceYawed`: `R_z(+yaw)·isoPixelToPos3D(iso, depth)`. CPU only.

**Never inline these equations in system code.** Always call the helpers
so there's one place to fix a coordinate-system bug.

The (1,1,1) depth axis belongs to the unrotated projection and cardinal
storage frames. Spatial view rotates the orthogonal projection rows and
uses their dot products for display depth and the exact inverse. Never
apply a storage-frame sum to a displayed ray; the
[projection contract](../../docs/design/iso-depth-axis-invariant.md)
defines both frames and their conversions.

## Rotation primitives (Z-yaw)

All camera-yaw and rotation math goes through this surface — never inline the
formulas. The convention is world→view = R\_z(−yaw), so view→world = R\_z(+yaw).

**Cardinal helpers** (snapped to multiples of π/2, `CardinalIndex` enum):

- `IRMath::rasterYawCardinalIndex(rasterYaw)` — snaps a rasterYaw to a
  `CardinalIndex` (0..3). CPU mirror of the shader `rasterYawCardinalIndex`.
- `IRMath::cardinalYawCosSin(cardinalIndex)` — returns `(cos, sin)` for the
  snapped angle. GPU mirror: `cardinalYawCosSin` in `ir_iso_common.glsl`.
- `IRMath::rotateCardinalZ(v, cardinalIndex)` — world→view rotation R\_z(−rasterYaw)
  at a cardinal snap. Templated over `vec3`/`ivec3`. GPU mirror: `rotateCardinalZ`.
- `IRMath::rotateCardinalZInv(v, cardinalIndex)` — view→world R\_z(+rasterYaw).
  GPU mirror: `rotateCardinalZInv`.

**Continuous helpers** (full continuous yaw):

- `IRMath::pos3DtoPos2DIsoYawed(worldPos, visualYaw)` — iso projection under
  a continuous Z-yaw: equivalent to `pos3DtoPos2DIso(R_z(−yaw) · worldPos)`.
  GPU mirror: `pos3DtoPos2DIsoYawed` in `ir_iso_common.glsl`.
- `IRMath::yawGrownIsoHalfExtent(halfExtent, cosYaw, sinYaw)` — conservative
  XY expansion of an AABB swept under yaw (for cull bounds). GPU mirror:
  `yawGrownIsoHalfExtent`.
- `IRMath::faceDeformationMatrix(face, residualYaw)` — 2×2 matrix that maps a
  face's un-yawed iso-pixel offset to its offset under a residual yaw
  (residualYaw ∈ [−π/4, π/4]). GPU mirror: `faceDeformationMatrix`.
- `IRMath::cameraMoveRelativeToYaw(isoDelta, visualYaw)` — returns the
  `cameraIso` delta that produces an on-screen shift equal to `isoDelta`
  under the screen-center default pivot (solves the 2×2 iso-projection system;
  identity at yaw=0; degenerate-guard at yaw=±2π/3). **Default pivot only** —
  an explicit pivot focus and `ORIGIN` mode move the effective camera 1:1, so
  they need the identity. A pan system never picks the yaw itself; it passes
  `IRRender::getCameraPanYaw()` (0 outside the default pivot):
  ```cpp
  camPos.pos_ = dragStart + cameraMoveRelativeToYaw(isoDelta, IRRender::getCameraPanYaw());
  ```
  **Why the default pivot qualifies: its focus tracks `cameraIso`.** The
  pre-compensation inverts `d effCam / d cameraIso`, which equals
  `P(R_z(−yaw)·Pinv(Δ))` only while the focus is re-derived from the live
  camera each frame — at any focus *depth*, since `isoPixelToPos3D`'s depth
  parameter shifts along `(1,1,1)` and projects to `(0,0)`. Latch the focus as
  a fixed **world point** and that derivative becomes the identity, so pan at
  any non-zero yaw moves content in the wrong direction and pops back when the
  focus re-derives. A depth-aware pivot latches the iso **depth** (plus a
  constant view offset) and derives the point live
  (`RenderManager::getDefaultRotationPivotFocus`);
  `test/render/camera_pan_pivot_test.cpp` guards it.

**Split helpers** (live in `engine/prefabs/irreden/render/camera.hpp`):

- `IRPrefab::Camera::computeYawSplit(visualYaw)` — returns `{rasterYaw, residualYaw}`:
  rasterYaw is the nearest π/2 cardinal; residualYaw is the leftover in [−π/4, π/4].
  Used by the trixel rasterizer and the per-axis canvas composite.
- `IRPrefab::Camera::getYaw()` / `getYawSplit()` — live camera yaw reads.

**Invariant.** At `visualYaw == 0` every helper collapses to its un-yawed
equivalent and produces byte-identical results to the pre-yaw path.

## Render-policy CPU mirrors

`ir_math.hpp` holds CPU mirrors of render GLSL/MSL policy: `kSunDepthScale`/`unpackSunDepth` (sun-depth packing), `CameraRasterPhase` and the `cameraRaster*` functions (raster phase and snapping), `trixelCanvasBackingSize`, and per-axis store sizing and anchor (`perAxisStoreAnchor`). They live here so one implementation is shared with the tests in `test/math` (`camera_subpixel_test.cpp`, `ir_math_viewport_helpers_test.cpp`) and is named as `IRMath::` by `docs/design/per-axis-trixel-canvas-rotation.md` and `docs/design/continuous-camera-zoom.md`. New render policy belongs in `engine/render` unless it needs such a CPU mirror.

## Layout helpers

`layout.hpp` — grid, zigzag, circle, spiral, helix, and arc-path placement helpers. Each returns a `vec3` for index `i` in `[0, count)`, called in a loop. Gotcha: most helpers take a `PlaneIso` argument — `XY` vs `YZ` axis swap is the #1 source of wrong depth and is silent at compile time.

## Color

`ir_math.hpp` keeps the core color API — HSV conversion (`colorToColorHSV`/`colorHSVToColor`), interpolation (`lerpColor`/`lerpHSV`), and `applyHSVOffset`; the `color.hpp` leaf holds only the `sortBy*` palette sorts. Gotcha: `applyHSVOffset` operates on packed u8 RGBA — don't mix with float HSV in the same expression. `IRColors::k*` are canned constants.

## Physics

`physics.hpp` — ballistic helpers (`impulseForHeight`, `flightTimeForHeight`, `heightForImpulse`), `isTunnelingSafe`, and the swept box test `sweptAabbHit` (entry fraction, axis and sign of first touch; `sweptAabbOverlap` is its hit flag). Use these; don't re-derive kinematics inline.

## Quaternions

Stored as `vec4(qx, qy, qz, qw)` — `.w` is the scalar (identity: `(0,0,0,1)`). `quatMul(a, b)` applies `b` then `a` — in joint chains: `quatMul(parentWorld, local)`. `rotateVectorByQuat(v, q)` is equivalent to `glm::rotate(quat, vec3)`.

## SQT transforms

`IRMath::SQT` (scale / quat-rotation / translation) is the math-layer value type mirroring the prefab `C_LocalTransform` / `C_WorldTransform` layout (which `engine/math/` can't name). `sqtToMat4(sqt)` builds `T·R·S`; `sqtCompose(parent, child)` reproduces `SYSTEM_PROPAGATE_TRANSFORM`'s composition so a chain folded in math matches the propagated `C_WorldTransform`; `sqtInverse(sqt)` is the analytic inverse (exact for uniform/rigid scale — the bind-pose domain). Used by `IRPrefab::Skeleton::skinMatrix`. **`sqtCompose`/`sqtInverse` are matrix-exact only for uniform scale** — non-uniform scale isn't closed under TRS; reach for `mat4` directly there.

## Random

`irreden/math/random.hpp` (not in `ir_math.hpp`; definitions in
`ir_math.cpp`) owns `randomBool/Int/Float`, `randomVec`, both `randomColor`
overloads, `threadRng`, and `seedThreadRng`. They route through a
per-thread `std::mt19937` (`IRMath::threadRng()`), so concurrent calls
from IRJob workers do not race. Threads default to a seed of `0`;
`IRJob::JobManager` reseeds the main thread and each worker from its
enkiTS id so cross-run determinism holds for a fixed worker count.
Non-job threads can seed explicitly via `IRMath::seedThreadRng(seed)`.

**`threadRng()` is not usable where cross-platform reproducibility is the
requirement.** Two reasons, both structural: its state is `thread_local`, so a
result depends on which worker ran the call; and `std::uniform_*_distribution`
is not implementation-portable even on top of a standard-specified `mt19937`
word stream. Code that must reproduce byte-for-byte across platforms takes an
explicit seed and maps raw generator words itself — see `IRMath::Pcg32` below.

## Field kernels (chunked-field placement kit)

Layout-agnostic kernels backing the chunked occupancy-field + placement-query
kit. The chunk-aware composition lives in `engine/prefabs/irreden/spatial/`;
only the pieces that are useful without a chunk grid live here.

| Header | What |
|---|---|
| `edt.hpp` | 1-D **squared** Euclidean distance transform over a `std::span` (Felzenszwalb–Huttenlocher lower-envelope pass, O(n)). Integer in, integer out — no `sqrt` anywhere; 2D/3D is this kernel run per axis. |
| `rng_pcg32.hpp` | `IRMath::Pcg32` — explicitly seeded, no thread-local state. Raw-word range mapping is **multiply-shift** (`(uint64(word) * n) >> 32`), one word per bounded value and no rejection, so a call's stream cost is fixed; `%` is portable but is a *different* map and forks the sequence. The deterministic-sampling generator; **not** a replacement for `threadRng()` in gameplay randomness. |

The kit also relies on `IRMath::isqrt` — the exact integer square root, largest
`n` with `n*n <= x`, no `std::sqrt` — which is a general primitive rather than a
field kernel and so lives in `ir_math.hpp`, not in a header above. `D6` needs it
for the placement draw's background-grid width, which is contractually
`floor(r/√2)` and must be reached without floating point.

Which of those exist yet is tracked in the doc's "Migration status" table, not
here. Locked contract for all of them:
[`docs/design/chunked-field-placement-kit.md`](../../docs/design/chunked-field-placement-kit.md)
(decisions `D4`, `D6`, `D7`, `D10`).

## Gotchas

- **Some math leaves are not in `ir_math.hpp`.** Include them directly:
  `irreden/math/easing_functions.hpp` (easing), `irreden/math/edt.hpp`
  (squared EDT), `irreden/math/random.hpp` (thread-local `random*`,
  `threadRng`), `irreden/math/rng_pcg32.hpp` (deterministic sampling),
  `irreden/math/color.hpp` (`sortBy*`), `irreden/math/physics.hpp`
  (`sweptAabbOverlap` and ballistics), and `irreden/math/sdf.hpp` (all of
  `IRMath::SDF`: `ShapeType`, `SHAPE_FLAG_*`, the fog-body factor constants,
  `kSurfaceThreshold`, evaluators, bounds, interior-cell traversal).
- **Don't mix 3D and iso coordinates without a helper.** Raw arithmetic on
  `vec3` and `vec2` iso positions is a common bug — always use the named
  conversion.
- **`PlaneIso` axis swaps are silent.** Swapping `XY` and `YZ` produces a
  valid render but the depth axis is wrong. Test at zoom 1 to catch it.
- **Voxel subdivisions matter.** In `SMOOTH` render mode, positions are
  multiplied by `subdivisions`, changing the effective step in iso space.
- **`IREasingFunctions` enum is not 1:1 with GLM.** Not all GLM easing
  functions are exposed; check `easing_functions.hpp` before assuming.
- Lua evaluates these curves through `IRMath.ease` in `lua_bindings_default.hpp`.

