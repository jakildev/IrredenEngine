#include "ir_glsl_dialect.metal"
#include "ir_iso_common.metal"
#include "ir_cardinal_voxel_receiver.metal"
#include "ir_per_axis_lighting.metal"
#include "ir_per_axis_cell_dispatch.metal"
#include "ir_sdf_common.metal"
#if IR_SHAPE_RECEIVER
#include "ir_shape_data.metal"
#include "ir_shape_receiver.metal"
#include "ir_selected_shape_receiver.metal"
#include "../ir_receiver_face.glsl"
#endif
// FrameDataSun, the cascade PCF sampler, and the world-space
// worldSunShadowFactor() lookup — shared with c_lighting_to_trixel's detached
// world-receive path.
#include "ir_sun_face_query_layout.metal"
#include "ir_sun_shadow_sample.metal"
#include "ir_per_axis_shadow.metal"
#if IR_SHAPE_RECEIVER
#include "ir_shape_shadow_receiver.metal"
#endif

// Mirrors shaders/c_compute_sun_shadow.glsl.

constant int kEmptyDistanceEncoded = 65535;

// On the per-axis path this stage is dispatched indirectly over only each axis's
// OCCUPIED cells (compacted by the STAGE_1 per-axis pre-pass). compactedCells
// holds the occupied linear cell indices; cellDrawArgs carries visibleCount at
// [kDispatchArgsBaseUint + 3]. Unused on the single-canvas 2D path.

