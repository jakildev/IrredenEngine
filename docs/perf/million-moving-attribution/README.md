# The moving million: where the extra frame time goes

These rounds rank costs. They are not the reference: two rounds on a shared
host, taken while other agents were building. Read which term is large, and do
not compare a later change against these milliseconds
([million-controls.md](../million-controls.md) holds the reference recipe).

When all one million entities move, a frame takes 27.24 ms instead of 11.60 ms
at yaw 0, and 23.04 ms instead of 9.59 ms on the yaw sweep. Almost all of the
difference is CPU time. The GPU does the same work in both arms.

| Extra ms per frame, moving minus frozen | yaw 0 | sweep | Follow-up |
|---|---:|---:|---|
| UPDATE systems, at 1.60 and 1.34 updates per frame | +8.83 | +7.59 | #6532, measured after in [moving-update-systems](../moving-update-systems/README.md) |
| Rebuilding the bounds of every voxel chunk | +2.61 | +2.37 | #6533, measured after in [chunk-bounds-on-workers](../chunk-bounds-on-workers/README.md) |
| `UpdateVoxelSetChildren` | +1.42 | +1.44 | #6534 |
| `update` outside its systems | +0.86 | +0.87 | none: scene start-up, not motion |
| All other render systems | +1.13 | +0.46 | none: no single one reaches 1 ms |
| GPU | +0.14 | −0.26 | none: under 1 ms |
| Unexplained remainder | +0.65 | +0.98 | none: under 1 ms |
| **Frame** | **+15.64** | **+13.45** | |

The remainder is 4% of the difference at yaw 0 and 7% on the sweep, so no
further instrument is needed. The bounds row is `vs1_chunk_gate` plus
`BuildLightOcclusionGrid::Refresh`.

## Runs

- Command, from a tree at `2b913c23a`:
  `python3 scripts/perf/million_controls.py --tree build-release --motion all --rounds 2 --output <dir>`
- Apple M4 Max, Metal, Release, AC power, 300 frames a run, 30 runs, one binary.
  Every run is `RESULT=CLEAN` and `QUIET=unguarded`. One-minute load was 7.5 to
  17.3 on 14 CPUs for the eight profiling-off runs the frame tables use.
- [cases.json](cases.json) records the two rounds and every case's arguments.
  [summary.md](summary.md) and [gpu-summary.md](gpu-summary.md) are the tool's
  own output. [raw/](raw/) holds each run's report, log and manifest.
  Personal checkout paths in the logs and manifests read `<worktree>`.
- No round is a host event: every frozen round is within 2% of its arm's
  median, against a limit of 15%.
- The 45° arms and the three `release-profiling-off-blocking-*` arms are kept in
  `raw/` and not used here.

Two things did not go to plan:

- **The matrix stopped once and was resumed.** `release-profiling-on-yaw45` in
  round 2 waited 600 s for the benchmark lock and gave up. That case and the
  two after it (`release-profiling-on-yaw0-moving`, `release-profiling-on-yaw0`)
  were then run through `repeat_profile.py` with the same arguments, in the same
  order. None of the three is a source for the frame tables. The two at yaw 0
  are half of that pose's GPU stage table, and load was 70 and 81 when they ended.
