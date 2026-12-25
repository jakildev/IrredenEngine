#include "scenes.hpp"

#include <irreden/ir_profile.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/render/components/component_entity_canvas.hpp>

using namespace IRComponents;
using IRMath::vec2;
using IRMath::vec3;

namespace FogDemo {

// --moving-observer analytic vision circle. The center orbits the
// origin in sub-cell per-frame steps (orbit × angular-step ≈ 0.4 cell/frame
// < 1 cell) so successive frames land on distinct sub-cell offsets — the case
// that exposes per-cell popping if the reveal snapped to integers. The disc
// edge uses the default antialiased softness (kFogVisionEdgeDefault).
constexpr float kObserverOrbit = 8.0f;
constexpr float kObserverAngularStep = 0.05f;

// Fixed-camera sequence: identical shots so the auto-screenshot captures the
// SAME view at successive frames. The player advances kWalkStepPerFrame (a
// sub-voxel step) every render frame; the capture cadence samples roughly every
// fifth frame, so consecutive stills show the disc + marker shifted ~1 cell —
// but the underlying motion is sub-voxel, and the disc edge slices the low
// landmarks into smooth crescents (revealing one, re-hiding another). A partial
// crescent is something a cell-snapped grid reveal cannot produce; that plus the
// smoothly-sliding edge are the movement+shape fidelity proof.
const IRVideo::AutoScreenshotShot kWalkShots[] = {
    {7.0f, vec2(0, 0), 0.0f, "fog_walk_0"},
    {7.0f, vec2(0, 0), 0.0f, "fog_walk_1"},
    {7.0f, vec2(0, 0), 0.0f, "fog_walk_2"},
    {7.0f, vec2(0, 0), 0.0f, "fog_walk_3"},
    {7.0f, vec2(0, 0), 0.0f, "fog_walk_4"},
    {7.0f, vec2(0, 0), 0.0f, "fog_walk_5"},
};

// ROI crop over the green slab's cut face at zoom9 (engine/render/CLAUDE.md
// "Verifying render changes" asks for an ROI-crop pair alongside full-frame
// shots on render PRs touching the trixel pipeline). Bounds are a per-host
// iteration point (see the shape_debug kCrops* note); tuned against this
// host's HiDPI 2560x1440 framebuffer.
constexpr IRVideo::RoiCrop kCropsEdgeZoom9[] = {
    {1200, 700, 480, 350, "cutface_slab"},
};

// Origin-centered shots at climbing magnification so the disc boundary (and the
// voxel objects straddling it) is sampled at multiple pixel scales — the
// before/after surface for the cross-section fix.
const IRVideo::AutoScreenshotShot kEdgeShots[] = {
    {5.0f, vec2(0, 0), 0.0f, "fog_edge_zoom5"},
    {9.0f,
     vec2(0, 0),
     0.0f,
     "fog_edge_zoom9",
     kCropsEdgeZoom9,
     sizeof(kCropsEdgeZoom9) / sizeof(kCropsEdgeZoom9[0])},
    {14.0f, vec2(0, 0), 0.0f, "fog_edge_zoom14"},
};

// ROI crop over the SDF blocker's -Y cut face at zoom9 (per engine/render/
// CLAUDE.md's ROI-crop request). -Y projects DOWN-screen in this iso, so the
// crop sits below the frame center. Bounds are a per-host iteration point
// (see the shape_debug kCrops* note); tuned against this host's 2560x1440
// framebuffer.
constexpr IRVideo::RoiCrop kCropsEdgeSdfBlocker9[] = {
    {800, 640, 440, 380, "cutface_sdf_blocker"},
};

// Origin-centered shots matching the --edge-zoom framing so the SDF blocker's
// cut wall reads against the same floor edge as the voxel twins.
const IRVideo::AutoScreenshotShot kEdgeSdfBlockerShots[] = {
    {5.0f, vec2(0, 0), 0.0f, "fog_edge_sdf_blocker_zoom5"},
    {9.0f,
     vec2(0, 0),
     0.0f,
     "fog_edge_sdf_blocker_zoom9",
     kCropsEdgeSdfBlocker9,
     sizeof(kCropsEdgeSdfBlocker9) / sizeof(kCropsEdgeSdfBlocker9[0])},
};

// Origin-centered, matching the --edge-zoom framing so the detached cut wall reads
// against the same floor edge as the GRID twin.
const IRVideo::AutoScreenshotShot kDetachedEdgeShots[] = {
    {5.0f, vec2(0, 0), 0.0f, "fog_detached_edge_zoom5"},
    {9.0f, vec2(0, 0), 0.0f, "fog_detached_edge_zoom9"},
    {5.0f, vec2(0, 0), IRMath::kHalfPi, "fog_detached_edge_yaw90_zoom5"},
};
const IRVideo::AutoScreenshotShot kDetachedBodyShots[] = {
    {9.0f, vec2(0, 0), 0.0f, "fog_detached_body"},
};
const IRVideo::AutoScreenshotShot kDetachedBodySoftShots[] = {
    {9.0f, vec2(0, 0), 0.0f, "fog_detached_body_soft"},
};
const IRVideo::AutoScreenshotShot kDetachedBodyHiddenShots[] = {
    {9.0f, vec2(0, 0), 0.0f, "fog_detached_body_hidden"},
};
const IRVideo::AutoScreenshotShot kDetachedBodyNoSolidShots[] = {
    {9.0f, vec2(0, 0), 0.0f, "fog_detached_body_no_solid"},
};
const IRVideo::AutoScreenshotShot kDetachedExemptShots[] = {
    {9.0f, vec2(0, 0), 0.0f, "fog_detached_exempt"},
};
const IRVideo::AutoScreenshotShot kDetachedFieldHiddenShots[] = {
    {9.0f, vec2(0, 0), 0.0f, "fog_detached_field_hidden"},
};

const IRVideo::AutoScreenshotShot kEdgeSmoothShots[] = {
    {5.0f, vec2(0, 0), 0.0f, "fog_edge_smooth5"},
    {9.0f, vec2(0, 0), 0.0f, "fog_edge_smooth9"},
    {14.0f, vec2(0, 0), 0.0f, "fog_edge_smooth14"},
};

// ROI crop over the central pillar's height-fade transition at zoom9 (per
// engine/render/CLAUDE.md's ROI-crop request). Bounds are a per-host iteration
// point (see the shape_debug kCrops* note); tuned against this host's HiDPI
// 2560x1440 framebuffer.
constexpr IRVideo::RoiCrop kCropsEdgeZCost9[] = {
    {1000, 360, 560, 560, "zcost_pillar_fade"},
};

// Origin-centered shots matching the other edge scenes' framing so the pillar's
// height fade reads against the same floor edge.
const IRVideo::AutoScreenshotShot kEdgeZCostShots[] = {
    {5.0f, vec2(0, 0), 0.0f, "fog_edge_zcost5"},
    {9.0f,
     vec2(0, 0),
     0.0f,
     "fog_edge_zcost9",
     kCropsEdgeZCost9,
     sizeof(kCropsEdgeZCost9) / sizeof(kCropsEdgeZCost9[0])},
};

constexpr IRVideo::RoiCrop kCropsEdgeZCostAsym9[] = {
    {700, 580, 400, 250, "zcost_asym_pillar_pair"},
};

const IRVideo::AutoScreenshotShot kEdgeZCostAsymShots[] = {
    {5.0f, vec2(0, 0), 0.0f, "fog_edge_zcost_asym5"},
    {9.0f,
     vec2(0, 0),
     0.0f,
     "fog_edge_zcost_asym9",
     kCropsEdgeZCostAsym9,
     sizeof(kCropsEdgeZCostAsym9) / sizeof(kCropsEdgeZCostAsym9[0])},
};

constexpr IRVideo::RoiCrop kCropsEdgeZCostCeiling9[] = {
    {1000, 360, 560, 560, "zcost_ceiling_pillar_cutoff"},
};

const IRVideo::AutoScreenshotShot kEdgeZCostCeilingShots[] = {
    {5.0f, vec2(0, 0), 0.0f, "fog_edge_zcost_ceiling5"},
    {9.0f,
     vec2(0, 0),
     0.0f,
     "fog_edge_zcost_ceiling9",
     kCropsEdgeZCostCeiling9,
     sizeof(kCropsEdgeZCostCeiling9) / sizeof(kCropsEdgeZCostCeiling9[0])},
};

// Same framing as kEdgeZCostCeilingShots; own labels so both variants gate.
// The last shot parks a non-cardinal yaw, so the scene renders through the
// per-axis rotation route, which FOG_TO_TRIXEL paints per occupied face: the
// above-ceiling pillar keeps its full height in the magenta unexplored colour.
constexpr IRVideo::RoiCrop kCropsEdgeZCostCeilingPaintYaw9[] = {
    {1100, 0, 300, 920, "zcost_ceiling_yaw_pillar"},
};
const IRVideo::AutoScreenshotShot kEdgeZCostCeilingPaintShots[] = {
    {5.0f, vec2(0, 0), 0.0f, "fog_edge_zcost_ceiling_paint5"},
    {9.0f,
     vec2(0, 0),
     0.0f,
     "fog_edge_zcost_ceiling_paint9",
     kCropsEdgeZCostCeiling9,
     sizeof(kCropsEdgeZCostCeiling9) / sizeof(kCropsEdgeZCostCeiling9[0])},
    {9.0f,
     vec2(0, 0),
     kEdgeZCostCeilingPaintYaw,
     "fog_edge_zcost_ceiling_paint_yaw9",
     kCropsEdgeZCostCeilingPaintYaw9,
     sizeof(kCropsEdgeZCostCeilingPaintYaw9) / sizeof(kCropsEdgeZCostCeilingPaintYaw9[0])},
};
const IRVideo::AutoScreenshotShot kPerAxisOverflowShots[] = {
    {9.0f, vec2(0, 0), kEdgeZCostCeilingPaintYaw, "fog_peraxis_overflow_yaw9"},
};

void probeDetachedCanvas(const State &demo) {
    const auto &canvas = IREntity::getComponent<C_EntityCanvas>(demo.detached_.canvasOwner_);
    IR_LOG_INFO(
        "FOG-CANVAS-PROBE factor={:.6f} hidden={}",
        canvas.fogRevealFactor_,
        canvas.fogHidden_
    );
}

// Per-frame hook for --moving-observer: point the single analytic vision
// circle at a smoothly-advancing float center. No grid write and no texture
// upload — the shader evaluates the disc per pixel, so the reveal tracks the
// sub-cell motion with a crisp, smoothly-sliding edge.
void driveMovingObserver(State &demo) {
    const float theta = static_cast<float>(demo.movingObserver_.frame_) * kObserverAngularStep;
    const float cx = kObserverOrbit * IRMath::cos(theta);
    const float cy = kObserverOrbit * IRMath::sin(theta);
    IRPrefab::Fog::setVisionCircle(cx, cy, static_cast<float>(kRevealRadius));
    ++demo.movingObserver_.frame_;
}

// Per-frame RENDER-front hook for --player-walk: advance the player's float
// position a sub-voxel step, move the marker entity there (UPDATE's
// PROPAGATE_TRANSFORM re-places it within a frame), and re-point the analytic
// vision circle at it. Render-driven so the walk advances in lockstep with the
// render-frame-counted auto-screenshot rather than the wall-clock UPDATE step.
void drivePlayerWalk(State &demo) {
    // This hook fires every frame, INCLUDING the warmup frames that run before
    // the first capture. Hold the marker at the start through warmup so the
    // captured sequence begins at kWalkStartX (otherwise the warmup frames walk
    // the player past the framed region before shot 0). The vision circle is
    // still set during warmup so the disc is present in the very first capture.
    if (demo.playerWalk_.frame_ < demo.capture_.warmupFrames_) {
        IRPrefab::Fog::setVisionCircle(kWalkStartX, kWalkY, kWalkVisionRadius);
        ++demo.playerWalk_.frame_;
        return;
    }
    const int walkedFrames = demo.playerWalk_.frame_ - demo.capture_.warmupFrames_;
    const float px = kWalkStartX + static_cast<float>(walkedFrames) * kWalkStepPerFrame;
    IREntity::setComponent(
        demo.playerWalk_.entity_,
        C_LocalTransform{vec3(px, kWalkY, kWalkGroundZ)}
    );
    IRPrefab::Fog::setVisionCircle(px, kWalkY, kWalkVisionRadius);
    ++demo.playerWalk_.frame_;
}

} // namespace FogDemo
