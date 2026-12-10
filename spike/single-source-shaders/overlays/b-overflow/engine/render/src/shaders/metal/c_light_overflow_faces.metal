// Route (b) entry file for c_light_overflow_faces. The entry declaration, the uniform-block
// structs and the context struct are written by hand; the kernel body and every include that
// touches a resource are the GLSL files, compiled inside the struct. Includes that name no
// resource stay the Metal twins.
#include "ir_glsl_dialect.metal"
#include "ir_iso_common.metal"
#include "ir_sun_projection.metal"
#include "ir_sun_face_query_layout.metal"
#include "ir_sun_shape_query.metal"
#include "ir_sun_hierarchy_bounds.metal"
#include "ir_per_axis_lighting.metal"
#include "ir_surface_lighting.metal"
// The GLSL files the Metal twins above stand in for: none of them names a resource. Both
// loaders expand an include once per path and ignore preprocessor conditionals, so naming
// them here keeps the GLSL includes below from pulling them into the context struct.
#if 0
#include "../ir_iso_common.glsl"
#include "../ir_projected_face.glsl"
#include "../ir_sun_projection.glsl"
#include "../ir_sun_face_query_layout.glsl"
#include "../ir_sun_shape_query.glsl"
#include "../ir_sdf_sun_ray.glsl"
#include "../ir_sun_hierarchy_bounds.glsl"
#include "../ir_per_axis_lighting.glsl"
#include "../ir_surface_lighting.glsl"
#include "../ir_tonemap.glsl"
#endif

#define IR_METAL_CONTEXT 1

// The GLSL query-layout file derives the record capacity from the bound length of the sun
// buffer; a Metal buffer pointer has no length, so the length is rebuilt from the capacity
// header word, and the two GLSL-only layout helpers the shared code calls are spelled here.
#define IR_SUN_DEPTH_BOUND_WORDS \
    (kSourceFaceRecordOffset + kSourceFaceTailFixedWords + \
     sunDepthBuf[kSourceFaceCapacityOffset] * kSourceFaceWordsPerRecord)
inline uint sourceFaceCapacity(uint boundWords) {
    return (boundWords - kSourceFaceRecordOffset - kSourceFaceTailFixedWords) / kSourceFaceWordsPerRecord;
}
inline uint sourceFaceHeaderIndex(uint boundWords) {
    return boundWords - (kSourceFaceRecordOffset - kSourceFaceHeaderOffset) - kSourceFaceTailFixedWords
        - sourceFaceCapacity(boundWords) * kSourceFaceWordsPerRecord;
}

struct FrameDataSun {
    float4 sunDirection;
    float sunIntensity;
    float sunAmbient;
    int shadowsEnabled;
    int aoEnabled;
    float4 sunBasisU; // xyz: sun basis; w: finite caster coverage
    float4 sunBasisV; // xyz: sun basis; w: second raster depth retained
    float2 sunBufferOriginUV;
    float2 sunBufferTexelSize;
    float2 cascadeOriginUV_0;
    float2 cascadeTexelSize_0;
    float2 cascadeOriginUV_1;
    float2 cascadeTexelSize_1;
    float cascadeSplitDepth;
    int cascadeCount;
    float sunSplatMaxTexels;  // unused here (sun-map bake only)
    // Maximum shadow-throw window (sun-Z voxels). BAKE_SUN_SHADOW_MAP sets it
    // from kSunShadowMaxDistance — the SAME distance the feeder / bake AABB
    // sweep uses — so a baked caster is receivable at its full throw and the
    // two cannot drift.
    float sunMaxShadowThrow;
    float4 sunCasterViewToWorld;
    int4 fogCeilingEnabled;
};

struct GPULightSource {
    float4 originAndType;
    float4 colorAndIntensity;
    float4 directionAndRadius;
    float4 coneAndSeedAlpha;
    float4 trueOriginVoxel;
};

struct FrameDataLightingToTrixel {
    int   lightingEnabled;
    int   lutEnabled;
    int   lightVolumeEnabled;
    float debugLightLevel;
    int   debugOverlayMode;
    int   hdrEnabled;
    float exposure;
    float skyIntensity;
    float4 skyColor;
    float4 detachedViewToWorld;
    int4 normalOptions;
    int4 shapeReceiverOptions;
};

struct LightVolumeParams {
    int   gridSize;
    int   halfExtent;
    int   lightCount;
    float stepFalloff;
    int4  worldOriginVoxel;
    int4 propagationOrigin;
};

