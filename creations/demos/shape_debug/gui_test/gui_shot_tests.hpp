#ifndef SHAPE_DEBUG_GUI_TEST_GUI_SHOT_TESTS_H
#define SHAPE_DEBUG_GUI_TEST_GUI_SHOT_TESTS_H

#include "../shape_debug_state.hpp"

#include <irreden/ir_video.hpp>

#include <span>

namespace IRShapeDebug {

// Each run's shot table and per-frame assertion hook
// (IRVideo::GuiTestConfig::shots_ and onAssertFrame_). A table that takes
// `state` points into the state of the first call, which must outlive the game
// loop.

// --gui-test
std::span<const IRVideo::GuiTestShot> helpOverlayGuiShots(ShapeDebugState &state);
void onHelpOverlayAssertFrame(ShapeDebugState &state, int shotIndex, bool isCaptureFrame);

// --continuous-zoom-gui-test
std::span<const IRVideo::GuiTestShot> continuousZoomGuiShots(ShapeDebugState &state);
// After initHoverParityFixture: the off-centre shot hovers its isolated voxel.
void initContinuousZoomGuiFixture(ShapeDebugState &state);
void onContinuousZoomGuiAssertFrame(ShapeDebugState &state, int shotIndex, bool isCaptureFrame);

// --cull-evict-test
std::span<const IRVideo::GuiTestShot> cullEvictGuiShots();
void initCullEvictScene(ShapeDebugState &state);
void onCullEvictAssertFrame(ShapeDebugState &state, int shotIndex, bool isCaptureFrame);

} // namespace IRShapeDebug

#endif // SHAPE_DEBUG_GUI_TEST_GUI_SHOT_TESTS_H
