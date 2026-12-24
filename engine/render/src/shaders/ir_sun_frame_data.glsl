// Binding 29 mirrors FrameDataSun (gpu_frame_data.hpp). Every consumer shares
// this std140 layout; BAKE_SUN_SHADOW_MAP owns the upload.
layout(std140, binding = 29) uniform FrameDataSun {
    uniform vec4 sunDirection;
    uniform float sunIntensity;
    uniform float sunAmbient;
    uniform int shadowsEnabled;
    uniform int aoEnabled;
    uniform vec4 sunBasisU; // xyz: sun basis; w: finite caster coverage
    uniform vec4 sunBasisV; // xyz: sun basis; w: second raster depth retained
    uniform vec2 sunBufferOriginUV;
    uniform vec2 sunBufferTexelSize;
    uniform vec2 cascadeOriginUV_0;
    uniform vec2 cascadeTexelSize_0;
    uniform vec2 cascadeOriginUV_1;
    uniform vec2 cascadeTexelSize_1;
    uniform float cascadeSplitDepth;
    uniform int cascadeCount;
    // Coverage-splat radius in sun texels; 0 selects the exact single-write
    // bake (docs/design/sun-shadow-bake-coverage.md).
    uniform float sunSplatMaxTexels;
    // Receiver shadow-throw window in sun-Z voxels: the distance the feeder
    // and bake AABB sweep, so a baked caster is receivable at its full throw.
    uniform float sunMaxShadowThrow;
    uniform vec4 sunCasterViewToWorld;
    uniform ivec4 fogCeilingEnabled;
    // Words allocated to SunShadowDepthMap (binding 28). The record capacity
    // and every header address derive from it (ir_sun_face_query_layout.glsl).
    uniform uint sunRecordBufferWords;
};