struct LightOverflowFacesContext {
    constant float4 &sunDirection;
    constant float &sunIntensity;
    constant float &sunAmbient;
    constant int &shadowsEnabled;
    constant int &aoEnabled;
    constant float4 &sunBasisU;
    constant float4 &sunBasisV;
    constant float2 &sunBufferOriginUV;
    constant float2 &sunBufferTexelSize;
    constant float2 &cascadeOriginUV_0;
    constant float2 &cascadeTexelSize_0;
    constant float2 &cascadeOriginUV_1;
    constant float2 &cascadeTexelSize_1;
    constant float &cascadeSplitDepth;
    constant int &cascadeCount;
    constant float &sunSplatMaxTexels;
    constant float &sunMaxShadowThrow;
    constant float4 &sunCasterViewToWorld;
    constant int4 &fogCeilingEnabled;
    device const uint *sunDepthBuf;
    device const GPULightSource *lights;
    texture3d<float, access::read> lightVolumeId;
    constant int &lightingEnabled;
    constant int &lutEnabled;
    constant int &lightVolumeEnabled;
    constant float &debugLightLevel;
    constant int &debugOverlayMode;
    constant int &hdrEnabled;
    constant float &exposure;
    constant float &skyIntensity;
    constant float4 &skyColor;
    constant float4 &detachedViewToWorld;
    constant int4 &normalOptions;
    constant int4 &shapeReceiverOptions;
    constant float2 &frameCanvasOffset;
    constant int2 &voxelRenderOptions;
    constant int &perAxisRoute;
    constant int2 &canvasSizePixels;
    constant int4 &visibleFaceIds;
    constant int4 &overflowScratchLayout;
    constant int4 &perAxisStoreFrame;
    constant int &_gridSize;
    constant int &_halfExtent;
    constant int &_lightCount;
    constant float &_stepFalloff;
    constant int4 &lightVolumeWorldOrigin;
    constant int4 &propagationOrigin;
    sampler2D paletteLUT;
    sampler3D lightVolume;
    texture2d<int, access::read> perAxisDistancesX;
    texture2d<int, access::read> perAxisDistancesY;
    texture2d<int, access::read> perAxisDistancesZ;
    device uint *overflowScratch;
    uint3 gl_WorkGroupID;
    uint3 gl_NumWorkGroups;
    uint3 gl_LocalInvocationID;
    // The C++ thread-group table's size for this kernel.
    const uint3 gl_WorkGroupSize = uint3(64u, 1u, 1u);

#include "../c_light_overflow_faces_body.glsl"
};

kernel void c_light_overflow_faces(
    constant FrameDataLightingToTrixel& frameData [[buffer(27)]],
    constant FrameDataVoxelToTrixel& voxelFrameData [[buffer(7)]],
    constant FrameDataSun& sunFrameData [[buffer(29)]],
    constant LightVolumeParams& lightVolumeParams [[buffer(23)]],
    device const uint* sunDepthBuf [[buffer(28)]],
    device const GPULightSource* lights [[buffer(4)]],
    device uint* overflowScratch [[buffer(8)]],
    texture2d<float, access::sample> paletteLUT [[texture(3)]],
    texture3d<float, access::sample> lightVolume [[texture(5)]],
    texture3d<float, access::read> lightVolumeId [[texture(7)]],
    texture2d<int, access::read> perAxisDistancesX [[texture(10)]],
    texture2d<int, access::read> perAxisDistancesY [[texture(11)]],
    texture2d<int, access::read> perAxisDistancesZ [[texture(12)]],
    uint3 groupId [[threadgroup_position_in_grid]],
    uint3 groupCount [[threadgroups_per_grid]],
    uint3 localId [[thread_position_in_threadgroup]]
) {
    constexpr sampler paletteSampler(filter::nearest, address::clamp_to_edge);
    constexpr sampler volumeSampler(filter::linear, address::clamp_to_edge);
    LightOverflowFacesContext context{
        sunFrameData.sunDirection,
        sunFrameData.sunIntensity,
        sunFrameData.sunAmbient,
        sunFrameData.shadowsEnabled,
        sunFrameData.aoEnabled,
        sunFrameData.sunBasisU,
        sunFrameData.sunBasisV,
        sunFrameData.sunBufferOriginUV,
        sunFrameData.sunBufferTexelSize,
        sunFrameData.cascadeOriginUV_0,
        sunFrameData.cascadeTexelSize_0,
        sunFrameData.cascadeOriginUV_1,
        sunFrameData.cascadeTexelSize_1,
        sunFrameData.cascadeSplitDepth,
        sunFrameData.cascadeCount,
        sunFrameData.sunSplatMaxTexels,
        sunFrameData.sunMaxShadowThrow,
        sunFrameData.sunCasterViewToWorld,
        sunFrameData.fogCeilingEnabled,
        sunDepthBuf,
        lights,
        lightVolumeId,
        frameData.lightingEnabled,
        frameData.lutEnabled,
        frameData.lightVolumeEnabled,
        frameData.debugLightLevel,
        frameData.debugOverlayMode,
        frameData.hdrEnabled,
        frameData.exposure,
        frameData.skyIntensity,
        frameData.skyColor,
        frameData.detachedViewToWorld,
        frameData.normalOptions,
        frameData.shapeReceiverOptions,
        voxelFrameData.frameCanvasOffset,
        voxelFrameData.voxelRenderOptions,
        voxelFrameData.perAxisRoute,
        voxelFrameData.canvasSizePixels,
        voxelFrameData.visibleFaceIds,
        voxelFrameData.overflowScratchLayout,
        voxelFrameData.perAxisStoreFrame,
        lightVolumeParams.gridSize,
        lightVolumeParams.halfExtent,
        lightVolumeParams.lightCount,
        lightVolumeParams.stepFalloff,
        lightVolumeParams.worldOriginVoxel,
        lightVolumeParams.propagationOrigin,
        sampler2D{paletteLUT, paletteSampler},
        sampler3D{lightVolume, volumeSampler},
        perAxisDistancesX,
        perAxisDistancesY,
        perAxisDistancesZ,
        overflowScratch,
        groupId,
        groupCount,
        localId
    };
    context.main();
}
