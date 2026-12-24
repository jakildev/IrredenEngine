#ifndef FOG_DEMO_SCENES_SCENES_H
#define FOG_DEMO_SCENES_SCENES_H

#include "../fog_demo_state.hpp"

#include <irreden/ir_render.hpp>

#include <string>

namespace FogDemo {

constexpr float kFogRimFadeCells = 8.0f;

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