- **One of the tool's checks refused the finished matrix.** The per-run checks
  passed on all 30 runs: population, profiling arm, pose, pivot, overflow, zoom
  and static residents. The binary, shader, script and power fingerprints agree.
  The culled-count check passed at 0° and 45° and refused the frozen sweep,
  whose two rounds average 798,068.7 and 798,057.6 visible voxels. They hold 300
  and 299 cull samples, and on a sweep each sample is another pose. The totals
  differ by 801,388, which is one pose's count, and both maxima are 811,173. The
  scenes are the same and the check is wrong for a sweep (#6535). The summary
  was therefore written by calling the tool's `summarize` directly.

## The breakdown

Each value is the mean of the two rounds, in ms per frame over all 300 frames.
The unindented rows add up to `Frame`. [breakdown.py](breakdown.py) prints these
tables from `raw/`.

### yaw 0

Reports: `raw/release-profiling-off-yaw0/` and
`raw/release-profiling-off-yaw0-moving/`, `round-1` and `round-2`, `run-1.txt`.

| Term, ms per frame | Frozen | Moving | Difference |
|---|---:|---:|---:|
| UPDATE systems | 0.02 | 8.85 | +8.83 |
| &nbsp;&nbsp;FogRevealEval | 0.00 | 3.54 | +3.54 |
| &nbsp;&nbsp;PropagateTransform | 0.01 | 2.13 | +2.12 |
| &nbsp;&nbsp;PeriodicIdle | 0.00 | 1.56 | +1.56 |
| &nbsp;&nbsp;PeriodicIdlePositionOffset | 0.00 | 1.56 | +1.56 |
| &nbsp;&nbsp;FogSubjectAdopt | 0.00 | 0.03 | +0.03 |
| &nbsp;&nbsp;other update systems | 0.01 | 0.03 | +0.02 |
| `update` outside its systems (start-up) | 0.00 | 0.87 | +0.86 |
| RENDER systems | 0.51 | 5.67 | +5.16 |
| &nbsp;&nbsp;`vs1_chunk_gate` | 0.01 | 2.57 | +2.57 |
| &nbsp;&nbsp;`vs1_pos` | 0.00 | 0.24 | +0.24 |
| &nbsp;&nbsp;rest of SingleVoxelToCanvasFirst | 0.12 | 0.19 | +0.07 |
| &nbsp;&nbsp;`BuildLightOcclusionGrid::Refresh` | 0.00 | 0.04 | +0.04 |
| &nbsp;&nbsp;rest of BuildLightOcclusionGrid | 0.21 | 0.99 | +0.78 |
| &nbsp;&nbsp;UpdateVoxelSetChildren | 0.00 | 1.42 | +1.42 |
| &nbsp;&nbsp;other render systems | 0.17 | 0.22 | +0.04 |
| INPUT systems | 0.00 | 0.00 | +0.00 |
| GPU (`commandBufferSpans`) | 11.05 | 11.19 | +0.14 |
| Pacing | 0.00 | 0.00 | +0.00 |
| Remainder | 0.02 | 0.67 | +0.65 |
| Frame | 11.60 | 27.24 | +15.64 |

| Counter | Frozen | Moving | Difference |
|---|---:|---:|---:|
| Fixed updates per frame, all frames | 0.70 | 1.60 | +0.90 |
| Fixed updates per frame, steady frames | 0.70 | 1.56 | +0.86 |
| UPDATE systems, ms per update | 0.03 | 5.53 | +5.50 |
| Position upload, MB per frame | 0.00 | 15.98 | +15.98 |
| Position copies per frame | 0.00 | 3.91 | +3.91 |
| Cull bound slots rebuilt per frame | 0.00 | 1,015,346.35 | +1,015,346.35 |
| Cull write notifications per frame | 0.00 | 6,851.64 | +6,851.64 |
| Most frames in flight at a frame's start | 1.00 | 0.00 | -1.00 |
| Steady frame mean, ms | 11.65 | 25.92 | +14.27 |
| First frame, all of it, ms per frame | 0.00 | 1.02 | +1.02 |
| Longest `update` call less every system's longest call, ms per frame | 0.00 | 0.84 | +0.84 |
| Warm-up after the first frame, above the steady mean, ms per frame | -0.01 | 0.39 | +0.40 |

### Yaw sweep

Reports: `raw/release-profiling-off-yawsweep/` and
`raw/release-profiling-off-yawsweep-moving/`, `round-1` and `round-2`,
`run-1.txt`.

| Term, ms per frame | Frozen | Moving | Difference |
|---|---:|---:|---:|
| UPDATE systems | 0.02 | 7.60 | +7.59 |
| &nbsp;&nbsp;FogRevealEval | 0.00 | 3.04 | +3.04 |
| &nbsp;&nbsp;PropagateTransform | 0.01 | 1.85 | +1.84 |
| &nbsp;&nbsp;PeriodicIdle | 0.00 | 1.36 | +1.36 |
| &nbsp;&nbsp;PeriodicIdlePositionOffset | 0.00 | 1.31 | +1.31 |
| &nbsp;&nbsp;FogSubjectAdopt | 0.00 | 0.03 | +0.03 |
| &nbsp;&nbsp;other update systems | 0.01 | 0.03 | +0.02 |
| `update` outside its systems (start-up) | 0.00 | 0.87 | +0.87 |
| RENDER systems | 0.90 | 5.17 | +4.27 |
| &nbsp;&nbsp;`vs1_chunk_gate` | 0.09 | 0.10 | +0.01 |
| &nbsp;&nbsp;`vs1_pos` | 0.00 | 0.25 | +0.25 |
| &nbsp;&nbsp;rest of SingleVoxelToCanvasFirst | 0.37 | 0.56 | +0.19 |
| &nbsp;&nbsp;`BuildLightOcclusionGrid::Refresh` | 0.00 | 2.36 | +2.36 |
| &nbsp;&nbsp;rest of BuildLightOcclusionGrid | 0.21 | 0.20 | -0.01 |
| &nbsp;&nbsp;UpdateVoxelSetChildren | 0.00 | 1.44 | +1.44 |
| &nbsp;&nbsp;other render systems | 0.22 | 0.25 | +0.03 |
| INPUT systems | 0.00 | 0.00 | +0.00 |
| GPU (`commandBufferSpans`) | 8.98 | 8.71 | -0.26 |
| Pacing | 0.00 | 0.00 | +0.00 |
| Remainder | -0.30 | 0.68 | +0.98 |
| Frame | 9.59 | 23.04 | +13.45 |

| Counter | Frozen | Moving | Difference |
|---|---:|---:|---:|
| Fixed updates per frame, all frames | 0.58 | 1.34 | +0.77 |
| Fixed updates per frame, steady frames | 0.58 | 1.32 | +0.74 |
| UPDATE systems, ms per update | 0.03 | 5.61 | +5.59 |
| Position upload, MB per frame | 0.00 | 15.86 | +15.86 |
| Position copies per frame | 0.00 | 2.77 | +2.77 |
| Cull bound slots rebuilt per frame | 13,333.33 | 991,250.56 | +977,917.23 |
| Cull write notifications per frame | 0.00 | 6,858.61 | +6,858.61 |
| Most frames in flight at a frame's start | 1.00 | 0.00 | -1.00 |
| Steady frame mean, ms | 9.76 | 22.04 | +12.28 |
| First frame, all of it, ms per frame | 0.01 | 1.02 | +1.01 |
| Longest `update` call less every system's longest call, ms per frame | 0.00 | 0.84 | +0.84 |
| Warm-up after the first frame, above the steady mean, ms per frame | -0.15 | 0.05 | +0.20 |

### Where each row is read

| Row | Report section |
|---|---|
| UPDATE, RENDER, INPUT, GPU, Pacing, Frame | `--- Frame decomposition ---` |
| Named systems | `--- Per-system timing ---`, `Total(ms)` ÷ 300 |
| `vs1_chunk_gate`, `vs1_pos`, `BuildLightOcclusionGrid::Refresh` | `--- CPU phase timing ---`, average × samples ÷ 300 |
| `update` outside its systems | `update` in `--- CPU phase timing ---`, average × samples ÷ 300, minus the `UPDATE` row |
| Remainder | `Remainder` in `--- Frame decomposition ---`, minus the row above |
| First frame, all of it | first value of `--- Frame times ---` ÷ 300 |
| Longest `update` call less every system's longest call | `Max(ms)` of `update`, minus the `Max(ms)` of each UPDATE system, ÷ 300 |
| Fixed updates per frame | `--- Update ticks (per frame, in order) ---` |
| Upload, copies, bound slots, write notifications | `--- Static residents ---` |
| Frames in flight | `--- Input latency ---` |

## What it says

**Updates: how many, and what each costs.** The moving arm runs 1.60 fixed
updates per rendered frame at yaw 0 and 1.34 on the sweep. The frozen arm runs
0.70 and 0.58. One moving update costs 5.53 and 5.61 ms against 0.03 ms. The
count is a result, not a separate cause: one update runs per 16.67 ms of frame
time, so a slower frame runs more of them. `FogRevealEval` is the largest
system, at 3.54 and 3.04 ms a frame. `PeriodicIdle` and
`PeriodicIdlePositionOffset` are the fixture's own wave.

**What bounds an update.** Mostly memory traffic. Each of the four systems reads
or writes about 130 to 220 bytes per entity, spread over component rows and the
heap records they own. A control that touches the same number of bytes per row
and does no other work gives the floor for each. Both columns ran headless on
the same M4 Max with 10 workers, one million rows, on a busy host:

| ms per update | Bytes only | System tick |
|---|---:|---:|
| `FogRevealEval` | 1.0 | 1.26 |
| `PropagateTransform` | 0.95 | 1.01 |
| `PeriodicIdlePositionOffset` | 0.97 | 0.97 |
| `PeriodicIdle` | 0.7 | 1.05 |

Cheaper arithmetic therefore changes little: a direct path for the single
translation offset takes `PropagateTransform` from 3.3 to 2.3 ms on one thread
and changes nothing on ten. What is left to gain is smaller rows, first of all
the 200-byte `C_VoxelSetNew` that `FogRevealEval` walks (#6583). The
`FogRevealEval` tick above counts its evaluated rows once per chunk. Counting
them per row, as in the runs of this document, reads 1.70 ms, because the
workers' counters share a cache line.

**Chunk bounds.** Every frame rebuilds the bounds of the whole pool, about one
million slots. At yaw 0 that work is inside `vs1_chunk_gate`. On a rotated frame
the light-occlusion grid gets there first, so it moves to
`BuildLightOcclusionGrid::Refresh`. It is one cost under two names.

**The position upload is cheap.** The moving arm sends 16 MB of positions a
frame, and `vs1_pos` reads about 0.25 ms. Writing those positions into the pool
(`UpdateVoxelSetChildren`) costs more than sending them.

**CPU time adds to the frame in full.** The frozen arms start frames with GPU
work still in flight (at most 1). The moving arms never do (0), because Metal's
`present()` waits for the GPU on a frame it classes as CPU-bound. So a moving
frame is CPU time plus GPU time, not the longer of the two. That wait is a
recorded decision, measured on a live million wave in
[cpu-bound-updates](../metal-frame-overlap/cpu-bound-updates/README.md): 25.65 ms
with it and 16.63 ms without. It is not a term in these tables and has no new
follow-up.

**Start-up.** A moving run opens its window at once, so the window includes the
scene's first frame, 295 to 316 ms long. Most of that frame is one `update` call
of 263 to 284 ms. No other frame reaches 112 ms, so the call can only be
in the first one. The update systems account for little of it, which leaves the
row `update` outside its systems. The `update` scope encloses those systems, so
the row shares no time with any other CPU row. At least 95% of it is that one call, in
every moving run: that is what is left after taking away each system's longest
call.

The whole first frame is 1.02 ms on the 300-frame mean. It is a counter and not a
term, because its system and GPU time is already in the rows above. The update
loop then catches up for a few frames at up to 8 updates each, which adds 0.39 ms
a frame at yaw 0 and 0.05 ms on the sweep, also already counted. None of this is a
cost of motion.

**The remainder on the sweep.** The frozen arm's remainder is negative (−0.30 ms)
because its CPU and GPU work overlap, so its rows add up to more than the frame.
The moving arm has no overlap and reads +0.68 ms. The difference of 0.98 ms holds
both.

**Two differences, on purpose.** The tables use all 300 frames, because the
report's sections do. The tool's summary leaves out the first 75 frames and
reads +14.27 ms at yaw 0 and +12.28 ms on the sweep.

## GPU stages

From the profiling-on arms (`raw/release-profiling-on-*`, section
`--- GPU stage timing ---`), exclusive ms per sampled frame with the sample
count. Stages that moved by less than 0.02 ms are left out.

yaw 0:

| GPU stage, exclusive ms (samples) | Frozen | Moving | Difference |
|---|---:|---:|---:|
| voxelCompact | 0.232 (378) | 0.193 (598) | -0.039 |
| voxelStage1 | 4.410 (380) | 4.451 (598) | +0.042 |
| voxelSunFaces | 3.158 (368) | 3.184 (598) | +0.026 |
| textToTrixel | 0.139 (477) | 0.115 (598) | -0.023 |
| buildLightOcclusionGrid | 0.014 (270) | not run | — |
| trixelToFb | 8.272 (492) | 9.130 (598) | +0.857 |
| cardinalSurfaceFb | 10.575 (507) | 11.075 (598) | +0.500 |

Yaw sweep:

| GPU stage, exclusive ms (samples) | Frozen | Moving | Difference |
|---|---:|---:|---:|
| voxelCompact | 0.220 (337) | 0.253 (598) | +0.033 |
| voxelStage1 | 5.130 (8) | 5.438 (6) | +0.307 |
| voxelCardinalOcclusion | 1.174 (8) | 1.233 (6) | +0.059 |
| voxelCardinalElect | 0.579 (8) | 0.602 (6) | +0.023 |
| voxelPerAxisOverflow | 2.377 (342) | 2.351 (590) | -0.026 |
| trixelToFb | 0.583 (411) | 0.324 (598) | -0.260 |
| cardinalSurfaceFb | 11.702 (8) | 11.303 (6) | -0.399 |
| perAxisSurfaceFb | 1.935 (406) | 1.767 (590) | -0.168 |

Do not add these rows up. The exclusive sum is about 30 ms against a GPU frame of
about 10 ms, because stages that share the GPU each count the shared time
([reading rule 1](../../design/gpu-stage-timing-cost-model.md#reading-rules)).
The largest change is `trixelToFb` at yaw 0, +0.86 ms, while the whole GPU frame
in the same runs moved by +0.25 ms (11.10 to 11.35 ms). No stage reaches 1 ms.
On the sweep the `voxelStage1` and `cardinalSurfaceFb` rows have 6 to 8 samples
each, because only the cardinal crossings run them.
