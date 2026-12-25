#include "shape_debug_verification.hpp"

#include "shape_debug_args.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/math/sdf.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/cull_viewport_state.hpp>
#include <irreden/render/systems/system_trixel_to_framebuffer.hpp>

#include <algorithm>
#include <optional>
#include <vector>

namespace IRShapeDebug {
namespace {

// Probe z for the DEFAULT-pivot blocks. center-depth's xy displacement off the
// pinned column equals this value in both axes (iso-ray geometry), so the
// predicted master-drift scales with it.
constexpr float kPivotVerifyProbeZ = 10.0f;
// The probe cylinder: radius kPivotVerifyProbeRadius about the vertical (z)
// axis, kPivotVerifyProbeHeight tall, carved into a voxel grid of half-extent
// kPivotVerifyProbeHalfExtent. Shared by the spawn and by the analytic focus
// oracle so the rendered geometry and the predicted focus cannot drift. Note
// the grid's z half-extent CLIPS the cylinder's 8.5 half-height to 8 — the
// oracle bounds its walk by the grid, not by the SDF alone, for that reason.
constexpr float kPivotVerifyProbeRadius = 4.0f;
constexpr float kPivotVerifyProbeHeight = 17.0f;
constexpr vec4 kPivotVerifyProbeParams =
    vec4(kPivotVerifyProbeRadius, kPivotVerifyProbeRadius, kPivotVerifyProbeHeight, 0.0f);
constexpr ivec3 kPivotVerifyProbeHalfExtent = ivec3(5, 5, 8);
// center-axis's grid is EVEN in x and y: centered on a half-integer xy, its
// voxels stay on the integer lattice while the cylinder's axis runs along cell
// boundaries — through the point where the yaw-0 crosshair ray enters the near
// cap (see pivotVerifyProbeCenter).
constexpr ivec3 kPivotVerifyAxisProbeGridSize =
    ivec3(10, 10, 2 * kPivotVerifyProbeHalfExtent.z + 1);
// background-center gets a SHORTER column. It has to clear the viewport-center
// ray in z for the center pixel to read background, and at zoom 8 a full-height
// probe pushed that far down the screen runs off the bottom of the framebuffer
// — a clipped silhouette's centroid is yaw-dependent, so the block would read
// DRIFT for a reason that has nothing to do with the pivot (measured 3.42px at
// zoom 8 before the shortening; 0.97/1.27 after).
constexpr float kPivotVerifyBackgroundProbeHeight = 9.0f;
constexpr vec4 kPivotVerifyBackgroundProbeParams =
    vec4(kPivotVerifyProbeRadius, kPivotVerifyProbeRadius, kPivotVerifyBackgroundProbeHeight, 0.0f);
constexpr ivec3 kPivotVerifyBackgroundProbeHalfExtent = ivec3(5, 5, 4);
// background-center: probe z on the pinned column, chosen so the
// viewport-center iso ray misses the cylinder entirely. The ray
// `anchor + t*(1,1,1)` sits within the carve's surface shell (radius + the
// half-voxel threshold, 4.5) only while `t*sqrt(2) <= 4.5`, i.e. t <= 3.18; the
// carved probe spans [z - 4, z + 4] = [4, 12], clear of that band, so the center
// pixel reads background while the probe itself stays on the pinned column (and
// therefore must hold its screen position).
constexpr float kPivotVerifyBackgroundProbeZ = 8.0f;
// center-axis / cursor-latch: the lattice step along the yaw-0 viewport-center
// ray at which the probe's near cap sits.
constexpr float kPivotVerifyAxisProbeStep = 6.0f;

// `[pivot-focus-assert]` bounds for a gesture's acquisition, in world units
// along the crosshair ray of the frame it acquired from. @p rayStepWorld is the
// world length of one yawed iso-depth unit along that ray (sqrt(3)/3 at every
// yaw). Both are derived from how the store keys a fragment, never fitted to
// readings: docs/design/camera-yaw-pivot.md §"Latch policy".
//
// A cardinal source's key sits on the store's lattice, which the latch removes
// (DefaultPivotLatch::kCardinalStoreLatticeDepth). What is left is where the
// keyed micro-face starts against where the ray enters the surface: at most
// one micro-face, 2/effSub depth units. The target is that entry point.
float pivotVerifyCardinalTolerance(int effectiveSubdivisions, float rayStepWorld) {
    return 2.0f / static_cast<float>(effectiveSubdivisions) * rayStepWorld;
}

// A per-axis (non-cardinal) source's key is its face origin's yawed depth,
// stored quantized. The target is the ray point level with the winning cell's
// center, and a face origin sits at most `0.5 * (|c - s| + |c + s| + 1)` depth
// units from its cell's center at (c, s) = (cos yaw, sin yaw); the store adds
// one quantum, 1/effSub.
float pivotVerifyPerAxisBound(float yaw, int effectiveSubdivisions, float rayStepWorld) {
    const float c = IRMath::cos(yaw);
    const float sn = IRMath::sin(yaw);
    const float faceOriginOffset = 0.5f * (IRMath::abs(c - sn) + IRMath::abs(c + sn) + 1.0f);
    return (faceOriginOffset + 1.0f / static_cast<float>(effectiveSubdivisions)) * rayStepWorld;
}

// cursor-latch's own tolerance: ONE world unit, i.e. one voxel.
//
// This block's focus is a `castVoxelRay` SURFACE hit — the marched point where
// the ray first lands inside the winning voxel's unit cube — while the analytic
// oracle predicts that voxel's CENTER. `castVoxelRay` accepts a sample when
// `roundVec3HalfUp(sample - origin)` is the voxel's cell, so the hit is within
// half a voxel of the center on every axis and the L2 gap is bounded by the
// cube's half-diagonal, `sqrt(3)/2 ~= 0.87`. That bound is TIGHT here rather
// than pessimistic: the iso ray runs along (1,1,1), so it enters through the
// cell's near corner and the measured delta is exactly 0.87 (macOS/Metal,
// zoom 4). Rounding the bound up to a whole voxel keeps the assert off a
// knife-edge float comparison without blunting it — the regression this block
// exists to catch, a revert to the iso-depth-0 latch, lands ~8.5 world units
// off, so the gate still has ~8x of margin.
constexpr float kCursorLatchFocusToleranceWorld = 1.0f;

// `[pivot-focus-assert]` tolerance for a HOLD — a shot the latch must not
// re-acquire in, whose focus is the previous one carried by any pan. Exact up
// to the float error of re-deriving the point from the camera.
constexpr float kPivotFocusHoldToleranceWorld = 1e-3f;

// Iso coordinate of the main canvas center with no camera applied: a world
// point W sits under the crosshair when `P_yaw(W) + effectiveCameraIso` equals
// it.
vec2 pivotVerifyCanvasCenterIso() {
    const ivec2 canvasSize = ivec2(IRRender::getMainCanvasSizeTrixels());
    return vec2(canvasSize) * 0.5f - vec2(IRMath::trixelOriginOffsetX1(canvasSize));
}

// World offset from the probe center of the cell at grid index @p index —
// createVoxelPoolShapeSized's own layout (a C_VoxelSetNew centered about its
// position), for an odd or even grid alike.
vec3 pivotVerifyProbeCellOffset(const ShapeDebugState &state, ivec3 index) {
    return vec3(index) - vec3(pivotVerifyProbeGridSize(state)) * 0.5f + vec3(0.5f);
}

// True when the probe's carve keeps the voxel at grid index @p index —
// createVoxelPoolShapeSized's own predicate over the same grid, so the rendered
// geometry and every oracle below cannot drift.
bool pivotVerifyProbeCellCarved(const ShapeDebugState &state, ivec3 index) {
    const ivec3 size = pivotVerifyProbeGridSize(state);
    // Outside the carved grid there is no voxel to win, however the unbounded
    // SDF reads there.
    if (index.x < 0 || index.y < 0 || index.z < 0 || index.x >= size.x || index.y >= size.y ||
        index.z >= size.z) {
        return false;
    }
    const auto sdfType = static_cast<IRMath::SDF::ShapeType>(IRRender::ShapeType::CYLINDER);
    const vec4 sdfParams = IRMath::SDF::effectiveParams(sdfType, pivotVerifyProbeParams(state));
    return IRMath::SDF::evaluate(pivotVerifyProbeCellOffset(state, index), sdfType, sdfParams) <=
           IRMath::SDF::kSurfaceThreshold;
}

// cursor-latch's oracle: the center of the voxel `castVoxelRay` names under the
// cursor parked on the anchor's pixel — the first carved voxel on the yaw-0
// viewport-center ray `anchor + a*(1,1,1)`. That probe is spawned on the
// integer lattice with its axis on the ray, so the voxel centers on the ray are
// the integer a. Returns the anchor when no voxel on the ray is carved.
vec3 pivotVerifyAnalyticFocus(const ShapeDebugState &state) {
    const vec3 center = pivotVerifyProbeCenter(state);
    const vec3 gridOrigin = center - vec3(pivotVerifyProbeGridSize(state)) * 0.5f + vec3(0.5f);
    // The ray leaves the carved grid for good once its z clears the grid top;
    // z along the ray IS a, so that bound is the walk's end.
    const int lastStep = static_cast<int>(center.z) + pivotVerifyProbeGridSize(state).z;
    for (int step = 0; step <= lastStep; ++step) {
        const vec3 world = kPivotVerifyDefaultAnchor + vec3(static_cast<float>(step));
        if (pivotVerifyProbeCellCarved(state, IRMath::roundVec3HalfUp(world - gridOrigin))) {
            return world;
        }
    }
    return kPivotVerifyDefaultAnchor;
}

// World length of one yawed iso-depth unit along a crosshair ray:
// `isoPixelToPos3D`'s depth step is (1,1,1)/3, and a Z-yaw preserves its length.
constexpr float kPivotVerifyDepthUnitWorld = 0.57735027f;

// The first carved cell the ray through canvas iso @p iso meets in a frame
// drawn at @p yaw, or nothing when it meets none (a gesture from that frame
// holds). The ray is every world point that projects to that iso at that pose,
// `isoPixelToPos3DYawed(iso, depth, yaw)`; each carved cell is intersected with
// it exactly (slab test on its unit cube) and the nearest entry wins. A ray
// that only touches a cube's edge or corner does not enter it.
std::optional<PivotCrosshairHit>
pivotVerifyRayHit(const ShapeDebugState &state, float yaw, vec2 iso) {
    const vec3 rayOrigin = IRMath::isoPixelToPos3DYawed(iso, 0.0f, yaw);
    const vec3 rayStep = IRMath::isoPixelToPos3DYawed(iso, 1.0f, yaw) - rayOrigin;
    const vec3 center = pivotVerifyProbeCenter(state);
    const ivec3 size = pivotVerifyProbeGridSize(state);
    constexpr float kMinChordDepth = 1e-4f;
    std::optional<PivotCrosshairHit> hit;
    float nearestEntry = 0.0f;
    for (int z = 0; z < size.z; ++z) {
        for (int y = 0; y < size.y; ++y) {
            for (int x = 0; x < size.x; ++x) {
                const ivec3 index = ivec3(x, y, z);
                if (!pivotVerifyProbeCellCarved(state, index)) {
                    continue;
                }
                const vec3 cellCenter = center + pivotVerifyProbeCellOffset(state, index);
                float enter = -1e30f;
                float exit = 1e30f;
                for (int axis = 0; axis < 3; ++axis) {
                    const float lo = cellCenter[axis] - 0.5f - rayOrigin[axis];
                    const float hi = cellCenter[axis] + 0.5f - rayOrigin[axis];
                    if (IRMath::abs(rayStep[axis]) < 1e-7f) {
                        if (lo > 0.0f || hi < 0.0f) {
                            enter = 1e30f;
                        }
                        continue;
                    }
                    const float t0 = lo / rayStep[axis];
                    const float t1 = hi / rayStep[axis];
                    enter = IRMath::max(enter, IRMath::min(t0, t1));
                    exit = IRMath::min(exit, IRMath::max(t0, t1));
                }
                if (exit - enter <= kMinChordDepth || (hit.has_value() && enter >= nearestEntry)) {
                    continue;
                }
                nearestEntry = enter;
                hit = PivotCrosshairHit{cellCenter, rayOrigin + rayStep * enter};
            }
        }
    }
    return hit;
}

// What the rays through one pixel's footprint meet: the crosshair ray and its
// eight neighbours one game pixel away — 1/zoom iso units at the shot's zoom. A
// line tested against unit cubes has no pixel footprint, so the pixel the
// readback samples can show any cell one of these rays enters first.
PivotCrosshairFootprint
pivotVerifyCrosshairFootprint(const ShapeDebugState &state, float yaw, vec2 iso, float zoom) {
    PivotCrosshairFootprint footprint;
    footprint.center_ = pivotVerifyRayHit(state, yaw, iso);
    const float step = 1.0f / zoom;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            const std::optional<PivotCrosshairHit> hit =
                (dx == 0 && dy == 0)
                    ? footprint.center_
                    : pivotVerifyRayHit(
                          state,
                          yaw,
                          iso + vec2(static_cast<float>(dx), static_cast<float>(dy)) * step
                      );
            if (hit.has_value() != footprint.center_.has_value()) {
                footprint.grazes_ = true;
            }
            if (!hit.has_value()) {
                continue;
            }
            std::vector<vec3> &cells = footprint.cellCenters_;
            if (std::find(cells.begin(), cells.end(), hit->cellCenter_) == cells.end()) {
                cells.push_back(hit->cellCenter_);
            }
        }
    }
    return footprint;
}

