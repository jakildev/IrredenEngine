#version 450 core

// Overflow-face lighting.
//
// The per-axis stage-1 append writes each exposed face that loses its
// cardinal-keyed store cell, and that the occluder prepass does not prove
// hidden, into a bounded overflow list. The framebuffer scatter draws each
// entry with its stored colorPacked. This compute pass, dispatched inside LIGHTING_TO_TRIXEL
// AFTER the per-axis CELL lighting (so the baked sun-shadow map at slot 28 and
// the 128^3 light volume are already bound), relights each overflow entry at its
// recovered WORLD position — sun-shadow cascade + light-volume + Lambert plus
// bounded cross-axis contact AO — and rewrites the entry's stored colorPacked
// in place, so the scatter composites LIT slivers while rotating. The surface
// route uses perAxisStoreFrame.w bit 0 to request AO-carrier-only output;
// perAxisRoute bit 1 is the diagnostic cross-axis disable.
//
// Overflow faces own no canvas cell, so contact AO is recovered directly from
// the three per-axis distance stores. The world sample path mirrors
// c_lighting_to_trixel.glsl's per-axis + world-receive
// branches (same sun/volume/Lambert/HDR math + shared helpers), so a revealed
// sliver shades consistently with the adjacent lit cells.
//
// Runs ONLY while rotating (per-axis canvases allocated); the cardinal path
// never dispatches this kernel.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

#include "c_light_overflow_faces_body.glsl"
