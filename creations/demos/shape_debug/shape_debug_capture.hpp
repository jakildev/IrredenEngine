#ifndef SHAPE_DEBUG_CAPTURE_H
#define SHAPE_DEBUG_CAPTURE_H

#include "shape_debug_state.hpp"

#include <irreden/ir_system.hpp>

#include <list>

namespace IRShapeDebug {

struct CaptureCallbacks {
    void (*shapeDebugCapture_)(int);
    void (*postEffectsCapture_)(int);
    void (*glitchSubjectCapture_)(int);
    void (*cullValidateCapture_)(int);
    void (*pivotFocusCapture_)(int);
    void (*movingCasterCapture_)(int);
    void (*lodSceneCapture_)(int);
    void (*lodZoomProfileCapture_)(int);
    void (*cursorLatchAssert_)(int, bool);
    void (*rotationPickAssert_)(int, bool);
    void (*cullEvictAssert_)(int, bool);
    void (*helpOverlayAssert_)(int, bool);
    void (*continuousZoomAssert_)(int, bool);
};

const IRVideo::AutoScreenshotShot &defaultViewShot();

void appendAutoScreenshotSystem(
    ShapeDebugState &state,
    std::list<IRSystem::SystemId> &renderPipeline,
    const CaptureCallbacks &callbacks
);

} // namespace IRShapeDebug

#endif // SHAPE_DEBUG_CAPTURE_H