// The point on the ray through canvas iso @p iso at @p yaw level with @p point in
// yawed depth.
vec3 pivotVerifyRayPointLevelWith(float yaw, vec2 iso, vec3 point) {
    const vec3 rayOrigin = IRMath::isoPixelToPos3DYawed(iso, 0.0f, yaw);
    const vec3 rayStep = IRMath::isoPixelToPos3DYawed(iso, 1.0f, yaw) - rayOrigin;
    return rayOrigin +
           rayStep * (IRMath::dot(point - rayOrigin, rayStep) / IRMath::dot(rayStep, rayStep));
}

void logPivotCompositeDepth(const ShapeDebugState &state, int shotIndex) {
    if (state.pivotVerifyBlock_ != PivotVerifyBlock::CENTER_AXIS) {
        return;
    }
    const IRRender::CompositeDepthSample sample =
        IRRender::readbackCompositeDepth(IRRender::getMainFramebufferCenterPixel());
    const IRRender::DecodedCompositeDepth decoded = IRRender::decodeCompositeDepth(sample.rawDist_);
    IR_LOG_INFO(
        "[pivot-composite-depth] block={} shot={} yaw={} subject={} valid={} tier={} "
        "raw_iso={} eff_sub={}",
        pivotVerifyBlockName(state.pivotVerifyBlock_),
        shotIndex,
        IRPrefab::Camera::getYaw(),
        state.pivotVerifySdf_ ? "sdf" : "voxel",
        sample.valid_ ? 1 : 0,
        decoded.tier_,
        decoded.iso_,
        IRRender::getVoxelRenderEffectiveSubdivisions()
    );
}

