#ifndef COMPONENT_ZOOM_LEVEL_H
#define COMPONENT_ZOOM_LEVEL_H

#include <irreden/ir_math.hpp>
#include <irreden/ir_constants.hpp>

namespace IRComponents {

struct C_ZoomLevel {
    IRMath::vec2 zoom_;

    C_ZoomLevel(IRMath::vec2 zoom)
        : zoom_{zoom} {}

    C_ZoomLevel(float zoom)
        : C_ZoomLevel{IRMath::vec2(zoom, zoom)} {}

    // Default
    C_ZoomLevel()
        : C_ZoomLevel{IRMath::vec2(1, 1)} {}

    void zoomIn() {
        zoom_ = IRMath::vec2(
            IRMath::roundVec(
                IRMath::clamp(
                    zoom_ * IRMath::vec2(2.0f),
                    IRConstants::kTrixelCanvasZoomMin,
                    IRConstants::kTrixelCanvasZoomMax
                )
            )
        );
    }

    void zoomOut() {
        zoom_ = IRMath::vec2(
            IRMath::roundVec(
                IRMath::clamp(
                    zoom_ / IRMath::vec2(2.0f),
                    IRConstants::kTrixelCanvasZoomMin,
                    IRConstants::kTrixelCanvasZoomMax
                )
            )
        );
    }
};

} // namespace IRComponents

#endif /* COMPONENT_ZOOM_LEVEL_H */
