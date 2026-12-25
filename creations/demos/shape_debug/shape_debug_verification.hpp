#ifndef SHAPE_DEBUG_VERIFICATION_H
#define SHAPE_DEBUG_VERIFICATION_H

#include "shape_debug_state.hpp"

#include <irreden/ir_math.hpp>
#include <irreden/render/default_pivot_latch.hpp>

namespace IRShapeDebug {

// World center of the --pivot-focus-demo pillar. Off the world origin in x/y AND
// at z > 0, so the origin pivot exhibits BOTH defects: its z=0 focus lands
// horizontally offset from a centered tall column, and an off-origin column
// orbits the origin. Shared by the spawn and the shot table so
// the focus exactly matches the rendered geometry.
constexpr vec3 kPivotPillarCenter = vec3(8.0f, -8.0f, 10.0f);

// --pivot-verify <block>: deterministic rotation-pivot invariance harness.
// Each block spawns ONE vertical voxel cylinder (Z-yaw-invariant silhouette, so
// its whole-silhouette centroid is immune to face-triplet changes) and sweeps
// the camera yaw through cardinals + non-cardinals at a fixed pan; jitter_probe
// --stationary then asserts the centroid holds its frame-0 position. Blocks:
//   focus-ctr     — explicit focus on the probe center, probe at screen center.
//   focus-off     — explicit focus on the probe center, probe panned off-center
//                   (catches errors that vanish exactly at screen center).
//   center-column — DEFAULT pivot; probe on the pinned vertical column (the
//                   depth-0 focus's xy) at z > 0. Verifies the implemented
//                   contract: the pivot correction pins the column
//                   {W : W.xy == F.xy}, so this probe must hold even though it
//                   renders below screen center.
//   center-depth  — DEFAULT pivot; probe AT the viewport center but at z > 0:
//                   on the center iso RAY, off the pinned column by (z, z) in
//                   xy. Encodes the ratified contract: the SURFACE point under
//                   the crosshair holds its screen position.
//   background-center — DEFAULT pivot, BACKGROUND center pixel: the probe sits
//                   on the pinned column but high enough in z that the
//                   viewport-center iso ray passes UNDER it (the ray is within
//                   the column's radius only for |z| <= r/sqrt(2)), so the
//                   center pixel reads background and the derive must fall back
//                   to `isoPixelToPos3D(viewCenterIso, 0)` — the depth-0
//                   point. center-column cannot cover this: its center pixel
//                   hits the probe and so never exercises the fallback.
//   center-axis   — DEFAULT pivot, probe axis through the point where the
//                   yaw-0 viewport-center ray enters its near cap, so the
//                   acquired surface point IS the probe's own axis point and
//                   rotating about it maps the column onto itself — the
//                   derived-focus twin of focus-ctr. It isolates how far the
//                   derive lands from that axis: a regression to the
//                   iso-depth-0 focus swings the probe about a point 8.5 world
//                   units away.
//   cursor-latch  — CURSOR pivot: center-axis's probe on an integer axis
//                   through the near-cap voxel the ray enters, and
//                   the focus comes from IRPrefab::CursorPivot::resolveFocusWorld
//                   — the real castVoxelRay path — with a synthetic cursor
//                   parked on the viewport-center anchor's screen pixel. The
//                   latch is resolved ONCE (mirroring mouse-DOWN) and held for
//                   the sweep. Because the resolved surface point sits on the
//                   probe's own axis, this block carries BOTH oracles: the
//                   whole-silhouette centroid gate AND a `[pivot-focus-assert]`
//                   line against the same analytic oracle center-axis uses.
//                   A regression to the iso-depth-0 latch lands 8.5
//                   world units off, an order of magnitude outside the gate.
//                   Runs on the GUI-test cycler rather than the plain
//                   auto-screenshot one: it needs synthetic cursor input and a
//                   per-frame hook (the shot cycler clears the pivot focus at
//                   every shot boundary, and the latched point is only known
//                   at runtime so it cannot ride the shot table).
//   acquire-continuity — DEFAULT pivot at a base yaw (--yaw, default 0), the
//                   center-depth probe placed on that yaw's crosshair ray. The
//                   view settles with the crosshair on background, pans the
//                   probe under it, then takes two yaw steps just above the
//                   latch's settle delta: each is a gesture that acquires the
//                   probe's surface. The last three shots straddle the first
//                   acquisition, and a displacement-free acquisition leaves
//                   them identical; the log shows the anchor jumping from the
//                   depth-0 point onto the probe.
//
// Every DEFAULT-pivot block emits a per-shot `[pivot-focus-assert]` line: the
// focus the engine derived from its live composite-depth readback against the
// geometric target for that shot (see logPivotFocusAssert). Which blocks ALSO
// carry a whole-silhouette centroid gate, and why the two default blocks above
// cannot, is `docs/design/camera-yaw-pivot.md` §"Known deviations" deviation 2
// — `scripts/pivot-verify.py` owns the routing.
// Requires --auto-screenshot (value = warmup frames per shot); score with
// scripts/pivot-verify.py. Same stable-storage discipline as the other tables.
//
// --pivot-verify-sdf: probe via the SDF solver instead of the voxel pool, so
// the two render paths' pivot conventions can be compared A/B — a layer that
// pins while the other orbits means the paths disagree on the rendered-center
// convention (invisible at yaw 0: a (0.5,0.5,0.5) offset rides the iso depth
// axis and projects to zero until rotated).

// Anchor of the DEFAULT-pivot blocks: an integer world point at iso depth 0
// (x + y + z == 0) so `isoPixelToPos3D(viewCenterIso, 0)` — the default-pivot
// focus derivation in getEffectiveCameraIso — recovers it EXACTLY when the pan
// places it under the viewport center. Integer placement keeps the probe on
// the voxel lattice (no displaced-pool tie noise in the measurement).
constexpr vec3 kPivotVerifyDefaultAnchor = vec3(12.0f, -12.0f, 0.0f);

// focus-off: iso offset of the pan away from probe-centered, so the pinned
// probe holds a NON-center screen position.
constexpr vec2 kPivotVerifyOffCenterIso = vec2(14.0f, 9.0f);

// acquire-continuity: the yaw of each of its two gesture steps — a few times
// the default pivot latch's settle delta, so each step is a gesture while the
// scene barely rotates. Not closer: the camera clamps yaw to (-π + 1e-4, π),
// which eats one settle delta of a step taken from a base yaw of π.
constexpr float kPivotVerifyAcquireYawStep = 5.0f * IRRender::DefaultPivotLatch::kYawSettleDelta;

// acquire-continuity: iso offset of the settle pan away from probe-centered —
// the viewport-center ray lands ~28 world units clear of the probe.
constexpr vec2 kPivotVerifyAcquireBackgroundIso = vec2(-40.0f, 0.0f);

// The carve of the --pivot-verify probe for the active block. Shared by the
// spawn and by the analytic focus oracle, so the rendered geometry and the
// predicted focus cannot drift.
vec4 pivotVerifyProbeParams(const ShapeDebugState &state);

// Cells per axis of the probe's voxel grid, centered on pivotVerifyProbeCenter.
ivec3 pivotVerifyProbeGridSize(const ShapeDebugState &state);

// Camera pan that places kPivotVerifyDefaultAnchor under the exact viewport
// center: inverts `viewCenterIso = canvasCenterIso - cameraIso`
// (getEffectiveCameraIso's default-focus derivation, before any acquisition) at
// `viewCenterIso == pos3DtoPos2DIso(anchor)`.
vec2 pivotVerifyDefaultPan();

float pivotVerifyBaseYaw(const ShapeDebugState &state);

// World center of the --pivot-verify probe cylinder for the active block.
vec3 pivotVerifyProbeCenter(const ShapeDebugState &state);

// True for the blocks that exercise the DEFAULT (derived) pivot focus rather
// than an explicit setRotationPivotFocus. These are the blocks the
// pinned-point oracle applies to.
bool pivotVerifyIsDefaultBlock(const ShapeDebugState &state);

// Per-frame half of the per-gesture oracle (a RENDER-tail system ahead of the
// shot cycler, so it reads each frame's settled state before a new shot's pose
// is applied): counts the frames on which the latch moved. A move whose frame
// also moved the camera is not counted — a pan carries the focus with it — so
// the pure-yaw gestures of these blocks each show exactly one move.
void trackPivotFocusFrame(ShapeDebugState &state);

void logPivotFocusAssert(ShapeDebugState &state, int shotIndex);

// Per-shot `[cull-validate] DOMAIN-STATE` line for the --cull-validate sweep
// (AutoScreenshotConfig::onCaptureFrame_, fired on the settled capture frame):
// the state half of the cull gate. scripts/cull-verify.py's image assertion is
// relative — cv_live_i against cv_frozen_i from the same run — so a freeze that
// accepts the call and pins nothing makes the frozen phase a second live
// capture and every pair byte-identical. That failure is invisible in pixels;
// it is only visible in the viewport the frames were culled against, which is
// what this line reports.
//
// Two freeze facts, because they fail independently: `frozen` is the flag
// applyShotCameraState wrote, `cull_frozen` is what updateCullViewport last
// honoured. A setter that is ignored reds the first; a cull update that stops
// running on the captured frame reds the second.
//
// `cam` / `zoom` are getEffectiveCameraIso() and getCameraZoom() — the two
// values updateCullViewport itself consumes — so pinned-vs-live is a
// like-for-like comparison rather than a proxy that can disagree with the cull
// under smooth-yaw pivot compensation. The capture-frame hook runs after
// SHAPES_TO_TRIXEL, so getCullViewport() is post-update for the frame the
// screenshot holds, not one frame stale.
void logCullValidateState(const ShapeDebugState &state, int shotIndex);

// Off the world iso origin on purpose: with the camera on it, a split that
// never carries its raster phase is exact, and the sweep could not tell the
// two apart.
constexpr vec2 kZoomCalibrationCamera = vec2(16.0f, 16.0f);

constexpr ivec3 kZoomCalibrationBoxSize = ivec3(5);
// CORNER-anchored: the cube spans world x in [-4, 1), y in [5, 10), so its
// silhouette covers iso x in [4, 14] — 20 to 30 cells from the view centre at
// the calibration camera. Ten cells wide, so every 0.1 step of zoom changes
// the on-screen width by two framebuffer pixels.
constexpr vec3 kZoomCalibrationBoxWorld = vec3(-4.0f, 5.0f, -8.0f);
constexpr Color kZoomCalibrationColor = Color{255, 96, 0, 255};

// Per-shot `[zoom-calibration]` line (AutoScreenshotConfig::onCaptureFrame_,
// fired on the settled capture frame): the placement the composite drew this
// frame with, in the terms scripts/render-continuous-zoom-metric.py needs to
// predict where the calibration cube's near edge lands and how far that is
// from a raster tie. `edge_fb` is each silhouette edge's offset from the
// framebuffer centre in framebuffer pixels, before the pixel grid rounds it.
void logZoomCalibrationState(int shotIndex);

} // namespace IRShapeDebug

#endif // SHAPE_DEBUG_VERIFICATION_H