constexpr float kZoomCalibrationNearEdgeIsoX = 4.0f;
constexpr float kZoomCalibrationFarEdgeIsoX = 14.0f;

} // namespace

vec4 pivotVerifyProbeParams(const ShapeDebugState &state) {
    return state.pivotVerifyBlock_ == PivotVerifyBlock::BACKGROUND_CENTER
               ? kPivotVerifyBackgroundProbeParams
               : kPivotVerifyProbeParams;
}

ivec3 pivotVerifyProbeGridSize(const ShapeDebugState &state) {
    if (state.pivotVerifyBlock_ == PivotVerifyBlock::CENTER_AXIS) {
        return kPivotVerifyAxisProbeGridSize;
    }
    const ivec3 halfExtent = state.pivotVerifyBlock_ == PivotVerifyBlock::BACKGROUND_CENTER
                                 ? kPivotVerifyBackgroundProbeHalfExtent
                                 : kPivotVerifyProbeHalfExtent;
    return 2 * halfExtent + ivec3(1);
}

vec2 pivotVerifyDefaultPan() {
    return pivotVerifyCanvasCenterIso() - IRMath::pos3DtoPos2DIso(kPivotVerifyDefaultAnchor);
}

float pivotVerifyBaseYaw(const ShapeDebugState &state) {
    return state.initialYawSet_ ? state.initialYaw_ : 0.0f;
}

