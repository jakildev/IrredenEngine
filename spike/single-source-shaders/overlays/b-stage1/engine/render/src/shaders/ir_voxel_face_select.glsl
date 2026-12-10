// Shared voxel face-selection + per-axis store-key math for the
// c_voxel_to_trixel stage-1 / stage-2 kernel family; both stages' taps key off
// these definitions, so their face sets and store cells agree.
//
// This is an include-FRAGMENT (like the stage bodies): the kernel wrappers
// include it AFTER ir_iso_common.glsl / ir_constants.glsl and BEFORE the stage
// body, with the fog-grid image slot supplied as a compile-time macro:
//   #define IR_VOXEL_FOG_GRID_BINDING {0|3}
// STAGE_1 binds the fog grid on image slot 0 (free there — it writes only the
// distance image on slot 1); STAGE_2's slot 0 is the colour output, so it
// binds the grid on slot 3. The binding is a wrapper #define because image
// slots cannot be runtime-parameterized in GLSL/MSL.
// Metal twin: metal/ir_voxel_face_select.metal — keep byte-identical math.
// GLSL's include resolver is recursive with a visited-set cycle guard
// (opengl_shader.cpp `resolveShaderIncludes`), so this fragment
// self-includes its own prerequisites rather than relying solely on
// the wrapper's include order — the wrapper's earlier include of
// ir_iso_common.glsl makes this a suppressed duplicate (the
// ir_per_axis_lighting.metal idiom).
#ifndef IR_METAL_CONTEXT
#include "ir_iso_common.glsl"
#define IR_OUT(T) out T
#define IR_INOUT(T) inout T
#endif

// Per-voxel analytic fog clip inputs, mirroring
// c_voxel_visibility_compact + c_fog_to_trixel. The world fog canvas binds its
// camera-anchored window texture and uploads the live vision circles at
// binding 27; every non-fog / detached canvas binds the shared 1×1 all-visible
// placeholder + a count-0 observer buffer, so `fogColumnReveal` short-circuits
// to "fully visible".
const float kFogExploredThreshold = 0.25;
// RG32UI: .r the state integer (fogTexelState decodes it), .g the cell's
// channel mask. The column cull and the cut-face test read the state alone:
// their radial loops stay a channel-blind conservative superset; ceiling
// selection reads both lanes for its exact source admission.
#ifndef IR_METAL_CONTEXT
layout(rg32ui, binding = IR_VOXEL_FOG_GRID_BINDING) readonly uniform uimage2D canvasFogOfWar;
#endif
#ifndef IR_METAL_CONTEXT
layout(std140, binding = 27) uniform FogObserverData {
    vec4 visionCircles[kMaxFogVisionCircles]; // (centerX, centerY, radius, edgeSoftness)
    int visionCircleCount;
    // The ivec4 tail after the count, spelled out so the heights land at 144:
    // the line-of-sight mask (read by the fog pass only) and the field column
    // at texel (0, 0) of the fog window, uploaded with the texture it indexes.
    int losSourceMask;
    int windowOriginX;
    int windowOriginY;
    // (observerZ, zCostUp, zCostDown, freeBand), at byte offset 144.
    // Ceiling selection reads observerZ; the detached radial drop uses costs.
    vec4 visionCircleHeights[kMaxFogVisionCircles];
    // Preserve the shared block offsets through the ceiling and treatment lanes.
    vec4 unexploredColor;
    vec4 losParams[kMaxFogVisionCircles];
    uvec4 visionCircleChannels[2];
    // (ceilingHeight, fadeHeight, 0, 0); negative height disables the ceiling.
    vec4 visionCircleCeilings[kMaxFogVisionCircles];
    vec4 revealSurfaceTreatment;
};
#endif

uvec2 fogSelectionCell(ivec2 column) {
    const ivec2 texel = fogWindowTexel(column, ivec2(windowOriginX, windowOriginY), imageSize(canvasFogOfWar));
    return texel.x < 0 ? uvec2(0u, kFogChannelDefault) : imageLoad(canvasFogOfWar, texel).rg;
}

