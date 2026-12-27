# The chunk-gate reading, and the ruling on the bound hierarchy

**The bound hierarchy over voxel-pool chunks is not built.** It was to be built
if the CPU chunk gate cost 0.3 ms a frame or more on a rotated pose. In 17 runs
across four arms the gate costs 0.060 to 0.096 ms. The highest value is a third
of the floor.

| Reading | Value | Floor | Ruling |
|---|---|---|---|
| 1. The hierarchy: `vs1_chunk_gate` per frame, frozen rotated arms | 0.060 to 0.096 ms | 0.3 ms in every run of one arm | Refuted. #6264 closes with no code. |
| 2. Storage order: scattered minus grid in `BuildLightOcclusionGrid::Refresh`, moving zoom-16 pair | middle value 0.713 ms of five runs | 0.5 ms | Follow-up filed as #6663, blocked on #6533. |
| 3. Dispatch width: `voxelCompact` exclusive time, grid order, zoom 16, frozen | 0.105 to 0.151 ms | 0.3 ms | No follow-up. |

The owner made these rulings on 2026-12-25, on the umbrella issue #6258, from
runs that already existed. No capture was taken for this page. Reading 1 says
nothing about pools larger than this one.

## What the runs are

Every run is a Release `IRPerfGrid` at one million entities on an Apple M4 Max,
macOS 27.2.1, Metal, offscreen. All were taken on a shared host while other
agents were building, and **none was taken with the quiet guard on**. The
question put to the owner said so, and the owner accepted them for this ruling.
They rank costs. They are not reference milliseconds, and a later change must
not be compared against them.

| Runs | Tree | Launched by | Sun record pool | Frames | Manifest | Quiet guard | One-minute load | Reports |
|---|---|---|---|---:|---|---|---|---|
| P | `f766c6241` | IRPerfGrid through `fleet-run --counts-only` | default | 60 and 300 | no | none raised | not recorded | [raw/unmanifested/f766c6241](raw/unmanifested/f766c6241/) |
| M1, M2 | `2b913c23a` | `million_controls.py --motion all --rounds 2` | default | 300 | yes | unguarded | 6.8 to 100.8 | [million-moving-attribution/raw](../million-moving-attribution/raw/) |
| S1, S2 | `4b43fe292` | IRPerfGrid launched directly | default | 60 | no | none raised | not recorded | [raw/unmanifested/4b43fe292-1](raw/unmanifested/4b43fe292-1/), [-2](raw/unmanifested/4b43fe292-2/) |
| D | `647f5adac` | `chunk_gate_controls.py --profiling on` | default | 60 | yes | unguarded | 10.6 to 53.5 | [release-default](../surface-draw-allocation-order/release-default/) |
| C8 | `647f5adac` | the same, `--sun-record-capacity 8` | 8 | 60 | yes | unguarded | 10.8 to 45.1 | [release-pool-8](../surface-draw-allocation-order/release-pool-8/) |
| C4M | `647f5adac` | the same, `--sun-record-capacity 4194304` | 4,194,304 | 60 | yes | unguarded | 9.3 to 12.6 | [release-pool-4194304](../surface-draw-allocation-order/release-pool-4194304/) |

- **M, D, C8 and C4M have manifests**, with the binary, shader and script
  hashes, the arguments, the launch time and the load of each run. They were
  committed with the pages they were taken for
  ([million-moving-attribution](../million-moving-attribution/README.md),
  [surface-draw-allocation-order](../surface-draw-allocation-order.md)) and
  are read in place.
- **P, S1 and S2 have no manifest.** The epic's steward ran them by hand to
  check the plans, and reported them on #6263 (the corrections of 2026-12-25).
  Their reports are committed here unchanged. The tree, the Release build and
  the load (12 to 63 for S1 and S2) are the steward's statement. Nothing in a
  report can confirm them, and no binary or shader hash exists.
- The arguments of P, S1 and S2 are the ones `chunk_gate_controls.py` and
  `million_controls.py` pass. P's zoom-4 cases leave out `--zoom 4`, which is
  the preset's default, and its tree predates the `spawn_order` field.
- D, C8 and C4M used `647f5adac` plus the uncommitted sun record capacity
  option in `scripts/perf/chunk_gate_controls.py` and the corresponding edits in
  `scripts/perf/test_chunk_gate_controls.py`. The runs differ only in the sun
  shadow record pool. All three count for Reading 1 because the pool affects
  GPU work while the chunk gate behaves the same. The per-arm table below
  uses default-pool runs only.
