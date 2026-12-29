# Objective: a million simple resident entities render at 60 fps under continuous camera motion

**Status:** active

## Outcome
A world holding one million simple resident voxel entities renders at a
sustained 60 fps at a fixed output resolution while the camera yaws and
zooms continuously, with representative lighting and shadows on, and with
the engine's identity intact: voxel geometry reconstructed as trixel faces,
canvases distorted for rotation, geometry-aware lighting, no meshes. Cost
tracks useful screen coverage rather than resident population, rotation
and zoom are close to cardinal parity, and simulation cadence is a separate
decision from render visibility.

## Done means
- [ ] `IRPerfGrid` at 100³ single-voxel entities (`voxel_pool_edge = 128`),
  with the wave frozen (`--wave-freeze`), FULL mode, zoom 4, default lighting
  and shadows, under a continuous yaw sweep, Release build, stage profiling
  off: mean frame ≤ 16.67 ms and p99 ≤ 25 ms on the M4 Max Metal reference
  host, recorded with `scripts/perf/repeat_profile.py` and committed under
  `docs/perf/` with binary, shader and runtime-script fingerprints.
- [ ] The same control with every entity moving (no `--wave-freeze`) meets
  the same targets of mean frame ≤ 16.67 ms and p99 ≤ 25 ms. Record and
  commit the moving wave the same way, including all three fingerprints.
- [x] The same population reports zero overflow drops across a 15-pose yaw
  sweep, and `scripts/perf/repeat_profile.py` rejects a sweep run that drops.
- [ ] The nine-yaw `IRCanvasStress` capture set stays RGB-identical across
  every optimization PR (`render-verify`).
