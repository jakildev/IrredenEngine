#ifndef GPU_PARTICLE_TYPES_H
#define GPU_PARTICLE_TYPES_H

#include <irreden/ir_math.hpp>
#include <cstdint>

namespace IRRender {

/// Single GPU particle record uploaded to the `GpuParticleData` SSBO, containing
/// position, velocity, lifetime, and color.
///
/// Layout matches std430:
///   offset 0..11   position_  (vec3, 12 B)
///   offset 12..15  lifetime_  (float, 4 B — fills vec3 trailing pad)
///   offset 16..27  velocity_  (vec3, 12 B)
///   offset 28..31  color_     (uint32, 4 B — fills vec3 trailing pad)
/// Total 32 B per record. See `c_update_gpu_particles.glsl` and
/// `c_render_gpu_particles_to_trixel.glsl` for the GPU mirror.
///
/// Lifetime semantics: `lifetime_ <= 0.0f` means the slot is dead; both the
/// update and render compute kernels skip such slots. Setting `lifetime_ = 0`
/// is the canonical way to despawn from the CPU side.
struct GpuParticle {
    IRMath::vec3 position_ = IRMath::vec3(0.0f);
    float lifetime_ = 0.0f;
    IRMath::vec3 velocity_ = IRMath::vec3(0.0f);
    std::uint32_t color_ = 0u;
};
static_assert(sizeof(GpuParticle) == 32, "GpuParticle must match std430 layout");

/// Per-frame UBO for both the update and render-to-trixel particle compute
/// passes. The render pass ignores the `*Update*` fields and vice versa, but
/// they share one UBO so a single CPU upload feeds both dispatches.
struct FrameDataGpuParticles {
    // Update-pass fields:
    float deltaTime_ = 0.0f;
    std::uint32_t particleCount_ = 0u;
    std::uint32_t _updatePad0_ = 0u;
    std::uint32_t _updatePad1_ = 0u;
    // Render-pass fields (mirror the trixel-canvas projection inputs):
    IRMath::vec2 cameraTrixelOffset_ = IRMath::vec2(0.0f);
    IRMath::ivec2 trixelCanvasOffsetZ1_ = IRMath::ivec2(0);
    IRMath::ivec2 canvasSizePixels_ = IRMath::ivec2(0);
    // (SubdivisionMode, effective subdivisions), as the voxel passes take it.
    IRMath::ivec2 voxelRenderOptions_ = IRMath::ivec2(0);
};
static_assert(
    sizeof(FrameDataGpuParticles) == 48, "FrameDataGpuParticles must match std140 layout"
);

/// GPU particle pool capacity per pool entity. Phase 1 caps the pool at this
/// fixed size; per-biome configurable capacity lands in Phase 2.
constexpr std::uint32_t kGpuParticlePoolCapacity = 4096u;

/// Cap on the number of stateless emitters per canvas. The 32 B header lives
/// in a UBO (slot 0); the emitter descriptors live in an SSBO (slot 4) —
/// only the header is subject to the 16 KB UBO guarantee. At 64 emitters
/// × 80 B = 5 120 B, the SSBO is a comfortable fit for Phase 1 workloads.
/// Tunable via a Phase 2 follow-up when real biome workloads land.
constexpr std::uint32_t kMaxStatelessEmitters = 64u;

/// Cap on particles per stateless emitter. The render dispatch fires
/// `emitterCount * kMaxParticlesPerEmitter` threads; threads with
/// `subIndex >= particlesPerEmitter` early-out, so a per-emitter
/// runtime cap of less than this constant pays its own way.
/// SYNC: kMaxParticlesPerEmitter must match the identically-named define in
/// c_render_stateless_particles_to_trixel.glsl and the Metal constant in
/// c_render_stateless_particles_to_trixel.metal — all three decompose gid
/// the same way; a value change in one that misses the others silently
/// breaks thread ID decomposition.
constexpr std::uint32_t kMaxParticlesPerEmitter = 256u;

/// Stateless particle emitter descriptor. Particles have no per-frame stored
/// state; each shader thread reconstructs its
/// particle's position and color from `(emitter, subIndex, currentTime)` via
/// a closed-form gravity-with-jitter trajectory. The descriptor is purely an
/// input — the GPU never mutates it.
///
/// Layout is std430 (vec3 fields naturally followed by a trailing float use
/// the 4-byte pad slot, so each row is 16 B — coincidentally std140-
/// compatible). Five rows total = 80 B per emitter.
///   row 0: origin_.xyz                 | baseLifetimeSeconds_
///   row 1: baseVelocity_.xyz           | spawnRate_
///   row 2: gravity_.xyz                | baseColorPacked_
///   row 3: positionJitter_.xyz         | emitterFlags_
///   row 4: velocityJitter_.xyz         | particlesPerEmitter_
struct GpuParticleEmitter {
    IRMath::vec3 origin_ = IRMath::vec3(0.0f);
    float baseLifetimeSeconds_ = 1.0f;
    IRMath::vec3 baseVelocity_ = IRMath::vec3(0.0f);
    float spawnRate_ = 1.0f;
    IRMath::vec3 gravity_ = IRMath::vec3(0.0f);
    std::uint32_t baseColorPacked_ = 0u;
    IRMath::vec3 positionJitter_ = IRMath::vec3(0.0f);
    std::uint32_t emitterFlags_ = 0u;
    IRMath::vec3 velocityJitter_ = IRMath::vec3(0.0f);
    std::uint32_t particlesPerEmitter_ = 0u;
};
static_assert(
    sizeof(GpuParticleEmitter) == 80,
    "GpuParticleEmitter must match std430 layout (80 B per emitter)"
);

/// Per-frame UBO header for the stateless particle render pass: inputs
/// (`currentTime_`, canvas projection
/// parameters) plus emitter count. The descriptor array lives in a
/// separate SSBO so the layout is straightforward `device` storage on
/// Metal rather than `constant` (UBO) storage, which sidestepped layout
/// flakiness with nested-struct arrays during Phase 1 bring-up.
///
/// `voxelRenderOptions_` mirrors `FrameDataVoxelToCanvas::voxelRenderOptions_`
/// (renderMode, effectiveSubdivisions). The particle pass reads it so each
/// particle paints a subdivision-scaled voxel diamond — same micro-position
/// walk the voxel pool uses — instead of a single 2×3 diamond regardless of
/// zoom. Without this the particle "voxels" stay at base resolution while
/// the voxel/SDF paths refine to sub² micro-cells per voxel under FULL mode,
/// and the two read as different sizes in the same frame.
struct FrameDataStatelessParticles {
    float currentTime_ = 0.0f;
    std::uint32_t emitterCount_ = 0u;
    IRMath::vec2 cameraTrixelOffset_ = IRMath::vec2(0.0f);
    IRMath::ivec2 trixelCanvasOffsetZ1_ = IRMath::ivec2(0);
    IRMath::ivec2 canvasSizePixels_ = IRMath::ivec2(0);
    IRMath::ivec2 voxelRenderOptions_ = IRMath::ivec2(0);
    IRMath::ivec2 _padding_ = IRMath::ivec2(0);
};
static_assert(
    sizeof(FrameDataStatelessParticles) == 48,
    "FrameDataStatelessParticles must match std140 layout (48 B header)"
);

} // namespace IRRender

#endif /* GPU_PARTICLE_TYPES_H */