vec3 pivotVerifyProbeCenter(const ShapeDebugState &state) {
    if (state.pivotVerifyBlock_ == PivotVerifyBlock::CENTER_COLUMN) {
        // On the pinned vertical column (anchor xy), shifted to z > 0.
        return vec3(kPivotVerifyDefaultAnchor.x, kPivotVerifyDefaultAnchor.y, kPivotVerifyProbeZ);
    }
    if (state.pivotVerifyBlock_ == PivotVerifyBlock::CENTER_DEPTH) {
        // On the viewport-center iso RAY at z = kPivotVerifyProbeZ: same screen
        // position as the anchor, off the pinned column by (z, z) in xy.
        return kPivotVerifyDefaultAnchor + vec3(kPivotVerifyProbeZ);
    }
    if (state.pivotVerifyBlock_ == PivotVerifyBlock::ACQUIRE_CONTINUITY) {
        // center-depth's probe, on the viewport-center ray of the BASE yaw —
        // the ray through the anchor along R_z(+yaw)·(1,1,1) — snapped to the
        // lattice. `isoPixelToPos3DYawed(0, 3z, yaw)` is exactly
        // z·R_z(+yaw)·(1,1,1).
        const vec3 alongRay = IRMath::isoPixelToPos3DYawed(
            vec2(0.0f),
            3.0f * kPivotVerifyProbeZ,
            pivotVerifyBaseYaw(state)
        );
        return kPivotVerifyDefaultAnchor + vec3(IRMath::roundVec3HalfUp(alongRay));
    }
    if (state.pivotVerifyBlock_ == PivotVerifyBlock::BACKGROUND_CENTER) {
        // On the pinned column, lifted clear of the viewport-center ray so the
        // center pixel reads background (see kPivotVerifyBackgroundProbeZ).
        return vec3(
            kPivotVerifyDefaultAnchor.x,
            kPivotVerifyDefaultAnchor.y,
            kPivotVerifyBackgroundProbeZ
        );
    }
    // Offsetting either axis probe's center by the grid's z half-extent is what
    // puts the near cap — not the mid-height — at the step.
    const float axisProbeZ =
        kPivotVerifyAxisProbeStep + static_cast<float>(kPivotVerifyProbeHalfExtent.z);
    if (state.pivotVerifyBlock_ == PivotVerifyBlock::CENTER_AXIS) {
        // Axis through the point where the yaw-0 viewport-center ray ENTERS the
        // near cap — the visible surface the default pivot acquires — so every
        // rotation about it maps the column onto itself. The ray runs along
        // (1,1,1) from the anchor and meets the cap's face plane, half a voxel
        // in front of the cap cells, at xy half a voxel short of the step: a
        // half-integer axis, hence the even grid.
        const float entryStep = kPivotVerifyAxisProbeStep - 0.5f;
        return vec3(
            kPivotVerifyDefaultAnchor.x + entryStep,
            kPivotVerifyDefaultAnchor.y + entryStep,
            axisProbeZ
        );
    }
    if (state.pivotVerifyBlock_ == PivotVerifyBlock::CURSOR_LATCH) {
        // Axis ON the viewport-center ray, through the center of the near-cap
        // voxel the ray enters: castVoxelRay names that voxel, and its center
        // is the probe's own axis point.
        return vec3(
            kPivotVerifyDefaultAnchor.x + kPivotVerifyAxisProbeStep,
            kPivotVerifyDefaultAnchor.y + kPivotVerifyAxisProbeStep,
            axisProbeZ
        );
    }
    // focus-ctr / focus-off pin the same off-origin z>0 center the
    // --pivot-focus-demo pillar uses.
    return kPivotPillarCenter;
}