- The million control at 45° and the grid-order arm at zoom 4 are the same
  scene. One is run for 300 frames by `million_controls.py` and the other for
  60 by `chunk_gate_controls.py`.

[cases.json](cases.json) lists all 42 runs with their reports, manifests,
arguments and load. [summary.md](summary.md) holds the tables on this page as
the script prints them. [readings.py](readings.py) writes both from the reports:

```bash
python3 docs/perf/chunk-gate-controls/readings.py --check
```

It checks each run first: a million entities, a chunk-gate witness on every
frame, no dropped overflow entry, a clean Release manifest where one exists, and
`chunk_gate_controls.py`'s own matrix checks on S1, S2, D, C8 and C4M. It exits 1
if a reading would change its ruling. When the M runs were taken, one check of
`million_controls.py` refused the frozen sweep's culled count. That check is
wrong for a sweep (#6535), and no reading uses the count.

## Reading 1: the hierarchy

**Rule.** `R` is the per-frame mean of the CPU scope `vs1_chunk_gate` on Release
frozen arms with stage profiling on, in spatial allocation order, at a rotated
pose: the million control at 45° and on the sweep, and the grid-order arms at
zoom 4 and 16. Build the hierarchy if `R` is 0.3 ms or more in every run of at
least one arm. Otherwise it is refuted.

| Arm | Run | `vs1_chunk_gate` ms per frame | Longest call ms | Frames | Same scope, stage profiling off |
|---|---|---:|---:|---:|---:|
| million control, 45°, frozen | M1 | 0.061 | 0.141 | 300 | 0.060 |
| million control, 45°, frozen | M2 | 0.060 | 0.068 | 300 | 0.059 |
| million control, sweep, frozen | P | 0.096 | 3.385 | 300 | — |
| million control, sweep, frozen | M1 | 0.092 | 2.495 | 300 | 0.092 |
| million control, sweep, frozen | M2 | 0.093 | 2.495 | 300 | 0.092 |
| grid order, zoom 4, frozen | P | 0.061 | 0.151 | 60 | — |
| grid order, zoom 4, frozen | S1 | 0.065 | 0.069 | 60 | — |
| grid order, zoom 4, frozen | S2 | 0.065 | 0.078 | 60 | — |
| grid order, zoom 4, frozen | D | 0.065 | 0.074 | 60 | — |
| grid order, zoom 4, frozen | C8 | 0.064 | 0.074 | 60 | — |
| grid order, zoom 4, frozen | C4M | 0.064 | 0.068 | 60 | — |
| grid order, zoom 16, frozen | P | 0.063 | 0.077 | 60 | — |
| grid order, zoom 16, frozen | S1 | 0.067 | 0.079 | 60 | — |
| grid order, zoom 16, frozen | S2 | 0.067 | 0.071 | 60 | — |
| grid order, zoom 16, frozen | D | 0.067 | 0.077 | 60 | — |
| grid order, zoom 16, frozen | C8 | 0.067 | 0.072 | 60 | — |
| grid order, zoom 16, frozen | C4M | 0.069 | 0.081 | 60 | — |

**Ruling: refuted.** No arm reaches 0.3 ms in any run. The runs with manifests
(M1, M2, D, C8, C4M) read 0.060 to 0.093 ms, and the owner's answer rests on
those. The runs without one read 0.061 to 0.096 ms.

- **The scattered arms read the same**, 0.062 to 0.071 ms over ten runs
  ([summary.md](summary.md)). They are not in the rule, which asks for spatial
  order.
- **Stage profiling does not move the scope.** The M arms were also run with
  stage profiling off, and the scope reads within 0.001 ms. This is a
  cross-check and does not count toward the ruling.
- **The reading is far from the floor, and load pushes it up.** Other builds
  on the host can add time to a CPU scope and cannot remove it. One-minute
  load was 6.8 to 100.8 during the runs with a manifest.

**The sweep without its cardinal frames.** The hierarchy leaves the cardinal
path alone, and four of the sweep's 300 frames are at a cardinal. Each one
rebuilds every chunk from its voxels inside this scope. The report has no
per-frame series for a scope, so the other 296 frames are bounded: lowest if
each cardinal frame cost the scope's longest call, highest if the four cost
nothing.

| Run | Cardinal frames | All 300 frames | Longest call | Other 296, at least | Other 296, at most |
|---|---:|---:|---:|---:|---:|
| P | 4 | 0.096 | 3.385 | 0.052 | 0.097 |
| M1 | 4 | 0.092 | 2.495 | 0.060 | 0.093 |
| M2 | 4 | 0.093 | 2.495 | 0.061 | 0.094 |

The true value is near the low end. The 45° arm never crosses a cardinal and
reads 0.060 ms, so about a third of the sweep's reading is work the hierarchy
would not have saved.

## Reading 2: storage order

**Rule as planned.** File a follow-up for storage-order or per-set gating work
if the scattered arm's frame mean is 0.5 ms or more above its grid twin's in
every run, or if the moving scattered arm uploads at least twice the grid arm's
position bytes. This reading cannot rule the hierarchy in.

**Neither half can decide.** The byte half cannot fire: a frame uploads at most
16,000,000 bytes, and the grid arm already uploads 11,624,737, so the ratio is
1.38 in every run. The frame-mean half fires on no pair, for reasons that are
not about storage order (the table is at the end of this section).

**Rule the owner chose (answer 2a).** Take the scattered arm's extra time in
`BuildLightOcclusionGrid::Refresh` on the moving zoom-16 pair. That scope
rebuilds the chunk bounds on a rotated frame. File the follow-up if the middle
value of the runs is 0.5 ms or more.

| Run | Grid `Refresh` ms | Scattered | Difference | Grid slots rebuilt per frame | Scattered | Grid ns per slot | Scattered ns per slot |
|---|---:|---:|---:|---:|---:|---:|---:|
| S1 | 1.792 | 2.505 | +0.713 | 726,618 | 1,000,000 | 2.47 | 2.50 |
| S2 | 1.850 | 2.633 | +0.783 | 726,618 | 1,000,000 | 2.55 | 2.63 |
| D | 2.032 | 2.464 | +0.432 | 726,618 | 1,000,000 | 2.80 | 2.46 |
| C8 | 1.705 | 2.889 | +1.184 | 726,618 | 1,000,000 | 2.35 | 2.89 |
| C4M | 1.736 | 2.358 | +0.622 | 726,618 | 1,000,000 | 2.39 | 2.36 |

**Ruling: the follow-up is filed, as #6663, blocked on #6533.** The middle
value is 0.713 ms. Four of the five runs are at or above 0.5 ms, and the three
runs with a manifest have a middle value of 0.622 ms. Scattered order rebuilds
273,382 extra slots per frame in every run. Dividing the time difference by
those extra slots gives 1.6 to 4.3 ns per extra slot. Dividing each arm's
whole scope time by all its slots gives 2.4 to 2.9 ns per slot. #6533
makes this rebuild faster for both orders, so #6663 measures again after it.

The frame-mean half, as planned, for the record:

| Pair | Run | Grid steady frame ms | Scattered | Difference | Grid GPU envelope | Scattered | Grid pacer sleep | Scattered | Grid fixed updates per frame | Scattered |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| zoom 16, moving | S1 | 26.02 | 38.45 | +12.43 | 8.10 | 8.69 | 0.00 | 0.00 | 1.90 | 2.37 |
| zoom 16, moving | S2 | 50.77 | 51.71 | +0.94 | 8.76 | 8.37 | 0.00 | 0.00 | 3.10 | 3.27 |
| zoom 16, moving | D | 31.19 | 27.08 | -4.11 | 8.03 | 9.41 | 0.00 | 0.00 | 2.12 | 1.92 |
| zoom 16, moving | C8 | 18.02 | 45.33 | +27.31 | 8.11 | 8.82 | 0.00 | 0.00 | 1.22 | 2.95 |
| zoom 16, moving | C4M | 26.93 | 32.49 | +5.56 | 13.09 | 20.65 | 0.00 | 0.00 | 1.80 | 2.17 |
| zoom 16, frozen | S1 | 8.35 | 8.42 | +0.08 | 5.99 | 5.72 | 4.02 | 2.86 | 0.50 | 0.50 |
| zoom 16, frozen | S2 | 8.34 | 8.78 | +0.43 | 4.98 | 6.36 | 4.28 | 3.05 | 0.50 | 0.53 |
| zoom 16, frozen | D | 8.38 | 8.90 | +0.52 | 6.11 | 6.60 | 4.17 | 2.98 | 0.50 | 0.55 |
| zoom 16, frozen | C8 | 8.39 | 8.78 | +0.40 | 6.69 | 6.31 | 3.83 | 2.96 | 0.52 | 0.53 |
| zoom 16, frozen | C4M | 12.48 | 20.27 | +7.79 | 12.26 | 19.93 | 0.19 | 0.12 | 0.77 | 1.27 |
| zoom 4, frozen | S1 | 9.06 | 9.11 | +0.05 | 8.71 | 7.84 | 1.20 | 2.99 | 0.57 | 0.58 |
| zoom 4, frozen | S2 | 9.18 | 9.12 | -0.06 | 8.77 | 7.83 | 1.04 | 3.04 | 0.58 | 0.58 |
| zoom 4, frozen | D | 9.11 | 9.17 | +0.06 | 8.73 | 7.81 | 0.83 | 2.70 | 0.57 | 0.58 |
| zoom 4, frozen | C8 | 8.46 | 8.97 | +0.51 | 7.31 | 7.71 | 3.81 | 3.00 | 0.50 | 0.57 |
| zoom 4, frozen | C4M | 27.62 | 52.22 | +24.59 | 27.01 | 49.15 | 0.14 | 0.12 | 1.68 | 3.10 |

- **Moving pair.** The two arms ran different numbers of fixed updates per
  frame, 1.22 to 3.27, and a busy host alone produces that. The difference
  runs from −4.11 to +27.31 ms.
- **Frozen pairs.** A frame cannot read below 8.33 ms, and outside C4M the
  pacer sleeps for 0.8 to 4.3 ms of it. An arm can cost that much more and
  show the same frame mean, so a small difference here is not evidence that
  storage order is free.
- **Zoom 4.** Scattered order uses less GPU time than grid order at the
  default pool (7.8 against 8.7 ms). That is the sun record pool and not a
  benefit of the order: see
  [surface-draw-allocation-order](../surface-draw-allocation-order.md).
- **C4M** holds every sun record. The moving grid-order arm at zoom 16
  goes from a GPU envelope of 8.03 to 8.76 ms at the default pool to 13.09 ms
  with C4M, about 1.5 to 1.6 times as long. The other arms in the table take
  at least twice as long on the GPU. The C4M frame means include the cost of
  changing the record pool.

## Reading 3: dispatch width

**Rule.** File a follow-up for admitted-chunk-list dispatch if `voxelCompact`
exclusive GPU time at grid order, zoom 16, is 0.3 ms or more. The plan did not
say which of the two zoom-16 arms decides. The owner chose the frozen one.

| Run | Sun record pool | Frozen `voxelCompact` ms | Frozen GPU envelope | Moving `voxelCompact` ms | Moving GPU envelope |
|---|---|---:|---:|---:|---:|
| P | default | 0.151 | 6.19 | 0.437 | 8.51 |
| S1 | default | 0.129 | 5.99 | 0.409 | 8.10 |
| S2 | default | 0.105 | 4.98 | 0.434 | 8.76 |
| D | default | 0.131 | 6.11 | 0.426 | 8.03 |
| C8 | 8 | 0.150 | 6.69 | 0.452 | 8.11 |
| C4M | 4,194,304 | 0.116 | 12.26 | 0.212 | 13.09 |

**Ruling: no follow-up.** The frozen arm reads 0.105 to 0.151 ms in six runs,
half the floor at most.

The moving arm reads 0.409 to 0.452 ms in five runs and 0.212 ms in the sixth.
The compact stage was given the same input in all six: 1,687 admitted chunks of
3,907 a frame. In the sixth the GPU frame was 13.1 ms instead of 8.0 to 8.8.
So the moving value depends on something other than dispatch width. The cause
is not established, and nothing is filed for it.

## Per arm

Default-pool runs only. A cell is the middle value, with the range when the
runs differ. Times are ms.

| Arm | Runs | Frame mean, profiling off | Frame p99, profiling off | Steady frame mean | First frame | Fixed updates per frame | GPU envelope | Pacer sleep | `vs1_chunk_gate` | `BuildLightOcclusionGrid::Refresh` | `voxelCompact` | `perAxisSurfaceFb` |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| million control, 45°, frozen | M1, M2 | 8.41 (8.33 to 8.48) | 8.89 (8.54 to 9.24) | 9.21 | 1.0 (0.9 to 1.1) | 0.55 | 8.51 (8.49 to 8.53) | 0.00 | 0.060 (0.060 to 0.061) | 0.000 | 0.214 (0.212 to 0.216) | 1.988 (1.964 to 2.013) |
| million control, sweep, frozen | P, M1, M2 | 9.59 (9.48 to 9.70) | 12.45 (12.11 to 12.78) | 10.66 (10.66 to 10.80) | 3.2 (3.1 to 4.3) | 0.63 (0.63 to 0.64) | 9.75 (9.73 to 9.82) | 0.00 | 0.093 (0.092 to 0.096) | 0.000 | 0.225 (0.214 to 0.226) | 1.903 (1.874 to 1.966) |
| grid order, zoom 4, frozen | P, S1, S2, D | not on record | not on record | 9.12 (9.06 to 9.18) | 10.1 (10.0 to 10.4) | 0.57 (0.57 to 0.58) | 8.72 (8.71 to 8.77) | 1.05 (0.83 to 1.20) | 0.065 (0.061 to 0.065) | 0.000 | 0.230 (0.210 to 0.253) | 1.955 (1.926 to 2.008) |
| grid order, zoom 16, frozen | P, S1, S2, D | not on record | not on record | 8.36 (8.34 to 8.38) | 8.3 (8.3 to 8.4) | 0.50 (0.50 to 0.52) | 6.05 (4.98 to 6.19) | 4.10 (3.90 to 4.28) | 0.067 (0.063 to 0.067) | 0.000 | 0.130 (0.105 to 0.151) | 0.308 (0.246 to 0.316) |
| scattered order, zoom 4, frozen | S1, S2, D | not on record | not on record | 9.12 (9.11 to 9.17) | 11.0 (10.7 to 11.2) | 0.58 | 7.83 (7.81 to 7.84) | 2.99 (2.70 to 3.04) | 0.065 (0.064 to 0.065) | 0.000 | 0.249 (0.248 to 0.263) | 0.586 (0.585 to 0.590) |
| scattered order, zoom 16, frozen | S1, S2, D | not on record | not on record | 8.78 (8.42 to 8.90) | 9.2 (8.4 to 9.8) | 0.53 (0.50 to 0.55) | 6.36 (5.72 to 6.60) | 2.98 (2.86 to 3.05) | 0.064 (0.064 to 0.065) | 0.000 | 0.206 (0.193 to 0.218) | 0.279 (0.241 to 0.292) |
| grid order, zoom 16, moving | P, S1, S2, D | not on record | not on record | 28.60 (23.94 to 50.77) | 362.9 (357.8 to 423.2) | 2.01 (1.73 to 3.10) | 8.31 (8.03 to 8.76) | 0.00 | 0.074 (0.068 to 0.083) | 1.821 (1.754 to 2.032) | 0.430 (0.409 to 0.437) | 0.881 (0.854 to 0.920) |
| scattered order, zoom 16, moving | S1, S2, D | not on record | not on record | 38.45 (27.08 to 51.71) | 362.9 (355.0 to 378.5) | 2.37 (1.92 to 3.27) | 8.69 (8.37 to 9.41) | 0.00 | 0.069 | 2.505 (2.464 to 2.633) | 0.258 (0.249 to 0.277) | 0.351 (0.346 to 0.368) |
| million control, 45°, moving | M1, M2 | 21.46 (21.21 to 21.71) | 40.20 (39.03 to 41.36) | 23.09 (19.87 to 26.31) | 350.5 (347.6 to 353.3) | 1.42 (1.25 to 1.58) | 8.70 (8.48 to 8.91) | 0.00 | 0.068 (0.063 to 0.072) | 2.407 (2.229 to 2.584) | 0.297 (0.286 to 0.308) | 1.611 (1.547 to 1.675) |
| million control, sweep, moving | M1, M2 | 23.04 (21.55 to 24.53) | 47.64 (46.05 to 49.24) | 22.77 (19.51 to 26.02) | 308.0 (300.6 to 315.4) | 1.41 (1.23 to 1.59) | 10.02 (10.02 to 10.03) | 0.00 | 0.097 (0.094 to 0.100) | 2.406 (2.316 to 2.497) | 0.253 (0.252 to 0.253) | 1.766 (1.736 to 1.797) |

| Arm | Chunks admitted per frame | Tested | Total | Slots per survivor | Position bytes per frame | Cull slots rebuilt per frame |
|---|---:|---:|---:|---:|---:|---:|
| million control, 45°, frozen | 3,426 | 3,907 | 3,907 | 1.085 | 0 | 0 |
| million control, sweep, frozen | 3,829 | 3,907 | 3,907 | 1.228 | 0 | 13,333 |
| grid order, zoom 4, frozen | 3,426 | 3,907 | 3,907 | 1.085 | 0 | 0 |
| grid order, zoom 16, frozen | 1,690 | 3,907 | 3,907 | 3.777 | 0 | 0 |
| scattered order, zoom 4, frozen | 3,907 | 3,907 | 3,907 | 1.237 | 0 | 0 |
| scattered order, zoom 16, frozen | 3,907 | 3,907 | 3,907 | 8.733 | 0 | 0 |
| grid order, zoom 16, moving | 1,687 | 3,907 | 3,907 | 3.746 (3.745 to 3.754) | 11,624,737 | 726,618 |
| scattered order, zoom 16, moving | 3,907 | 3,907 | 3,907 | 8.685 (8.675 to 8.710) | 16,000,000 | 1,000,000 |
| million control, 45°, moving | 3,426 | 3,907 | 3,907 | 1.085 | 15,056,978 | 941,061 |
| million control, sweep, moving | 3,829 | 3,907 | 3,907 | 1.228 | 15,856,413 (15,856,370 to 15,856,456) | 991,251 (991,249 to 991,252) |

How to read the columns:

- **Only the first two timing columns come from profiling-off runs.** Every
  other column is from the profiling-on run of the same arm, whose GPU stage
  timers add work. Do not subtract one kind from the other.
- **Scopes are ms per recorded frame**: the report's average per call, times
  its calls, divided by the frames. Stages are exclusive GPU ms per sampled
  invocation.
- **First frame.** A moving run's window includes the scene's start-up frame,
  300 to 423 ms here. The steady mean leaves out the first quarter of the
  window, so use it for a moving arm.
- **Slots per survivor** is admitted pool slots per voxel the compact kept.
  It measures how loose the chunk bounds are: 1.09 on screen in grid order,
  8.73 off screen in scattered order.
- **The gate tests every chunk.** `Tested` equals `Total` in every run, which
  is the flat loop the hierarchy would have replaced.

## Not on record

The plan for this page asked for a guarded capture of both control scripts.
The ruling was made without it, so these are missing:

- **A quiet-guarded run.** There is none.
- **Profiling-off runs of the six chunk-gate arms.** Their frame mean and p99
  are not on record. No reading uses them.
- **Drawable wait.** Every run was offscreen and acquired no drawable, so no
  report has `presented_drawable_wait_ms`. The pacer sleep is the offscreen
  equivalent: the time a frame waits for its 8.33 ms interval.
- **Manifests for P, S1 and S2**, as said above.
- **The plan's host-event check on the moving arms.** The plan called a round
  more than 15% from its arm's middle frame mean a host event that invalidates
  the matrix. The frozen arms pass: every default-pool run is within 4%. The
  two moving zoom-16 arms do not (77% and 34%), because the fixed-update count
  per frame varied with load. Readings 1 and 3 use frozen arms only. Reading 2
  uses a CPU scope of the moving pair whose cost per slot held at 2.4 to
  2.9 ns in all five runs.

## What the measured trees do not hold

None of the four trees holds any of these, so every moving-arm value above is
from before them:

| Change | State on 2026-12-25 | What it changes |
|---|---|---|
| Moving transform propagation, for #6532 | on master as `2cc167845` | The moving arms' UPDATE time |
| Batched dynamic voxel child updates, for #6534 | on master as `ad26768f3` | The moving arms' `UpdateVoxelSetChildren` |
| Chunk bound rebuilds on the job workers, #6533 | on master as `702740d28` | `BuildLightOcclusionGrid::Refresh`, the scope Reading 2 uses |
| No exact sun-shadow search far past the record ceiling, #6607 | not in the measured trees | `perAxisSurfaceFb` in grid order |

None of them edits the frozen chunk gate, so Reading 1 does not depend on them.
