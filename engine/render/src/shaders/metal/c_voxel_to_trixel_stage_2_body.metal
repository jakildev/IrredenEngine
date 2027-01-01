// Shared stage-2 compute BODY — Metal twin of c_voxel_to_trixel_stage_2_body.glsl.
// An include-FRAGMENT, not a standalone shader: the thin wrappers supply the
// prerequisite includes, the `#define IR_STORE_WINNER_ELECTION {0|1}`, and the
// `#define IR_STAGE2_KERNEL_NAME`, then `#include` this body. The wrappers:
//   c_voxel_to_trixel_stage_2.metal        → ELECTION 0, kernel name
//     c_voxel_to_trixel_stage_2        (the default dispatch, the election
//     guard textually absent)
//   c_voxel_to_trixel_stage_2_winner.metal → ELECTION 1, kernel name
//     c_voxel_to_trixel_stage_2_winner (the cardinal winner-guarded dispatch)
//   c_voxel_to_trixel_stage_2_per_axis.metal → PER_AXIS 1, kernel name
//     c_voxel_to_trixel_stage_2_per_axis (the per-axis colour pass, one
//     invocation per list entry, guarded by the per-axis election)
// The general wrappers compile with the per-axis pass textually absent; the
// per-axis wrapper compiles with every cardinal and detached path absent. The
// body is kept include-free to mirror the GLSL twin's wrapper-supplied chain.

#ifndef IR_PER_AXIS_PASS
#define IR_PER_AXIS_PASS 0
#endif

// The depth re-test reads the image-atomic scratch buffer (atomic_load) rather
// than the R32I texture: stage 1's atomic writes land in that scratch.

struct IndirectDispatchParamsRO {
    uint numGroupsX;
    uint numGroupsY;
    uint numGroupsZ;
    uint visibleCount;
};

inline void writeColorTap(
    int2 canvasPixel,
    int voxelDistance,
    float4 voxelColor,
    uint2 packedEntityId,
    int2 canvasSize,
    device const atomic_int* distanceScratch,
    texture2d<float, access::write> triangleCanvasColors,
    texture2d<int, access::write> triangleCanvasDistances,
    texture2d<uint, access::write> triangleCanvasEntityIds
) {
    if (!isInsideCanvas(canvasPixel, canvasSize)) {
        return;
    }
    const uint linearIndex =
        uint(canvasPixel.y) * uint(canvasSize.x) + uint(canvasPixel.x);
    const int canvasDistance =
        atomic_load_explicit(&distanceScratch[linearIndex], memory_order_relaxed);
    if (voxelDistance != canvasDistance) {
        return;
    }
    const uint2 pixel = uint2(canvasPixel);
    triangleCanvasColors.write(voxelColor, pixel);
    triangleCanvasDistances.write(int4(voxelDistance, 0, 0, 0), pixel);
    triangleCanvasEntityIds.write(uint4(packedEntityId, 0u, 0u), pixel);
}

#if IR_PER_AXIS_PASS
// Per-axis color tap with the deterministic-winner guard. The depth re-test
// alone admits every face whose encoded key ties the settled winner (equal
// keys arise from the 4-bit frac quantization on the per-axis store), and the
// non-atomic texture write then makes the color/entity-id planes
// last-writer-wins — GPU-scheduling-dependent, so they would vary run-to-run
// at a fixed pose. The winner scratch (resolved between the stages by stage
// 1's per-axis election dispatch) holds the minimum run-stable voxel pool
// index among the tied faces; requiring `voxelIndex == winner` admits exactly
// one writer. The cardinal paths use the plain writeColorTap — their integer
// iso key is a bijection of CELLS, and displaced-voxel cell collisions
// dispatch the ELECTION variant (writeColorTapCardinalWinner).
inline void writeColorTapPerAxis(
    int2 canvasPixel,
    int voxelDistance,
    float4 voxelColor,
    uint2 packedEntityId,
    uint voxelIndex,
    int2 canvasSize,
    device const atomic_int* distanceScratch,
    device const atomic_uint* perAxisWinnerIds,
    texture2d<float, access::write> triangleCanvasColors,
    texture2d<int, access::write> triangleCanvasDistances,
    texture2d<uint, access::write> triangleCanvasEntityIds
) {
    if (!isInsideCanvas(canvasPixel, canvasSize)) {
        return;
    }
    const uint linearIndex =
        uint(canvasPixel.y) * uint(canvasSize.x) + uint(canvasPixel.x);
    if (atomic_load_explicit(&perAxisWinnerIds[linearIndex], memory_order_relaxed) !=
        voxelIndex) {
        return;
    }
    writeColorTap(
        canvasPixel, voxelDistance, voxelColor, packedEntityId, canvasSize,
        distanceScratch, triangleCanvasColors, triangleCanvasDistances,
        triangleCanvasEntityIds
    );
}
#endif

