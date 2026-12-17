# Presented overlap regression: diagnosis

This record diagnoses the presented-window latency regression that the
[presented-window record](../windowed/README.md) measured and the
[drawable-wait record](../drawable-wait/README.md) failed to explain. It
changes no shipping behaviour. It adds per-frame overlap records,
two measurement-only `WorldConfig` keys and the presets that select them.
The estimator, the thresholds, the leads, the resource ownership and the
admission are unchanged.

## Findings

The regression is real but smaller than the earlier record measured. Over 20
interleaved rounds the overlap arm's `input_to_present_ms` mean is
**+0.183 ± 0.059 ms** above blocking (paired mean ± standard error). In the
five graded rounds its mean sits outside the blocking spread and its p99 sits
inside. It has two independent terms:

1. **Cadence, in every short-lead arm (about +0.02 to +0.05 ms of mean).**
   Updates run at a fixed 60 Hz. Overlap renders frames about 1% faster
   (11.53 ms against 11.66 ms), so more frames run no update. Those frames
   report the previous update's poll, which is one frame older (about 23 ms
   against 11.5 ms). The stale share rises from 30.0% to 30.8–31.3%. At the
   blocking gap of 11.64 ms, each point of stale share adds about 0.116 ms to
   the mean. Lower fresh and stale latencies offset part of that. The
   remainder is +0.054 ± 0.007 ms with the lead pinned short and
   +0.023 ± 0.006 ms with a spinning start wait. A frame does not wait
   longer for its input. The metric averages over more frames that did not
   poll.
2. **Long lead with efficiency-core placement (the slow runs, up to +1 ms).**
   Every slow run in this record (efficiency-core starts above 5% of steady
   frames) ran long lead:
   - default overlap: 5 of 20;
   - long lead pinned: 7 of 32;
   - short lead pinned, spinning start wait, blocking: 0 of 60.

   On this M4 Max, CPUs 0–3 run a fixed loop 3–4× slower than CPUs 4–13
   ([core probe](core_probe.c), [output](core_probe.txt)). A frame that starts
   on an efficiency core spends 1.74–1.76 ms on the CPU, against 0.51–0.73 ms on a
   performance core. That sample keeps the CPU estimate above the long-lead
   exit ratio, so the long lead persists. The persistence feeds itself: 40% of
   the default arm's long-lead frames start on an efficiency core, against 6%
   with the lead pinned long.

   This is the state #5965 measured offscreen on master: render CPU time goes
   from 0.48 ms to about 1.5 ms as the efficiency-core share rises, adding up
   to about 1 ms of latency. The slow presented runs here show the same longer
   CPU times, so a presented window enters that state too.

The controlled experiments rule out staging and waits as the term behind slow
rounds:

- **Staging is not the term.** With the lead pinned long, every frame stages
  2.0 MB through the in-flight blit, against 0.27 MB pinned short. On
  performance cores that costs 0.012 ms of CPU time per frame (0.513 against
  0.501 ms on-CPU). In the pinned-long slow runs, efficiency-core frames stage
  about as many bytes as performance-core frames (1,575–2,070 KB against
  1,919–2,078 KB). In the default arm's slow runs they stage more, because
  every efficiency-core frame is a long-lead frame and the performance-core
  frames mix both leads.
- **Waits are not the term.** Mean on-CPU time equals the mean predictor
  sample to within 0.02 ms in every arm and mode, so the sample is execution, not blocked time.
  Drawable waits are 0.01–0.04 ms, submission joins at most 0.033 ms and the
  input hold 0.05 ms.
- **The pacing sleep is necessary for efficiency-core placement.** With the
  lead pinned long, the same schedule with a spinning start wait produced
  0 slow runs of 12. The sleeping arm produced 3 of 12 in the same rounds
  (probability 0.05 if the spin changed nothing, at the pooled 7/32 rate).
  The spinning arm's paired latency was 0.174 ± 0.077 ms lower. This agrees
  with #5964's finding that extra timer wakes move the main thread onto
  efficiency cores.
- **The sleep is not sufficient.** Short-lead frames sleep as long before
  their start (10.98 ms start wait against 10.80 ms long). None of the
  16,209 short-lead frames in 60 runs started on an efficiency core.