kernel void IR_SUN_SHADOW_KERNEL_NAME(
#if IR_SHAPE_RECEIVER
    constant ShapeProjectionData &receiverFrame [[buffer(23)]],
    device const ShapeDescriptor *receiverShapes [[buffer(20)]],
    device const uint *receiverOwners [[buffer(22)]],
    device const ShapeTileDescriptor *receiverTiles [[buffer(30)]],
#endif
    constant FrameDataVoxelToTrixel &frameData [[buffer(7)]],
    constant FrameDataSun &sunFrameData [[buffer(29)]],
    device const uint *sunDepthBuf [[buffer(28)]],
    texture2d<int, access::read> trixelDistances [[texture(0)]],
    texture2d<float, access::write> canvasSunShadow [[texture(1)]],
    texture2d<uint, access::read> trixelEntityIds [[texture(2)]],
    const device uint* compactedCells [[buffer(25)]],
    const device uint* cellDrawArgs [[buffer(26)]],
    uint3 globalId [[thread_position_in_grid]],
    uint3 groupId [[threadgroup_position_in_grid]],
    uint localIndex [[thread_index_in_threadgroup]],
    uint3 numGroups [[threadgroups_per_grid]]
) {
    int2 size = int2(
        int(trixelDistances.get_width()),
        int(trixelDistances.get_height())
    );
    int2 pixel;
    if (frameData.perAxisRoute != 0) {
        const uint idx = perAxisCellInvocationIndex(
            groupId.x, groupId.y, numGroups.x, localIndex
        );
        if (idx >= cellDrawArgs[kDispatchArgsBaseUint + 3u]) {
            return;
        }
        pixel = perAxisCellPixel(compactedCells[idx], size.x);
    } else {
        pixel = int2(globalId.xy);
        if (pixel.x >= size.x || pixel.y >= size.y) {
            return;
        }
    }

    int encoded = trixelDistances.read(uint2(pixel)).x;
    // Per-axis canvas uses INT_MAX as the empty sentinel; single-canvas uses 65535.
    // A single-canvas empty texel and (surface variant) a cardinal voxel
    // surface are left unwritten: lighting returns before sampling either on
    // the same frame. The invariant and its readers are listed in
    // system_compute_sun_shadow.hpp.
    if (encoded >= (frameData.perAxisRoute != 0 ? 0x7FFFFFFF : kEmptyDistanceEncoded)) {
        if (frameData.perAxisRoute != 0) {
            canvasSunShadow.write(float4(1.0, 0.0, 0.0, 0.0), uint2(pixel));
        }
        return;
    }
#if !IR_SHAPE_RECEIVER
    if (sunFrameData.shadowsEnabled == 0) {
        canvasSunShadow.write(float4(1.0, 0.0, 0.0, 0.0), uint2(pixel));
        return;
    }
#endif
#if IR_SKIP_CARDINAL_SURFACE
    if (isCardinalVoxelSurface(trixelEntityIds.read(uint2(pixel)).xy)) {
        return;
    }
#endif

    // Shared decode helpers (ir_iso_common) own both encodings' bit layouts
    // (per-axis / single-canvas, flip carrier).
    int rawDepth = decodeDepthRoute(encoded, frameData.perAxisRoute);
    int face = decodeSlot(encoded);
    int flip = decodeFlipRoute(encoded, frameData.perAxisRoute);
    int cardinalIndex = rasterYawCardinalIndex(frameData.rasterYaw);

    if (frameData.perAxisRoute != 0) {
        const int faceId = frameData.visibleFaceIds[face] ^ flip;
        const float3 faceOrigin = perAxisCellToWorld3DSubCell(
            pixel, encoded, faceId, frameData.perAxisStoreFrame
        );
        const float factor = sunFrameData.shadowsEnabled == 0 ? 1.0
            : perAxisSunShadowFactor(faceOrigin, faceId, sunFrameData, sunDepthBuf);
        canvasSunShadow.write(float4(factor, 0.0, 0.0, 0.0), uint2(pixel));
        return;
    }

    float3 pos3D;
    float3 normal;
    if (spatialViewEnabled(frameData.cameraViewRotation)) {
        pos3D = trixelCanvasPixelToWorld3DSpatial(pixel, rawDepth, frameData.trixelCanvasOffsetZ1, frameData.frameCanvasOffset, frameData.voxelRenderOptions, frameData.cameraViewRotation);
        normal = rotateByQuat(faceOutwardNormal(face), frameData.cameraViewRotation);
    } else if (frameData.residualYaw != 0.0) {
        // Smooth-yaw receive. While rotating, voxels leave the single canvas
        // (per-axis scatter) and its remaining SDF/text content is stored at the
        // FULL visualYaw with view-frame depth — recover with the matching smooth
        // inverse. The cardinal recovery would return a residual-rotated world pos
        // here and sample the sun map off the true surface. Mirrors GLSL.
        pos3D = trixelCanvasPixelToWorld3DSmoothYaw(
            pixel,
            rawDepth,
            frameData.trixelCanvasOffsetZ1,
            frameData.frameCanvasOffset,
            frameData.voxelRenderOptions,
            frameData.visualYaw
        );
        normal = rotateYawZInv(faceOutwardNormal(face), frameData.visualYaw);
    } else {
        int recoveryDepth = rawDepth;
#if IR_SHAPE_RECEIVER
        const bool smoothMode = receiverFrame.voxelRenderOptions.x != 0 &&
                                receiverFrame.voxelRenderOptions.y > 1;
        recoveryDepth = cardinalShapeReceiverDepth(
            rawDepth,
            receiverFrame.voxelRenderOptions.y,
            selectedShapeIndex(
                pixel, size.x, receiverFrame, receiverOwners, receiverTiles
            ) >= 0,
            smoothMode && receiverFrame.smoothYawEnabled == 0,
            receiverFrame.finiteCoverage != 0
        );
#endif
        pos3D = trixelCanvasPixelToWorld3D(
            pixel,
            recoveryDepth,
            frameData.trixelCanvasOffsetZ1,
            frameData.frameCanvasOffset,
            frameData.voxelRenderOptions,
            frameData.rasterYaw
        );
        // Rotate raster-frame face normal to world frame so normal bias and slope
        // bias are applied in the correct world-space direction at non-zero camera
        // yaw. No-op at yaw=0 (cardinalIndex=0). Matches the AO shader pattern.
        normal = rotateCardinalZInv(faceOutwardNormal(face), cardinalIndex);
    }
    // Riser-polarity flip: a flipped face's true outward normal is the
    // NEGATION of the slot-derived one — without it the normal bias pushes the
    // shadow sample INTO the caster and the riser reads fully sun-shadowed.
    // Negation commutes with the frame rotations above, so one flip covers
    // both recovery branches; flip == 0 everywhere on non-rotated content.
    if (flip != 0) {
        normal = -normal;
    }

    float receiverFace = 0.0;
#if IR_SHAPE_RECEIVER
    if (selectedShapeBoxReceiver(pixel, size.x, float2(pixel),
            receiverFrame, receiverShapes, receiverOwners, receiverTiles,
            false,
            pos3D, normal)) {
        receiverFace = encodeReceiverFace(normal);
    } else if (selectedShapeBoxUsesWorldFaceSlot(pixel, size.x,
                   receiverFrame, receiverShapes, receiverOwners, receiverTiles)) {
        normal = faceOutwardNormal6(frameData.visibleFaceIds[face] ^ flip);
        receiverFace = encodeReceiverFace(normal);
    }

#endif

    // Exact voxel receivers select cascades in world units, independent of
    // raster density. Shape and raster-origin paths retain their stored depth.
    float factor = 1.0;
    if (sunFrameData.shadowsEnabled != 0) {
        if (frameData.residualYaw == 0.0 && sunFrameData.sunBasisU.w != 0.0 &&
            decodeEntityIdCardinalVoxel(trixelEntityIds.read(uint2(pixel)).xy)) {
            const float3 surface = cardinalVoxelSurfaceCenter(
                pixel, encoded, frameData.trixelCanvasOffsetZ1, frameData.frameCanvasOffset,
                frameData.voxelRenderOptions, cardinalIndex);
            factor = worldSurfaceSunShadowFactor(surface, normal, pos3DtoDistance(surface),
                sunFrameData.sunCasterViewToWorld, sunFrameData, sunDepthBuf);
        } else {
#if IR_SHAPE_RECEIVER
            float3 shadowPosition;
            if (selectedShapeAnalyticShadowReceiver(pixel, size.x,
                    receiverFrame, receiverShapes, receiverOwners, receiverTiles,
                    shadowPosition))
                factor = worldSurfaceSunShadowFactor(shadowPosition, normal,
                    float(rawDepth), sunFrameData.sunCasterViewToWorld, sunFrameData, sunDepthBuf);
            else
#endif
                factor = worldSunShadowFactor(pos3D, normal, float(rawDepth), sunFrameData, sunDepthBuf);
        }
    }
    canvasSunShadow.write(float4(factor, 0.0, 0.0, receiverFace), uint2(pixel));
}
