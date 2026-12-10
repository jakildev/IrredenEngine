/*
 * Project: Irreden Engine
 * File: c_voxel_to_trixel_stage_1_body.glsl
 * Author: Evin Killian jakildev@gmail.com
 * Created Date: October 2023
 * -----
 * Modified By: <your_name> <Month> <YYYY>
 */

// Shared stage-1 compute body: an include fragment, not a standalone shader. Six wrappers
// compile it:
//   c_voxel_to_trixel_stage_1.glsl        → FEEDER 0, ELECTION 0 = visible dispatch
//   c_voxel_to_trixel_stage_1_feeder.glsl → FEEDER 1, ELECTION 0 = shadow-feeder dispatch
//   c_voxel_to_trixel_stage_1_winner_resolve.glsl
//                                         → FEEDER 0, ELECTION 1 = cardinal
//     winner-election dispatch
//   c_voxel_to_trixel_stage_1_per_axis.glsl
//                                         → PER_AXIS 1, ELECTION 0 = per-axis store
//   c_voxel_to_trixel_stage_1_per_axis_winner_resolve.glsl
//                                         → PER_AXIS 1, ELECTION 1 = per-axis
//     winner election
//   c_voxel_to_trixel_stage_1_overflow_append.glsl
//                                         → PER_AXIS 1, ELECTION 0, OVERFLOW_APPEND 1 =
//     per-axis overflow append
// Each wrapper defines IR_FEEDER_PASS, IR_STORE_WINNER_ELECTION and IR_VOXEL_FOG_GRID_BINDING,
// then includes, in this order: ir_iso_common.glsl, ir_constants.glsl, ir_voxel_dispatch.glsl,
// ir_voxel_face_select.glsl, this body. The per-axis wrappers also define IR_PER_AXIS_PASS;
// the append wrapper defines IR_OVERFLOW_APPEND and includes ir_per_axis_face_footprint.glsl
// and ir_per_axis_occlusion.glsl ahead of the body.
// The body carries no `#include` of its own because its
// prerequisite chain is macro-parameterized (ir_voxel_face_select.glsl reads
// IR_VOXEL_FOG_GRID_BINDING; this body reads IR_FEEDER_PASS / IR_STORE_WINNER_ELECTION /
// IR_PER_AXIS_PASS), and a self-include could resolve a macro-consuming file above the
// wrapper's `#define`.
// Variant-only code sits under `#if IR_FEEDER_PASS` / `#if IR_STORE_WINNER_ELECTION` /
// `#if IR_PER_AXIS_PASS` / `#if IR_OVERFLOW_APPEND` so each kernel compiles with the other
// variants' branches textually absent: a runtime uniform branch would be predicated on every
// invocation of the hottest kernel. Which pass a per-axis kernel runs is its program, never a
// uniform; `perAxisRoute` only names the axis there, and the general kernels never read it.

#ifndef IR_OVERFLOW_APPEND
#define IR_OVERFLOW_APPEND 0
#endif
#ifndef IR_PER_AXIS_PASS
#define IR_PER_AXIS_PASS 0
#endif

#if IR_PER_AXIS_PASS
// local_size_x MUST equal kPerAxisEntriesPerGroup (ir_voxel_dispatch.glsl): one invocation per
// per-axis list entry.
#ifndef IR_METAL_CONTEXT
layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;
#endif
#else
// local_size_z MUST equal kStageMicroSlicesPerGroup (ir_constants.glsl). It stays a literal
// because a compute-shader layout qualifier needs a literal on every GL driver; the shared
// constant drives the micro-slice math and guard.
#ifndef IR_METAL_CONTEXT
layout(local_size_x = 2, local_size_y = 3, local_size_z = 8) in;
#endif
#endif