bool pivotVerifyIsDefaultBlock(const ShapeDebugState &state) {
    return state.pivotVerifyBlock_ == PivotVerifyBlock::CENTER_COLUMN ||
           state.pivotVerifyBlock_ == PivotVerifyBlock::CENTER_DEPTH ||
           state.pivotVerifyBlock_ == PivotVerifyBlock::BACKGROUND_CENTER ||
           state.pivotVerifyBlock_ == PivotVerifyBlock::CENTER_AXIS ||
           state.pivotVerifyBlock_ == PivotVerifyBlock::ACQUIRE_CONTINUITY;
}

void trackPivotFocusFrame(ShapeDebugState &state) {
    if (!pivotVerifyIsDefaultBlock(state)) {
        return;
    }
    PivotGestureOracle &oracle = state.pivotGestureOracle_;
    const vec3 focus = IRRender::getDefaultRotationPivotFocus();
    const vec2 cameraIso = IRRender::getCameraPosition2DIso();
    const vec2 zoom = IRRender::getCameraZoom();
    if (oracle.hasFrame_ && cameraIso == oracle.frameCameraIso_ && zoom == oracle.frameZoom_ &&
        focus != oracle.frameFocus_) {
        ++oracle.latchMoves_;
    }
    if (!oracle.hasFrame_) {
        oracle.startYaw_ = IRPrefab::Camera::getYaw();
    }
    oracle.hasFrame_ = true;
    oracle.frameFocus_ = focus;
    oracle.frameCameraIso_ = cameraIso;
    oracle.frameZoom_ = zoom;
}