#if IR_STORE_WINNER_ELECTION
// Cardinal colour tap with the deterministic-winner guard — the single-canvas
// counterpart of writeColorTapPerAxis. Once independently displaced voxels
// round into the same integer cell, the cardinal (iso pixel, encoded depth) key
// stops being a bijection of live voxels, the depth re-test admits every tied
// face, and the colour/entity-id planes go last-writer-wins. The winner scratch —
// elected between the stages by c_voxel_to_trixel_stage_1_winner_resolve over
// the identical cardinal geometry — holds the minimum run-stable voxel pool
// index among the tied faces; requiring `voxelIndex == winner` admits exactly
// one writer. Same-voxel multi-taps of one (pixel, key) all carry identical
// values, so the surviving writes stay order-independent.
inline void writeColorTapCardinalWinner(
    int2 canvasPixel,
    int voxelDistance,
    float4 voxelColor,
    uint2 packedEntityId,
    uint voxelIndex,
    int2 canvasSize,
    device const atomic_int* distanceScratch,
    device const atomic_uint* perAxisWinnerIds,
    texture2d<float, access::write> triangleCanvasColors,
    texture2d<int, access::write> triangleCanvasDistances,
    texture2d<uint, access::write> triangleCanvasEntityIds
) {
    if (!isInsideCanvas(canvasPixel, canvasSize)) {
        return;
    }
    const uint linearIndex =
        uint(canvasPixel.y) * uint(canvasSize.x) + uint(canvasPixel.x);
    if (atomic_load_explicit(&perAxisWinnerIds[linearIndex], memory_order_relaxed) !=
        voxelIndex) {
        return;
    }
    writeColorTap(
        canvasPixel, voxelDistance, voxelColor, packedEntityId, canvasSize,
        distanceScratch, triangleCanvasColors, triangleCanvasDistances,
        triangleCanvasEntityIds
    );
}
#endif

