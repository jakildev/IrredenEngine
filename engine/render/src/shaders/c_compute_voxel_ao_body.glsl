// Four face-tangent depth samples approximate local ambient visibility.
// Contributions require mutually facing surfaces and decay with separation.
// Unmarked single-canvas receivers use the tilt-aware resample to suppress
// staircase AO. Integer-lattice marked cardinal voxel receivers use exact
// world occupancy.

layout(local_size_x = 16, local_size_y = 16, local_size_z = 1) in;

#include "ir_iso_common.glsl"
#include "ir_cardinal_voxel_receiver.glsl"
#include "ir_per_axis_lighting.glsl"
#include "ir_per_axis_cell_dispatch.glsl"
#if IR_AO_SHAPE_RECEIVER
#include "ir_shape_data.glsl"
#endif

// Same threshold LIGHTING_TO_TRIXEL uses for "empty pixel" — encoded
// distances >= 65535 mean the clear value was never overwritten.
const int kEmptyDistanceEncoded = 65535;

const float kAORadiusSquared = 4.0;
// Rejects a neighbour decoded onto the receiver's own position (zero
// separation has no direction to weight and would divide by zero).
const float kAOMinDistanceSquared = 1.0e-6;
// A monotone staircase returns to the receiver's own face one cell beyond
// a different-face step, ~1 voxel further out along the receiver normal; a
// coplanar same-face blip (d ~ 0) is not a staircase and keeps its AO.
// Chosen empirically against measured staircase captures, not derived from
// voxel geometry; any value strictly between a coplanar return (d ~ 0) and
// the next tread (d ~ 1) works.
const float kAOStaircaseStepHeight = 0.5;

#include "ir_frame_data_voxel_to_trixel.glsl"

// Only `aoEnabled` is read by this shader.
#include "ir_sun_frame_data.glsl"

layout(r32i, binding = 0) readonly uniform iimage2D trixelDistances;
layout(rgba8, binding = 1) writeonly uniform image2D canvasAO;
layout(r32i, binding = 2) readonly uniform iimage2D perAxisDistancesX;
layout(r32i, binding = 3) readonly uniform iimage2D perAxisDistancesY;
layout(r32i, binding = 4) readonly uniform iimage2D perAxisDistancesZ;
layout(rg32ui, binding = 5) readonly uniform uimage2D trixelEntityIds;

const int kLightOcclusionGridSize = 256;
const int kLightOcclusionGridHalfExtent = 128;
layout(std430, binding = 28) readonly buffer LightOcclusionGrid {
    ivec4 occlusionWorldOrigin;
    uint occlusionBits[];
};

// Per-axis compacted occupied-cell list + per-axis indirect-args region.
// On the per-axis path the dispatch runs over the compacted cells and each
// cell's canvas pixel is recovered from its linear index. Bound per axis via
// bindRange (offsets into the three axis regions).
layout(std430, binding = 25) readonly buffer PerAxisCellCompacted {
    uint compactedCells[];
};
layout(std430, binding = 26) readonly buffer PerAxisCellIndirect {
    uint cellDrawArgs[];
};

#if IR_AO_SHAPE_RECEIVER
layout(std140, binding = 23) uniform AOShapeReceiverFrame {
    ShapeProjectionData receiverFrame;
};
layout(std430, binding = 22) readonly buffer AOShapeOwners {
    uint aoShapeOwners[];
};
layout(std430, binding = 30) readonly buffer AOShapeTiles {
    ShapeTileDescriptor aoShapeTiles[];
};
#endif

