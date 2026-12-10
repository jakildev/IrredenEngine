#include "ir_iso_common.metal"
#include "ir_particle_splat.metal"

struct FrameDataGpuParticles {
    float _updateDeltaTime;
    uint particleCount;
    uint _updatePad0;
    uint _updatePad1;
    float2 cameraTrixelOffset;
    int2 trixelCanvasOffsetZ1;
    int2 canvasSizePixels;
    int2 voxelRenderOptions;
};

struct Particle {
    packed_float3 position;
    float lifetime;
    packed_float3 velocity;
    uint color;
};

kernel void c_render_gpu_particles_to_trixel(
    constant FrameDataGpuParticles& frameData [[buffer(23)]],
    device const Particle* particles [[buffer(4)]],
    device atomic_int* distanceScratch [[buffer(16)]],
    texture2d<float, access::write> triangleCanvasColors [[texture(0)]],
    texture2d<int, access::write> triangleCanvasDistances [[texture(1)]],
    uint gid [[thread_position_in_grid]]
) {
    if (gid >= frameData.particleCount) return;

    Particle p = particles[gid];
    if (p.lifetime <= 0.0) return;

    splatParticleCube(
        float3(p.position),
        unpackColor(p.color),
        frameData.cameraTrixelOffset,
        frameData.trixelCanvasOffsetZ1,
        frameData.canvasSizePixels,
        frameData.voxelRenderOptions,
        distanceScratch,
        triangleCanvasColors,
        triangleCanvasDistances
    );
}
