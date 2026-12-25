#ifndef SHAPE_DEBUG_GUI_TEST_SCREEN_PROBE_H
#define SHAPE_DEBUG_GUI_TEST_SCREEN_PROBE_H

#include "../shape_debug_state.hpp"

#include <irreden/ir_math.hpp>
#include <irreden/render/widgets.hpp>

#include <string>

namespace IRShapeDebug {

// Glyph commands batched and a panel inside the GUI canvas say a surface was
// laid out, not that anyone can see it: the canvas still has to reach the
// screen target at the right place and scale. Assertions that need that read
// the composited frame itself.
//
// The image is the whole screen target, RGBA8, rows top-first. It is read by a
// system at the RENDER tail — after the last pass that draws to the target,
// where the readback is defined in every window mode — on each live frame of a
// shot that asks for it. The assertion hook runs ahead of the composite, so on
// the capture frame it reads the previous frame's image, which the settle
// window has already made the frame being captured. Whole-target rather than a
// sub-rectangle because the backends disagree on which edge a region's y is
// measured from.
void readScreenProbe(ShapeDebugState &state);

constexpr int kScreenProbeColorTolerance = 4;

bool colorsMatch(Color a, Color b, int tolerance);
std::string colorString(Color color);

// Screen-target pixel a GUI-canvas point is drawn at: the GUI canvas spans the
// main framebuffer, which the screen pass draws centered in the target at the
// output scale. Built from the target's own extent rather than through the
// cursor mapping, so it states where the frame must put the point instead of
// where the engine's cursor chain believes it did.
vec2 guiTrixelToScreenTargetPx(vec2 guiTrixel, IRMath::ivec2 screenTargetSize);

// Pixels of the screen probe inside the GUI-texel rect `rect` that match `color`.
int countScreenPixels(const ScreenProbe &probe, const IRPrefab::GuiRect &rect, Color color);

} // namespace IRShapeDebug

#endif // SHAPE_DEBUG_GUI_TEST_SCREEN_PROBE_H
