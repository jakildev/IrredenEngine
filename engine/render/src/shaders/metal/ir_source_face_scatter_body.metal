#include <metal_stdlib>
using namespace metal;
#include "ir_iso_common.metal"
#include "ir_glsl_dialect.metal"
#include "../ir_source_face_depth.glsl"
#include "ir_fog_color.metal"
#include "ir_sun_face_query_layout.metal"
#include "ir_sun_shadow_sample.metal"
#include "../ir_source_face_lighting.glsl"
struct VertexIn { float2 position [[attribute(0)]]; };
struct GlobalConstants { int kMinTriangleDistance; int kMaxTriangleDistance; };
struct FrameDataIsoTriangles {
    float4x4 mpMatrix;
    float2 zoomLevel;
    float2 canvasOffset;
    float2 textureOffset;
    float2 mouseHoveredTriangleIndex;
    float2 effectiveSubdivisionsForHover;
    float showHoverHighlight;
    int distanceOffset;
    int2 perAxisBase;
    float visualYaw;
    int scatterDebugMode;
    int4 visibleFaceIds;
    float4 _detachedResidualPad;
    float4 viewToWorldRotation;
    float4 scatterFbResolution;
    int depthColorMode;
    float depthColorExtent;
    int anyPerTrixelPriority;
    int depthPriorityMode;
    int overflowMode;
    int trixelSampleLayout;
    uint fogBodyFactorEncoded;
    uint fogUnexploredColorPacked;
};
struct SourceFaceVertex {
    float4 position [[position]];
    float4 color [[flat]];
    uint priority [[flat]];
    float depth [[center_no_perspective]];
    float3 worldPosition [[center_no_perspective]];
    float3 worldNormal [[flat]];
    float4 directSunAndExposure [[flat]];
    float ao [[flat]];
    uint lightingMode [[flat]];
};
struct SourceFaceFragment {
    float4 color [[color(0)]];
#if !IR_SOURCE_FACE_EARLY_DEPTH
    float depth [[depth(any)]];
#endif
};
vertex SourceFaceVertex IR_SOURCE_FACE_VERTEX(
    VertexIn in [[stage_in]], uint instanceId [[instance_id]],
    constant GlobalConstants& globals [[buffer(1)]],
    texture2d<float> triangleColors [[texture(0)]],
    constant FrameDataIsoTriangles& frameData [[buffer(3)]],
    device const SourceVoxelFaces& sourceFaces [[buffer(8)]],
    device const uint* sourceOrder [[buffer(25)]]) {
    SourceFaceVertex out;
    const bool earlyDepth = sourceCanvasEarlyDepth(
        atomic_load_explicit(&sourceFaces.maxAbsPositionBits, memory_order_relaxed),
        atomic_load_explicit(&sourceFaces.maxPriority, memory_order_relaxed),
        atomic_load_explicit(&sourceFaces.depthInvalid, memory_order_relaxed),
        frameData._detachedResidualPad, frameData.effectiveSubdivisionsForHover.x,
        frameData.effectiveSubdivisionsForHover.y, frameData.distanceOffset,
        frameData.depthPriorityMode, globals.kMinTriangleDistance, globals.kMaxTriangleDistance);
    if (earlyDepth != (IR_SOURCE_FACE_EARLY_DEPTH != 0)) {
        out.position = float4(2.0, 2.0, 2.0, 1.0);
        return out;
    }
    const SourceVoxelFace face = sourceFaces.faces[sourceOrder[128u + instanceId * kFaceSortRecordWords + 1u]];
    // The alpha cutout is per face and lives here so neither fragment stage discards:
    // the early route forces early fragment tests, which a discard would turn into depth holes.
    if (face.color.a < 0.1) {
        out.position = float4(2.0, 2.0, 2.0, 1.0);
        return out;
    }
    const int faceId = int(face.centerAndFace.w);
    const int axis = faceId >> 1;
    float3 eu, ev;
    faceInPlaneUnitAxes(axis, eu, ev);
    float3 corner = face.centerAndFace.xyz - float3(0.5);
    corner[axis] += float(faceId & 1);
    corner += eu * (in.position.x + 0.5) + ev * (in.position.y + 0.5);
    const float3 viewCorner = rotateByQuat(corner, frameData._detachedResidualPad);
    const float density = frameData.effectiveSubdivisionsForHover.x;
    const float2 iso = pos3DtoPos2DIsoYawed(viewCorner, 0.0) * density + float2(density - 1.0);
    const float2 extent = float2(triangleColors.get_width(), triangleColors.get_height());
    out.position = frameData.mpMatrix * float4(iso.x / extent.x, -iso.y / extent.y, 0.0, 1.0);
    out.position.y = -out.position.y;
    out.depth = dot(viewCorner, float3(1.0)) * density * float(kDepthEncodeShift) *
        frameData.effectiveSubdivisionsForHover.y;
#if IR_SOURCE_FACE_EARLY_DEPTH
    out.position.z = ((out.depth + float(frameData.distanceOffset) - float(globals.kMinTriangleDistance)) /
        float(globals.kMaxTriangleDistance - globals.kMinTriangleDistance)) * out.position.w;
#endif
    const float3 modelNormal = faceOutwardNormal6(faceId);
    const float3 localCenter = face.centerAndFace.xyz + modelNormal * 0.5;
    out.worldPosition = face.worldCenterAndAO.xyz + rotateByQuat(
        viewCorner - rotateByQuat(localCenter, frameData._detachedResidualPad), frameData.viewToWorldRotation);
    out.worldNormal = rotateByQuat(rotateByQuat(modelNormal, frameData._detachedResidualPad), frameData.viewToWorldRotation);
    out.directSunAndExposure = face.directSunAndExposure;
    out.ao = face.worldCenterAndAO.w;
    out.lightingMode = face.owner.z;
    out.color = face.color;
    out.priority = decodePriority(face.owner.xy);
    return out;
}
// Never add a discard, a depth write or a side effect to the early route: each makes early
// and late tests disagree, and a depth-hidden fragment would otherwise run the sun-shadow
// query in full.
#if IR_SOURCE_FACE_EARLY_DEPTH
[[early_fragment_tests]]
#endif
fragment SourceFaceFragment IR_SOURCE_FACE_FRAGMENT(
    SourceFaceVertex in [[stage_in]],
    constant FrameDataIsoTriangles& frameData [[buffer(3)]],
    constant GlobalConstants& globals [[buffer(1)]],
    constant FrameDataSun& sunFrameData [[buffer(29)]],
    device const uint* sunDepthBuf [[buffer(28)]]) {
    SourceFaceFragment out;
#if !IR_SOURCE_FACE_EARLY_DEPTH
    const int tier = max(frameData.depthPriorityMode, int(in.priority));
    float depth = in.depth + float(frameData.distanceOffset);
    if (tier > 0) depth = clamp(in.depth + float(depthForegroundTierCenter(globals.kMinTriangleDistance, tier)),
        float(depthForegroundTierLo(globals.kMinTriangleDistance, tier)),
        float(depthForegroundTierHi(globals.kMinTriangleDistance, tier)));
    else depth = max(depth, float(globals.kMinTriangleDistance + kDepthForegroundBandWidth + 1));
    out.depth = (depth - float(globals.kMinTriangleDistance)) /
        float(globals.kMaxTriangleDistance - globals.kMinTriangleDistance);
#endif
    out.color = in.color;
    if (in.lightingMode != kSourceLightingBaked) {
        const float visibility = worldSurfaceSunShadowFactor(in.worldPosition, in.worldNormal,
            pos3DtoDistance(in.worldPosition), frameData.viewToWorldRotation, sunFrameData, sunDepthBuf);
        out.color = sourceFaceLitColor(in.color, in.directSunAndExposure, in.ao,
            in.lightingMode, visibility);
    }
    if (frameData.fogBodyFactorEncoded != 0u) {
        const float fogFactor = float(frameData.fogBodyFactorEncoded - 1u) / 255.0f;
        out.color.rgb = fogStateColor(
            fogFactor,
            out.color.rgb,
            unpackColor(frameData.fogUnexploredColorPacked).rgb
        );
    }
    return out;
}
