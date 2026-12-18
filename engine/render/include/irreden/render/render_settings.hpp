#ifndef IR_RENDER_SETTINGS_H
#define IR_RENDER_SETTINGS_H

#include <irreden/ir_math.hpp>
#include <irreden/render/ir_render_enums.hpp>

namespace IRRender {

/// Default unit vector pointing from surfaces toward the sun: mostly overhead
/// with a small -X / -Y tilt. Those are the outward normals of the visible
/// X_FACE / Y_FACE in iso view (see `faceOutwardNormal`), so Lambert shading
/// gives brightness Z > X > Y.
inline constexpr IRMath::vec3 kDefaultSunDirectionSource{-0.3f, -0.2f, -0.93f};
/// 1 / length(kDefaultSunDirectionSource).
inline constexpr float kDefaultSunDirectionScale = 1.0025598f;
inline constexpr IRMath::vec3 kDefaultSunDirection =
    kDefaultSunDirectionSource * kDefaultSunDirectionScale;

static_assert(
    IRMath::dot(kDefaultSunDirection, kDefaultSunDirection) > 1.0f - 2e-6f &&
        IRMath::dot(kDefaultSunDirection, kDefaultSunDirection) < 1.0f + 2e-6f,
    "kDefaultSunDirection must be unit length"
);

/// The unit vector along @p direction, or @c kDefaultSunDirection when
/// @p direction has zero length.
inline IRMath::vec3 normalizedSunDirection(IRMath::vec3 direction) {
    const float length = IRMath::length(direction);
    return length > 0.0f ? direction / length : kDefaultSunDirection;
}

/// Lighting and debug settings owned by @c RenderManager. Creations write them
/// through the @c IRRender:: setters in `ir_render.hpp`, which own the clamps
/// and the sun normalisation.
struct RenderSettings {
    IRMath::vec3 sunDirection_ = kDefaultSunDirection;
    float sunIntensity_ = 1.0f;
    float sunAmbient_ = 0.4f;
    bool sunShadowsEnabled_ = true;
    bool aoEnabled_ = true;
    bool voxelOcclusionCullEnabled_ = true;
    /// Per-voxel Hi-Z refine layered on the chunk pre-pass; active only while
    /// @c voxelOcclusionCullEnabled_ is also set.
    bool voxelPerVoxelOcclusionEnabled_ = true;
    DebugOverlayMode debugOverlayMode_ = DebugOverlayMode::NONE;
    bool depthColorDebugOn_ = false;
    float depthColorDebugExtent_ = 0.0f;
    bool hdrEnabled_ = false;
    float hdrExposure_ = 1.0f;
    float skyIntensity_ = 0.0f;
    IRMath::vec3 skyColor_ = IRMath::vec3(0.5f, 0.7f, 1.0f);
};

} // namespace IRRender

#endif /* IR_RENDER_SETTINGS_H */