// The single canvas holds continuous-yaw SDF/text depth at a residual yaw
// (voxels move to the per-axis canvases), so it needs the smooth-yaw inverse,
// like the sun-shadow, lighting and fog receivers; the cardinal inverse would
// return residual-rotated positions that read a flat face as creased.
// IR_AO_SMOOTH_YAW selects the inverse at compile time: COMPUTE_VOXEL_AO
// dispatches the c_compute_voxel_ao_smooth_yaw variant exactly when the
// uploaded residualYaw is non-zero.
vec3 singleCanvasPixelToWorld3D(ivec2 pixel, int rawDepth, int cardinalIndex) {
#if IR_AO_SHAPE_RECEIVER
    const bool smoothMode = receiverFrame.voxelRenderOptions.x != 0 &&
                            receiverFrame.voxelRenderOptions.y > 1;
    const bool finiteCoverage = receiverFrame.finiteCoverage != 0;
    uint shapeOwnerKey = 0xffffffffu;
    if (finiteCoverage && receiverFrame.shapeCount > 0) {
        shapeOwnerKey = aoShapeOwners[
            uint(pixel.y * receiverFrame.canvasSize.x + pixel.x)
        ];
    }
    const bool shapeOwned = shapeOwnerKey != 0xffffffffu &&
                            aoShapeTiles[
                                shapeOwnerKey / kShapeSamplesPerTile
                            ].shapeIndex >= 0;
    // AO reconstructs a world position, so it removes the lattice offset
    // before either cardinal or smooth-yaw inverse maps the stored depth.
    rawDepth = cardinalShapeReceiverDepth(
        rawDepth,
        receiverFrame.voxelRenderOptions.y,
        shapeOwned,
        smoothMode && receiverFrame.smoothYawEnabled == 0,
        finiteCoverage
    );
#endif
    if (spatialViewEnabled(cameraViewRotation))
        return trixelCanvasPixelToWorld3DSpatial(pixel, rawDepth, trixelCanvasOffsetZ1, frameCanvasOffset, voxelRenderOptions, cameraViewRotation);
#if IR_AO_SMOOTH_YAW
    return trixelCanvasPixelToWorld3DSmoothYaw(
        pixel, rawDepth, trixelCanvasOffsetZ1, frameCanvasOffset, voxelRenderOptions, visualYaw
    );
#else
    return trixelCanvasPixelToWorld3D(
        pixel, rawDepth, trixelCanvasOffsetZ1, frameCanvasOffset, voxelRenderOptions, cardinalIndex
    );
#endif
}

bool voxelOcclusionCellCovered(ivec3 worldCell) {
    const ivec3 local = worldCell - occlusionWorldOrigin.xyz;
    const int halfExtent = kLightOcclusionGridHalfExtent;
    return !any(lessThan(local, ivec3(-halfExtent))) &&
           !any(greaterThanEqual(local, ivec3(halfExtent)));
}

bool voxelOcclusionGetBit(ivec3 worldCell) {
    if (!voxelOcclusionCellCovered(worldCell)) return false;
    const ivec3 local = worldCell - occlusionWorldOrigin.xyz;
    const uvec3 cell = uvec3(local + ivec3(kLightOcclusionGridHalfExtent));
    const uint flatIndex =
        (cell.z * uint(kLightOcclusionGridSize) + cell.y) *
        uint(kLightOcclusionGridSize) + cell.x;
    const uint bits = occlusionBits[flatIndex >> 5u];
    return ((bits >> (flatIndex & 31u)) & 1u) != 0u;
}

int loadPerAxisDistance(int axis, ivec2 pixel) {
    if (axis == 0) return imageLoad(perAxisDistancesX, pixel).x;
    if (axis == 1) return imageLoad(perAxisDistancesY, pixel).x;
    return imageLoad(perAxisDistancesZ, pixel).x;
}

bool contactGridCoversFace(vec3 receiverOrigin, int receiverFaceId, ivec3 t1, ivec3 t2) {
    const ivec3 tangents[4] = ivec3[4](t1, -t1, t2, -t2);
    for (int i = 0; i < 4; ++i) {
        const int candidateFaceId = perAxisContactFaceId(tangents[i]);
        const vec3 candidateOrigin =
            perAxisContactCandidateOrigin(receiverOrigin, receiverFaceId, tangents[i]);
        const vec3 ownerCell = candidateOrigin - float(candidateFaceId & 1) *
            faceOutOfPlaneUnitAxis(candidateFaceId >> 1);
        if (!voxelOcclusionCellCovered(roundHalfUp(ownerCell))) return false;
    }
    return true;
}

float crossAxisContactOcclusion(
    vec3 receiverOrigin,
    int receiverFaceId,
    ivec3 tangent
) {
    const int candidateFaceId = perAxisContactFaceId(tangent);
    const vec3 candidateOrigin =
        perAxisContactCandidateOrigin(receiverOrigin, receiverFaceId, tangent);
    const vec3 ownerCell = candidateOrigin - float(candidateFaceId & 1) *
        faceOutOfPlaneUnitAxis(candidateFaceId >> 1);
    if (!voxelOcclusionGetBit(roundHalfUp(ownerCell))) return 0.0;

    const vec3 separation = perAxisFaceCenter(candidateOrigin, candidateFaceId) -
                            perAxisFaceCenter(receiverOrigin, receiverFaceId);
    const float distanceSquared = dot(separation, separation);
    if (distanceSquared <= kAOMinDistanceSquared || distanceSquared >= kAORadiusSquared)
        return 0.0;
    const float receiverFacing = max(
        dot(separation, vec3(faceOutwardNormal6I(receiverFaceId))), 0.0
    );
    const float occluderFacing = max(
        dot(-separation, vec3(faceOutwardNormal6I(candidateFaceId))), 0.0
    );
    const float facing = receiverFacing * occluderFacing;
    if (facing <= 0.0) return 0.0;
    const float rangeWeight = 1.0 - distanceSquared / kAORadiusSquared;
    return facing / distanceSquared * rangeWeight * rangeWeight;
}