- [ ] Rotation parity: in the `parity` suite of
  `scripts/perf/rotation_controls.py` (zoom 1, FULL mode, wave frozen at
  amplitude 5, the `parity-wave5-*` arms), the raw 45°/0° GPU-time ratio of
  the 64³ cell is ≤ 1.25×. It read 1.39× on 2026-12-24 (7.82 / 5.61 ms). The
  45° grid-71 arm, which nearly matches the 0° grid-64 projected area, read
  1.36× the same day. That ratio is a comparison and has no limit. Both
  readings are macOS / Metal Debug on a busy host, two 120-frame runs per arm
  (#6460; fixture in `docs/perf/rotation-controls.md`).
- [ ] Zoom parity: at fixed population the zoom 1 → zoom 4 frame-time ratio
  is ≤ 1.25× at both 0° and 45° (today 1.41× / 1.33× Debug).
- [ ] Visibility rejection at one million resident entities keeps the CPU
  chunk gate (`vs1_chunk_gate`) below 0.3 ms per frame on average for each
  frozen rotated Release arm (`docs/perf/chunk-gate-controls/README.md`).
  Every profile report gives the admitted, tested and total chunk counts.
  The unbounded-depth yaw suite stays green
  (`ContinuousYawViewportHasNoDepthCutoff`,
  `StaticChunkReentersViewportAcrossFullYawTurn`).
- [ ] Simulation cadence is decoupled: the million control averages ≤ 1
  fixed update per rendered frame at 60 fps (today about 3), with a
  staggered-update or interpolation control documented under `docs/perf/`.
- [ ] The visual gates hold on `origin/master` throughout: `render-verify`
  for `shape_debug`, `canvas_stress` and `lighting`;
  `scripts/render-ao-staircase-metric.py`; the source-face geometry gates in
  `docs/design/trixel-face-reconstruction-validation.md`; and the mixed
  SDF/voxel private-canvas and SDF BOX extent gates this objective adds.
- [ ] An OpenGL host repeats the million control and the 64³ matrix with a
  `--yaw` cell axis (#3130), and the CI perf gate gates (#2817, #3471).

## Non-goals
Meshes or greedy meshing; sub-trixel geometry; a million independently
animated private-canvas objects; replacing the distance/color/id trixel
texture contract; blur, bias or inflated coverage as an edge fix; turning
shadows off as the first lever; new projection modes.

## Current state
Checked against master `f980aa72e` on 2026-12-23. The 2026-12-27 update
covers the two wave sweeps and the visibility ruling from committed records.
No new run was taken. The earlier readings below used Apple M4 Max, Metal,
Release, stage profiling off, frozen wave, zoom 4.

| Million control | Mean frame ms | Source |
|---|---:|---|
| 0° / 45°, September reference | 34.30 / 44.60 | `docs/perf/million-controls.md` § Reference |
| 0° / 58.31°, 2026-12-08, overlap arm | 11.52 / 9.76 | `docs/perf/metal-frame-overlap/README.md` |
| 45° / full-turn sweep, master `f6d489ad6` | 10.97–11.12 / 12.12–12.38 | `docs/perf/million-rotation-attribution/arm-means.json` |

Rows 1 and 2. Two Release yaw sweeps per wave on the M4 Max with stage
profiling off give these steady-frame results, excluding the first 75 frames
of each run (`docs/perf/million-moving-attribution/README.md` and its
fingerprinted reports).

| Wave | Mean frame ms | p99 ms | Fixed updates per frame |
|---|---:|---:|---:|
| Frozen | 9.76 | 12.76 | 0.58 |
| Moving | 22.04 | 31.81 | 1.32 |

The frozen wave met both limits and the moving wave exceeded both. These
runs used a shared host without the quiet guard and predate the changes for
#6532, #6533 and #6534. The reference and the rewrite of this section from
it remain open under #4950.

Rows 3 and 4. All 300 poses of the full-turn sweep drop nothing
(`docs/perf/continuous-yaw-sweep.md`),
`repeat_profile.py` fails a run whose overflow list drops an entry
(`overflow_failure`), and hidden lane faces are rejected before the sort
(PR #5084: at 45°, 2,364,165 candidates become 51,719 lane records). Row 4,
the nine-yaw `IRCanvasStress` identity, is a per-PR practice with no committed
check. The owner split it from the overflow check on 2026-12-24.

Rows 5 and 6. Neither parity ratio is measured at its fixture on current
master. PR #6336 added the matched-extent rotation arms (#6265).

Row 7. On 2026-12-25 the owner ruled out a hierarchy at one million
entities (#6258). Across 17 runs on four frozen rotated Release arms,
`vs1_chunk_gate` averaged 0.060 to 0.096 ms per frame, below the 0.3 ms
limit (`docs/perf/chunk-gate-controls/README.md`). Rejection uses a flat
loop over 256-slot allocation chunks (`buildChunkVisibilityMask`) and a
per-voxel GPU test. Every profile report gives the admitted, tested and
total chunk counts (#6259). Both yaw tests are in
`test/ecs/chunk_bounds_eviction_test.cpp`.

Rows 8 to 10. Static residents stop paying per-update work (PR #5073,
`docs/design/static-residents.md`), the cadence control is documented
(`docs/perf/fog-reveal-stagger.md`), and the 2026-12-08 reports read 0.7 and
0.6 fixed updates per rendered frame at the two static poses. The table above
gives both sweep counts. The visual gates were not run for this update.
`docs/design/voxel-and-sdf-rendering.md` § Current acceptance work
still lists the SDF BOX extent, SDF face ownership and OpenGL validation as
open. #2817, #3471 and #3130 are closed, and no OpenGL host has run
the million control (`docs/perf/capacity-envelope/README.md`).

Epics #4990 and #5004 closed on 2026-11-29, #4952 on 2026-12-07 and #6258
on 2026-12-25. Open epics are #4946 (#4950 remains) and #4997 (#5283 and
#6014 remain). The owner accepted the 0.5 to 1.0 ms the single sun-shadow
receiver model costs under rotation (#5236).

**Campaign:** `million-entity-render` — driven per
[`docs/agents/campaign-protocol.md`](../../agents/campaign-protocol.md);
the live worklist is
[`docs/design/campaigns/million-entity-render.md`](../campaigns/million-entity-render.md).

## Progress ledger
| Date | Epic / issue | Delta |
|---|---|---|
| 2026-09-14 | PRs #3386–#3412, #3415–#3424, #3431–#3439 | shadow reception, finite face casting, receiver alignment, rotation/subdivision audit and controls |
| 2026-09-15 | PRs #3442–#3449 | update-span coalescing, native CPU stacks, GPU-write preservation, overflow dedup, equal-depth ties |
| 2026-09-17 | PRs #3450–#3452, #3461–#3468, #3477, #3484 | light-volume pruning, unbounded yaw visibility tests, million capacity, overflow demand sizing, live-count lighting and sorting, full-frame GPU accounting, source-face presentation, geometric AO |
| 2026-09-18 | — | objective seeded from the recovered Codex session worklists |
| 2026-09-21 | PRs #3577, #3645 | `--yaw` takes radians and `repeat_profile.py` gates the logged pose; continuous yaw is a profiled fixture checked from the run witness, and all 300 poses of a full turn drop nothing (`docs/perf/continuous-yaw-sweep.md`) |
| 2026-11-16 | #4954 / PR #5084; #5009 / PR #5073; #5006 / PR #5118 | hidden overflow-lane faces rejected before sort, relight and draw (at 45°, 2,364,165 candidates → 51,719 lane records); static residents stop paying per-update work; windowed fog-reveal cadence control documented |
| 2026-11-29 | #4990, #5004 | epics closed, six children each: render-thread CPU and Metal backend overheads; fixed-update cost at a million residents |
| 2026-12-07 | #4952 | epic closed, nine children: per-frame geometry cost follows screen coverage under yaw |
| 2026-12-08 | #5000 / PR #5161 | bounded Metal frame overlap with paced input; Release million control reads 11.52 ms at 0° and 9.76 ms at 58.31°, with 0.7 and 0.6 fixed updates per rendered frame (`docs/perf/metal-frame-overlap/README.md`) |
| 2026-12-11 | #5236 / PR #5242 | rotation slowdown since `44955ae9f` attributed: #5202 adds 0.50 to 0.73 ms at 45° and 0.99 ms on the sweep, accepted by the owner; `f6d489ad6` reads 10.97–11.12 ms at 45° and 12.12–12.38 ms on the sweep |
| 2026-12-23 | sweep; #6258 | re-checked against master `f980aa72e` from committed records; no row ticks; the reference task #4950 is still open; epic #6258 filed with 7 children to measure the chunk gate before a bound hierarchy is built |
| 2026-12-24 | owner decision | row 2 split in two: the overflow-drops half is ticked on `docs/perf/continuous-yaw-sweep.md` and the drop check in `scripts/perf/repeat_profile.py`; the nine-yaw `IRCanvasStress` identity half is its own open row 3, and the rows after it move down by one |
| 2026-12-27 | #6674 / #6258 | The owner’s 2026-12-25 decisions give frozen and moving waves the same frame-time limits in rows 1 and 2, shifting later rows down one. Epic #6258 closed after the measured chunk-gate cost ruled out a hierarchy (#6264 closed without code). Row 7 now sets a cost bound. |
| 2026-12-29 | #6688 / #6258 | The owner’s 2026-12-26 decision measures rotation parity by GPU time at zoom 1, replacing the 2.06× frame-time ratio at zoom 4. Frame time waits for the display, and the 64³ cube runs off the screen at zoom 4. The row stays open at 1.39× against 1.25×. |
