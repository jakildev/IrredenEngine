// Route (b) entry file for c_voxel_to_trixel_stage_1. The entry declaration and the context
// struct are written by hand; the body and ir_voxel_face_select are the GLSL files, compiled
// inside the struct. ir_iso_common, ir_constants and ir_voxel_dispatch stay the Metal twins:
// the first declares no resource, the other two differ from OpenGL on purpose (thread-group
// depth 32 against 8), so the C++ thread-group table stays in charge with no GLSL change.
#include "ir_glsl_dialect.metal"
#include "ir_iso_common.metal"
#include "ir_constants.metal"
#include "ir_voxel_dispatch.metal"

#define IR_METAL_CONTEXT 1
#define IR_FEEDER_PASS 0
#define IR_STORE_WINNER_ELECTION 0
#define IR_VOXEL_FOG_GRID_BINDING 0

// 12 B per voxel — must match C_Voxel layout in
// engine/prefabs/irreden/voxel/components/component_voxel.hpp.
struct Voxel {
    uint colorPacked;
    uint materialFlagBone;
    uint reserved;
};

struct FogObserverData {
    float4 visionCircles[kMaxFogVisionCircles];
    int visionCircleCount;
    int losSourceMask;
    int windowOriginX;
    int windowOriginY;
    float4 visionCircleHeights[kMaxFogVisionCircles];
    float4 unexploredColor;
    float4 losParams[kMaxFogVisionCircles];
    uint4 visionCircleChannels[2];
    float4 visionCircleCeilings[kMaxFogVisionCircles];
    float4 revealSurfaceTreatment;
};

struct VoxelToTrixelStage1Context {
    constant float2 &frameCanvasOffset;
    constant int2 &trixelCanvasOffsetZ1;
    constant int2 &voxelRenderOptions;
    constant int2 &voxelDispatchGrid;
    constant int &voxelCount;
    constant int &perAxisRoute;
    constant int2 &canvasSizePixels;
    constant int2 &cullIsoMin;
    constant int2 &cullIsoMax;
    constant float &visualYaw;
    constant float &rasterYaw;
    constant float &residualYaw;
    constant float &isDetachedCanvas;
    constant float4 *faceDeform;
    constant int4 &visibleFaceIds;
    constant float4 &voxelDepthAxis;
    constant float4 &detachedWorldReceive;
    constant int4 &visibleIsoBounds;
    constant int &resolveMode;
    constant int &occlusionCullMipCount;
    constant int &feederSubCap;
    constant int &feederPassTailBase;
    constant int4 &overflowScratchLayout;
    constant int4 &overflowSortStep;
    constant float4 &detachedViewToWorld;
    constant int4 &perAxisStoreFrame;
    constant int4 &fogCeilingEnabled;
    constant float4 &cameraViewRotation;
    device const float4 *positions;
    device const Voxel *voxels;
    device const uint *compactedVoxelIndices;
    device const uint &numGroupsX;
    device const uint &numGroupsY;
    device const uint &numGroupsZ;
    device const uint &visibleCount;
    iimage2DAtomic triangleCanvasDistances;
    device atomic_uint *perAxisWinnerIds;
    texture2d<uint, access::read> canvasFogOfWar;
    constant float4 *visionCircles;
    constant int &visionCircleCount;
    constant int &losSourceMask;
    constant int &windowOriginX;
    constant int &windowOriginY;
    constant float4 *visionCircleHeights;
    constant float4 &unexploredColor;
    constant float4 *losParams;
    constant uint4 *visionCircleChannels;
    constant float4 *visionCircleCeilings;
    constant float4 &revealSurfaceTreatment;
    uint3 gl_WorkGroupID;
    uint3 gl_LocalInvocationID;

#include "../ir_voxel_face_select.glsl"
#include "../c_voxel_to_trixel_stage_1_body.glsl"
};

struct IndirectDispatchParamsRO {
    uint numGroupsX;
    uint numGroupsY;
    uint numGroupsZ;
    uint visibleCount;
};

kernel void c_voxel_to_trixel_stage_1(
    constant FrameDataVoxelToTrixel& frameData [[buffer(7)]],
    device const float4* positions [[buffer(5)]],
    device const Voxel* voxels [[buffer(6)]],
    device const uint* compactedVoxelIndices [[buffer(25)]],
    device const IndirectDispatchParamsRO& indirectParams [[buffer(26)]],
    device atomic_int* distanceScratch [[buffer(16)]],
    texture2d<uint, access::read> canvasFogOfWar [[texture(0)]],
    constant FogObserverData& fogObservers [[buffer(27)]],
    device atomic_uint* perAxisWinnerIds [[buffer(28)]],
    uint3 groupId [[threadgroup_position_in_grid]],
    uint3 localId3 [[thread_position_in_threadgroup]]
) {
    VoxelToTrixelStage1Context context{
        frameData.frameCanvasOffset,
        frameData.trixelCanvasOffsetZ1,
        frameData.voxelRenderOptions,
        frameData.voxelDispatchGrid,
        frameData.voxelCount,
        frameData.perAxisRoute,
        frameData.canvasSizePixels,
        frameData.cullIsoMin,
        frameData.cullIsoMax,
        frameData.visualYaw,
        frameData.rasterYaw,
        frameData.residualYaw,
        frameData.isDetachedCanvas,
        frameData.faceDeform,
        frameData.visibleFaceIds,
        frameData.voxelDepthAxis,
        frameData.detachedWorldReceive,
        frameData.visibleIsoBounds,
        frameData.resolveMode,
        frameData.occlusionCullMipCount,
        frameData.feederSubCap,
        frameData.feederPassTailBase,
        frameData.overflowScratchLayout,
        frameData.overflowSortStep,
        frameData.detachedViewToWorld,
        frameData.perAxisStoreFrame,
        frameData.fogCeilingEnabled,
        frameData.cameraViewRotation,
        positions,
        voxels,
        compactedVoxelIndices,
        indirectParams.numGroupsX,
        indirectParams.numGroupsY,
        indirectParams.numGroupsZ,
        indirectParams.visibleCount,
        iimage2DAtomic{distanceScratch, frameData.canvasSizePixels},
        perAxisWinnerIds,
        canvasFogOfWar,
        fogObservers.visionCircles,
        fogObservers.visionCircleCount,
        fogObservers.losSourceMask,
        fogObservers.windowOriginX,
        fogObservers.windowOriginY,
        fogObservers.visionCircleHeights,
        fogObservers.unexploredColor,
        fogObservers.losParams,
        fogObservers.visionCircleChannels,
        fogObservers.visionCircleCeilings,
        fogObservers.revealSurfaceTreatment,
        groupId,
        localId3
    };
    context.main();
}
