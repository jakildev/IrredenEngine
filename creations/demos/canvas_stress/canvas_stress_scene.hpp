#ifndef CANVAS_STRESS_SCENE_H
#define CANVAS_STRESS_SCENE_H

#include "canvas_stress_state.hpp"

// What canvas_stress spawns at startup. Call order sets entity ids and pool
// slots, which render references depend on.

namespace CanvasStress {

// ── Unified rotation-harness comparison region ──────────────────────
// One labeled entity per rotation technique in a screen-horizontal row, all
// driven by the shared camera Z-yaw. OPT-IN (`--only compare`) — every manifest
// shot renders the whole world pool, so world content added here would break the
// byte-identical detached-canvas canary. Geometry: world (D,D,0) projects straight down in iso
// (iso.y = -2D); stepping (-s,+s,0) per cell spreads them horizontally (iso.x =
// 2s). Camera stays at (0,0) — detached canvases cull on a pan.
constexpr float kCompareDepth = 24.0f;  // iso.y = -48; row sits just below center
constexpr float kCompareSpread = 30.0f; // iso.x step = +-60 between cell centers
constexpr IRMath::vec3 kCompareCenterWorld{kCompareDepth, kCompareDepth, 0.0f};
constexpr IRMath::vec3 kCompareRowStep{-kCompareSpread, kCompareSpread, 0.0f};
constexpr IRMath::ivec3 kCompareCubeSize{12, 12, 12};
constexpr float kCompareZoom = 1.4f; // tight framing — isolated, no clutter
// Label offset below each cell along canvas-Y, scaled per-frame by the live
// subdivision factor so it tracks cell size across zoom. Tuned empirically.
constexpr int kCompareLabelBelowCells = 16;
// 0 = GRID-attached spin, 1 = world-Z-yaw GRID (static), 2 = DETACHED SO(3).
// Distinct hues so the three techniques read apart even before the labels.
constexpr IRMath::Color kCompareColors[3]{
    {235, 130, 90, 255},
    {110, 200, 240, 255},
    {180, 235, 110, 255},
};
constexpr const char *kCompareLabels[3]{"GRID spin", "world Z-yaw", "detached SO(3)"};
// World position of comparison cell `i` (0..2), centered row at iso.y = -2D.
inline IRMath::vec3 compareCellWorld(int index, bool spatialView) {
    return kCompareCenterWorld + static_cast<float>(index - 1) * kCompareRowStep +
           (spatialView ? IRMath::vec3(0, 0, -6) : IRMath::vec3(0));
}

void initEntities(CanvasStressState &state);
// The flag-selected scenes that spawn ahead of the default population.
void spawnModeScenes(CanvasStressState &state, IREntity::EntityId mainCanvas);

} // namespace CanvasStress

#endif /* CANVAS_STRESS_SCENE_H */
