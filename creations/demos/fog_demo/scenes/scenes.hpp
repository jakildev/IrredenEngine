#ifndef FOG_DEMO_SCENES_SCENES_H
#define FOG_DEMO_SCENES_SCENES_H

#include "../fog_demo_state.hpp"

#include <irreden/ir_render.hpp>

#include <string>

namespace FogDemo {

constexpr float kFogRimFadeCells = 8.0f;
constexpr float kOcclusionRadius = 12.0f;
constexpr float kOcclusionGroundZ = 4.5f;
constexpr float kOcclusionEyeHeight = 1.5f;
constexpr IRMath::vec2 kOcclusionGroundObserver{-6.0f, 0.0f};
// Both observers stand the same eye height above their drawn surface planes.
constexpr IRMath::vec3 kOcclusionRidgeObserver{0.0f, 0.0f, -0.5f};
constexpr IRMath::vec3 kOcclusionRidgeCenter{0.0f, 0.0f, 1.0f};
constexpr IRMath::ivec3 kOcclusionRidgeSize{2, 16, 4};
constexpr IRMath::vec3 kOcclusionBlockerCenter{0.5f, 0.5f, 1.5f};
constexpr IRMath::vec4 kOcclusionBlockerSize{2.0f, 16.0f, 4.0f, 0.0f};
constexpr IRMath::ivec3 kOcclusionLongWallSize{2, 30, 4};
constexpr float kOcclusionTwoSourcesRadius = 10.0f;
constexpr IRMath::vec2 kOcclusionSourceA{-6.0f, -6.0f};
constexpr IRMath::vec2 kOcclusionSourceB{7.0f, 6.0f};
constexpr IRMath::Color kOcclusionRidgeColor{200, 170, 120, 255};
constexpr IRMath::Color kOcclusionBlockerColor{200, 120, 220, 255};
constexpr IRMath::ivec3 kColumnTopPlateauSize{6, 6, 9};
// At yaw zero, the visible X_NEG and Y_NEG walls lie on these lower corners.
constexpr IRMath::vec2 kColumnTopPlateauMin{-3.0f, -3.0f};
constexpr IRMath::vec2 kColumnTopControlMin{-15.0f, 1.0f};
constexpr float kColumnTopGroundPlaneZ = 4.0f;
constexpr float kColumnTopTopPlaneZ =
    kColumnTopGroundPlaneZ - static_cast<float>(kColumnTopPlateauSize.z);
constexpr float kColumnTopEdge = 1.0f;
constexpr IRMath::vec2 kColumnTopTopObserver{0.0f, 0.0f};
constexpr float kColumnTopTopRadius = 6.0f;
constexpr IRMath::vec2 kColumnTopFootObserver{-8.0f, -8.0f};
constexpr float kColumnTopFootRadius = 20.0f;
constexpr float kColumnTopFootCeiling = 4.0f;
constexpr IRMath::Color kColumnTopPlateauColor{225, 180, 95, 255};
constexpr IRMath::Color kColumnTopControlColor{120, 200, 215, 255};
// Retaining at least one voxel per column keeps treated cut heights aligned.
constexpr float kRevealTreatmentDensity = 0.5f;
constexpr float kRevealTreatmentTone = 0.5f;

extern const IRVideo::AutoScreenshotShot kOcclusionGroundShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionHighGroundShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionBlockerShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionBlockerInertShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionTwoSourcesShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionFlatShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionGroundLosOffShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionHighGroundSoftShots[1];
extern const IRVideo::AutoScreenshotShot kOcclusionColumnTopShots[2];

OcclusionScene parseOcclusionScene(const std::string &name);
IRMath::vec3 occlusionGroundEye();
void requireSurfaceProbe(bool condition, const char *message);
bool colorNear(IRMath::Color color, IRMath::vec3 expected, float tolerance);
bool colorMatches(IRMath::Color color, IRMath::vec3 expected);
bool colorEquals(IRMath::Color a, IRMath::Color b);
bool carrierIsEntity(IRMath::uvec2 carrier, IREntity::EntityId entity);
int rasterScale(const IRRender::FrameDataVoxelToCanvas &frameData);
IRMath::vec3 canvasTexelToWorld(
    IRMath::ivec2 texel, int encoded, const IRRender::FrameDataVoxelToCanvas &frameData
);
IRMath::vec3
predictFieldColor(float state, IRMath::vec3 source, IRMath::vec3 unexplored, float hardDistPastRim);
void probeOcclusionLineOfSight(State &state);
void driveOcclusionHoleControl(State &state);
void snapshotOcclusionHoleBefore(State &state);
void probeOcclusionHoles(State &state, int shotIndex);
void probeOcclusionSurface(State &state);
void probeColumnTop(State &state);
void initOcclusionScene(State &state);

IREntity::EntityId createEdgeGroundSlab(IRMath::ivec2 footprint = {60, 60});

} // namespace FogDemo

#endif /* FOG_DEMO_SCENES_SCENES_H */