How the overlap arm gets into long lead:

- **At window open.** The default arm opens the profile window in long lead
  in 20 of 20 runs. Its estimate carries over from the settle frames (mean
  1.074 ms, up to 2.040 ms). Six runs were still in long lead after the 75
  warm-up frames, and five of those six are the arm's five slow runs. The
  spinning arm also opens long, from a lower 0.667 ms estimate, and none of
  its runs is still long after warm-up.
- **After the window opened.** Three short-to-long entries happened. Each
  followed a single performance-core CPU sample of 1.0–1.6 ms. Those frames
  staged 15 KB and had no efficiency-core frame among the 20 before them. All
  three recovered to short lead. The source of those single spikes is
  unidentified.

## Provenance and method

- Host: Apple M4 Max (10 performance + 4 efficiency cores), macOS 27.2.1,
  Metal, AC power, `--window-mode background`, one online awake display.
  CPUs 0–3 are the efficiency cores ([core probe](core_probe.c)).
- One Release `IRPerfGrid` binary for every run, SHA-256
  `fc2820d8e132aab87dbf5dc1fa9c3399b7678127c66809b0efbbe37efd6661cd`, built
  from this branch's commit `b3ebe9eb9` on a clean tree (`"changes": ""` in
  every main-matrix manifest). The follow-up manifests list modified files
  under `docs/` only. The follow-up preset is a runtime script, and the
  binary hash is unchanged.
