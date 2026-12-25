#ifndef SHAPE_DEBUG_GUI_TEST_LOD_PREFAB_SCENES_H
#define SHAPE_DEBUG_GUI_TEST_LOD_PREFAB_SCENES_H

#include "../shape_debug_state.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_video.hpp>

#include <span>

namespace IRShapeDebug {

struct LodVariantPair {
    IREntity::EntityId coarse_;
    IREntity::EntityId fine_;
};

// A coarse cube (band [LOD_3 .. LOD_4]) and a fine ball (band [LOD_0 .. LOD_2])
// centered on the origin of the active canvas. The ball is inscribed in its own
// box, so a cube at least as wide reaches past it.
LodVariantPair
spawnLodVariantPair(int coarseSize, Color coarseColor, int fineSize, Color fineColor);

// --lod-dense-swap
std::span<const IRVideo::AutoScreenshotShot> lodDenseSwapShots();
void initLodDenseSwapScene();

// --load-prefab: the shots are written to ShapeDebugState::loadPrefabShots_.
void buildLoadPrefabShots(ShapeDebugState &state);
void initLoadPrefabScene(ShapeDebugState &state);

} // namespace IRShapeDebug

#endif // SHAPE_DEBUG_GUI_TEST_LOD_PREFAB_SCENES_H
