#ifndef CANVAS_GATHER_H
#define CANVAS_GATHER_H

#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/gpu_frame_data.hpp>

namespace IRRender {

inline IRMath::vec2 gatherTranslation(
    const IRMath::CameraRasterPhase *zoomFrame,
    IRMath::vec2 cameraIso,
    IRMath::vec2 parityOffsetIso,
    IRMath::vec2 canvasZoom,
    int density
) {
    using namespace IRMath;
    if (zoomFrame != nullptr) {
        const vec2 translation(cameraRasterGatherTranslation(
            *zoomFrame,
            cameraIso * float(density),
            parityOffsetIso,
            density
        ));
        return translation * vec2(1.0f, -IRPlatform::kIsoToScreenSign.y);
    }
    return vec2(
        cameraSubPixelOffsets((cameraIso + parityOffsetIso) * float(density), canvasZoom, ivec2(1))
            .framebufferGamePxOffset_
    );
}

inline IRMath::vec2 gatherTexelAtPixel(
    IRMath::ivec2 pixel,
    float targetHeight,
    IRMath::vec4 map,
    IRMath::vec2 textureOffset,
    IRMath::vec2 textureSize
) {
    using namespace IRMath;
    // Match canvasPositionFromPixel at the fragment centre. A continuous
    // cursor can fall in a texel skipped entirely by a minifying gather.
    const vec2 fragment(pixel.x + 0.5f, targetHeight - pixel.y - 0.5f);
    return IRMath::floor(
        (fragment - vec2(map)) * vec2(map.z, -map.w) + textureOffset + textureSize * 0.5f
    );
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