#if !IR_PER_AXIS_PASS
// Emit a face's 2x3 trixel block through the deformation matrix D; only a
// detached canvas super-samples (n up to 6).
// Under IR_STORE_WINNER_ELECTION every tap routes through the winner guard;
// the guarded tap set must stay a SUBSET of stage 1's election footprint (it
// is: both stages emit `base + roundHalfUp(D * src)` over the same lattice, and
// stage 1's n never undercuts stage 2's).
inline void emitDeformedFace(
    int2 base,
    float2x2 D,
    int voxelDistance,
    float4 voxelColor,
    uint2 packedEntityId,
    uint2 localId,
    bool isDetached,
    int faceId,
    bool dilate,
    int2 canvasSize,
    device const atomic_int* distanceScratch,
    texture2d<float, access::write> triangleCanvasColors,
    texture2d<int, access::write> triangleCanvasDistances,
    texture2d<uint, access::write> triangleCanvasEntityIds
#if IR_STORE_WINNER_ELECTION
    , uint voxelIndex
    , device const atomic_uint* perAxisWinnerIds
#endif
) {
    const int maxN = isDetached ? 6 : 1;
    const int n = clamp(int(ceil(max(length(D[0]), length(D[1])))), 1, maxN);
    const float inv = 1.0 / float(n);
    // Conservative coverage — mirror of stage 1's footprint
    // dilation so the colour/entity tap reaches the same gap pixels the distance
    // tap claimed; writeColorTap's depth re-test paints only the occlusion winner.
    int2 su = int2(0);
    int2 sv = int2(0);
    if (dilate) {
        faceInPlaneIsoSteps(faceId, su, sv);
    }
    for (int sy = 0; sy < n; ++sy) {
        for (int sx = 0; sx < n; ++sx) {
            const float2 src = float2(localId) + float2(float(sx), float(sy)) * inv;
            const int2 p = base + roundHalfUp(D * src);
#if IR_STORE_WINNER_ELECTION
            writeColorTapCardinalWinner(
                p, voxelDistance, voxelColor, packedEntityId, voxelIndex, canvasSize,
                distanceScratch, perAxisWinnerIds, triangleCanvasColors,
                triangleCanvasDistances, triangleCanvasEntityIds
            );
            if (dilate) {
                writeColorTapCardinalWinner(
                    p + su, voxelDistance, voxelColor, packedEntityId, voxelIndex, canvasSize,
                    distanceScratch, perAxisWinnerIds, triangleCanvasColors,
                    triangleCanvasDistances, triangleCanvasEntityIds
                );
                writeColorTapCardinalWinner(
                    p - su, voxelDistance, voxelColor, packedEntityId, voxelIndex, canvasSize,
                    distanceScratch, perAxisWinnerIds, triangleCanvasColors,
                    triangleCanvasDistances, triangleCanvasEntityIds
                );
                writeColorTapCardinalWinner(
                    p + sv, voxelDistance, voxelColor, packedEntityId, voxelIndex, canvasSize,
                    distanceScratch, perAxisWinnerIds, triangleCanvasColors,
                    triangleCanvasDistances, triangleCanvasEntityIds
                );
                writeColorTapCardinalWinner(
                    p - sv, voxelDistance, voxelColor, packedEntityId, voxelIndex, canvasSize,
                    distanceScratch, perAxisWinnerIds, triangleCanvasColors,
                    triangleCanvasDistances, triangleCanvasEntityIds
                );
            }
#else
            writeColorTap(
                p, voxelDistance, voxelColor, packedEntityId, canvasSize,
                distanceScratch, triangleCanvasColors, triangleCanvasDistances,
                triangleCanvasEntityIds
            );
            if (dilate) {
                writeColorTap(
                    p + su, voxelDistance, voxelColor, packedEntityId, canvasSize,
                    distanceScratch, triangleCanvasColors, triangleCanvasDistances,
                    triangleCanvasEntityIds
                );
                writeColorTap(
                    p - su, voxelDistance, voxelColor, packedEntityId, canvasSize,
                    distanceScratch, triangleCanvasColors, triangleCanvasDistances,
                    triangleCanvasEntityIds
                );
                writeColorTap(
                    p + sv, voxelDistance, voxelColor, packedEntityId, canvasSize,
                    distanceScratch, triangleCanvasColors, triangleCanvasDistances,
                    triangleCanvasEntityIds
                );
                writeColorTap(
                    p - sv, voxelDistance, voxelColor, packedEntityId, canvasSize,
                    distanceScratch, triangleCanvasColors, triangleCanvasDistances,
                    triangleCanvasEntityIds
                );
            }
#endif
        }
    }
}
#endif

// 12 B per voxel — must match C_Voxel layout in
// engine/render/include/irreden/render/components/component_voxel.hpp.
struct Voxel {
    uint colorPacked;
    uint materialFlagBone;
    uint reserved;
};

// Textures 0/1/2 are the colour, distance, and entity-id outputs, so the fog
// grid binds at [[texture(3)]]; the texture + observers are passed into
// ir_voxel_face_select.metal's shared functions as arguments.

