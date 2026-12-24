#ifndef FOG_DEMO_SCENES_CEILING_H
#define FOG_DEMO_SCENES_CEILING_H

#include "../fog_demo_state.hpp"

#include <irreden/ir_math.hpp>
#include <irreden/ir_video.hpp>

// The --ceiling-treatment family: its geometry, shot tables, probes and scene
// builder.
namespace FogDemo {

inline constexpr float kCeilingVisionRadius = 14.0f;
inline constexpr float kCeilingVisionEdge = 2.0f;
inline constexpr float kCeilingObserverZ = 4.0f;
inline constexpr float kCeilingHeight = 5.0f;
inline constexpr float kCeilingFade = 4.0f;
inline constexpr int kCeilingColumnHeight = 16;
inline constexpr int kCeilingColumnFootprint = 4;
// The rim column's far corner stays inside radius - edge, so its reveal is
// radially full and only the ceiling grades it.
inline constexpr IRMath::vec3 kCeilingCentreColumn{0.0f, 0.0f, kCeilingObserverZ};
inline constexpr IRMath::vec3 kCeilingRimColumn{8.0f, 0.0f, kCeilingObserverZ};
inline constexpr IRMath::vec3 kCeilingBodyTwin{0.0f, 8.0f, kCeilingObserverZ};
// Integral translations preserve the caster snap and receiver-trixel phases.
// The lanes are nearly perpendicular to the shadow ray and stay disjoint;
// fractional offsets would compare different sampled footprints.
inline constexpr IRMath::vec3 kCeilingShadowCentre{0.0f, 0.0f, kCeilingObserverZ};
inline constexpr IRMath::vec3 kCeilingShadowRim{11.0f, -5.0f, kCeilingObserverZ};
inline constexpr IRMath::vec3 kCeilingShadowBody{22.0f, -10.0f, kCeilingObserverZ};
inline constexpr IRMath::vec3 kCeilingShadowControlPosition{-11.0f, 5.0f, kCeilingObserverZ};
static_assert(
    kCeilingShadowRim.x == static_cast<int>(kCeilingShadowRim.x) &&
        kCeilingShadowRim.y == static_cast<int>(kCeilingShadowRim.y) &&
        kCeilingShadowControlPosition.x == -kCeilingShadowRim.x &&
        kCeilingShadowControlPosition.y == -kCeilingShadowRim.y &&
        kCeilingShadowBody.x == 2.0f * kCeilingShadowRim.x &&
        kCeilingShadowBody.y == 2.0f * kCeilingShadowRim.y,
    "ceiling-shadow controls must preserve integral receiver and caster lattice phases"
);
// Positive soft presence retains integer rises 0 through ceiling + fade - 1.
inline constexpr int kCeilingShadowControlHeight = static_cast<int>(kCeilingHeight + kCeilingFade);
static_assert(kCeilingShadowControlHeight == 9);
// The curved variant swaps the centre FIELD column and the BODY twin for
// cylinders of the same footprint, which only the analytic-shape caster route
// bakes. A shape takes its BODY reveal verdict at its centre, so the centre
// stays under the ceiling plane while the top rises past the retained levels.
inline constexpr float kCeilingShadowCylinderHeight = 10.0f;
static_assert(
    0.5f * (kCeilingShadowCylinderHeight - 1.0f) < kCeilingHeight &&
        kCeilingShadowCylinderHeight - 1.0f > float(kCeilingShadowControlHeight - 1),
    "the BODY cylinder must be revealed at its centre and cast above the retained levels"
);
inline constexpr IRMath::vec4 kCeilingShadowCylinder{
    kCeilingColumnFootprint * 0.5f,
    kCeilingColumnFootprint * 0.5f,
    kCeilingShadowCylinderHeight,
    0.0f
};
inline constexpr float kCeilingShotYaw = 0.35f;
inline constexpr IRVideo::AutoScreenshotShot kCeilingShots[] = {
    {9.0f, IRMath::vec2(0, 0), 0.0f, "fog_ceiling9"},
    {9.0f, IRMath::vec2(0, 0), kCeilingShotYaw, "fog_ceiling_yaw9"},
};
inline constexpr IRVideo::AutoScreenshotShot kCeilingHardShots[] = {
    {9.0f, IRMath::vec2(0, 0), 0.0f, "fog_ceiling_hard9"},
    {9.0f, IRMath::vec2(0, 0), kCeilingShotYaw, "fog_ceiling_hard_yaw9"},
};
inline constexpr IRVideo::AutoScreenshotShot kCeilingTreatmentShots[] = {
    {9.0f, IRMath::vec2(0, 0), 0.0f, "fog_ceiling_treatment9"},
    {9.0f, IRMath::vec2(0, 0), kCeilingShotYaw, "fog_ceiling_treatment_yaw9"},
};
inline constexpr IRVideo::AutoScreenshotShot kCeilingShadowShots[] = {
    {9.0f, IRMath::vec2(0, 0), 0.0f, "fog_ceiling_shadow9"},
    {9.0f, IRMath::vec2(0, 0), kCeilingShotYaw, "fog_ceiling_shadow_yaw9"},
};
inline constexpr IRVideo::AutoScreenshotShot kCeilingShadowCurvedShots[] = {
    {9.0f, IRMath::vec2(0, 0), 0.0f, "fog_ceiling_shadow_curved9"},
};

// Runs at the render front; logs FOG-SURFACE-PROBE for the cardinal frame and,
// under camera yaw, for the per-axis route.
void probeCeilingSurface(State &demo);
// Runs at the render front; logs FOG-SHADOW-PROBE.
void probeCeilingShadow(State &demo);
void initCeilingTreatmentScene(State &demo);

} // namespace FogDemo

#endif /* FOG_DEMO_SCENES_CEILING_H */