- Million control: `--auto-profile 300 --yaw 0 --wave-freeze --no-overlay
  --pivot-origin`. CPU-bound control: the same without `--wave-freeze`, plus
  `--worker-threads 0`. The scenes and configs are the
  [presented-window record](../windowed/README.md#commands)'s. Warm-up is the
  report's first 75 of 300 frames. Every analysis reads only steady frames,
  except the window-start table and the per-mode table, which say so.
- Arms (presets under `creations/demos/perf_grid/configs/perf/`):

  | Arm | Preset | What differs |
  |---|---|---|
  | blocking | `million-profiling-off-blocking.lua` | `metal_frame_overlap = false` |
  | overlap | `million-profiling-off.lua` | shipping default |
  | spin | `million-profiling-off-start-spin-only.lua` | **experimental:** start wait spins instead of sleeping |
  | lead-short | `million-profiling-off-lead-short.lua` | **experimental:** lead pinned short |
  | lead-long | `million-profiling-off-lead-long.lua` | **experimental:** lead pinned long |
  | lead-long-spin | `million-profiling-off-lead-long-spin.lua` | **experimental:** lead pinned long, spinning start wait |
  | cpu-blocking / cpu-overlap | `profiling-off-blocking.lua` / `profiling-off.lua` | CPU-bound control |

  `metal_cpu_bound_overlap` is false in every arm.
- Order: [`run_matrix.sh`](run_matrix.sh). The million arms rotate their
  order every round, and the CPU-bound pair alternates. Main matrix: rounds
  1–20 with every million arm, plus the CPU-bound pair in rounds 1–5. Follow-up:
  12 rounds of `MATRIX_ARMS="lead-long lead-long-spin"`.
- Verdicts: all 134 retained runs (110 main, 24 follow-up) report
  `QUIET=guarded` and `RESULT=CLEAN`. Three main-matrix attempts were
  rejected and rerun: spin in rounds 5 and 11, lead-long in round 20. Each
  recorded `QUIET=breach` from another process on the GPU (`ir-acquire` exit
  76). A first follow-up attempt was discarded whole. Its new preset had not
  been staged into the build directory, so all 12 of its spinning runs drew
  the default 262,144-entity scene and still exited `RESULT=CLEAN` (#5999).
  [`analyze.py`](analyze.py) now refuses any run whose `Workload` line is not
  its scene's.
- Raw evidence: `raw/r<round>/<arm>/` and `followup/r<round>/<arm>/` hold
  each run's `run-1.txt` report, `manifest.json` (command, binary, shader
  and runtime-script fingerprints, verdict) and `run-1.log`. Lock-queue
  progress lines are dropped from the logs. Local paths read `<worktree>`,
  `<engine-root>`, `<home>` and `<tmp>`.
- Tables: `python3 analyze.py` regenerates every table below from the raw
  trees and writes every per-run reading to [`summary.json`](summary.json).

## The per-frame overlap records

Each report carries `--- Frame overlap records ---`: one row per recorded
frame, in order, joined by frame index to the frame's own drawable wait,
staged bytes, update count and latency endpoints. An absent field prints `-`.
A blocking frame records a `joined` start and its own join. A frame without
frame timing records nothing.
`scripts/perf/frame_overlap_records.py` parses the section and summarises it
by mode and core class.

The join needs every series to start on the same frame. When this corpus was
captured, PerfGrid restarted its profile window from a RENDER system. That
frame was timed but had already lost its latency record, so the million runs
wrote 299 rows for 300 timed frames. Each row sat beside the preceding
frame's `frame_ms`, `updates` and `staged_bytes`. The 10 CPU-bound runs open
no static window and have 300 aligned rows. `analyze.py` re-pairs each
shifted row with its own frame: frame time and update count from the report's
in-order series, staged bytes from the next row. The last frame's staged
bytes were never written. Per frame, a stale input (18 ms or older) coincides
with a frame that ran no update in 39,924 of 40,028 rows after re-pairing,
against 16,871 before it. The re-pairing moved no conclusion. The arm staging
means moved by 1 KB per frame, the slow-run table's by at most 63 KB, and
updates per frame by at most 0.0045. Larger moves in `summary.json` are in
per-run subgroups of one or a few frames: a single efficiency-core frame
that staged 15 KB had carried its predecessor's 2 MB.

The engine restarts a window at the top of the next loop frame, so every
series opens on one whole frame. The writer refuses an index join when there
are fewer latency records than timed frames, and the parser refuses such a
report.

Tests prove the alignment and the absent-field behaviour:

- `InputLatency.EachOverlapRecordLandsOnTheFrameThatPresentedIt`, `.AnOverlapRecordWithNoOpenFrameOrWhenDisabledIsDropped`;
- `InputLatencyReport.OverlapRecordsAlignWithTheirFramesAndMarkAbsentFields`, `.ARunWithoutOverlapRecordsWritesNoOverlapRows`, `.FewerLatencyRecordsThanTimedFramesWritesNoOverlapRows`, `.ATrailingLatencyRecordPastTheTimedFramesIsDropped`;
- `AutoProfileWindowTest.RestartEndsTheHoldOnTheNextFrame`, `.TheRequestingFrameCountsTowardNoWindow`;
- `MetalFrameOverlap.WithoutFrameTimingAFrameRecordsNoOverlap`, `.ASerializedFrameRecordsAJoinedStartAndItsOwnJoin`, `.OverlapRecordsFollowThePredictorFromStartupToALead`, `.ALeadOverridePinsTheModeAndKeepsTheEstimates`, `.ASpinOnlyStartWaitSpendsItsWaitOnTheCpu`;
- `WorldConfigMetalOverlap.SpinOnlyStartWaitIsOffByDefaultAndSetByPresetAlone`, `.LeadModeOverrideIsEmptyByDefaultAndSetByPresetAlone`;
- `scripts/perf/test_frame_overlap_records.py` and `test_profile_parser.py`.

`input_to_present_ms` keeps its `gpu-complete` endpoint. It is not physical
display presentation.

## Graded rounds (criterion 1)

Rounds 1–5, the first five interleaved pairs per fixture. "Starts j/u/s/l"
counts steady frames whose start was joined, unpaced, short lead or long lead.

| Round | Arm | Latency mean | p99 | `frame_start_to_submit` | Steady frame | GPU-work starts | Max in flight | Drains | Skipped | Updates/frame | E-core starts | Starts j/u/s/l |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | million-blocking | 14.969 | 23.334 | 0.393 | 11.640 | 0/224 | 0 | 0 | 0 | 0.6978 | 0.00 | 225/0/0/0 |
| 1 | million-overlap | 15.083 | 23.386 | 0.499 | 11.530 | 223/224 | 1 | 0 | 0 | 0.6933 | 0.00 | 0/0/225/0 |
| 2 | million-blocking | 15.013 | 23.544 | 0.434 | 11.670 | 0/224 | 0 | 0 | 0 | 0.6978 | 0.00 | 225/0/0/0 |
| 2 | million-overlap | 15.093 | 23.433 | 0.489 | 11.490 | 224/224 | 1 | 0 | 0 | 0.6889 | 0.00 | 0/0/225/0 |
| 3 | million-blocking | 14.973 | 23.279 | 0.396 | 11.640 | 0/224 | 0 | 0 | 0 | 0.6978 | 0.00 | 225/0/0/0 |
| 3 | million-overlap | 15.116 | 23.437 | 0.515 | 11.470 | 224/224 | 1 | 0 | 0 | 0.6844 | 0.00 | 0/0/195/30 |
| 4 | million-blocking | 15.006 | 23.583 | 0.442 | 11.660 | 0/224 | 0 | 0 | 0 | 0.6978 | 0.00 | 225/0/0/0 |
| 4 | million-overlap | 15.067 | 23.109 | 0.475 | 11.470 | 224/224 | 1 | 0 | 0 | 0.6889 | 0.00 | 0/0/225/0 |
| 5 | million-blocking | 15.012 | 23.513 | 0.433 | 11.670 | 0/224 | 0 | 0 | 0 | 0.7022 | 0.00 | 225/0/0/0 |
| 5 | million-overlap | 15.010 | 23.040 | 0.472 | 11.460 | 224/224 | 1 | 0 | 0 | 0.6889 | 0.00 | 0/0/225/0 |
| 1 | cpu-blocking | 15.567 | 21.289 | 8.386 | 11.600 | 0/225 | 0 | 0 | 0 | 0.6978 | 0.00 | 225/0/0/0 |
| 1 | cpu-overlap | 15.471 | 20.899 | 8.141 | 11.260 | 0/225 | 0 | 0 | 0 | 0.6756 | 0.00 | 225/0/0/0 |
| 2 | cpu-blocking | 15.636 | 21.524 | 8.485 | 11.700 | 0/225 | 0 | 0 | 0 | 0.7022 | 0.00 | 225/0/0/0 |
| 2 | cpu-overlap | 15.627 | 22.931 | 8.418 | 11.690 | 0/225 | 0 | 0 | 0 | 0.7022 | 0.00 | 225/0/0/0 |
| 3 | cpu-blocking | 15.676 | 21.413 | 8.455 | 11.830 | 0/225 | 0 | 0 | 0 | 0.7067 | 0.00 | 225/0/0/0 |
| 3 | cpu-overlap | 15.398 | 20.623 | 7.952 | 11.030 | 0/225 | 0 | 0 | 0 | 0.6622 | 0.00 | 225/0/0/0 |
| 4 | cpu-blocking | 15.712 | 21.862 | 8.692 | 12.210 | 0/225 | 0 | 0 | 0 | 0.7333 | 0.00 | 225/0/0/0 |
| 4 | cpu-overlap | 15.591 | 21.283 | 8.396 | 11.540 | 0/225 | 0 | 0 | 0 | 0.6933 | 0.00 | 225/0/0/0 |
| 5 | cpu-blocking | 15.644 | 22.033 | 8.505 | 11.980 | 0/225 | 0 | 0 | 0 | 0.7200 | 0.00 | 225/0/0/0 |
| 5 | cpu-overlap | 15.661 | 22.130 | 8.555 | 12.060 | 0/225 | 0 | 0 | 0 | 0.7244 | 0.00 | 225/0/0/0 |

| Scene | Metric | Blocking five-round spread | Overlap five-round mean | Within spread? |
|---|---|---:|---:|---|
| Million control | `input_to_present_ms` mean | 14.969–15.013 ms | 15.074 ms | No (above) |
| Million control | `input_to_present_ms` p99 | 23.279–23.583 ms | 23.281 ms | Yes |
| CPU-bound | `input_to_present_ms` mean | 15.567–15.712 ms | 15.550 ms | No (below: better) |
| CPU-bound | `input_to_present_ms` p99 | 21.289–22.033 ms | 21.573 ms | Yes |

Every overlap round keeps at least 223 of 224 million steady frames starting
with GPU work in flight. CPU-bound frames stay serialized (0/225 in both
arms). No run drained mid-frame, skipped a frame or held more than one frame
in flight. The experimental arms' graded-round rows are in the generated
tables (`python3 analyze.py`).

## All rounds, million arms

| Arm | Runs | Slow runs (E-core starts > 5%) | Mean E-core share | Long-lead share | Latency mean | Paired Δ vs blocking (mean ± sd/√n) | p99 | Paired Δ p99 | Latency, P-core runs | Work less hold, P-core runs | Staged KB/frame, P-core runs |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| blocking | 20 | 0 | 0.000 | 0.000 | 15.025 | +0.000 ± 0.000 | 23.490 | +0.000 ± 0.000 | 15.025 | 0.430 | 15 |
| overlap | 20 | 5 | 0.084 | 0.193 | 15.209 | +0.183 ± 0.059 | 23.751 | +0.261 ± 0.161 | 15.084 | 0.473 | 313 |
| spin | 20 | 0 | 0.000 | 0.000 | 15.048 | +0.023 ± 0.006 | 23.122 | -0.367 ± 0.031 | 15.048 | 0.429 | 287 |
| lead-short | 20 | 0 | 0.000 | 0.000 | 15.079 | +0.054 ± 0.007 | 23.294 | -0.195 ± 0.044 | 15.079 | 0.451 | 271 |
| lead-long | 20 | 4 | 0.054 | 1.000 | 15.286 | +0.260 ± 0.041 | 23.582 | +0.092 ± 0.161 | 15.217 | 0.488 | 2016 |

"P-core runs" excludes the slow runs. "Work less hold" is the predictor's
sample less the frame's input hold.

## Cadence

| Arm | Runs | Updates / frame | Steady frame ms | Stale share | Fresh latency | Stale latency | Fresh latency, P-core runs | Stale share, P-core runs |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| blocking | 20 | 0.6996 | 11.664 | 0.3004 | 11.525 | 23.167 | 11.525 | 0.3004 |
| overlap | 20 | 0.6920 | 11.531 | 0.3080 | 11.688 | 23.147 | 11.549 | 0.3099 |
| spin | 20 | 0.6867 | 11.459 | 0.3133 | 11.492 | 22.897 | 11.492 | 0.3133 |
| lead-short | 20 | 0.6893 | 11.494 | 0.3107 | 11.528 | 22.965 | 11.528 | 0.3107 |
| lead-long | 20 | 0.6822 | 11.370 | 0.3178 | 11.682 | 23.015 | 11.592 | 0.3203 |

A stale frame's input is at least 18 ms old. Updates per frame times frames
per second stays at 60.0 in every arm. The stale share equals the share of
frames that ran no update to within 0.001.

## Window start and transitions

| Arm | Runs opening in long lead | Opening CPU estimate, mean (min–max) ms | Runs still long after 75 warm-up frames | Slow runs among them |
|---|---:|---|---:|---:|
| overlap | 20/20 | 1.074 (0.605–2.040) | 6 | 5 |
| spin | 20/20 | 0.667 (0.604–0.846) | 0 | 0 |

Short-to-long entries after the window opened:

| Round | Arm | Frame | Estimate / GPU estimate | Peak sample in the 20 frames before | Its on-CPU | Its core | Its staged KB | E-core frames in those 20 |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| 6 | million-overlap | 167 | 0.0722 | 1.581 | 1.581 | 12 | 15 | 0 |
| 9 | million-overlap | 222 | 0.0701 | 1.236 | 0.947 | 9 | 15 | 0 |
| 15 | million-overlap | 192 | 0.0701 | 1.001 | 1.001 | 9 | 15 | 0 |

## Slow runs

| Round | Arm | E-core share | Long-lead share | Latency mean | On-CPU P / E (ms) | Staged KB P / E | Latency P / E frames |
|---|---|---:|---:|---:|---|---|---|
| 1 | million-lead-long | 0.33 | 1.00 | 15.680 | 0.775 / 1.684 | 1979 / 1575 | 15.384 / 16.223 |
| 7 | million-overlap | 0.45 | 0.82 | 15.740 | 0.651 / 1.786 | 1468 / 1867 | 15.284 / 16.262 |
| 9 | million-lead-long | 0.06 | 1.00 | 15.286 | 0.504 / 1.760 | 1988 / 2070 | 15.256 / 16.518 |
| 11 | million-overlap | 0.20 | 0.46 | 15.378 | 0.594 / 1.720 | 792 / 1709 | 15.364 / 15.655 |
| 14 | million-overlap | 0.31 | 0.58 | 15.535 | 0.571 / 1.836 | 992 / 1746 | 15.251 / 16.130 |
| 16 | million-lead-long | 0.49 | 1.00 | 15.833 | 0.735 / 1.801 | 2078 / 1680 | 15.536 / 16.112 |
| 17 | million-lead-long | 0.18 | 1.00 | 15.440 | 0.560 / 1.678 | 1919 / 1605 | 15.305 / 15.957 |
| 18 | million-overlap | 0.06 | 0.44 | 15.247 | 0.540 / 1.861 | 957 / 1625 | 15.161 / 16.367 |
| 19 | million-overlap | 0.65 | 1.00 | 16.019 | 1.021 / 1.724 | 2052 / 1742 | 15.765 / 16.137 |

## Waits and CPU time by start mode and core class

Every recorded frame, warm-up included, in ms.

| Arm | Start mode | Core | Frames | Start wait | Input wait | Submit join | Drawable wait | Lead | CPU sample | On-CPU |
|---|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| blocking | joined | P | 5980 | 0.000 | 0.000 | 0.000 | 0.009 | - | 0.428 | 0.427 |
| overlap | long | P | 910 | 10.570 | 0.000 | 0.033 | 0.016 | 0.528 | 0.734 | 0.733 |
| overlap | long | E | 618 | 10.212 | 0.000 | 0.000 | 0.042 | 0.877 | 1.762 | 1.748 |
| overlap | short | P | 4452 | 10.985 | 0.051 | 0.000 | 0.011 | 0.097 | 0.512 | 0.511 |
| spin | long | P | 203 | 10.763 | 0.000 | 0.017 | 0.012 | 0.338 | 0.498 | 0.497 |
| spin | short | P | 5777 | 10.976 | 0.047 | 0.000 | 0.010 | 0.091 | 0.476 | 0.475 |
| lead-short | short | P | 5980 | 10.984 | 0.052 | 0.000 | 0.010 | 0.097 | 0.502 | 0.501 |
| lead-long | long | P | 5626 | 10.804 | 0.000 | 0.007 | 0.012 | 0.294 | 0.514 | 0.513 |
| lead-long | long | E | 354 | 10.242 | 0.000 | 0.000 | 0.043 | 0.849 | 1.756 | 1.740 |

## Follow-up: is the sleep necessary?

**Hypothesis:** long lead places the main thread on efficiency cores through
the pacing sleep. **Intervention:** the same pinned long lead with a spinning
start wait. **Control:** the pinned long lead with its shipping sleep, in the
same rounds and alternating order.

| Arm | Runs | Slow runs (E-core starts > 5%) | Mean E-core share | Latency mean | Paired Δ vs lead-long | p99 | On-CPU, P-core frames | Start wait |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| lead-long | 12 | 3 | 0.083 | 15.365 | +0.000 ± 0.000 | 23.788 | 0.582 | 10.739 |
| lead-long-spin | 12 | 0 | 0.000 | 15.191 | -0.174 ± 0.077 | 23.066 | 0.462 | 10.838 |

**Outcome:** necessary but not sufficient (see Findings). The spin's own cost
is a performance core held busy for the whole ~10.8 ms start wait. Power was
not measured.

## Acceptance criteria of #5860

| Criterion | Reading | Evidence |
|---|---|---|
| 1. Reproduce or bound the presented regression; five interleaved pairs per fixture, every run guarded and clean | Reproduced: million mean outside the blocking spread (15.074 against 14.969–15.013 ms); p99 inside. CPU-bound mean 0.017 ms below the spread, p99 inside. 134/134 runs `QUIET=guarded`, `RESULT=CLEAN` | Graded rounds; `raw/`, `followup/` |
| 2. Aligned frame records with focused tests; `gpu-complete` label kept | Per-frame rows: raw sample, EMA before and after, GPU estimate, lead mode and size, start and input waits, drawable wait, submission and serialize joins, update count, staged bytes, in-flight state, cores | The per-frame overlap records |
| 3. Slow rounds' transitions: work, waits or another term, from controlled experiments | Another term. Persistence follows efficiency-core placement, which needs the pacing sleep (0/12 with a spin, 3/12 without). Staging costs 0.012 ms, and waits stay under 0.05 ms. Bounded open question below | Follow-up; waits table; slow runs |
| 4. One executing submission, completion-gated resources, input/update order, CPU-bound serialization; `metal_cpu_bound_overlap` false | Max one frame in flight and 0 drains in all 134 runs. CPU-bound 0/225 overlapped starts. Experimental arms are labelled presets. The Metal resource suites pass | Graded rounds; test run in the PR |
| 5. Correction proposal or precise unresolved diagnosis, mapped to #5734 | Below | Below |

## Mapping to #5734's open gates

- **Gate 1** (drawable wait): settled by the
  [drawable-wait record](../drawable-wait/README.md). It is not the term.
- **Gate 2** (overlap mean and p99 within the blocking five-round spread for
  both scenes, with at least 90% of million steady frames starting with GPU
  work in flight):
  - Million p99, CPU-bound p99 and the in-flight share pass on this binary.
  - The million mean fails by 0.061 ms.
  - The CPU-bound mean sits 0.017 ms below the spread. It is better than
    blocking but literally outside.
  - The cadence term alone (+0.023 to +0.054 ms paired in the short-lead
    arms) is comparable to the blocking spread's 0.044 ms width. So any arm
    that renders faster at a fixed update rate can fail the mean gate as
    written, even with no slow run.
- **Gate 3** (offscreen controls): not measured here. This branch changes no
  default and no shipping path. The offscreen matrix is owed by whichever PR
  changes the policy.

## Correction proposal (not shipped)

1. **Keep the main thread off efficiency cores in long lead.** The evidence
   points at the sleep inside long lead. Candidates, in order of evidence:
   - a completion-interruptible wait in place of the timed sleep (#5964's
     direction; it also removes a timer wake);
   - a short spin preamble sized from this record;
   - an efficiency-core sample kept out of the EMA, so placement cannot hold
     long lead by itself.

   Each must pass #5964's criterion 3 (30 interleaved pairs against the
   committed 0.118 / 0.361 / 0.160 ms bounds) and the offscreen matrix.
