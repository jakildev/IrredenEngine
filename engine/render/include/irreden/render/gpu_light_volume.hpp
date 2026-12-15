#ifndef GPU_LIGHT_VOLUME_H
#define GPU_LIGHT_VOLUME_H

#include <irreden/ir_math.hpp>
#include <cstdint>

namespace IRRender {

/// Maximum number of light sources uploaded per frame to the
/// `LightSourceBuffer` SSBO consumed by the GPU light-volume seed pass.
/// Lights past this cap are silently dropped on the CPU side; the cap is
/// generous for the engine's current "few dozen lights" workloads.
constexpr std::uint32_t kLightVolumeMaxSources = 256;

/// Upper bound on GPU dilation iterations the propagate pass dispatches
/// each frame. `system_compute_light_volume` picks an adaptive iteration
/// count per frame from the gathered lights' max `C_LightSource::radius_`
/// and clamps it to this constant — small-radius scenes pay only for the
/// iterations they need, while pathological per-cell costs on weaker GPU
/// drivers (WSLg Mesa-d3d12, integrated Intel GL) stay bounded. Phase 1c
/// Radius-class passes share a per-frame budget derived from this cap.
constexpr int kLightVolumePropagateIterations = 32;

constexpr int kLightVolumeFlagHasSpot = 1 << 0;

/// CPU mirror of the `LightSource` GPU struct uploaded to the
/// `LightSourceBuffer` SSBO. One entry per active `C_LightSource`
/// entity. Layout follows std430: every member is a `vec4` so the GPU
/// stride is 80 bytes per record. Decoded in `c_seed_light_volume` for seeding
/// and propagation, and in `c_lighting_to_trixel` for spot-cone consumption.
struct GPULightSource {
    /// xyz = the volume texel origin the seed writes to: the light's
    /// world voxel origin (round-half-up of `C_WorldTransform.translation_`)
    /// for in-window lights, or the per-axis-clamped window-boundary cell for
    /// an out-of-window light (see `gatherLightSources`); w = `LightType`
    /// cast to float. This is the SEED cell, NOT the light's apex — the spot
    /// cone reads `trueOriginVoxel_` for the true apex.
    IRMath::vec4 originAndType_ = IRMath::vec4(0.0f);
    /// xyz = emissive RGB in [0, 1]; w = intensity scalar.
    IRMath::vec4 colorAndIntensity_ = IRMath::vec4(0.0f);
    /// xyz = unit direction (SPOT cone axis / DIRECTIONAL ray; unused for
    /// EMISSIVE / POINT); w = radius in voxel cells (clamped to
    /// `kLightVolumePropagateIterations`).
    IRMath::vec4 directionAndRadius_ = IRMath::vec4(0.0f);
    /// x = cone aperture in degrees (SPOT only); y = seed residual alpha
    /// in (0, 1] — 1.0 for lights inside the camera-anchored window,
    /// boundary-distance-discounted for lights seeded at the clamped
    /// window edge (see `gatherLightSources`); zw = std430 padding.
    IRMath::vec4 coneAndSeedAlpha_ = IRMath::vec4(0.0f);
    /// xyz = the light's TRUE world voxel origin (unclamped apex), used by
    /// `c_lighting_to_trixel`'s spot-cone factor so an out-of-window spot's
    /// cone stays oriented from its real apex rather than the clamped seed
    /// cell. Equals `originAndType_.xyz` for in-window lights. w = std430 padding.
    IRMath::vec4 trueOriginVoxel_ = IRMath::vec4(0.0f);
};
static_assert(sizeof(GPULightSource) == 80, "GPULightSource must match std430 layout");

/// CPU mirror of the propagate pass UBO. Uploaded each frame by
/// `system_compute_light_volume`. Read by `c_seed_light_volume.glsl`,
/// `c_propagate_light_volume.glsl`, and `c_lighting_to_trixel.glsl`.
struct LightVolumeParams {
    /// Must match `kLightVolumeSize` in
    /// `component_canvas_light_volume.hpp` (128 today).
    int gridSize_ = 128;
    /// `kLightVolumeSize / 2` — half-extent for world ↔ texel offset.
    int halfExtent_ = 64;
    /// Number of valid entries in the `LightSourceBuffer` SSBO this frame.
    int lightCount_ = 0;
    /// Per-pass alpha decrement. A mixed-radius frame uploads one complete
    /// params block per radius class; single-class frames retain one upload.
    /// The struct default mirrors the global cap so a fresh `LightVolumeParams{}`
    /// behaves like today's 32-cell radius before the first per-frame write.
    float stepFalloff_ = 1.0f / 32.0f;
    /// Camera-anchored origin. The 128³ light volume is centered on this world
    /// voxel each frame so a panned camera
    /// keeps lights in-range. Stored as `ivec4` for std140 alignment;
    /// `.xyz` is the volume origin and `.w` is `kLightVolumeFlagHasSpot`.
    IRMath::ivec4 worldOriginVoxel_ = IRMath::ivec4(0);
    /// Texel origin of the workgroup-aligned propagation box; w is the first
    /// light index seeded by the current radius-class pass.
    IRMath::ivec4 propagationOrigin_ = IRMath::ivec4(0);
};
static_assert(sizeof(LightVolumeParams) == 48, "LightVolumeParams must match std140 layout");

/// Camera-anchored light-occlusion SSBO header. Written to the first 16 bytes
/// of `LightOcclusionGridBuffer` each
/// frame by `system_build_light_occlusion_grid`; the voxel + SDF-blocker
/// bitfields occupy the remainder (see `kLightOcclusionHeaderByteSize`
/// consumers in `system_build_light_occlusion_grid.hpp` and the SSBO
/// declarations in `c_propagate_light_volume.glsl` /
/// `metal/c_propagate_light_volume.metal`). The header avoids a second
/// buffer slot — Metal compute encoders share one global
/// `setBuffer(slot)` table per encoder, so a UBO and SSBO at the same
/// slot fight; embedding the header in the SSBO sidesteps the conflict
/// entirely. `.xyz` is the world voxel that maps to local cell
/// `(0,0,0)`; `.w` is reserved.
struct LightOcclusionGridHeader {
    IRMath::ivec4 worldOriginVoxel_ = IRMath::ivec4(0);
};
static_assert(
    sizeof(LightOcclusionGridHeader) == 16, "LightOcclusionGridHeader must match std430 layout"
);

} // namespace IRRender

#endif /* GPU_LIGHT_VOLUME_H */
