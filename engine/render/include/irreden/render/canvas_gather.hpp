#ifndef CANVAS_GATHER_H
#define CANVAS_GATHER_H

#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/gpu_frame_data.hpp>

namespace IRRender {

/// Framebuffer translation of a canvas's gather quad, in pixels whose Y counts
/// up on every backend. `IRMath`'s camera offsets sign Y for the screen, so both
/// placements convert it.
inline IRMath::vec2 gatherTranslation(
    const IRMath::CameraRasterPhase *zoomFrame,
    IRMath::vec2 cameraIso,
    IRMath::vec2 parityOffsetIso,
    IRMath::vec2 canvasZoom,
    int density
) {
    using namespace IRMath;
    const vec2 framebufferFromScreenSign(1.0f, -IRPlatform::kIsoToScreenSign.y);
    if (zoomFrame != nullptr) {
        const vec2 translation(cameraRasterGatherTranslation(
            *zoomFrame,
            cameraIso * float(density),
            parityOffsetIso,
            density
        ));
        return translation * framebufferFromScreenSign;
    }
    const CameraSubPixelOffsets snapped =
        cameraSubPixelOffsets((cameraIso + parityOffsetIso) * float(density), canvasZoom, ivec2(1));
    return vec2(snapped.framebufferGamePxOffset_) * framebufferFromScreenSign;
}

inline IRMath::vec2 gatherFragmentCenter(IRMath::ivec2 pixel, float targetHeight) {
    return {pixel.x + 0.5f, targetHeight - pixel.y - 0.5f};
}

struct CanvasGather {
    IRMath::vec2 center_;
    IRMath::vec2 extent_;
    IRMath::vec2 canvasZoom_;
    IRMath::vec2 cameraOffset_;
};

inline CanvasGather canvasGather(
    const IRComponents::C_TrixelCanvasRenderBehavior &behavior,
    const IRMath::CameraRasterPhase *phase,
    IRMath::vec2 camera,
    IRMath::vec2 zoom,
    int subdivisions,
    IRMath::vec2 target,
    IRMath::vec2 textureSize,
    IRMath::vec2 logicalSize
) {
    using namespace IRMath;
    const int density = behavior.applyRenderSubdivisions_ ? subdivisions : 1;
    const vec2 parity(behavior.parityOffsetIsoX_, behavior.parityOffsetIsoY_);
    const vec2 canvasZoom = zoom / float(density);
    const vec2 translation = gatherTranslation(
        behavior.useCameraPositionIso_ && behavior.useCameraZoom_ ? phase : nullptr,
        camera,
        parity,
        canvasZoom,
        density
    );
    return {
        target * 0.5f + translation,
        target * canvasZoom * (textureSize / logicalSize),
        canvasZoom,
        (camera + parity) * float(density)
    };
}

} // namespace IRRender

#endif /* CANVAS_GATHER_H */
