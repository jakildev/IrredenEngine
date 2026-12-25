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
  FULL mode, zoom 4, default lighting and shadows, under a continuous yaw
  sweep, Release build, stage profiling off: mean frame ≤ 16.67 ms and p99
  ≤ 25 ms on the M4 Max Metal reference host, recorded with
  `scripts/perf/repeat_profile.py` and committed under `docs/perf/` with
  binary, shader and runtime-script fingerprints.
- [x] The same population reports zero overflow drops across a 15-pose yaw
  sweep, and `scripts/perf/repeat_profile.py` rejects a sweep run that drops.
- [ ] The nine-yaw `IRCanvasStress` capture set stays RGB-identical across
  every optimization PR (`render-verify`).
- [ ] Rotation parity: the 64³ zoom-4 cell's 45°/0° frame-time ratio falls
  from 2.06× (30.3 / 14.7 ms Debug) to ≤ 1.25× at matched projected extent
  (`docs/perf/rotation-controls.md` fixture).
- [ ] Zoom parity: at fixed population the zoom 1 → zoom 4 frame-time ratio
  is ≤ 1.25× at both 0° and 45° (today 1.41× / 1.33× Debug).
- [ ] Visibility rejection is hierarchical: a region query rejects
  off-viewport populations before per-voxel compaction, the cull readback
  reports admitted-vs-total for it, and the unbounded-depth yaw suite
  (`ContinuousYawViewportHasNoDepthCutoff`,
  `StaticChunkReentersViewportAcrossFullYawTurn`) stays green.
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
Checked against master `f980aa72e` on 2026-12-23 from committed records; no
run was taken for this update and no row verifies. Apple M4 Max, Metal,
Release, stage profiling off, frozen wave, zoom 4:

| Million control | Mean frame ms | Source |
|---|---:|---|
| 0° / 45°, September reference | 34.30 / 44.60 | `docs/perf/million-controls.md` § Reference |
| 0° / 58.31°, 2026-12-08, overlap arm | 11.52 / 9.76 | `docs/perf/metal-frame-overlap/README.md` |
| 45° / full-turn sweep, master `f6d489ad6` | 10.97–11.12 / 12.12–12.38 | `docs/perf/million-rotation-attribution/arm-means.json` |

Rows 1 to 3: the row-1 reference is not recorded. No committed table holds
the sweep's p99 with binary, shader and runtime-script fingerprints; #4950
(open) owns it and the rewrite of this section from it. Its thread holds an
uncommitted reading (2026-11-25): all-frame p99 22.07 ms on the sweep, and a
24.07 ms mean with every entity moving. Row 2 is met: all 300 poses of the
full-turn sweep drop nothing (`docs/perf/continuous-yaw-sweep.md`),
`repeat_profile.py` fails a run whose overflow list drops an entry
(`overflow_failure`), and hidden lane faces are rejected before the sort
(PR #5084: at 45°, 2,364,165 candidates become 51,719 lane records). Row 3,
the nine-yaw `IRCanvasStress` identity, is a per-PR practice with no committed
check; the owner split it from row 2 on 2026-12-24.

Rows 4 to 6: neither parity ratio is measured at its fixture on current
master; #6265 adds the matched-extent rotation arms. Rejection is a flat loop
over 256-slot allocation chunks (`buildChunkVisibilityMask`) and a per-voxel
GPU test, with no region query and no admitted-against-total report; both yaw
tests are in `test/ecs/chunk_bounds_eviction_test.cpp`. Epic #6258 (7
children, #6259–#6265, filed 2026-12-23) measures the chunk gate first, and
#6263 rules on building the bound hierarchy (#6264).

Rows 7 to 9: static residents stop paying per-update work (PR #5073,
`docs/design/static-residents.md`), the cadence control is documented
(`docs/perf/fog-reveal-stagger.md`), and the 2026-12-08 reports read 0.7 and
0.6 fixed updates per rendered frame at the two static poses; the sweep and
moving-wave figures are uncommitted. The visual gates were not run for this
update; `docs/design/voxel-and-sdf-rendering.md` § Current acceptance work
still lists the SDF BOX extent, SDF face ownership and OpenGL validation as
open. #2817 and #3471 are closed, #3130 is open, and no OpenGL host has run
the million control (`docs/perf/capacity-envelope/README.md`).

Epics closed: #4990 and #5004 (2026-11-29) and #4952 (2026-12-07). Open: #4946
(#4950 remains), #4997 (#5283 and #6014 remain) and #6258. The owner accepted
the 0.5 to 1.0 ms the single sun-shadow receiver model costs under rotation
(#5236).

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
