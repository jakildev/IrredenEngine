#ifndef COLLISION_OVERLAP_DEMO_PLAYGROUND_SCENE_H
#define COLLISION_OVERLAP_DEMO_PLAYGROUND_SCENE_H

// The playground: a walled arena of 300 mixed-shape bodies that bounce off
// fixed solids and each other, flash on a hit and are launched again when they rest.
//
// A run prints `PLAYGROUND bodies=<b> shapes=<s> hits=<h> body_hits=<bh>
// overlapping_pairs=<o>` after 900 updates.
// A longevity run prints `PLAYGROUND_LONGEVITY tick=1800 hits_last_300=<h>`
// after 1800 updates and closes the window.

#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>

#include <list>
#include <optional>
#include <string>

namespace Playground {

struct Config {
    bool longevity_ = false;
};

inline constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {2.0f, IRMath::vec2(0.0f, 0.0f), 0.0f, "playground"},
};

// Updates before the shot, enough for the bodies to spread and hit.
inline constexpr int kShotSettleFrames = 420;

// The `playground` table of a --config-preset file; empty when the path is
// empty or the file has none.
std::optional<Config> readPreset(const std::string &path);

// Spawns the arena and the bodies and points the camera at them.
void spawn();

// Creates the scene's UPDATE stages, through the voxel stages.
std::list<IRSystem::SystemId> createUpdatePipeline(const Config &config);

} // namespace Playground

#endif /* COLLISION_OVERLAP_DEMO_PLAYGROUND_SCENE_H */
