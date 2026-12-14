#version 450 core

#include "ir_glitch_common.glsl"

// Covers the pass's output image, the main framebuffer's twin, texel for texel
// (`framebufferSelfMvp`); v_framebuffer_to_screen then places that image on
// screen as it would the framebuffer itself.

layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aTexCoords;

// Main-framebuffer texel coordinates. Derived here from the colour's size so
// the vertex stage reads the composite too: a pass whose vertex stage reads no
// texture can start before the composite finishes, and its GPU timestamp then
// includes that wait.
out vec2 TexelCoords;
// Centre of the depth effect's interval: the first non-background depth
// among the probes, or 1.0 when every probe is background. Uniform across
// the pass, so the probe scan runs per vertex rather than per fragment.
flat out float DepthCenter;

layout (binding = 0) uniform sampler2D mainColor;
layout (binding = 1) uniform sampler2D mainDepth;

#include "ir_framebuffer_glitch_frame_data.glsl"

void main() {
    ivec2 size = textureSize(mainColor, 0);
    TexelCoords = aTexCoords * vec2(size);
    DepthCenter = 1.0;
    if (hashInputs.w != 0u) {
        for (int i = 0; i < kGlitchDepthProbeCount; ++i) {
            int probe = (int(hashInputs.z) + i) % kGlitchDepthProbeCount;
            float probeDepth = texelFetch(mainDepth, glitchDepthProbePixel(probe, size), 0).r;
            if (probeDepth < 1.0) {
                DepthCenter = probeDepth;
                break;
            }
        }
    }
    gl_Position = mvpMatrix * vec4(aPos, 1.0, 1.0);
}