float crossAxisContactOcclusionFromStore(
    vec3 receiverOrigin,
    int receiverFaceId,
    ivec3 tangent,
    ivec2 storeSize
) {
    const int candidateFaceId = perAxisContactFaceId(tangent);
    const vec3 candidateOrigin =
        perAxisContactCandidateOrigin(receiverOrigin, receiverFaceId, tangent);
    const ivec2 candidateCell =
        perAxisFaceOriginToStoreCell(candidateOrigin, perAxisStoreFrame);
    if (!isInsideCanvas(candidateCell, storeSize)) return 0.0;

    const int encoded = loadPerAxisDistance(candidateFaceId >> 1, candidateCell);
    if (encoded == 0x7FFFFFFF) return 0.0;
    const int recoveredFaceId = visibleFaceIds[decodeSlot(encoded)] ^ decodeFlipPerAxis(encoded);
    if (recoveredFaceId != candidateFaceId) return 0.0;

    const vec3 recoveredOrigin = perAxisCellToWorld3DSubCell(
        candidateCell, encoded, recoveredFaceId, perAxisStoreFrame
    );
    const vec3 originError = recoveredOrigin - candidateOrigin;
    if (dot(originError, originError) > 0.004) return 0.0;

    const vec3 separation = perAxisFaceCenter(recoveredOrigin, recoveredFaceId) -
                            perAxisFaceCenter(receiverOrigin, receiverFaceId);
    const float distanceSquared = dot(separation, separation);
    if (distanceSquared <= kAOMinDistanceSquared || distanceSquared >= kAORadiusSquared)
        return 0.0;
    const float receiverFacing = max(
        dot(separation, vec3(faceOutwardNormal6I(receiverFaceId))), 0.0
    );
    const float occluderFacing = max(
        dot(-separation, vec3(faceOutwardNormal6I(recoveredFaceId))), 0.0
    );
    const float facing = receiverFacing * occluderFacing;
    if (facing <= 0.0) return 0.0;
    const float rangeWeight = 1.0 - distanceSquared / kAORadiusSquared;
    return facing / distanceSquared * rangeWeight * rangeWeight;
}

