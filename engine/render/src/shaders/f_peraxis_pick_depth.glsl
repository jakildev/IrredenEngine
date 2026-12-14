#version 450 core

#include "ir_scatter_depth.glsl"
#include "ir_pick_record.glsl"

layout(std140, binding = 3) uniform PickDepthFrame {
    vec4 compositePrefix[16];
    ivec2 queryTexturePixel;
};
layout(std430, binding = 14) buffer HoveredEntityIdBuffer {
    PickRecord pick;
};

flat in vec4 vColor;
noperspective in float vDepth;
noperspective in vec2 vQuadParam;
flat in vec2 vDepthSlope;
flat in float vCellTieOffset;

void main() {
    if (ivec2(gl_FragCoord.xy) != queryTexturePixel || vColor.a < 0.1) discard;
    const float depth = scatterFragmentDepth(vDepth, vDepthSlope, vQuadParam, vCellTieOffset);
    atomicMin(pick.scatterDepthBits, floatBitsToUint(clamp(depth, 0.0, 1.0)));
    discard;
}
