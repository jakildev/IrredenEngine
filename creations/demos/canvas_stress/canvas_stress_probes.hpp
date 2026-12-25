#ifndef CANVAS_STRESS_PROBES_H
#define CANVAS_STRESS_PROBES_H

#include "canvas_stress_state.hpp"

#include <irreden/ir_system.hpp>
#include <irreden/render/gui_test_assertions.hpp>

#include <string>

// The scripted probes behind canvas_stress's opt-in groups and capture logs. A
// function that creates a system only returns its id: the caller places it, so
// create order and pipeline order stay with the caller. `state` must outlive the
// run, as the systems and the hover assertion keep a reference to it.

namespace CanvasStress {

IRPrefab::GuiTest::Assertion hoverCanaryAssertion(const CanvasStressState &state);
void onHoverCanaryAssertFrame(CanvasStressState &state, int shotIndex, bool isCaptureFrame);

void advanceModeSwitchCapture(CanvasStressState &state, int shotIndex);
IRSystem::SystemId createModeSwitchProbeSystem(CanvasStressState &state);
IRSystem::SystemId createModeSwitchCaptureProbeSystem(CanvasStressState &state);

// Appends one `[grid-capacity]` line to the --grid-capacity-probe file per
// change of the focused GRID set's authored/allocated slots, the rebuild's
// growth and failure counts, and the main pool's resident and peak slots.
// A file, not the log, so Release profile runs report it too. Runs after
// both GRID rebuild arms.
IRSystem::SystemId createGridCapacityProbe(
    CanvasStressState &state, IRSystem::SystemId rebuild, const std::string &path
);

void advanceDetachCapture(CanvasStressState &state, int shotIndex);
IRSystem::SystemId createDetachEarlyDriver(CanvasStressState &state);
IRSystem::SystemId createDetachLateDriver(CanvasStressState &state);
IRSystem::SystemId createDetachCensus(CanvasStressState &state);

void spawnResidencyScene(CanvasStressState &state);
IRSystem::SystemId createResidencyPanDriver(CanvasStressState &state);
IRSystem::SystemId createResidencyCensus(CanvasStressState &state);

// Capture-only: the shadowbox ray's primary sun words per cascade and how many
// main-canvas pixels each fixture caster rasterized, so a lost depth is
// attributed to the sun map rather than to a culled caster. Stalls the GPU.
void logSunPrimaryProbe(const CanvasStressState &state, int shotIndex);

} // namespace CanvasStress

#endif /* CANVAS_STRESS_PROBES_H */