// Reveal in [0,1] of a column whose center is `dist` world units from a vision
// circle's center. A hard disc (`softness <= 0`) reveals strictly inside:
// revealed iff `dist < radius`, so a column exactly on the rim is hidden. It is
// spelled with step because smoothstep(radius, radius, dist) is undefined in
// GLSL and MSL alike, and drivers resolve that tie differently. The rule holds
// at `dist` as computed; `length` is not correctly rounded, so which columns
// tie is itself up to the backend. A soft disc (`softness > 0`) blends across
// [radius - softness, radius + softness].
// Every per-column test that must agree on which columns a hard disc hides —
// the cut-face rule (fogColumnReveal) and stage 1's own-column drop
// (fogColumnRevealZ) — routes through this one definition; two spellings of the
// tie leave a column dropped with no cut wall painted behind it.
float fogDiscRevealAtDistance(float dist, float radius, float softness) {
    if (softness <= 0.0) {
        return 1.0 - step(radius, dist);
    }
    return 1.0 - smoothstep(radius - softness, radius + softness, dist);
}

// Fog reveal of world grid COLUMN `col` in [0,1]. Stage 1 emits the cut face's
// DISTANCE for `reveal < 1.0` and stage 2 paints colour on the same
// set of faces — both through this one definition, so the cut wall's depth and
// colour cannot desync. Explored grid memory and in/at-disc columns are kept;
// the 1×1 placeholder reads as fully visible, and a column outside the window
// reads as UNEXPLORED grid state, so only the circles can reveal it.
float fogColumnReveal(ivec2 col) {
    const ivec2 fogSize = imageSize(canvasFogOfWar);
    if (fogSize.x <= 1) {
        return 1.0; // 1×1 all-visible placeholder (non-fog / detached canvas)
    }
    const ivec2 cell = fogWindowTexel(col, ivec2(windowOriginX, windowOriginY), fogSize);
    if (cell.x >= 0 && fogTexelState(imageLoad(canvasFogOfWar, cell).r) >= kFogExploredThreshold) {
        return 1.0; // explored / visible grid memory — keep (FOG_TO_TRIXEL fades it)
    }
    float reveal = 0.0;
    for (int i = 0; i < visionCircleCount; ++i) {
        reveal = max(
            reveal,
            fogDiscRevealAtDistance(
                length(vec2(col) - visionCircles[i].xy), visionCircles[i].z, visionCircles[i].w
            )
        );
    }
    return reveal;
}

// Own-column DROP reveal, evaluated at the cell point NEAREST each vision-circle
// center rather than the cell center. The drop keeps a column iff this is > 0,
// so a column the disc merely CLIPS (center outside R, unit cell still overlaps
// the reveal region) is KEPT and rasters its full footprint; FOG_TO_TRIXEL then
// trims it per pixel at the exact analytic edge instead of the geometry ending
// on the voxel lattice. kFogColumnKeepAa is a small rim so the hard-disc
// smoothstep is non-degenerate.
//
// kFogHiddenKeepCells widens that keep into a RING of fog-hidden columns
// around the disc: FOG_TO_TRIXEL's image-space
// cut repaints a hidden pixel as the cylinder's cut surface, so hidden matter
// near the rim must still RENDER (lit, normally shaded) for the cut to have
// colour to work from. The ring bounds how deep a cut face can be recovered
// (≈ keep/√2 cells of height); columns past it drop. Ring voxels
// also cast sun shadows / AO near the rim. Mirrored in
// c_voxel_visibility_compact.{glsl,metal}'s kCullSafetyCells (keep superset).
const float kFogColumnCellHalf = 0.5;
const float kFogColumnKeepAa = 0.5;
const float kFogHiddenKeepCells = 8.0;
float fogColumnRevealNearest(ivec2 col) {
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
        const vec2 nearest = clamp(
            visionCircles[i].xy, vec2(col) - kFogColumnCellHalf, vec2(col) + kFogColumnCellHalf
        );
        reveal = max(
            reveal,
            fogVisionCircleReveal(
                nearest, visionCircles[i], kFogColumnKeepAa + kFogHiddenKeepCells
            )
        );
    }
    return reveal;
}

// The face-selection verdict both stage kernels branch on. `keepFace == false`
// ⇒ the caller returns without emitting. `isCutFace` marks a non-exposed
// VERTICAL face kept ONLY by the fog cut rule — the object's interior
// cross-section wall; stage 2 folds it into the stored entity id (bit 29) so
// LIGHTING_TO_TRIXEL force-lights it, stage 1 ignores it.
struct VoxelFaceSelect {
    int faceId;                 // possibly riser-flipped
    int riserFlip;              // 1 = opposite polarity of the slot's triplet face
    bool bothPolaritiesExposed; // dual-emit predicate (cardinal subdivided path)
    bool fogActive;             // world fog route gate
    ivec2 worldColumn;          // world fog column (valid iff fogActive)
    bool keepFace;
    bool isCutFace;
};

