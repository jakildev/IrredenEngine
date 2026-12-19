#ifndef COLLISION_OVERLAP_DEMO_SCALE_STRESS_H
#define COLLISION_OVERLAP_DEMO_SCALE_STRESS_H

// The collider scaling scene (docs/design/collision-broad-phase.md, "The
// measurement slice"): unit colliders on a lattice, a share of them moving,
// under either collision scan. scripts/perf/collider_controls.py is the only
// reader of its SCALE_STRESS line.

#include <irreden/ir_system.hpp>

namespace ScaleStress {

// Declares the demo arguments that pick a cell. Call before IREngine::init.
void registerArgs();

// True when the parsed arguments ask for this scene.
bool requested();

// Spawns the cell named by the parsed arguments.
void spawn();

// True for a response cell, false for an event cell: scale_stress.lua
// composes the UPDATE pipeline for it.
bool responseMode();
bool sleepMode();

// The scene systems that bracket the UPDATE pipeline: the first stamps the
// update's start; the last prints the SCALE_STRESS line at UPDATE tick 100,
// or prints it with an over-cap marker and closes the window when one of the
// first two updates takes longer than 250 ms.
IRSystem::SystemId startSystem();
IRSystem::SystemId summarySystem();

} // namespace ScaleStress

#endif /* COLLISION_OVERLAP_DEMO_SCALE_STRESS_H */
