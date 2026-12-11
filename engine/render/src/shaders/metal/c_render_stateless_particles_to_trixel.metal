#include "ir_iso_common.metal"
#include "ir_particle_splat.metal"

// SYNC: must match kMaxParticlesPerEmitter in ir_render_types.hpp and
// the GLSL define in c_render_stateless_particles_to_trixel.glsl.
constant uint kMaxParticlesPerEmitter = 256u;

struct GpuParticleEmitter {
    packed_float3 origin;
    float baseLifetime;
    packed_float3 baseVelocity;
    float spawnRate;
    packed_float3 gravity;
    uint baseColor;
    packed_float3 positionJitter;
    uint emitterFlags;
    packed_float3 velocityJitter;
    uint particlesPerEmitter;
};

struct FrameDataStatelessParticles {
    float currentTime;
    uint emitterCount;
    float2 cameraTrixelOffset;
    int2 trixelCanvasOffsetZ1;
    int2 canvasSizePixels;
    int2 voxelRenderOptions;
    int2 _padding;
};

kernel void c_render_stateless_particles_to_trixel(
    constant FrameDataStatelessParticles& frameData [[buffer(0)]],
    device const GpuParticleEmitter* emitters [[buffer(4)]],
    device atomic_int* distanceScratch [[buffer(16)]],
    texture2d<float, access::write> triangleCanvasColors [[texture(0)]],
    texture2d<int, access::write> triangleCanvasDistances [[texture(1)]],
    uint gid [[thread_position_in_grid]]
) {
    const uint emitterId = gid / kMaxParticlesPerEmitter;
    const uint subIndex  = gid % kMaxParticlesPerEmitter;
    if (emitterId >= frameData.emitterCount) return;

    const GpuParticleEmitter e = emitters[emitterId];
    if (subIndex >= e.particlesPerEmitter) return;

    // The guard keeps spawnOffset finite for a non-positive spawnRate. Such a
    // rate leaves only subIndex 0 live (offset 0); every later subIndex gets an
    // offset >= 1e6 s, so it returns on ageRaw < 0 until currentTime passes
    // that. It does not disable the emitter; particlesPerEmitter = 0 does.
    const float spawnRateSafe = max(e.spawnRate, 1e-6f);
    const float spawnOffset = float(subIndex) / spawnRateSafe;
    const float ageRaw = frameData.currentTime - spawnOffset;
    if (ageRaw < 0.0f) return;
    const float lifetimeSafe = max(e.baseLifetime, 1e-6f);
    const float age = fmod(ageRaw, lifetimeSafe);
    const uint cycle = uint(floor(ageRaw / lifetimeSafe));

    const uint seed = hash3(emitterId, subIndex, cycle);
    const float3 jitterPos = float3(e.positionJitter) * randomUnitVec(seed);
    const float3 jitterVel = float3(e.velocityJitter) * randomUnitVec(seed ^ 0xABCDu);

    const float3 position = float3(e.origin) + jitterPos
                          + (float3(e.baseVelocity) + jitterVel) * age
                          + 0.5f * float3(e.gravity) * age * age;

    splatParticleCube(
        position,
        unpackColor(e.baseColor),
        frameData.cameraTrixelOffset,
        frameData.trixelCanvasOffsetZ1,
        frameData.canvasSizePixels,
        frameData.voxelRenderOptions,
        distanceScratch,
        triangleCanvasColors,
        triangleCanvasDistances
    );
}