kernel void IR_STAGE2_KERNEL_NAME(
    constant FrameDataVoxelToTrixel& frameData [[buffer(7)]],
    device SourceVoxelFaces& sourceFaces [[buffer(8)]],
    device const float4* positions [[buffer(5)]],
    device const Voxel* voxels [[buffer(6)]],
    device const uint2* entityIds [[buffer(13)]],
    device const uint* compactedVoxelIndices [[buffer(25)]],
    device const IndirectDispatchParamsRO& indirectParams [[buffer(26)]],
    device const atomic_int* distanceScratch [[buffer(16)]],
    texture2d<float, access::write> triangleCanvasColors [[texture(0)]],
    texture2d<int, access::write> triangleCanvasDistances [[texture(1)]],
    texture2d<uint, access::write> triangleCanvasEntityIds [[texture(2)]],
    texture2d<uint, access::read> canvasFogOfWar [[texture(3)]],
    constant FogObserverData& fogObservers [[buffer(27)]],
    device atomic_uint* perAxisWinnerIds [[buffer(28)]],
    uint3 groupId [[threadgroup_position_in_grid]],
    uint3 localId3 [[thread_position_in_threadgroup]]
) {
#if IR_PER_AXIS_PASS
    const uint compactedIdx =
        perAxisDispatchEntry(groupId.xy, indirectParams.numGroupsX, localId3.x);
    if (compactedIdx >= indirectParams.visibleCount) return;
#else
    const int microSliceCount = voxelDispatchMicroSliceCount(
        frameData.voxelRenderOptions.x, frameData.voxelRenderOptions.y);
    const uint2 dispatchLane = voxelDispatchLane(
        groupId.x + groupId.y * indirectParams.numGroupsX,
        groupId.z, localId3.z, uint(microSliceCount));
    const uint compactedIdx = dispatchLane.x;
    if (compactedIdx >= indirectParams.visibleCount) return;
    const int zIdx = int(dispatchLane.y);
    if (zIdx >= microSliceCount) return;
#endif

    const uint voxelIndex = compactedVoxelIndices[compactedIdx];
    const float4 voxelPosition = positions[voxelIndex];
    float4 voxelColor = unpackColor(voxels[voxelIndex].colorPacked);
    if (voxelColor.a == 0.0) {
        return;
    }
#if IR_PER_AXIS_PASS
    const int axis = frameData.perAxisRoute - 1;
    const int slot = perAxisVisibleSlot(frameData.visibleFaceIds, axis);
    const int faceSelectRoute = frameData.perAxisRoute;
#else
    const uint2 localId = localId3.xy;
    const int slot = localIDToFace_2x3(localId);
    const int faceSelectRoute = 0;
#endif
    int faceId = frameData.visibleFaceIds[slot];

    const int2 canvasSize = frameData.canvasSizePixels;
    // Pack the per-voxel priority tier (low 2 bits of Voxel.reserved) into
    // the top 2 bits of the stored entity id via the shared carrier chokepoint.
    // Default reserved == 0 ⇒ id unchanged. Read by f_trixel_to_framebuffer as the
    // per-trixel tier; masked off by every id reader (decodeEntityId).
    uint2 packedEntityId =
        encodeEntityIdWithPriority(entityIds[voxelIndex], voxels[voxelIndex].reserved & 0x3u);

    const bool reVoxelize = frameData.visibleFaceIds.w != 0;

    const uint flagsByte = (voxels[voxelIndex].materialFlagBone >> 8u) & 0xFFu;

    // Face selection — the visible-triplet × exposed-mask gate, the
    // silhouette-riser flip + dual-emit predicate, and the fog cut-face
    // widening — is shared with stage 1 via ir_voxel_face_select.metal: both
    // stages key their taps off ONE definition, so the colour tap cannot desync
    // from the distance tap. The own-column drop is NOT repeated here — stage 1
    // drops those voxels' distances on every route, so the depth re-test in
    // writeColorTap rejects their colour taps.
    const VoxelFaceSelect sel = selectVoxelFace(
        canvasFogOfWar, fogObservers, faceId, reVoxelize,
        voxels[voxelIndex].reserved, flagsByte, voxelPosition,
        faceSelectRoute, frameData.isDetachedCanvas,
        frameData.detachedWorldReceive, frameData.detachedViewToWorld,
        frameData.fogCeilingEnabled.x
    );
    if (!sel.keepFace) return;
    faceId = sel.faceId;
    const int riserFlip = sel.riserFlip;
    // A face kept ONLY by the fog cut rule is the interior cross-section wall —
    // fold the flag into the id (bit 29) AFTER the priority encode (which strips
    // it via kEntityIdHighWordMask) so LIGHTING_TO_TRIXEL force-lights it.
    // Non-cut ⇒ id unchanged.
    packedEntityId = encodeEntityIdCutFace(packedEntityId, sel.isCutFace);
    // Reserved bit 3 (kFogBody) marks a fog BODY and bits 11:4 carry its
    // reveal factor: fold both into the id (bit 28, bits 27:20) so
    // FOG_TO_TRIXEL paints every pixel of the body at that one factor.
    packedEntityId = encodeEntityIdFogBody(
        packedEntityId,
        (voxels[voxelIndex].reserved & (1u << 3u)) != 0u,
        (voxels[voxelIndex].reserved >> 4u) & 0xFFu
    );

#if IR_PER_AXIS_PASS
    // Mirrors stage 1's per-axis geometry exactly so the color/entity-id tap
    // lands on the same single store cell + depth the distance tap did: the
    // cell and key derive through the SAME shared helper and the one
    // perAxisStoreFrame. The store holds one cell per face; the framebuffer
    // scatter reconstructs the deformed face quad. The own-column fog clip is
    // not repeated: stage 1 dropped those faces' distances and election, so the
    // winner guard rejects them.
    if ((faceId >> 1) != axis) return;
    const int2 perAxisBase = frameData.perAxisStoreFrame.xy;
    int voxelDistance;
    const int3 facePos =
        perAxisStoreFacePos(
            voxelPosition, faceId, slot, axis, riserFlip, frameData.perAxisStoreFrame.z,
            voxelDistance
        );
    writeColorTapPerAxis(
        perAxisBase + pos3DtoPos2DIso(facePos), voxelDistance, voxelColor,
        packedEntityId, voxelIndex, canvasSize, distanceScratch, perAxisWinnerIds,
        triangleCanvasColors, triangleCanvasDistances, triangleCanvasEntityIds
    );
#else
    const bool bothPolaritiesExposed = sel.bothPolaritiesExposed;
    const int cardinalIndex = rasterYawCardinalIndex(frameData.rasterYaw);
    const bool dilateRevox = frameData.visibleFaceIds.w == 1;

    // Per-slot 2x2 deformation matrix packed column-major: `.xy` = column 0,
    // `.zw` = column 1.
    if (frameData.isDetachedCanvas > 0.5 && !reVoxelize) {
        if (any(int2(localId) != faceOffset_2x3(slot, 0))) return;
        if (frameData.isDetachedCanvas > 1.5f) {
            if (zIdx != 0) return;
            const uint index = atomic_fetch_add_explicit(&sourceFaces.count, 1u, memory_order_relaxed);
            // Bound actual emitted positions, including GPU-authored geometry.
            if (sourceFacePositionFinite(voxelPosition.xyz)) {
                atomic_fetch_max_explicit(&sourceFaces.maxAbsPositionBits,
                    sourceFacePositionMagnitudeBits(voxelPosition.xyz), memory_order_relaxed);
            } else {
                atomic_fetch_or_explicit(&sourceFaces.depthInvalid, 1u, memory_order_relaxed);
            }
            atomic_fetch_max_explicit(&sourceFaces.maxPriority,
                decodePriority(packedEntityId), memory_order_relaxed);

            sourceFaces.faces[index].centerAndFace = float4(voxelPosition.xyz, float(faceId));
            sourceFaces.faces[index].color = voxelColor;
            sourceFaces.faces[index].directSunAndExposure = float4(0.0);
            sourceFaces.faces[index].worldCenterAndAO = float4(0.0);
            sourceFaces.faces[index].owner = uint4(packedEntityId, 0u, 0u);
            // Unique source keys make coplanar draw ownership independent of append order.
            const uint order = 128u + index * kFaceSortRecordWords;
            atomic_store_explicit(&perAxisWinnerIds[order], voxelIndex * 3u + uint(slot), memory_order_relaxed);
            atomic_store_explicit(&perAxisWinnerIds[order + 1u], index, memory_order_relaxed);
            atomic_store_explicit(&perAxisWinnerIds[order + 2u], 0u, memory_order_relaxed);
            atomic_store_explicit(&perAxisWinnerIds[order + 3u], 0u, memory_order_relaxed);
            atomic_fetch_add_explicit(&perAxisWinnerIds[1u], 1u, memory_order_relaxed);
            return;
        }
        const int density = frameData.voxelRenderOptions.x != 0 ? max(frameData.voxelRenderOptions.y, 1) : 1;
        const DetachedFaceFootprint face = detachedFaceFootprint(
            voxelPosition.xyz, faceId, density, zIdx,
            float2x2(frameData.faceDeform[0].xy, frameData.faceDeform[0].zw),
            float2x2(frameData.faceDeform[1].xy, frameData.faceDeform[1].zw),
            frameData.voxelDepthAxis.xyz,
            trixelFrameOffset(frameData.trixelCanvasOffsetZ1, frameData.frameCanvasOffset, frameData.voxelRenderOptions)
        );
        const int parity = localTrixelOriginParity(frameData.trixelCanvasOffsetZ1);
        for (int y = max(face.lo.y, 0); y <= min(face.hi.y, frameData.canvasSizePixels.y - 1); ++y) {
            for (int x = max(face.lo.x, 0); x <= min(face.hi.x, frameData.canvasSizePixels.x - 1); ++x) {
                const int2 pixel = int2(x, y);
                const int depth = detachedFaceSampleDepth(face, pixel, parity, slot);
                if (depth == kDetachedFaceMissDepth) continue;
#if IR_STORE_WINNER_ELECTION
                writeColorTapCardinalWinner(pixel, depth, voxelColor, packedEntityId, voxelIndex, canvasSize, distanceScratch, perAxisWinnerIds, triangleCanvasColors, triangleCanvasDistances, triangleCanvasEntityIds);
#else
                writeColorTap(pixel, depth, voxelColor, packedEntityId, canvasSize, distanceScratch, triangleCanvasColors, triangleCanvasDistances, triangleCanvasEntityIds);
#endif
            }
        }
        return;
    }

    const float2x2 D = float2x2(
        frameData.faceDeform[slot].xy,
        frameData.faceDeform[slot].zw
    );

    if (frameData.isDetachedCanvas <= 0.5 && frameData.residualYaw == 0.0) {
        packedEntityId = encodeEntityIdCardinalVoxel(packedEntityId);
        if (isIntegerLatticeVoxelPosition(voxelPosition.xyz)) {
            packedEntityId = encodeEntityIdCardinalVoxelLattice(packedEntityId);
        }
    }

    // Depth-only shadow-feeder path — mirror of c_voxel_to_trixel_stage_2_body.glsl.
    // On the cardinal single-canvas world route, a voxel whose cardinal iso
    // position lies outside the un-widened visible viewport but inside the
    // shadow-feeder-widened cull is an off-screen SHADOW FEEDER: it only casts
    // sun shadows via stage 1's distance bake and is never displayed/lit/picked.
    // Stage 1 supplies depth for the sun bake. The four-iso-pixel
    // margin covers the two-pixel footprint and AO's two-pixel neighbour
    // reach. A four-pixel staircase probe can reach unmarked feeder depth
    // at the low-y edge and miss a return on a fractional or cut voxel.
    // With sun shadows off visibleIsoBounds equals cullIsoMin/Max so nothing is
    // skipped.
    //
    // Why no on-screen pixel resolves from a feeder (measured on the GL twin —
    // not a proof): on this route stage 1's write set per voxel is
    // base + {0,1} x {0,1,2}, i.e. reach +1 texel in x and +2 in y from the
    // classify centre and 0 toward -x/-y, and visibleIsoBounds carries a
    // +4-iso-px margin (kGpuMargin) that covers it with 2-3 texels of slack.
    // KEEP IN SYNC: widening the emit hull past that reach — or narrowing
    // kGpuMargin — reopens the gap. scripts/feeder-margin-verify.py is the
    // executed gate (GL host; this shader is the mirror).
    //
    // On Metal the "stage 1 writes its depth" premise needs one more step:
    // stage 1's atomics land in the image-atomic scratch buffer, not the
    // texture, and this skip means the winner tap never materializes a feeder
    // texel. The driver calls RenderDevice::resolveImageAtomicScratch on the
    // distance texture right after the feeder dispatch, so trixelDistances
    // carries the ring by the time any texture reader runs. Keep the two
    // together: dropping the resolve silently empties the ring for the bake,
    // AO, and the distance Hi-Z.
    if (frameData.residualYaw == 0.0f && frameData.isDetachedCanvas < 0.5f) {
        int3 feederPos = roundHalfUp(voxelPosition.xyz);
        if (cardinalIndex != 0) {
            // Plain cardinal rotation — no lower-corner shift;
            // mirrors the compact cull and the stage-1 store.
            feederPos = rotateCardinalZ(feederPos, cardinalIndex);
        }
        // One definition with the compact cull's Step-B classify
        // (isShadowFeederIso, ir_iso_common.metal) so the skip and the
        // classification cannot drift. The predicate re-tests the two route
        // terms — provably true inside this gate; the gate itself stays as the
        // cheap early-out that avoids the cardinal projection above.
        if (isShadowFeederIso(
                pos3DtoPos2DIso(feederPos),
                frameData.visibleIsoBounds,
                frameData.residualYaw,
                frameData.isDetachedCanvas
        )) {
            return;
        }
    }

    if (frameData.voxelRenderOptions.x == 0) {
        // roundHalfUp mirrors stage 1's cell resolution exactly — hardware
        // round() ties are implementation-defined, and a mismatch here makes
        // writeColorTap's depth re-test reject the tap at tie positions.
        int3 voxelPositionInt = roundHalfUp(voxelPosition.xyz);
        if (cardinalIndex != 0) {
            // Plain cardinal rotation — no lower-corner shift;
            // MUST mirror stage 1's store cell bit-identically.
            voxelPositionInt = rotateCardinalZ(voxelPositionInt, cardinalIndex);
        }
        // Detached entities project occlusion depth onto the entity-rotated
        // iso axis; world/GRID keeps the fixed (1,1,1) via pos3DtoDistance.
        // MUST mirror stage 1's distance-tap depth or the re-test in
        // writeColorTap rejects the tap.
        const int rawDepth = frameData.isDetachedCanvas > 0.5f
            ? isoDepthAlongAxis(voxelPositionInt, frameData.voxelDepthAxis.xyz)
            : pos3DtoDistance(voxelPositionInt);
        const int voxelDistance = encodeDepthWithFace(rawDepth, slot, riserFlip);
        const int2 base =
            trixelFrameOffset(
                frameData.trixelCanvasOffsetZ1,
                frameData.frameCanvasOffset,
                frameData.voxelRenderOptions
            ) +
            pos3DtoPos2DIso(voxelPositionInt);
        emitDeformedFace(
            base,
            D,
            voxelDistance,
            voxelColor,
            packedEntityId,
            localId,
            frameData.isDetachedCanvas > 0.5f,
            faceId,
            dilateRevox,
            canvasSize,
            distanceScratch,
            triangleCanvasColors,
            triangleCanvasDistances,
            triangleCanvasEntityIds
#if IR_STORE_WINNER_ELECTION
            , voxelIndex
            , perAxisWinnerIds
#endif
        );
        return;
    }

    const int subdivisions = max(frameData.voxelRenderOptions.y, 1);
    const int u = zIdx / subdivisions;
    const int v = zIdx % subdivisions;

    const float3 voxelPositionAligned = snapNearIntegerVoxelPosition(voxelPosition.xyz);
    const int3 voxelPositionFixed = roundHalfUp(voxelPositionAligned * float(subdivisions));
    const int2 frameOffsetFixed = trixelFrameOffset(
        frameData.trixelCanvasOffsetZ1,
        frameData.frameCanvasOffset,
        frameData.voxelRenderOptions
    );

    // View-space micro position at non-zero cardinals — byte-identical mirror
    // of stage 1's form (rotate the CELL origin + FACE ID, then run cardinal-0
    // face math); the colour tap desyncs from the distance if the two stages
    // disagree here.
    int3 viewCellFixed = voxelPositionFixed;
    int viewFaceId = faceId;
    if (cardinalIndex != 0) {
        // Plain cardinal rotation — no lower-corner shift; mirrors
        // stage 1's subdivided branch bit-identically.
        viewCellFixed = rotateCardinalZ(voxelPositionFixed, cardinalIndex);
        viewFaceId = rotateFaceIdCardinalZ(faceId, cardinalIndex);
    }
    const int3 microPositionFixed =
        faceMicroPositionFixed6(viewFaceId, viewCellFixed, u, v, subdivisions);
    // Detached: mirror stage 1's entity-rotated occlusion axis; depth is in
    // subdivision units on both branches so the encode is the same.
    const int depthBase = frameData.isDetachedCanvas > 0.5f
        ? isoDepthAlongAxis(microPositionFixed, frameData.voxelDepthAxis.xyz)
        : pos3DtoDistance(microPositionFixed);
    const int voxelDistance = encodeDepthWithFace(depthBase, slot, riserFlip);
    const int2 base = frameOffsetFixed + pos3DtoPos2DIso(microPositionFixed);
    emitDeformedFace(
        base,
        D,
        voxelDistance,
        voxelColor,
        packedEntityId,
        localId,
        frameData.isDetachedCanvas > 0.5f,
        viewFaceId,
        dilateRevox,
        canvasSize,
        distanceScratch,
        triangleCanvasColors,
        triangleCanvasDistances,
        triangleCanvasEntityIds
#if IR_STORE_WINNER_ELECTION
        , voxelIndex
        , perAxisWinnerIds
#endif
    );

    // Both-exposed dual emit — mirror of stage 1's opposite-face emit so the
    // colour tap lands on the riser plane's pixels too.
    // `viewFaceId ^ 1` after rotation == rotating the opposite face, since
    // rotateFaceIdCardinalZ maps opposite-face pairs to opposite-face pairs.
    if (bothPolaritiesExposed) {
        const int3 microOpposite =
            faceMicroPositionFixed6(viewFaceId ^ 1, viewCellFixed, u, v, subdivisions);
        const int depthOpposite = frameData.isDetachedCanvas > 0.5f
            ? isoDepthAlongAxis(microOpposite, frameData.voxelDepthAxis.xyz)
            : pos3DtoDistance(microOpposite);
        // Mirror of stage 1: the opposite plane is the non-triplet polarity.
        const int distanceOpposite = encodeDepthWithFace(depthOpposite, slot, riserFlip ^ 1);
        const int2 baseOpposite = frameOffsetFixed + pos3DtoPos2DIso(microOpposite);
        emitDeformedFace(
            baseOpposite,
            D,
            distanceOpposite,
            voxelColor,
            packedEntityId,
            localId,
            frameData.isDetachedCanvas > 0.5f,
            viewFaceId ^ 1,
            dilateRevox,
            canvasSize,
            distanceScratch,
            triangleCanvasColors,
            triangleCanvasDistances,
            triangleCanvasEntityIds
#if IR_STORE_WINNER_ELECTION
            , voxelIndex
            , perAxisWinnerIds
#endif
        );
    }
#endif
}