// Coordinate chain: World 3D -> Iso 2D -> Canvas pixel
//   canvasPixel = trixelCanvasOffsetZ1 + floor(cameraIso) + pos3DtoPos2DIso(world)
// frameCanvasOffset holds floor(cameraIso) from the CPU side.
// Canvas Y increases upward; the trixel-to-framebuffer pass flips V.
#ifndef IR_METAL_CONTEXT
layout(std140, binding = 7) uniform FrameDataVoxelToTrixel {
    uniform vec2 frameCanvasOffset;         // floor(cameraIso)
    uniform ivec2 trixelCanvasOffsetZ1;     // canvas origin for Z-face voxels
    uniform ivec2 voxelRenderOptions;
    uniform ivec2 voxelDispatchGrid;
    uniform int voxelCount;
    // Smooth-camera-Z-yaw per-axis axis (mirrors
    // FrameDataVoxelToCanvas::perAxisRoute_): 1/2/3 = the X/Y/Z per-axis canvas
    // the IR_PER_AXIS_PASS kernels walk. The general kernels never read it.
    uniform int perAxisRoute;
    uniform ivec2 canvasSizePixels;         // trixel canvas dimensions
    uniform ivec2 cullIsoMin;               // iso-space cull viewport (matches CPU chunk mask)
    uniform ivec2 cullIsoMax;
    uniform float visualYaw;                // continuous Z-yaw (radians)
    uniform float rasterYaw;                // cardinal-snap multiple of pi/2 nearest visualYaw
    // visualYaw - rasterYaw, in [-pi/4, pi/4]. faceDeform[] absorbs it during
    // the trixel emit.
    uniform float residualYaw;
    // 1.0 for a detached entity canvas, 0.0 for the world canvas. Gates
    // emitDeformedFace max super-sample level (world: 2, detached: 6).
    uniform float isDetachedCanvas;
    // Per-slot deformation matrix packed column-major into vec4: .xy = col0,
    // .zw = col1 of IRMath::faceDeformationMatrix(axis(visibleFaceIds[slot]),
    // residualYaw). **Indexed by visible-triplet SLOT (0/1/2)**, not by axis —
    // at non-zero cardinal the WORLD face whose matrix lives at slot s
    // changes per `visibleFaceIds[s]`. Identity at residualYaw==0.
    uniform vec4 faceDeform[3];
    // Per-slot world FaceId (0..5 = X_NEG/X_POS/Y_NEG/Y_POS/Z_NEG/Z_POS) —
    // the three camera-visible faces resolved by
    // `IRMath::visibleFaceTripletCardinal` on the CPU. Slot 0/1/2 map to the
    // workgroup-local face slot returned by `localIDToFace_2x3`; `.w` != 0
    // marks a re-voxelize detached canvas. At cardinal 0 the default
    // {0, 2, 4} = {X_NEG, Y_NEG, Z_NEG}.
    uniform ivec4 visibleFaceIds;
    // Model-frame iso depth axis `R⁻¹·(1,1,1)` for the per-voxel occlusion
    // metric. (1,1,1) for the world canvas / identity entity, so
    // isoDepthAlongAxis collapses to pos3DtoDistance; a rotated DETACHED
    // canvas uploads `IRMath::isoDepthAxisModel(rotation)`. `.w` is std140
    // padding. std140 offset 144.
    uniform vec4 voxelDepthAxis;
    // World-receive offset for a world-placed detached re-voxelize solid.
    // `.xyz` = the entity's world cell origin (`roundVec3HalfUp(translation)`,
    // the SAME offset c_lighting_to_trixel adds to world-sample shadow + light);
    // `.w` = 1.0 when world-placed, else 0.0. The detached re-voxelize canvas
    // rasters its pool in the pool-centered MODEL frame, so the fog cut-face +
    // own-column tests recover each voxel's WORLD column as
    // `roundHalfUp(voxelPosition.xy) + roundHalfUp(.xy)`
    // and decide "hidden" against the shared world fog grid. std140 offset 160,
    // matching FrameDataVoxelToCanvas; the all-zero value leaves the world /
    // per-axis / screen-locked canvases unaffected.
    uniform vec4 detachedWorldReceive;
    // Un-widened iso cull viewport for the depth-only shadow-feeder path.
    // Read by stage 2 only; declared here so the reserved lane lands at the same
    // std140 offset (192) as FrameDataVoxelToCanvas::resolveMode_.
    uniform ivec4 visibleIsoBounds;
    // Reserved; no shader reads it. Which per-axis pass a dispatch runs is its
    // compiled variant. Kept so every binding-7 shader shares one std140 layout.
    uniform int resolveMode;
    // Per-voxel Hi-Z occlusion-cull gate, read by the compact only — declared
    // here so the feeder lanes land at their real std140 offsets (200/204)
    // behind FrameDataVoxelToCanvas::occlusionCullMipCount_ at 196.
    uniform int occlusionCullMipCount;
    // Shadow-feeder dispatch partition. Which pass this kernel is (visible vs
    // feeder) is the compile-time `IR_FEEDER_PASS`, not a uniform. The feeder
    // variant reads from the TAIL of the compacted buffer at
    // feederPassTailBase-1-compactedIdx and rasters a STRIDED micro-grid capped
    // to feederSubCap per face edge (feederSubCap² cells vs effSub²); the
    // visible variant never touches these two fields. Feeders are off-screen
    // shadow casters — their coarser trixel depth feeds only the sun-shadow
    // bake, never an on-screen pixel. feederSubCap == effSub rasters feeders at
    // full visible density. Both lanes stay in the std140 block (offsets
    // 200/204) so every binding-7 shader shares one layout.
    uniform int feederSubCap;
    uniform int feederPassTailBase;
    // Overflow scratch layout: region base offsets (in uints) into the unified
    // binding-28 scratch + the entry cap. .x is non-zero while this frame's
    // occluder pyramid is bound for the append, .y = ctrl block (draw args +
    // counters), .z = overflow entries, .w = entry cap. Region 0 holds winner
    // ids. std140 offset 208 mirrors
    // FrameDataVoxelToCanvas::overflowScratchLayout_. Read by the append.
    uniform ivec4 overflowScratchLayout;
    uniform ivec4 overflowSortStep;
    uniform vec4 detachedViewToWorld;
    // Frame the per-axis store is keyed in: .xy = store cell of the frame's iso
    // origin, .z = cardinal index of the view the key positions are rotated
    // into. FrameDataVoxelToCanvas::perAxisStoreFrame_ (offset 256).
    uniform ivec4 perAxisStoreFrame;
    // .x non-zero while the bound fog window has a ceiling-enabled source
    // live; face selection's one-uniform ceiling gate.
    // FrameDataVoxelToCanvas::fogCeilingEnabled_ (offset 272).
    uniform ivec4 fogCeilingEnabled;
    uniform vec4 cameraViewRotation;
};
#endif

#ifndef IR_METAL_CONTEXT
layout(std430, binding = 5) readonly buffer PositionBuffer {
    vec4 positions[];
};
#endif

// 12 B per voxel — must match C_Voxel layout in
// engine/prefabs/irreden/voxel/components/component_voxel.hpp.
#ifndef IR_METAL_CONTEXT
struct Voxel {
    uint colorPacked;
    uint materialFlagBone;
    uint reserved;
};
#endif

#ifndef IR_METAL_CONTEXT
layout(std430, binding = 6) readonly buffer ColorBuffer {
    Voxel voxels[];
};
#endif