void logPivotFocusAssert(ShapeDebugState &state, int shotIndex) {
    const bool cursorLatch = state.pivotVerifyBlock_ == PivotVerifyBlock::CURSOR_LATCH;
    if (!pivotVerifyIsDefaultBlock(state) && !cursorLatch) {
        return;
    }
    logPivotCompositeDepth(state, shotIndex);
    // `view_held` reports whether the camera pan/zoom still matches the first
    // capture's — a precondition for the sweep blocks, whose shot tables hold
    // the view fixed; acquire-continuity pans by design.
    const vec2 cameraIso = IRRender::getCameraPosition2DIso();
    const vec2 zoom = IRRender::getCameraZoom();
    if (!state.hasPivotFocusAssertView_) {
        state.pivotFocusAssertCameraIso_ = cameraIso;
        state.pivotFocusAssertZoom_ = zoom;
        state.hasPivotFocusAssertView_ = true;
    }
    const bool viewHeld =
        cameraIso == state.pivotFocusAssertCameraIso_ && zoom == state.pivotFocusAssertZoom_;
    const float yaw = IRPrefab::Camera::getYaw();

    if (cursorLatch) {
        // The cursor latch is resolved once and held for the sweep, so it is
        // asserted against the yaw-0 analytic focus on every shot.
        const vec3 analytic = pivotVerifyAnalyticFocus(state);
        const float worldDelta = IRMath::length(state.cursorLatchFocus_ - analytic);
        IR_LOG_INFO(
            "[pivot-focus-assert] block={} shot={} yaw={} gesture=0 latch_moves=0 "
            "derived=({},{},{}) target=({},{},{}) world_delta={} tolerance={} view_held={} "
            "result={}",
            pivotVerifyBlockName(state.pivotVerifyBlock_),
            shotIndex,
            yaw,
            state.cursorLatchFocus_.x,
            state.cursorLatchFocus_.y,
            state.cursorLatchFocus_.z,
            analytic.x,
            analytic.y,
            analytic.z,
            worldDelta,
            kCursorLatchFocusToleranceWorld,
            viewHeld ? 1 : 0,
            worldDelta <= kCursorLatchFocusToleranceWorld ? "PASS" : "FAIL"
        );
        return;
    }

    // Each shot is a one-frame pose snap, so a shot whose yaw differs from the
    // previous capture's is one rotation gesture, acquired from the previous
    // shot's settled frame. The expected focus is:
    //   - gesture over a surface from a cardinal frame — where that frame's
    //     crosshair ray enters the surface, within one micro-face (half the
    //     store lattice on the SDF probe);
    //   - gesture over a surface from a per-axis frame — the crosshair-ray point
    //     level with the center of a cell some ray of the pixel's footprint
    //     enters first, within the derived bound of at least one such cell;
    //   - gesture over background, or no gesture — the previous focus carried by
    //     the pan, exactly (the latch holds);
    //   - shot 0 — the never-acquired depth-0 point under the viewport center.
    // And the latch may move at most once in a gesture shot, never otherwise.
    // Reported, not graded (result=SKIP): a gesture whose source footprint
    // grazes the probe (skip=grazing), and a per-axis gesture on the SDF probe
    // (skip=sdf-per-axis) — the per-axis bound is derived from the voxel
    // store's face origins, which an SDF fragment does not have.
    PivotGestureOracle &oracle = state.pivotGestureOracle_;
    const vec3 derived = IRRender::getDefaultRotationPivotFocus();
    // The latch's own gesture test: a yaw change above its settle delta.
    const float previousYaw = oracle.hasPrevious_ ? oracle.yaw_ : oracle.startYaw_;
    const bool gesture =
        IRMath::abs(yaw - previousYaw) > IRRender::DefaultPivotLatch::kYawSettleDelta;
    vec3 target = IRMath::isoPixelToPos3D(pivotVerifyCanvasCenterIso() - cameraIso, 0.0f);
    vec3 targetCell = target;
    float tolerance = kPivotFocusHoldToleranceWorld;
    const char *source = "none";
    const char *skip = nullptr;
    int footprintCells = 0;
    bool neighbourCell = false;
    const bool targetKnown = oracle.hasPrevious_ || !gesture;
    const PivotCrosshairFootprint &footprint = oracle.sourceFootprint_;
    if (oracle.hasPrevious_) {
        if (gesture && footprint.center_.has_value()) {
            const PivotCrosshairHit &hit = *footprint.center_;
            tolerance = oracle.sourceTolerance_;
            source = oracle.sourceCardinal_ ? "cardinal" : "per-axis";
            if (oracle.sourceCardinal_) {
                target = hit.entry_;
                targetCell = hit.cellCenter_;
            } else {
                // The crosshair ray's own cell, else the nearest of the
                // footprint's cells — each on the crosshair ray the latch
                // recovers along — so neighbour_cell=1 marks a reading that
                // passes only on a cell a neighbouring ray enters.
                footprintCells = static_cast<int>(footprint.cellCenters_.size());
                targetCell = hit.cellCenter_;
                target = pivotVerifyRayPointLevelWith(oracle.yaw_, oracle.sourceIso_, targetCell);
                if (IRMath::length(derived - target) > tolerance) {
                    float nearest = IRMath::length(derived - target);
                    for (const vec3 &cell : footprint.cellCenters_) {
                        const vec3 level =
                            pivotVerifyRayPointLevelWith(oracle.yaw_, oracle.sourceIso_, cell);
                        const float delta = IRMath::length(derived - level);
                        if (delta < nearest) {
                            nearest = delta;
                            target = level;
                            targetCell = cell;
                        }
                    }
                }
                neighbourCell = targetCell != hit.cellCenter_;
                if (state.pivotVerifySdf_) {
                    skip = "sdf-per-axis";
                }
            }
        } else {
            target = oracle.derived_ + IRMath::isoPixelToPos3D(oracle.cameraIso_ - cameraIso, 0.0f);
            targetCell = target;
        }
        if (gesture && footprint.grazes_) {
            skip = "grazing";
        }
    }
    const bool graded = skip == nullptr;
    const float worldDelta = IRMath::length(derived - target);
    const bool movesOk = oracle.latchMoves_ <= (gesture ? 1 : 0);
    const bool pass = targetKnown && worldDelta <= tolerance && movesOk;
    IR_LOG_INFO(
        "[pivot-focus-assert] block={} shot={} yaw={} gesture={} latch_moves={} "
        "derived=({},{},{}) target=({},{},{}) source={} cell=({},{},{}) footprint_cells={} "
        "neighbour_cell={} skip={} world_delta={} tolerance={} view_held={} result={}",
        pivotVerifyBlockName(state.pivotVerifyBlock_),
        shotIndex,
        yaw,
        gesture ? 1 : 0,
        oracle.latchMoves_,
        derived.x,
        derived.y,
        derived.z,
        target.x,
        target.y,
        target.z,
        source,
        targetCell.x,
        targetCell.y,
        targetCell.z,
        footprintCells,
        neighbourCell ? 1 : 0,
        graded ? "none" : skip,
        worldDelta,
        tolerance,
        viewHeld ? 1 : 0,
        !graded ? "SKIP" : (pass ? "PASS" : "FAIL")
    );

    // This frame is the source of the next shot's gesture, if it is one.
    const vec2 crosshairIso = pivotVerifyCanvasCenterIso() - IRRender::getEffectiveCameraIso();
    const int effectiveSubdivisions = IRRender::getVoxelRenderEffectiveSubdivisions();
    const float rayStepWorld = kPivotVerifyDepthUnitWorld;
    oracle.hasPrevious_ = true;
    oracle.yaw_ = yaw;
    oracle.cameraIso_ = cameraIso;
    oracle.derived_ = derived;
    oracle.sourceIso_ = crosshairIso;
    oracle.sourceFootprint_ = pivotVerifyCrosshairFootprint(state, yaw, crosshairIso, zoom.x);
    oracle.sourceCardinal_ = IRPrefab::Camera::computeYawSplit(yaw).second == 0.0f;
    if (oracle.sourceCardinal_) {
        oracle.sourceTolerance_ = pivotVerifyCardinalTolerance(effectiveSubdivisions, rayStepWorld);
    } else {
        oracle.sourceTolerance_ = pivotVerifyPerAxisBound(yaw, effectiveSubdivisions, rayStepWorld);
    }
    oracle.latchMoves_ = 0;
}