// Face selection for one (voxel, slot) invocation — the visible-triplet ×
// exposed-mask gate, the silhouette-riser flip and dual-emit
// predicate for rotated content, and the fog cut-face widening
// (including the per-axis routes). Stage 1 keys its distance taps and
// stage 2 its colour/entity-id taps off the SAME verdict, which is the
// contract that keeps the two kernels' face sets identical.
//
// The exact form of the `perAxisRouteIn <= 2` comparison term in `fogActive` is
// load-bearing beyond its logic: it fixes how the GLSL/MSL compiler schedules
// the non-fog per-axis store, and restructuring it reshuffles the Metal
// per-axis tie-winner resolution. A world-placed
// re-voxelize detached canvas rasters in the pool-centered MODEL frame, so its
// world column rotates by detachedViewToWorldIn before adding
// detachedWorldReceiveIn.xy. The radial rule cuts only X/Y faces; ceiling selection below also exposes Z caps.
VoxelFaceSelect selectVoxelFace(
    const int faceIdIn,
    const bool reVoxelize,
    const uint reserved,
    const uint flagsByte,
    const vec4 voxelPosition,
    const int perAxisRouteIn,
    const float isDetachedCanvasIn,
    const vec4 detachedWorldReceiveIn,
    const vec4 detachedViewToWorldIn,
    const int fogCeilingEnabledIn
) {
    VoxelFaceSelect sel;
    sel.faceId = faceIdIn;
    // Only the legacy cardinal raster uses opposite-polarity risers. Resampled
    // private canvases and continuous per-axis quads retain the visible triplet:
    // an exposed back face cannot become camera-facing at a staircase edge.
    const bool rotatedEmit = !reVoxelize && perAxisRouteIn == 0 && (reserved & 4u) != 0u;
    sel.riserFlip = 0;
    if (rotatedEmit && !faceIsExposed(flagsByte, sel.faceId) &&
        faceIsExposed(flagsByte, sel.faceId ^ 1)) {
        sel.faceId = sel.faceId ^ 1;
        sel.riserFlip = 1;
    }
    // Both-exposed silhouette-riser dual emit: a rotated staircase
    // EDGE cell can have BOTH polarities of a slot's axis exposed; the riser flip
    // never fires there, so the cardinal subdivided path emits both
    // planes (the per-axis store takes NO second tap).
    sel.bothPolaritiesExposed = rotatedEmit && faceIsExposed(flagsByte, sel.faceId) &&
        faceIsExposed(flagsByte, sel.faceId ^ 1);
    // World fog route: fires on the world fog route (perAxisRoute==0 — the
    // GRID world canvas or a world-placed re-voxelize detached canvas)
    // AND the X/Y per-axis rotation routes (1/2 — a cut face is a
    // vertical X/Y face that rides the matching axis canvas under continuous
    // yaw). Ceiling selection has its own predicate including the Z route.
    sel.fogActive = visionCircleCount > 0 && perAxisRouteIn <= 2 &&
        (isDetachedCanvasIn < 0.5 ||
         (perAxisRouteIn == 0 && detachedWorldReceiveIn.w != 0.0));
    sel.worldColumn = ivec2(0);
    if (sel.fogActive) {
        sel.worldColumn = isDetachedCanvasIn > 0.5
            ? roundHalfUp(rotateByQuat(voxelPosition.xyz, detachedViewToWorldIn)).xy +
                  roundHalfUp(detachedWorldReceiveIn.xy)
            : roundHalfUp(voxelPosition.xyz).xy;
    }
    // Exposed-face gate widened with the fog CUT-FACE rule: at the fog
    // boundary a non-exposed VERTICAL face becomes the interior cross-section
    // wall when the solid neighbor COLUMN it faces is not fully revealed
    // (`reveal < 1.0` — the cut exists across the whole soft band and
    // the per-pixel FOG_TO_TRIXEL mask owns the smooth silhouette; a hard disc
    // collapses to the binary boundary).
    // A fog BODY (reserved bit 3) is never sliced: it renders whole at one
    // factor, so its interior faces stay hidden and the cut rule is skipped.
    sel.keepFace = faceIsExposed(flagsByte, sel.faceId);
    sel.isCutFace = false;
    if (!sel.keepFace && sel.faceId < kFaceZNeg && sel.fogActive && (reserved & 8u) == 0u) {
        const ivec2 probeStep = isDetachedCanvasIn > 0.5
            ? roundHalfUp(rotateByQuat(
                  vec3(faceOutwardNormal6I(sel.faceId)), detachedViewToWorldIn)).xy
            : faceOutwardNormal6I(sel.faceId).xy;
        sel.keepFace = fogColumnReveal(sel.worldColumn + probeStep) < 1.0;
        sel.isCutFace = sel.keepFace;
    }

    // Whether any bound source has a ceiling is a per-frame fact the CPU
    // publishes (FrameDataVoxelToCanvas::fogCeilingEnabled_), so a FIELD voxel
    // on a frame with no ceiling pays one uniform read, never a source scan.
    // BODY never needs ceiling selection.
    const bool ceilingActive = (reserved & 8u) == 0u && fogCeilingEnabledIn != 0 &&
        (isDetachedCanvasIn < 0.5 ||
         (perAxisRouteIn == 0 && detachedWorldReceiveIn.w != 0.0));
    if (ceilingActive) {
        const vec3 worldPosition = isDetachedCanvasIn > 0.5
            ? rotateByQuat(voxelPosition.xyz, detachedViewToWorldIn) + detachedWorldReceiveIn.xyz
            : voxelPosition.xyz;
        const ivec3 worldVoxel = roundHalfUp(worldPosition);
        const uvec2 ownCell = fogSelectionCell(worldVoxel.xy);
        if (!fogCeilingRetained(worldVoxel, ownCell, visionCircles, visionCircleHeights, visionCircleCeilings, visionCircleChannels, visionCircleCount,
                               revealSurfaceTreatment, revealSurfaceTreatment.w)) {
            sel.keepFace = false;
            return sel;
        }
        if (!sel.keepFace) {
            const vec3 worldNormal = isDetachedCanvasIn > 0.5
                ? rotateByQuat(vec3(faceOutwardNormal6I(sel.faceId)), detachedViewToWorldIn)
                : vec3(faceOutwardNormal6I(sel.faceId));
            const ivec3 neighbour = roundHalfUp(worldPosition + worldNormal);
            sel.keepFace = !fogCeilingRetained(neighbour, fogSelectionCell(neighbour.xy),
                visionCircles, visionCircleHeights, visionCircleCeilings, visionCircleChannels, visionCircleCount, revealSurfaceTreatment, revealSurfaceTreatment.w);
            sel.isCutFace = sel.keepFace;
        }
    }
    return sel;
}