// Face-occlusion bit indices live at `2 + faceId` in `materialFlagBone`'s
// byte 5, mirroring `IRComponents::VoxelFlags::kFaceOccluded*` in
// engine/prefabs/irreden/voxel/components/component_voxel.hpp. The
// exposed-face test (visible-triplet × exposed-mask) is centralized in
// `faceIsExposed(flagsByte, faceId)` from ir_iso_common.glsl.

#ifndef IR_METAL_CONTEXT
layout(std430, binding = 25) readonly buffer CompactedIndices {
    uint compactedVoxelIndices[];
};
#endif

#ifndef IR_METAL_CONTEXT
layout(std430, binding = 26) readonly buffer IndirectDispatchParams {
    uint numGroupsX;
    uint numGroupsY;
    uint numGroupsZ;
    uint visibleCount;
};
#endif

#ifndef IR_METAL_CONTEXT
layout(r32i, binding = 1) uniform iimage2D triangleCanvasDistances;
#endif

// Per-cell deterministic-winner scratch: the winner-resolve dispatches
// atomicMin the depth-winning faces' run-stable voxel pool indices here (reset
// to 0xFFFFFFFF by the CPU), and stage 2's winner-guarded tap writes
// color/entity-id only for the winning index. A buffer (not a texture image)
// because Metal has no second image-atomic slot; it transiently reuses
// kBufferIndex_PerAxisResolveScratch. Only the IR_STORE_WINNER_ELECTION
// variants write winner ids (and the append writes the regions past them); the
// store, visible and feeder kernels leave them untouched.
#ifndef IR_METAL_CONTEXT
layout(std430, binding = 28) buffer PerAxisWinnerScratch {
    uint perAxisWinnerIds[];
};
#endif

// The fog grid, the observer block (including visionCircleHeights, which only
// this body's detached-canvas and per-axis Z-cost drops read — a named uniform
// block admits one declaration), fogColumnReveal/Nearest and the shared
// face-selection / per-axis store-key math come from ir_voxel_face_select.glsl.
// The fog grid takes image slot 0 via IR_VOXEL_FOG_GRID_BINDING; the distance
// image is slot 1.

void writeDistanceTap(const ivec2 canvasPixel, const int voxelDistance) {
    if (!isInsideCanvas(canvasPixel, imageSize(triangleCanvasDistances))) return;
    imageAtomicMin(triangleCanvasDistances, canvasPixel, voxelDistance);
}

// Winner-resolve tap (IR_STORE_WINNER_ELECTION): among the faces whose encoded
// distance equals the settled atomicMin winner at this cell, elect the
// smallest run-stable voxel pool index. A per-axis list entry emits exactly
// one face (its axis's visible slot), so voxelIndex is unique per
// per-axis tap and the election is a total order — stage 2's matching guard
// then admits exactly one writer, making the color/entity-id planes
// order-independent like the distance plane's atomicMin.
// The cardinal election variant (IR_STORE_WINNER_ELECTION 1) reuses this
// tap at every cardinal-branch distance-tap site: a voxel can tap a cell more
// than once there (a slot's 2x3 block, the re-voxelize dilation, the dual
// emit), but all same-voxel taps that match one settled key carry identical
// color/entity-id values, so stage 2's guarded writes stay order-independent.
void resolveWinnerTap(const ivec2 canvasPixel, const int voxelDistance, const uint voxelIndex) {
    const ivec2 canvasSize = imageSize(triangleCanvasDistances);
    if (!isInsideCanvas(canvasPixel, canvasSize)) return;
    if (imageLoad(triangleCanvasDistances, canvasPixel).x != voxelDistance) return;
    const uint cell = uint(canvasPixel.y) * uint(canvasSize.x) + uint(canvasPixel.x);
    atomicMin(perAxisWinnerIds[cell], voxelIndex);
}

#if IR_PER_AXIS_PASS
void countPerAxisStoreDrop() {
    atomicAdd(perAxisWinnerIds[uint(overflowScratchLayout.y) + 8u], 1u);
}

void writePerAxisDistanceTap(
    const ivec2 canvasPixel, const int voxelDistance, const bool visible
) {
    if (!isInsideCanvas(canvasPixel, imageSize(triangleCanvasDistances))) {
        if (visible) countPerAxisStoreDrop();
        return;
    }
    imageAtomicMin(triangleCanvasDistances, canvasPixel, voxelDistance);
}

bool perAxisStoreDropIsVisible(const vec3 voxelPosition) {
    const ivec3 voxelCell = roundHalfUp(voxelPosition);
    const ivec2 isoPos = spatialViewEnabled(cameraViewRotation)
                             ? roundHalfUp(spatialViewIso(
                                   vec3(voxelCell) - kVoxelRasterCellAnchor,
                                   cameraViewRotation
                               ))
                             : roundHalfUp(pos3DtoPos2DIsoYawedCellAnchor(
                                   vec3(voxelCell), visualYaw
                               ));
    return all(greaterThanEqual(isoPos, visibleIsoBounds.xy)) &&
           all(lessThanEqual(isoPos, visibleIsoBounds.zw));
}
#endif

