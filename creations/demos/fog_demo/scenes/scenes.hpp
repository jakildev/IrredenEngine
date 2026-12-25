#ifndef FOG_DEMO_SCENES_SCENES_H
#define FOG_DEMO_SCENES_SCENES_H

#include "../fog_demo_state.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/voxel/components/component_shape_descriptor.hpp>

#include <span>
#include <string>
#include <vector>

// Scene builders the entry file defines and the scene units call.
IREntity::EntityId createShape(
    IRMath::vec3 position, IRRender::ShapeType type, IRMath::vec4 params, IRMath::Color color
);
IREntity::EntityId createFieldShape(
    IRMath::vec3 position, IRRender::ShapeType type, IRMath::vec4 params, IRMath::Color color
);

namespace FogDemo {

constexpr IRMath::Color kFogDebugUnexploredColor{255, 0, 255, 255};
// The non-cardinal yaw that renders the paint scenes through the per-axis route.
constexpr float kEdgeZCostCeilingPaintYaw = 0.35f;
// A texel darker than this before fog contributes no ratio: the divisor is
// noise there.
constexpr float kBodyProbeMinLuminance = 8.0f;
constexpr float kFogRimFadeCells = 8.0f;
// The observer height and penalty-free band of the --edge-zcost family.
constexpr float kEdgeZCostObserverZ = 4.5f; // ~floor level (iso +Z is downward)
constexpr float kEdgeZCostCeilingFreeBand = 8.0f;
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
// Logs "<tag> FAIL: <message>" and exits non-zero unless @p condition holds.
void requireFogProbe(const char *tag, bool condition, const char *message);
void requireSurfaceProbe(bool condition, const char *message);
bool colorNear(IRMath::Color color, IRMath::vec3 expected, float tolerance);
bool colorMatches(IRMath::Color color, IRMath::vec3 expected);
bool colorEquals(IRMath::Color a, IRMath::Color b);
bool carrierIsEntity(IRMath::uvec2 carrier, IREntity::EntityId entity);
bool matchesFogDebugColor(IRMath::Color color);
void tallyEntityTexels(
    const std::vector<IREntity::EntityId> &ids,
    const std::vector<IRMath::Color> &colors,
    std::span<const IREntity::EntityId> entities,
    int &texels,
    int &unexplored
);
void countEntityTexels(std::span<const IREntity::EntityId> entities, int &texels, int &unexplored);
float luminanceOf(IRMath::Color color);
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

// Runs at the render front; logs FOG-PAINT-PROBE for the central pillar.
void probeCeilingPillarPaint(State &demo);
// Runs at the render front; logs FOG-PERAXIS-PROBE once at the paint yaw.
void probePerAxisPaint(State &demo);

// --explored-decay, --ghost-policy and --entity-reveal: scenes and probes.
struct C_GhostPolicyMover {};
struct C_GhostPolicyElbow {};
constexpr float kGhostPolicyHiddenObserverX = -80.0f;
constexpr float kEntityRevealRadius = 20.0f;
constexpr float kEntityRevealSoftEdge = 4.0f;
constexpr float kEntityRevealSpacing = 5.0f;
constexpr int kEntityRevealBodyHeight = 16;
constexpr int kEntityRevealDropColumnHeight = 6;

extern const IRVideo::AutoScreenshotShot kExploredDecayShots[5];
extern const IRVideo::AutoScreenshotShot kGhostPolicyShots[3];
extern const IRVideo::AutoScreenshotShot kEntityRevealShots[1];
extern const IRVideo::AutoScreenshotShot kEntityRevealSoftShots[1];

// Runs at the render front; sets the fog's simulation clock for the frame.
void driveExploredDecayClock(State &demo);
void initExploredDecayScene(State &demo);
// Logs FOG-EXPLORED-DECAY for the captured shot and advances the clock.
void probeExploredDecay(State &demo, int shotIndex);
// Logs FOG-GHOST-PROBE; the second shot re-reveals the remembered spot.
void probeGhostPolicy(State &demo, int shotIndex);

// Runs just ahead of FOG_TO_TRIXEL; the next frame's body probe reads it.
void snapshotBodyProbeBeforeFog(State &demo);
// Runs at the render front; logs FOG-BODY-PROBE once after warmup.
void probeEntityRevealBodies(State &demo);
// Runs at the render front; logs FOG-ID-PROBE once after warmup.
void probeEntityRevealIds(State &demo);

} // namespace FogDemo

#endif /* FOG_DEMO_SCENES_SCENES_H */