// Per-axis base-resolution store position + encoded key. Returns the
// face-plane position in the STORE FRAME — the world lattice position rotated
// into the cardinal view `storeCardinal` — whose projection
// `storeOrigin + pos3DtoPos2DIso(.)` is the store cell; writes the encoded
// distance key, the store-frame iso depth, through `encodedDistance`. Stage 1's
// distance/mask/append/election taps and stage 2's colour tap all derive the
// cell + key through this one definition, so stage 2's store matches stage 1's
// exactly. Full sub-cell fracs (u/v in-plane + w
// out-of-plane) ride the encoding so a fractionally-positioned face
// reconstructs on its TRUE plane; integer content encodes 8/8/8 (zero
// offsets). The 4-bit frac quantization here is where equal keys arise — two
// sub-cell offsets in one 1/16 bucket encode byte-identically — which is what
// the downstream store winner election resolves.
ivec3 perAxisStoreFacePos(
    const vec4 voxelPosition,
    const int faceId,
    const int slot,
    const int axis,
    const int riserFlip,
    const int storeCardinal,
    IR_OUT(int) encodedDistance
) {
    const vec3 worldAligned = snapNearIntegerVoxelPosition(voxelPosition.xyz);
    const ivec3 worldPos = roundHalfUp(worldAligned);
    const ivec3 facePos =
        rotateCardinalZ(faceMicroPositionFixed6(faceId, worldPos, 0, 0, 1), storeCardinal);
    const vec3 fracInCell = worldAligned - vec3(worldPos);
    encodedDistance =
        encodeDepthWithFaceFrac(pos3DtoDistance(facePos), slot, axis, fracInCell, riserFlip);
    return facePos;
}