#if IR_OVERFLOW_APPEND
// Overflow append. An exposed face that loses its cardinal store cell is
// retained for finite-quad rasterization and the framebuffer depth test,
// unless the occluder prepass proves no sample of its footprint can pass that
// test. Entries carry the exact (cardinal cell, encoded distance) pair the
// store would have written plus the raw colorPacked, so the scatter's overflow
// branch reuses the per-cell recovery bit-for-bit.
//
// Control-block words past the draw arguments: 5 = entries dropped at the cap,
// 6 = faces rejected with no sample in their footprint, 7 = faces rejected
// behind the occluder prepass. A rejected face is never counted as dropped.
void overflowAppendTap(
    const ivec2 perAxisBase, const ivec3 facePos, const int voxelDistance, const uint colorPacked,
    const bool isCutFace, const uint voxelIndex, const bool visible
) {
    const ivec2 cardPix = perAxisBase + pos3DtoPos2DIso(facePos);
    // Off-canvas cardinal key never stored (writeDistanceTap dropped it) and is
    // outside the worst-case-sized render domain — mirror the silent drop.
    if (!isInsideCanvas(cardPix, imageSize(triangleCanvasDistances))) {
        if (visible) countPerAxisStoreDrop();
        return;
    }
    if (imageLoad(triangleCanvasDistances, cardPix).x == voxelDistance) {
        return; // this face IS (or ties) the settled winner — the cell path draws it
    }
    const uint ctrlBase = uint(overflowScratchLayout.y);
    if (overflowScratchLayout.x != 0) {
        // The whole footprint is tested: a face-origin sample cannot prove
        // occlusion of the finite quad.
        const PerAxisScatterView view = perAxisScatterView(canvasSizePixels);
        const int occlusion = perAxisFaceOcclusion(
            perAxisFaceFootprint(cardPix, voxelDistance, view), ivec2(view.framebufferSize)
        );
        if (occlusion != kFaceMayOwnPixel) {
            atomicAdd(perAxisWinnerIds[ctrlBase + (occlusion == kFaceUnsampled ? 6u : 7u)], 1u);
            return;
        }
    }
    const uint idx = atomicAdd(perAxisWinnerIds[ctrlBase + 1u], 1u);
    if (idx >= uint(overflowScratchLayout.w)) {
        // Cap hit: pair the add back off so instanceCount settles at exactly
        // min(appends, cap), and count the drop for the CPU one-shot warn
        // (never silent). No reader sees the transient over-cap value — the
        // indirect draw is barriered behind this whole dispatch.
        atomicAdd(perAxisWinnerIds[ctrlBase + 1u], 0xFFFFFFFFu); // == -1 (wraps)
        atomicAdd(perAxisWinnerIds[ctrlBase + 5u], 1u);
        return;
    }
    const uint entryBase = uint(overflowScratchLayout.z) + idx * kFaceSortRecordWords;
    perAxisWinnerIds[entryBase + 0u] =
        packOverflowEntryCell(cardPix, isCutFace);
    perAxisWinnerIds[entryBase + 1u] = colorPacked;
    perAxisWinnerIds[entryBase + 2u] = uint(voxelDistance);
    perAxisWinnerIds[entryBase + 3u] = packOverflowVoxelAO(voxelIndex, 1.0);
}
#endif

#if !IR_PER_AXIS_PASS
// Emit a face's 2x3 trixel block through the deformation matrix D.
// Super-samples by D's magnification to fill the face with no forward-
// mapping gaps. World canvas caps at n=2 (Z-yaw residual ≤ π/4 yields
// column lengths ≤ √3, since |col0|² = 3 - 2(c±s) ≤ 3 for X/Y faces);
// detached canvases cap at n=6 for full SO(3).
// At residualYaw==0 on any canvas the identity D collapses n to 1.
// KEEP IN SYNC with c_voxel_visibility_compact.{glsl,metal} voxelOccludedByHiZ:
// the per-voxel Hi-Z occlusion cull's sampled window MUST be a conservative
// superset of this function's write set (`base + roundHalfUp(D * src)` for src
// across the [0,2)x[0,3) invocation lattice), so a visible voxel's own last-frame
// depth write always lands in the window it is tested against. Widening this
// emission hull (a larger super-sample lattice, a new dilation, a bigger D)
// without widening the compact's window false-culls voxels whose write escapes
// the stale window (static-scene silhouette holes).
// Under IR_STORE_WINNER_ELECTION every distance tap in this function becomes a
// resolveWinnerTap, so the election dispatch's footprint equals the store's by
// construction — a missed site would leave winner == 0xFFFFFFFF at a tapped
// pixel and stage 2's guard would reject ALL writers there (a colour hole).
// KEEP IN SYNC with kGpuMargin, the shadow-feeder classify margin in
// system_voxel_to_trixel.hpp: stage 2's depth-only feeder skip is safe only
// because this write set stays INSIDE that margin. On the cardinal world route
// (identity D, n == 1) the set is base + {0,1}x{0,1,2} — reach +1 texel in x,
// +2 in y, 0 toward -x/-y — against a 4-texel margin. Widening the hull widens
// this obligation too; overrunning THIS bound makes an on-screen pixel resolve
// from a voxel whose colour tap stage 2 skipped. Gate:
// scripts/feeder-margin-verify.py.
void emitDeformedFace(
    const ivec2 base, const mat2 D, const int voxelDistance, const int faceId,
    const bool dilate
#if IR_STORE_WINNER_ELECTION
    , const uint voxelIndex
#endif
) {
    int maxN = isDetachedCanvas > 0.5 ? 6 : 2;
    int n = clamp(int(ceil(max(length(D[0]), length(D[1])))), 1, maxN);
    float inv = 1.0 / float(n);
    // Conservative coverage: a re-voxelize canvas bakes the entity rotation
    // into integer CELL positions, so round-to-cell leaves sub-cell gaps
    // between adjacent rotated cells once projected to iso. Each emitted surface
    // face dilates by ±1px along its two in-plane iso axes so the gap pixels
    // fill with the nearest face (imageAtomicMin keeps the occlusion winner;
    // stage 2's depth re-test paints the matching colour). Every other canvas
    // (world, per-axis, detached forward-scatter) emits the exact footprint.
    ivec2 su = ivec2(0);
    ivec2 sv = ivec2(0);
    if (dilate) {
        faceInPlaneIsoSteps(faceId, su, sv);
    }
    for (int sy = 0; sy < n; ++sy) {
        for (int sx = 0; sx < n; ++sx) {
            vec2 src = vec2(gl_LocalInvocationID.xy) + vec2(float(sx), float(sy)) * inv;
            ivec2 p = base + roundHalfUp(D * src);
#if IR_STORE_WINNER_ELECTION
            resolveWinnerTap(p, voxelDistance, voxelIndex);
            if (dilate) {
                resolveWinnerTap(p + su, voxelDistance, voxelIndex);
                resolveWinnerTap(p - su, voxelDistance, voxelIndex);
                resolveWinnerTap(p + sv, voxelDistance, voxelIndex);
                resolveWinnerTap(p - sv, voxelDistance, voxelIndex);
            }
#else
            writeDistanceTap(p, voxelDistance);
            if (dilate) {
                writeDistanceTap(p + su, voxelDistance);
                writeDistanceTap(p - su, voxelDistance);
                writeDistanceTap(p + sv, voxelDistance);
                writeDistanceTap(p - sv, voxelDistance);
            }
#endif
        }
    }
}