void main() {
    const ivec2 size = imageSize(trixelDistances);
    ivec2 pixel;
    if (perAxisRoute != 0) {
        // Indirect dispatch over the compacted occupied-cell list, folded into
        // a capped 2-D workgroup grid by c_per_axis_cell_finalize; recover the
        // flat group index the same way c_voxel_visibility_compact does.
        const uint idx = perAxisCellInvocationIndex(
            gl_WorkGroupID.x, gl_WorkGroupID.y, gl_NumWorkGroups.x, gl_LocalInvocationIndex
        );
        if (idx >= cellDrawArgs[kDispatchArgsBaseUint + 3u]) {
            return;
        }
        pixel = perAxisCellPixel(compactedCells[idx], size.x);
    } else {
        pixel = ivec2(gl_GlobalInvocationID.xy);
        if (pixel.x >= size.x || pixel.y >= size.y) {
            return;
        }
    }

    int encoded = imageLoad(trixelDistances, pixel).x;
    // Per-axis canvas uses INT_MAX as empty sentinel; single-canvas uses 65535.
    const int kEmpty = (perAxisRoute != 0) ? 0x7FFFFFFF : kEmptyDistanceEncoded;
    if (encoded >= kEmpty) {
        imageStore(canvasAO, pixel, vec4(1.0, 0.0, 0.0, 0.0));
        return;
    }
    if (aoEnabled == 0) {
        imageStore(canvasAO, pixel, vec4(1.0, 0.0, 0.0, 0.0));
        return;
    }

    // The rasterizer writes the visible-triplet slot (0/1/2). Slot → world
    // FaceId via `visibleFaceIds[slot]` — single source of face metadata
    // shared with the raster, so AO's "step out of the surface" arithmetic
    // uses the actually-visible face's outward normal and tangents at every
    // cardinal.
    int slot = decodeSlot(encoded);
    // The riser-polarity flip selects the OPPOSITE same-axis face, so the
    // outward-normal step walks out of the true surface instead of into the
    // solid. The tangent pair is polarity-invariant (both branches cover NEG
    // and POS of each axis).
    int flip = decodeFlipRoute(encoded, perAxisRoute);
    int faceId = visibleFaceIds[slot] ^ flip;
    const bool spatialSingle = perAxisRoute == 0 && spatialViewEnabled(cameraViewRotation);
    if (spatialSingle) faceId = (slot * 2) ^ flip;
    // Shared decode helpers (ir_iso_common) own both encodings' bit layouts
    // (per-axis / single-canvas, and the flip carrier).
    int rawDepth = decodeDepthRoute(encoded, perAxisRoute);
    int cardinalIndex = rasterYawCardinalIndex(rasterYaw);
    // A per-axis canvas stores the world frame face-locally (perAxisRoute != 0),
    // so recover world-pos via isoPixelToPos3D; the single canvas stores an
    // iso pixel recovered by singleCanvasPixelToWorld3D.
    bool perAxis = perAxisRoute != 0;
    vec3 pos3D = perAxis
        ? perAxisCellToWorld3DSubCell(pixel, encoded, faceId, perAxisStoreFrame)
        : singleCanvasPixelToWorld3D(pixel, rawDepth, cardinalIndex);
    const bool cardinalFaceCanonicalVoxel = !perAxis && !spatialSingle &&
        isCardinalVoxelFaceCanonicalSurface(imageLoad(trixelEntityIds, pixel).xy);
    vec3 contactPos3D = pos3D;
    if (cardinalFaceCanonicalVoxel) {
        contactPos3D = vec3(roundHalfUp(
            cardinalVoxelSurfaceCenter(
                pixel,
                encoded,
                trixelCanvasOffsetZ1,
                frameCanvasOffset,
                voxelRenderOptions,
                cardinalIndex
            ) + 0.5 * faceOutOfPlaneUnitAxis(faceId >> 1)
        ));
    }

    // World-frame outward normal + in-plane tangents for the camera-visible
    // face this pixel rendered. The tangent step is rotated through
    // R_z(-rasterYaw) before iso projection so the neighbour-sample
    // direction lands on the canvas pixel that actually holds the
    // +tangent neighbour at this cardinal.
    vec3 worldOutward = vec3(faceOutwardNormal6I(faceId));
    if (spatialSingle) worldOutward = rotateByQuat(worldOutward, cameraViewRotation);
    ivec3 t1, t2;
    // The tangent sign doesn't matter (AO samples ±t1, ±t2), so both
    // polarities of a face axis share one pair.
    if (faceId == kFaceZNeg || faceId == kFaceZPos) {
        t1 = ivec3(1, 0, 0);
        t2 = ivec3(0, 1, 0);
    } else if (faceId == kFaceXNeg || faceId == kFaceXPos) {
        t1 = ivec3(0, 1, 0);
        t2 = ivec3(0, 0, 1);
    } else {
        // Y_NEG or Y_POS
        t1 = ivec3(1, 0, 0);
        t2 = ivec3(0, 0, 1);
    }

    int scale = effectiveTrixelSubdivisionScale(voxelRenderOptions);
    ivec2 deltaT1;
    ivec2 deltaT2;
    if (perAxis) {
        // Per-axis canvas is BASE-RESOLUTION: 1 cell = 1 world voxel.
        // A +/-1 cell step along each canvas axis is the +/-1 in-plane neighbour.
        deltaT1 = ivec2(1, 0);
        deltaT2 = ivec2(0, 1);
    } else {
        ivec3 t1View = cardinalIndex == 0 ? t1 : rotateCardinalZ(t1, cardinalIndex);
        ivec3 t2View = cardinalIndex == 0 ? t2 : rotateCardinalZ(t2, cardinalIndex);
        deltaT1 = pos3DtoPos2DIso(t1View) * scale;
        deltaT2 = pos3DtoPos2DIso(t2View) * scale;
    }

    const bool gridCoversContact = (perAxis || cardinalFaceCanonicalVoxel) &&
        contactGridCoversFace(contactPos3D, faceId, t1, t2);
    float occlusion = 0.0;
    if (gridCoversContact) {
        occlusion += crossAxisContactOcclusion(contactPos3D, faceId, t1);
        occlusion += crossAxisContactOcclusion(contactPos3D, faceId, -t1);
        occlusion += crossAxisContactOcclusion(contactPos3D, faceId, t2);
        occlusion += crossAxisContactOcclusion(contactPos3D, faceId, -t2);
    } else if (perAxis) {
        occlusion += crossAxisContactOcclusionFromStore(pos3D, faceId, t1, size);
        occlusion += crossAxisContactOcclusionFromStore(pos3D, faceId, -t1, size);
        occlusion += crossAxisContactOcclusionFromStore(pos3D, faceId, t2, size);
        occlusion += crossAxisContactOcclusionFromStore(pos3D, faceId, -t2, size);
    }
    if (cardinalFaceCanonicalVoxel && gridCoversContact) {
        const float ao = 1.0 - occlusion * 0.25;
        imageStore(canvasAO, pixel, vec4(ao, 0.0, 0.0, 0.0));
        return;
    }
    for (int dir = 0; dir < 4; ++dir) {
        ivec2 delta;
        if (dir == 0) delta = deltaT1;
        else if (dir == 1) delta = -deltaT1;
        else if (dir == 2) delta = deltaT2;
        else delta = -deltaT2;
        ivec2 samplePixel = pixel + delta;
        if (samplePixel.x < 0 || samplePixel.x >= size.x ||
            samplePixel.y < 0 || samplePixel.y >= size.y) continue;

        int neighbourEncoded = imageLoad(trixelDistances, samplePixel).x;
        if (neighbourEncoded >= kEmpty) continue;

        int neighbourFaceId = visibleFaceIds[decodeSlot(neighbourEncoded)] ^
            decodeFlipRoute(neighbourEncoded, perAxisRoute);
        if (spatialSingle) neighbourFaceId = (decodeSlot(neighbourEncoded) * 2) ^ decodeFlipSingle(neighbourEncoded);
        if (neighbourFaceId == faceId) continue;

        int neighbourRawDepth = decodeDepthRoute(neighbourEncoded, perAxisRoute);
        vec3 neighbourPos3D;
        if (perAxis) {
            neighbourPos3D = perAxisCellToWorld3DSubCell(samplePixel, neighbourEncoded, neighbourFaceId, perAxisStoreFrame);
        } else {
            neighbourPos3D = singleCanvasPixelToWorld3D(samplePixel, neighbourRawDepth, cardinalIndex);
        }

        vec3 separation = neighbourPos3D - pos3D;
        float distanceSquared = dot(separation, separation);
        if (distanceSquared <= kAOMinDistanceSquared || distanceSquared >= kAORadiusSquared) continue;

        // Both faces must look into the shared cavity: a convex edge (tread
        // top meeting its own riser) has one facing term <= 0 and drops out.
        float receiverFacing = max(dot(separation, worldOutward), 0.0);
        float occluderFacing = max(
            dot(-separation, spatialSingle ? rotateByQuat(vec3(faceOutwardNormal6I(neighbourFaceId)), cameraViewRotation) : vec3(faceOutwardNormal6I(neighbourFaceId))), 0.0
        );
        float facing = receiverFacing * occluderFacing;
        if (facing <= 0.0) continue;

        // Tilt-aware same-face resample. The concave corner where a
        // staircase tread meets the next riser and a genuine crease (the
        // L-prism notch) are locally identical — same normals, same relative
        // position — so the only screen-space signal is whether the surface
        // RETURNS to the receiver's own face one cell beyond the step: a
        // monotone staircase continues as the next tread (same slot, still in
        // front), whereas a real crease meets a multi-cell perpendicular wall
        // that does not. Single-canvas path only — a per-axis canvas holds a
        // single face, so its stair-step neighbours already fail the
        // different-face test. This remains for unmarked single-canvas
        // producers; integer-lattice marked attached-world GRID faces take
        // the canonical occupancy path above.
        if (!perAxis) {
            ivec2 beyondPixel = pixel + 2 * delta;
            if (beyondPixel.x >= 0 && beyondPixel.x < size.x &&
                beyondPixel.y >= 0 && beyondPixel.y < size.y) {
                int beyondEncoded = imageLoad(trixelDistances, beyondPixel).x;
                // "Returns to the receiver's own face" compares (slot, flip) —
                // a flipped cell one step beyond is not the receiver's surface.
                if (beyondEncoded < kEmpty && decodeSlot(beyondEncoded) == slot &&
                    decodeFlipSingle(beyondEncoded) == flip) {
                    vec3 beyondPos3D = singleCanvasPixelToWorld3D(
                        beyondPixel, decodeDepthSingle(beyondEncoded), cardinalIndex
                    );
                    if (dot(beyondPos3D - pos3D, worldOutward) > kAOStaircaseStepHeight) continue;
                }
            }
        }

        float rangeWeight = 1.0 - distanceSquared / kAORadiusSquared;
        occlusion += facing / distanceSquared * rangeWeight * rangeWeight;
    }

    float ao = 1.0 - occlusion * 0.25;
    imageStore(canvasAO, pixel, vec4(ao, 0.0, 0.0, 0.0));
}
