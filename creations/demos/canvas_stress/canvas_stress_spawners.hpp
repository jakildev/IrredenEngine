#ifndef CANVAS_STRESS_SPAWNERS_H
#define CANVAS_STRESS_SPAWNERS_H

#include "canvas_stress_state.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/common/components/component_rotation_mode.hpp>

#include <cstdint>

// The entities canvas_stress's opt-in and default groups are built from. Call
// order sets entity ids and pool slots, which render references depend on.

namespace CanvasStress {

// Orbit ring: a wider second ring of MORE shape variety that
// tumbles around the existing center cluster. Each entry carves a distinct
// silhouette out of a centered voxel box and spins it, cycling the three
// rotation modes so one ring exercises the main world canvas (GRID) AND both
// detached-canvas paths (forward-scatter DETACHED + DETACHED_REVOXELIZE) side by
// side. Colors are uniform per shape so the silhouette reads cleanly; the
// multi-color re-voxelize L-prism stays the dedicated exposed-mask canary.
enum class OrbitShape { CUBE, SPHERE, OCTAHEDRON, PYRAMID, CROSS, FRAME };

// One world-placed DETACHED unit for the two depth-priority carrier demos: a
// per-entity canvas + private 10³ voxel cube. The two carriers stay separate
// spec fields so each demo isolates exactly one of them:
//   - voxelPriority_ — the per-TRIXEL carrier (`--only interpenetrate`): a
//     non-zero tier goes through changeVoxelPriorityAll, so the stage-2 raster
//     packs it into the entity-id carrier and f_trixel_to_framebuffer resolves
//     tier = max(perEntityTier = 0, perTrixelTier = N).
//   - depthPriority_ — the per-ENTITY foreground carrier (`--only orbitswap`):
//     C_EntityCanvas::depthPriority_ pins the WHOLE canvas into the
//     entity-foreground near band (depthPriorityMode_ = 1), so the composite
//     resolves tier = max(perEntityTier = 1, perTrixelTier = 0) = 1. Deliberately
//     NOT combined with changeVoxelPriorityAll.
// World-placed (not screen-locked) so the composite depth-sorts the unit against
// the other one on the shared trixelDistances. SEPARATE canvas per unit: both
// carriers arbitrate ACROSS canvases at finalization, so two units on one canvas
// would resolve at the canvas raster (atomicMin), upstream of the partition.
//
// `rotate_` selects which re-voxelize fill path the carrier must survive:
//   - false — STATIC at identity: the fill runs MODE 0 (forward positions only),
//     so the CPU per-frame Voxel-record (binding 6) upload carries `reserved`
//     into the raster. This path always carried priority.
//   - true  — ROTATED: a FIXED non-cardinal initial pose (so even under
//     `--no-spin` the fill runs the MODE 1 inverse resample, not the identity
//     MODE 0 passthrough) plus continuous AutoSpin when spin is enabled. MODE 1
//     authors the dest Voxel record GPU-side from the per-pool source grid, which
//     carries `reserved` — so the per-trixel tier survives rotation. Under
//     `--no-spin` the pose is deterministic, so `--depth-probe <overlap>` reads a
//     stable tier for a headless gate. For the per-ENTITY carrier the pose is
//     load-bearing for the GATE, not the carrier: a rotated 10³ cube's silhouette
//     spans its larger ≈10√3 AABB, so the probe pixel stays inside it across the
//     whole auto-screenshot camera-yaw suite (an axis-aligned cube shrinks off
//     the pixel at off-cardinal shots, and the nearer world-tier unit would then
//     win → tier 0).
struct PriorityUnitSpec {
    const char *canvasPrefix_;
    int index_;
    vec3 worldPos_;
    Color color_;
    std::uint8_t voxelPriority_ = 0;
    int depthPriority_ = 0;
    bool rotate_ = false;
};

IRMath::Color compositePaletteColor(int index);

IREntity::EntityId spawnDetachedVoxelObject(
    CanvasStressState &state,
    int index,
    IRMath::vec3 worldPos,
    IRMath::vec3 spinAxis,
    float spinRate,
    IRMath::Color color
);

IREntity::EntityId spawnDetachedReVoxelizeSolid(
    int index,
    IRMath::vec3 worldPos,
    IRMath::vec4 initialRotation,
    IRMath::vec3 spinAxis,
    float spinRate,
    IRMath::Color color,
    bool carveAsymmetric,
    bool multiColor = false,
    bool screenLocked = false,
    IRMath::ivec3 solidSize = kReVoxSolidSize
);

void spawnOrbitShape(
    CanvasStressState &state,
    int index,
    IRMath::vec3 worldPos,
    OrbitShape shape,
    IRComponents::RotationMode mode,
    int extent,
    IRMath::vec3 spinAxis,
    float spinRate,
    IRMath::vec4 initialRotation,
    IRMath::Color color
);

void spawnPriorityDetachedUnit(CanvasStressState &state, const PriorityUnitSpec &spec);
void spawnSmallZoomRepro(CanvasStressState &state);
void spawnPerTrixelInterpenetration(CanvasStressState &state);
void spawnImpulseSolids();
void spawnPerEntityPrioritySwap(CanvasStressState &state);
void spawnSharedParts(CanvasStressState &state);
void spawnDetachScene(CanvasStressState &state);

} // namespace CanvasStress

#endif /* CANVAS_STRESS_SPAWNERS_H */