// Detached canvases retain the height-cost radial drop. Ceiling retention is
// owned by selectVoxelFace, including partial dissolve and neighbour caps.
float fogColumnRevealZ(ivec2 col, float voxelZ) {
    const ivec2 fogSize = imageSize(canvasFogOfWar);
    if (fogSize.x <= 1) {
        return 1.0;
    }
    const ivec2 cell = fogWindowTexel(col, ivec2(windowOriginX, windowOriginY), fogSize);
    if (cell.x >= 0 && fogTexelState(imageLoad(canvasFogOfWar, cell).r) >= kFogExploredThreshold) {
        return 1.0;
    }
    float reveal = 0.0;
    for (int i = 0; i < visionCircleCount; ++i) {
        const vec4 h = visionCircleHeights[i];
        const float dzUp = max(h.x - voxelZ, 0.0);
        const float dzDown = max(voxelZ - h.x, 0.0);
        const float distEff = length(vec2(col) - visionCircles[i].xy) +
            h.y * max(dzUp - h.w, 0.0) + h.z * max(dzDown - h.w, 0.0);
        reveal = max(
            reveal,
            fogDiscRevealAtDistance(distEff, visionCircles[i].z, visionCircles[i].w)
        );
    }
    return reveal;
}
#endif

void main() {
#if IR_PER_AXIS_PASS
    // One invocation per entry of this axis's list (binding 25/26 are bound to
    // the axis's region and indirect struct).
    const uint compactedIdx =
        perAxisDispatchEntry(gl_WorkGroupID.xy, numGroupsX, gl_LocalInvocationID.x);
    if (compactedIdx >= visibleCount) return;
    const uint voxelIndex = compactedVoxelIndices[compactedIdx];
#else
    const int microSliceCount = voxelDispatchMicroSliceCount(
        voxelRenderOptions.x,
#if IR_FEEDER_PASS
        feederSubCap
#else
        voxelRenderOptions.y
#endif
    );
    const uvec2 dispatchLane = voxelDispatchLane(
        gl_WorkGroupID.x + gl_WorkGroupID.y * numGroupsX,
        gl_WorkGroupID.z, gl_LocalInvocationID.z, uint(microSliceCount));
    const uint compactedIdx = dispatchLane.x;
    if (compactedIdx >= visibleCount) return;
    const int zIdx = int(dispatchLane.y);
    if (zIdx >= microSliceCount) return;

#if IR_FEEDER_PASS
    const int feederCap = max(feederSubCap, 1);
    // Feeders were tail-appended by the compact (slot i at feederPassTailBase-1-i);
    // binding 26 is bound to struct 1 for this feeder dispatch, so the
    // `visibleCount`/`numGroupsX` this kernel reads are the feeder count.
    uint voxelIndex = compactedVoxelIndices[uint(feederPassTailBase) - 1u - compactedIdx];
#else
    // The visible list is read forward from struct 0.
    uint voxelIndex = compactedVoxelIndices[compactedIdx];
#endif
#endif
    const vec4 voxelPosition = positions[voxelIndex];

    // `slot` is the per-voxel visible-triplet index (0/1/2) — a workgroup
    // label that maps to a diamond region (right column / left column / top
    // row) and to the per-slot deformation matrix. `faceId` is the WORLD
    // FaceId (0..5) the camera sees at this slot, resolved by the CPU per
    // cardinal via `IRMath::visibleFaceTripletCardinal`. A per-axis entry
    // emits only the slot on its list's axis.
#if IR_PER_AXIS_PASS
    const int axis = perAxisRoute - 1;
    const int slot = perAxisVisibleSlot(visibleFaceIds, axis);
    const int faceSelectRoute = perAxisRoute;
#else
    const int slot = localIDToFace_2x3(gl_LocalInvocationID.xy);
    const int faceSelectRoute = 0;
#endif
    int faceId = visibleFaceIds[slot];

    // Re-voxelize marker: detached canvases (visibleFaceIds.w != 0) bake the
    // entity rotation into the CELL positions and raster at cardinal 0.
    const bool reVoxelize = visibleFaceIds.w != 0;
    const bool dilateRevox = visibleFaceIds.w == 1;

    // Exposed-face gate: emit only when the world face this slot renders is
    // BOTH camera-visible (guaranteed by the slot-to-faceId resolution) AND
    // exposed (neighbor cell empty). Interior voxels of a solid cube emit
    // nothing — surface area, not volume — so an interior +X copy can never
    // depth-tie an exterior -X copy into a stripe artifact. Bit position
    // matches `IRComponents::VoxelFlags::kFaceOccluded(faceId)`.
    //
    // Re-voxelize canvases gate here too: the GPU scatter (c_revoxelize_detached
    // MODE 1) authors the ROTATED-frame exposed mask from dest-grid adjacency
    // (the GPU twin of REBUILD_GRID_VOXELS' CPU mask), so `flags_` is valid in
    // the rotated frame. `reVoxelize` also drives the emit dilation.
    const uint flagsByte = (voxels[voxelIndex].materialFlagBone >> 8u) & 0xFFu;

    // Face selection — the visible-triplet × exposed-mask gate, the
    // silhouette-riser flip + dual-emit predicate for rotated content, and the
    // fog cut-face widening — is shared with stage 2 via
    // ir_voxel_face_select.glsl: both stages key their taps off ONE definition,
    // so the colour tap cannot desync from the distance tap.
    const VoxelFaceSelect sel = selectVoxelFace(
        faceId, reVoxelize, voxels[voxelIndex].reserved, flagsByte,
        voxelPosition, faceSelectRoute, isDetachedCanvas, detachedWorldReceive,
        detachedViewToWorld, fogCeilingEnabled.x
    );
    if (!sel.keepFace) return;
    faceId = sel.faceId;
    const int riserFlip = sel.riserFlip;
    const bool fogWholeBodyExempt = (voxels[voxelIndex].reserved & (1u << 3u)) != 0u;

#if IR_PER_AXIS_PASS
    // Smooth camera Z-yaw per-axis routing
    // (docs/design/per-axis-trixel-canvas-rotation.md). The X/Y/Z axis canvas
    // stores ONE cell per face (not the emitDeformedFace super-sampled
    // cluster). `atomicMin` resolves voxel-vs-voxel occlusion per cell (nearest
    // face on this view ray wins), so every non-empty cell is exactly one
    // occlusion-winning face. The framebuffer scatter
    // (system_trixel_to_framebuffer) forward-projects each non-empty cell as
    // its true deformed face quad — recovering the world origin from
    // (cell - perAxisBase, decodeDepthPerAxis, visualYaw) — with no
    // gather/parity inverse, so the gather-parity stripe class cannot occur.
    // The face SHAPE is reconstructed at scatter time, so the per-slot deform D
    // is not applied here.
    // The store taps, the election and stage 2 walk the same list with the same
    // face selection, so the elected face writes the textures at every cell the
    // store taps touched (the occupied-cell store reset depends on it).
    //
    // Per-axis own-column fog clip: reveal <= 0 (FULLY hidden), applied on
    // EVERY axis (1/2/3) so a rotating boundary object clips its hidden half
    // identically (a hidden column's Z face would otherwise float on the Z
    // axis). The nearest-cell metric keeps the same hidden ring as the
    // cardinal world route because the fog pass paints every per-axis sample.
    // visionCircleCount==0 and the 1×1 placeholder grid short-circuit
    // non-fog rotating scenes.
    if (!fogWholeBodyExempt && visionCircleCount > 0 &&
        fogColumnRevealNearest(roundHalfUp(voxelPosition.xyz).xy) <= 0.0) {
        return;
    }
    if ((faceId >> 1) != axis) return;
    // Store-frame iso store: key each face by the iso pixel of its position
    // in the nearest-cardinal view, `perAxisStoreFrame.xy +
    // pos3DtoPos2DIso(rotateCardinalZ(facePos, perAxisStoreFrame.z))`,
    // rather than the in-plane (y,z)/(x,z)/(x,y) lattice. The in-plane
    // lattice collapses faces sharing an in-plane column but differing in
    // depth-along-the-fixed-axis (separate objects stacked along the axis)
    // onto one cell -> the back face is dropped even though it is
    // screen-separated. The cardinal iso key depends on all three coords, so
    // screen-separated faces land in distinct cells and both survive;
    // collisions occur only for genuine same-pixel cardinal occlusion
    // (resolved by the rawDepth atomicMin). The frame is a CARDINAL view, not
    // the live one: a yawed iso store would collapse the compressed axis and
    // make the inverse singular, whereas here the recovery `isoPixelToPos3D`
    // is exact at every yaw. The scatter reprojects the recovered origin
    // under the live yaw.
    // The store origin is whole-iso: the per-axis store is BASE-resolution
    // regardless of effSub, so it must NOT be density-scaled like the
    // subdivided cardinal canvas (a density-scaled origin jitters under pan);
    // the voxel's continuous sub-cell offset rides the encoding so the scatter
    // can sub-pixel-shift the face quad.
    const ivec2 perAxisBase = perAxisStoreFrame.xy;
    int voxelDistance;
    const ivec3 facePos =
        perAxisStoreFacePos(
            voxelPosition, faceId, slot, axis, riserFlip, perAxisStoreFrame.z, voxelDistance
        );
#if IR_OVERFLOW_APPEND
    const uint fogClassByte = encodeFogOverflowClassByte(
        fogWholeBodyExempt, (voxels[voxelIndex].reserved >> 4u) & 0xFFu
    );
    const uint overflowColor =
        (voxels[voxelIndex].colorPacked & 0x00FFFFFFu) | (fogClassByte << 24u);
    overflowAppendTap(
        perAxisBase,
        facePos,
        voxelDistance,
        overflowColor,
        sel.isCutFace,
        voxelIndex,
        perAxisStoreDropIsVisible(voxelPosition.xyz)
    );
#elif IR_STORE_WINNER_ELECTION
    // Equal keys arise from perAxisStoreFacePos's 4-bit frac quantization —
    // this election is what keeps the stage-2 color tap deterministic among
    // them.
    resolveWinnerTap(perAxisBase + pos3DtoPos2DIso(facePos), voxelDistance, voxelIndex);
#else
    writePerAxisDistanceTap(
        perAxisBase + pos3DtoPos2DIso(facePos),
        voxelDistance,
        perAxisStoreDropIsVisible(voxelPosition.xyz)
    );
#endif
#else
    const bool bothPolaritiesExposed = sel.bothPolaritiesExposed;
    const int cardinalIndex = rasterYawCardinalIndex(rasterYaw);

    // Per-voxel analytic fog clip — STAGE-1-ONLY (stage 2 never repeats it:
    // with the distances dropped, its colour taps are rejected by the depth
    // re-test). On the single-canvas world fog route, drop a voxel whose OWN
    // world column is FULLY hidden (reveal <= 0) so FOG_TO_TRIXEL can't
    // hard-black its faces; a PARTIALLY revealed boundary column is KEPT so
    // FOG_TO_TRIXEL fades the object's silhouette on the same smooth curve as
    // the floor. The GRID canvas keeps a disc-adjacent RING of hidden columns
    // (fogColumnRevealNearest's kFogHiddenKeepCells) so the image-space fog cut
    // has hidden matter to repaint; a world-placed DETACHED canvas carries no
    // fog pass, so it clips tight at the voxel lattice (fogColumnReveal <= 0).
    // The per-axis kernels run the SAME reveal<=0 clip in their own variant;
    // non-fog scenes short-circuit on fogActive.
    // The GRID drop is z-FREE: a voxel above the height ceiling but inside the
    // disc keeps its geometry and FOG_TO_TRIXEL paints it the unexplored colour
    // per pixel — removing it would expose the ground through a hollow, shorter
    // body (its neighbours' occluded-face flags suppress the top face). The
    // detached canvas, which has no paint pass, drops on its own world Z.
    bool ownColumnHidden = isDetachedCanvas > 0.5
        ? fogColumnRevealZ(sel.worldColumn, voxelPosition.z) <= 0.0
        : fogColumnRevealNearest(sel.worldColumn) <= 0.0;
    if (!fogWholeBodyExempt && sel.fogActive && ownColumnHidden) {
        return;
    }

    // At cardinalIndex==0 the rotation is the identity; gating it behind a
    // branch keeps the GLSL/MSL compilers from reshuffling instructions or
    // changing depth-tie ordering on the GPU, so the yaw-0 raster is exactly
    // the unrotated raster.

    // Per-slot deformation matrix — `D` shapes the diamond corner offsets
    // under residualYaw and (for detached canvas) per-face SO(3). At cardinal
    // 0 + residualYaw==0 every slot's D is the identity, so the per-slot
    // path collapses to faceOffset_2x3(slot, subPixel).
    if (isDetachedCanvas > 0.5 && !reVoxelize) {
        if (any(notEqual(ivec2(gl_LocalInvocationID.xy), faceOffset_2x3(slot, 0)))) return;
        const int density = voxelRenderOptions.x != 0 ? max(voxelRenderOptions.y, 1) : 1;
        const DetachedFaceFootprint face = detachedFaceFootprint(
            voxelPosition.xyz, faceId, density, zIdx,
            mat2(faceDeform[0].xy, faceDeform[0].zw),
            mat2(faceDeform[1].xy, faceDeform[1].zw),
            voxelDepthAxis.xyz,
            trixelFrameOffset(trixelCanvasOffsetZ1, frameCanvasOffset, voxelRenderOptions)
        );
        const int parity = localTrixelOriginParity(trixelCanvasOffsetZ1);
        for (int y = max(face.lo.y, 0); y <= min(face.hi.y, canvasSizePixels.y - 1); ++y) {
            for (int x = max(face.lo.x, 0); x <= min(face.hi.x, canvasSizePixels.x - 1); ++x) {
                const ivec2 pixel = ivec2(x, y);
                const int depth = detachedFaceSampleDepth(face, pixel, parity, slot);
                if (depth == kDetachedFaceMissDepth) continue;
#if IR_STORE_WINNER_ELECTION
                resolveWinnerTap(pixel, depth, voxelIndex);
#else
                writeDistanceTap(pixel, depth);
#endif
            }
        }
        return;
    }

    const mat2 D = mat2(faceDeform[slot].xy, faceDeform[slot].zw);

    if (voxelRenderOptions.x == 0) {
        // roundHalfUp, not hardware round(): half-integer voxel positions must
        // resolve to the same cell here, in stage 2's re-derivation, and in the
        // CPU-side IRMath::roundHalfUp consumers — hardware round() ties are
        // implementation-defined and leave a one-cell seam along tie planes.
        ivec3 voxelPositionInt = roundHalfUp(voxelPosition.xyz);
        if (cardinalIndex != 0) {
            // Plain cardinal rotation — no lower-corner shift: it renders the
            // cardinal-0 raster of the rotated scene, anchored on the authored
            // position like the SDF path and the picking inverses. A
            // lower-corner shift would rotate the mass about its lower-corner
            // lattice (anchor p + 0.5), orbiting any pinned focus.
            voxelPositionInt = rotateCardinalZ(voxelPositionInt, cardinalIndex);
        }
        // Encode `slot` (not faceId) in depth — it fits the 2-bit field, and
        // AO/lighting recover the world faceId via visibleFaceIds[slot] from
        // the same UBO.
        // Detached entities raster in model space (camera yaw zeroed), so the
        // occlusion order projects onto the entity-rotated iso axis.
        // The world canvas keeps the fixed (1,1,1) via pos3DtoDistance
        // (voxelPositionInt is integer, so the detached path's
        // roundHalfUp(dot(pos,(1,1,1))) would equal x+y+z at identity too —
        // the branch only guards the GRID fast path).
        const int rawDepth = isDetachedCanvas > 0.5
            ? isoDepthAlongAxis(voxelPositionInt, voxelDepthAxis.xyz)
            : pos3DtoDistance(voxelPositionInt);
        const int voxelDistance = encodeDepthWithFace(rawDepth, slot, riserFlip);
        const ivec2 base =
            trixelFrameOffset(trixelCanvasOffsetZ1, frameCanvasOffset, voxelRenderOptions) +
            pos3DtoPos2DIso(voxelPositionInt);
        emitDeformedFace(
            base, D, voxelDistance, faceId, dilateRevox
#if IR_STORE_WINNER_ELECTION
            , voxelIndex
#endif
        );
        return;
    }

    const int subdivisions = max(voxelRenderOptions.y, 1);
#if IR_FEEDER_PASS
    // Strided feeder micro-grid — a coarser STRIDED SUBSET of the full
    // [0,subdivisions)² face cells (NOT a corner block, so a bake sample lands
    // across the whole face). Integer (i*subdivisions)/cap is monotone +
    // full-span; cap == subdivisions degenerates to the visible identity
    // mapping. Geometry stays in `subdivisions` units — only the sampling
    // density drops.
    const int u = ((zIdx / feederCap) * subdivisions) / feederCap;
    const int v = ((zIdx % feederCap) * subdivisions) / feederCap;
#else
    const int u = zIdx / subdivisions;
    const int v = zIdx % subdivisions;
#endif

    const vec3 voxelPositionAligned = snapNearIntegerVoxelPosition(voxelPosition.xyz);
    const ivec3 voxelPositionFixed = roundHalfUp(voxelPositionAligned * float(subdivisions));
    const ivec2 frameOffsetFixed =
        trixelFrameOffset(trixelCanvasOffsetZ1, frameCanvasOffset, voxelRenderOptions);

    // Six-face micro position — POS faces start at the cell's high-coordinate
    // side (`+ subdivisions` on the fixed axis), NEG faces at the low side. At
    // a non-zero cardinal the micro position is computed NATIVELY IN VIEW
    // SPACE — rotate the CELL origin (scale is per-world-unit, matching
    // `voxelPositionFixed = round(worldPos * subdivisions)`), rotate the FACE
    // ID, then run the same cardinal-0 face math on the pair. Rotating a
    // world-computed face plane after the fact instead treats a plane BOUNDARY
    // as a cell index: a rotated-in POS face lands one sub-unit past its
    // neighbor faces' coverage, leaving a background seam along every shared
    // edge of that face at cardinals 1/2/3. View-space math is seam-free by
    // construction (it IS the cardinal-0 raster of the rotated scene) and
    // matches the exact inverse recovery (`trixelCanvasPixelToWorld3D`).
    // Stage 2 mirrors this exactly for the colour tap.
    ivec3 viewCellFixed = voxelPositionFixed;
    int viewFaceId = faceId;
    if (cardinalIndex != 0) {
        // Plain cardinal rotation — no lower-corner shift, as on the
        // unsubdivided path. The whole cell grid translates uniformly, so face
        // adjacency (and the seam-free view-space face math) is preserved;
        // stage 2 mirrors this exactly.
        viewCellFixed = rotateCardinalZ(voxelPositionFixed, cardinalIndex);
        viewFaceId = rotateFaceIdCardinalZ(faceId, cardinalIndex);
    }
    const ivec3 microPositionFixed =
        faceMicroPositionFixed6(viewFaceId, viewCellFixed, u, v, subdivisions);
    // Detached entities project occlusion depth onto the entity-rotated iso
    // axis; world/GRID keeps the (x+y+z) fixed-(1,1,1) form. Depth is
    // in subdivision units on both branches, so the encode scale is unchanged.
    const int depthBase = isDetachedCanvas > 0.5
        ? isoDepthAlongAxis(microPositionFixed, voxelDepthAxis.xyz)
        : (microPositionFixed.x + microPositionFixed.y + microPositionFixed.z);
    const int voxelDistance = encodeDepthWithFace(depthBase, slot, riserFlip);
    const ivec2 base = frameOffsetFixed + pos3DtoPos2DIso(microPositionFixed);
    emitDeformedFace(
        base, D, voxelDistance, viewFaceId, dilateRevox
#if IR_STORE_WINNER_ELECTION
        , voxelIndex
#endif
    );

    // Both-exposed dual emit: the opposite face plane rasters its own
    // pixels here (faceMicroPositionFixed6 is polarity-dependent), so the riser
    // needs its own deformed-face emit — same view-space form as the primary.
    // `viewFaceId ^ 1` after rotation == rotating the opposite face, since
    // rotateFaceIdCardinalZ maps opposite-face pairs to opposite-face pairs.
    if (bothPolaritiesExposed) {
        const ivec3 microOpposite =
            faceMicroPositionFixed6(viewFaceId ^ 1, viewCellFixed, u, v, subdivisions);
        const int depthOpposite = isDetachedCanvas > 0.5
            ? isoDepthAlongAxis(microOpposite, voxelDepthAxis.xyz)
            : (microOpposite.x + microOpposite.y + microOpposite.z);
        // The opposite plane is by construction the non-triplet polarity of
        // this slot (riserFlip is always 0 when both polarities are exposed).
        const int distanceOpposite = encodeDepthWithFace(depthOpposite, slot, riserFlip ^ 1);
        const ivec2 baseOpposite = frameOffsetFixed + pos3DtoPos2DIso(microOpposite);
        emitDeformedFace(
            baseOpposite, D, distanceOpposite, viewFaceId ^ 1, dilateRevox
#if IR_STORE_WINNER_ELECTION
            , voxelIndex
#endif
        );
    }
#endif
}