void logCullValidateState(const ShapeDebugState &state, int shotIndex) {
    const auto &cull = IRRender::getCullViewport();
    const vec2 liveCameraIso = IRRender::getEffectiveCameraIso();
    const vec2 liveZoom = IRRender::getCameraZoom();
    const bool labelKnown =
        shotIndex >= 0 && shotIndex < static_cast<int>(state.cullValidateShotLabels_.size());
    IR_LOG_INFO(
        "[cull-validate] DOMAIN-STATE shot={} index={} frozen={} cull_frozen={} "
        "cull_cam={:.4f},{:.4f} cull_zoom={:.4f},{:.4f} cull_canvas={},{} "
        "cam={:.4f},{:.4f} zoom={:.4f},{:.4f}",
        labelKnown ? state.cullValidateShotLabels_[shotIndex].data() : "unlabeled",
        shotIndex,
        IRRender::isCullingFrozen() ? 1 : 0,
        cull.frozen_ ? 1 : 0,
        cull.cameraIso_.x,
        cull.cameraIso_.y,
        cull.zoom_.x,
        cull.zoom_.y,
        cull.canvasSize_.x,
        cull.canvasSize_.y,
        liveCameraIso.x,
        liveCameraIso.y,
        liveZoom.x,
        liveZoom.y
    );
}