2. **Stop the window opening in long lead.** The settle frames' estimate
   carries into the first profiled frames. Five of the six default runs still
   long after warm-up are the slow runs. Seeding the estimate at the static
   settle, or bounding how long a long lead can last without a fresh
   long-lead sample, would remove that entry path. Either is a policy
   change, so it belongs to #5734 or #5283, not this record.
3. **Contract question for #5734 gate 2 (human / architect).** Should a
   presented latency gate grade fresh-input frames, or a paired delta
   against the committed noise bound, rather than the raw mean against a
   five-round blocking spread? The cadence term is a property of fixed-step
   updates, not added input latency, and it scales with the throughput gain.
   #4997's latency contract is not relaxed here.

## Unresolved, and the next experiment

Short lead sleeps as long as long lead before its start, yet never lands on
an efficiency core. Something else about long lead completes the placement.
The candidates this record cannot separate:

- **(a) Input hold.** Long lead has no input hold: short lead spins 0.05 ms
  just before the GPU completes.
- **(b) Wake timing.** Long lead's wake lands 0.3–0.9 ms before GPU
  completion and the display-link events, rather than about 0.1 ms before.

The discriminating experiment is a pinned long lead with the short mode's
input hold applied (measurement-only), against the pinned long lead, in 12
or more alternating rounds:

- **The hold removes placement:** (a) is the term.
- **It does not:** run a pinned short lead with a long-sized lead to test
  (b).

The three single performance-core spikes that started in-window long leads
(1.0–1.6 ms, no staging, no wait) are also unexplained. Their source would
need a sampled profile of those frames.
