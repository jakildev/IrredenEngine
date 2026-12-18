#ifndef COMPONENT_CULL_VIEWPORT_H
#define COMPONENT_CULL_VIEWPORT_H

#include <irreden/ir_math.hpp>

namespace IRRender {

// The cull viewport every render system culls against. Captures the camera
// iso position, zoom, and active canvas size: live values while the cull is
// live, the values at the freeze transition while it is frozen. Each system
// derives per-canvas iso bounds from it via isoViewport().
struct CullViewportState {
    IRMath::vec2 cameraIso_ = IRMath::vec2(0.0f);
    IRMath::vec2 zoom_ = IRMath::vec2(1.0f);
    IRMath::ivec2 canvasSize_ = IRMath::ivec2(0);
    // The freeze state the last updateCullViewport honoured, which lags the
    // request in C_CullViewport::freezeRequested_ until the next update.
    bool frozen_ = false;

    IRMath::IsoBounds2D isoViewport(int margin = 0) const {
        return isoViewportForCanvas(canvasSize_, margin);
    }

    // The same viewport for a system that renders on a different canvas than
    // the one captured at freeze time.
    IRMath::IsoBounds2D isoViewportForCanvas(IRMath::ivec2 canvas, int margin = 0) const {
        return IRMath::visibleIsoViewport(
            cameraIso_,
            IRMath::trixelOriginOffsetZ1(canvas),
            canvas,
            zoom_,
            margin
        );
    }
};

// The world voxel the light volume and occlusion grid center on, pinned at
// the cull-freeze transition so a freeze also holds the light window.
// `IRRender::detail::frozenAwareCameraAnchorVoxel` (camera_anchor.hpp) is the
// only writer.
struct LightAnchorFreezeState {
    IRMath::ivec3 anchor_ = IRMath::ivec3(0);
    bool frozen_ = false;
};

} // namespace IRRender

namespace IRComponents {

// Singleton row holding the world's cull state, read and written through
// `cull_viewport_state.hpp`. `Command<TOGGLE_CULLING_FREEZE>` and the
// auto-screenshot shot table set `freezeRequested_`; the three cull-viewport
// updaters (VOXEL_TO_TRIXEL_STAGE_1, SHAPES_TO_TRIXEL, BAKE_SUN_SHADOW_MAP)
// honour it into `viewport_`. `minimapEnabled_` defaults on, so a creation
// that registers DEBUG_CULLING_MINIMAP shows it without calling the setter.
struct C_CullViewport {
    bool freezeRequested_ = false;
    bool minimapEnabled_ = true;
    IRRender::CullViewportState viewport_{};
    IRRender::LightAnchorFreezeState lightAnchor_{};
};

} // namespace IRComponents

#endif /* COMPONENT_CULL_VIEWPORT_H */