void logZoomCalibrationState(int shotIndex) {
    const vec2 cameraIso = IRRender::getEffectiveCameraIso();
    const vec2 zoom = IRRender::getCameraZoom();
    const ivec2 scale = IRRender::getOutputScaleFactor();
    const int density = IRMath::max(IRRender::getVoxelRenderEffectiveSubdivisions(), 1);
    const IRMath::CameraRasterPhase *frame = IRPrefab::Camera::zoomFrame(cameraIso, zoom);
    const IREntity::EntityId mainCanvas = IRRender::getCanvas("main");
    const auto behaviorOpt =
        IREntity::getComponentOptional<IRComponents::C_TrixelCanvasRenderBehavior>(mainCanvas);
    const IRComponents::C_TrixelCanvasRenderBehavior behavior =
        behaviorOpt.has_value() ? **behaviorOpt : IRComponents::C_TrixelCanvasRenderBehavior{};
    const vec2 gather = IRSystem::System<IRSystem::TRIXEL_TO_FRAMEBUFFER>::canvasGatherTranslation(
        frame,
        behavior,
        cameraIso,
        zoom / static_cast<float>(density),
        density
    );
    const ivec2 residual = IRPrefab::Camera::screenResidual(cameraIso, zoom, scale);
    const ivec2 backing =
        IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(mainCanvas).size_;
    const double texelPx = 2.0 * static_cast<double>(zoom.x) / density;
    const double rasterTexels =
        static_cast<double>(IRMath::floor(cameraIso.x * static_cast<float>(density)));
    // The canvas store's iso frame sits one texel up-left of the raw canvas
    // index (the same `+ (1, 1)` as `IRRender::mouseCanvasTexelWorld()`).
    const double originTexel = static_cast<double>(IRMath::trixelOriginOffsetZ1(backing).x) + 1.0;
    const auto edgeFramebufferPx = [&](float edgeIsoX) {
        const double texel = originTexel + rasterTexels + static_cast<double>(edgeIsoX) * density;
        return static_cast<double>(gather.x) + (texel - 0.5 * backing.x) * texelPx;
    };
    IR_LOG_INFO(
        "[zoom-calibration] index={} continuous={} zoom={:.6f} density={} "
        "cam={:.6f},{:.6f} scale={} phase={:.9f},{:.9f} gather={:.9f},{:.9f} residual={},{} "
        "edge_fb={:.9f},{:.9f}",
        shotIndex,
        IRPrefab::Camera::isZoomContinuous() ? 1 : 0,
        zoom.x,
        density,
        cameraIso.x,
        cameraIso.y,
        scale.x,
        frame != nullptr ? frame->phase_.x : 0.0,
        frame != nullptr ? frame->phase_.y : 0.0,
        gather.x,
        gather.y,
        residual.x,
        residual.y,
        edgeFramebufferPx(kZoomCalibrationNearEdgeIsoX),
        edgeFramebufferPx(kZoomCalibrationFarEdgeIsoX)
    );
}

} // namespace IRShapeDebug
