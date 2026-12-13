#ifndef CULL_VIEWPORT_STATE_H
#define CULL_VIEWPORT_STATE_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>

#include <irreden/render/components/component_cull_viewport.hpp>

namespace IRRender {

// Accessors for the world's `C_CullViewport` singleton. They keep the cull
// state reachable from layers that do not depend on the command module,
// including the engine/video screenshot harness.
//
// `singleton<T>()`'s first call is a `createEntity`, which must run on the
// main thread outside a tick, so every system that reads or writes the state
// calls `ensureCullViewportSingleton()` from `create()`. Each accessor is a
// singleton lookup: a system that reads the state per canvas or per entity
// resolves `cullViewportSingleton()` once in `beginTick` and passes the
// component down instead.
inline IRComponents::C_CullViewport &cullViewportSingleton() {
    return IREntity::singleton<IRComponents::C_CullViewport>();
}

inline void ensureCullViewportSingleton() {
    cullViewportSingleton();
}

// The cull-freeze request: pins the cull viewport at its current pose so the
// camera can free-fly while the cull stays put.
inline bool isCullingFrozen() {
    return cullViewportSingleton().freezeRequested_;
}

inline void setCullingFrozen(bool frozen) {
    cullViewportSingleton().freezeRequested_ = frozen;
}

inline bool isCullingMinimapEnabled() {
    return cullViewportSingleton().minimapEnabled_;
}

inline void setCullingMinimapEnabled(bool enabled) {
    cullViewportSingleton().minimapEnabled_ = enabled;
}

// Chunk margin for the CPU-side cull gate in REBUILD_GRID_VOXELS and the GPU
// chunk-visibility mask in VOXEL_TO_TRIXEL_STAGE_1.  Both use this value so
// the CPU skip decision is never tighter than the GPU raster decision:
// if the GPU still renders a chunk's voxels, the CPU must still rebuild them.
constexpr int kCullChunkMargin = 8;

// Called during the render event, once per frame or once per rastered canvas.
// While live it tracks the passed values; on the freeze transition it
// captures them once, and later calls while still frozen leave them pinned.
inline void updateCullViewport(
    IRComponents::C_CullViewport &cull,
    IRMath::vec2 liveCameraIso,
    IRMath::vec2 liveZoom,
    IRMath::ivec2 liveCanvasSize
) {
    CullViewportState &s = cull.viewport_;
    const bool nowFrozen = cull.freezeRequested_;
    if (!nowFrozen || !s.frozen_) {
        s.cameraIso_ = liveCameraIso;
        s.zoom_ = liveZoom;
        s.canvasSize_ = liveCanvasSize;
    }
    s.frozen_ = nowFrozen;
}

inline void updateCullViewport(
    IRMath::vec2 liveCameraIso, IRMath::vec2 liveZoom, IRMath::ivec2 liveCanvasSize
) {
    updateCullViewport(cullViewportSingleton(), liveCameraIso, liveZoom, liveCanvasSize);
}

inline const CullViewportState &getCullViewport() {
    return cullViewportSingleton().viewport_;
}

// Read-only view of the pinned light anchor, for consumers that report the
// light window bounds (a lighting demo's DOMAIN-STATE hook, the minimap).
inline const LightAnchorFreezeState &getLightAnchorFreeze() {
    return cullViewportSingleton().lightAnchor_;
}

} // namespace IRRender

#endif /* CULL_VIEWPORT_STATE_H */
