#version 450 core

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

#include "ir_iso_common.glsl"
#include "ir_per_axis_lighting.glsl"
#define IR_FOG_LOS_BINDING 4
#include "ir_fog_common.glsl"

#include "ir_frame_data_voxel_to_trixel.glsl"

layout(std430, binding = 8) buffer OverflowFogScratch {
    uint overflowScratch[];
};

void main() {
    const uint workGroupIndex = gl_WorkGroupID.x + gl_WorkGroupID.y * gl_NumWorkGroups.x;
    const uint gid = workGroupIndex * gl_WorkGroupSize.x + gl_LocalInvocationID.x;
    const uint entryCount = overflowScratch[uint(overflowScratchLayout.y) + 1u];
    if (gid >= entryCount) {
        return;
    }

    const uint entryBase = uint(overflowScratchLayout.z) + gid * kFaceSortRecordWords;
    const uint packedCell = overflowEntryCell(overflowScratch[entryBase + 0u]);
    const uint colorPacked = overflowScratch[entryBase + 1u];
    const int encoded = int(overflowScratch[entryBase + 2u]);
    const uint fogClassByte = colorPacked >> 24u;
    if (fogClassByte != kFogOverflowFieldByte) {
        const float bodyState = fogOverflowBodyState(fogClassByte);
        if (bodyState < 1.0) {
            overflowScratch[entryBase + 1u] =
                packColor(fogApplyBody(bodyState, unpackColor(colorPacked)));
        }
        return;
    }
    const ivec2 cell = ivec2(int(packedCell & 0xFFFFu), int(packedCell >> 16u));
    const int faceId =
        visibleFaceIds[decodeSlot(encoded)] ^ decodeFlipPerAxis(encoded);
    const vec3 pos3D = perAxisCellToWorld3DSubCell(cell, encoded, faceId, perAxisStoreFrame);
    float aaFloor = 0.0;
    vec3 losSample = pos3D;
    vec3 columnPoint = pos3D;
    if (visionCircleCount > 0) {
        const vec3 neighbor = perAxisCellToWorld3DSubCell(cell + ivec2(1, 0), encoded, faceId, perAxisStoreFrame);
        aaFloor = length(neighbor.xy - pos3D.xy);
        if (losSourceMask != 0) {
            losSample = fogLosCanonicalSample(pos3D, faceId, kFogLosRoutePerAxis, 1);
            columnPoint = fogLosColumnPoint(pos3D, faceId, kFogLosRoutePerAxis, 1, 0);
        }
    }

    if (overflowEntryIsCutFace(overflowScratch[entryBase + 0u])) {
        const vec3 facePoint = pos3D;
        if (fogCeilingCutFace(facePoint, faceId)) {
            const vec4 sourceColor = unpackColor(colorPacked);
            const vec4 capColor = fogApplyCutCap(sourceColor, revealSurfaceTreatment.z);
            overflowScratch[entryBase + 1u] = packColor(capColor);
            return;
        }
    }

    const FogReveal reveal =
        fogRevealSample(pos3D, losSample, columnPoint, faceId >> 1, aaFloor, false);
    if (reveal.state >= 1.0) {
        return;
    }
    const vec4 sourceColor = unpackColor(colorPacked);
    overflowScratch[entryBase + 1u] =
        packColor(fogApplyReveal(reveal, faceId >> 1, sourceColor));
}
