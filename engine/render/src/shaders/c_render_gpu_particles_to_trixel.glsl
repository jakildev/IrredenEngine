#version 450 core

layout(local_size_x = 64) in;

#include "ir_iso_common.glsl"

layout(std140, binding = 23) uniform FrameDataGpuParticles {
    float _updateDeltaTime;
    uint particleCount;
    uint _updatePad0;
    uint _updatePad1;
    vec2 cameraTrixelOffset;
    ivec2 trixelCanvasOffsetZ1;
    ivec2 canvasSizePixels;
    ivec2 voxelRenderOptions;
};

struct Particle {
    vec3 position;
    float lifetime;
    vec3 velocity;
    uint color;
};

layout(std430, binding = 4) readonly buffer ParticleBuffer {
    Particle particles[];
};

layout(rgba8, binding = 0) writeonly uniform image2D triangleCanvasColors;
layout(r32i, binding = 1) uniform iimage2D triangleCanvasDistances;

#include "ir_particle_splat.glsl"

void main() {
    uint idx = gl_GlobalInvocationID.x;
    if (idx >= particleCount) return;

    Particle p = particles[idx];
    if (p.lifetime <= 0.0) return;

    splatParticleCube(
        p.position,
        unpackColor(p.color),
        cameraTrixelOffset,
        trixelCanvasOffsetZ1,
        voxelRenderOptions
    );
}
