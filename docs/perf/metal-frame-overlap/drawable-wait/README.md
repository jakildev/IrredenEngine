# Presented drawable wait: telemetry and a rejected estimator subtraction

This record measures the presented `nextDrawable()` wait and tests whether it
explains the million-control latency regression that the
[presented-window record](../windowed/README.md) measured. **It does not.**
The wait is real, aligned to its frame and inside the overlap CPU estimate,
but at the million control its run means are 9–65 µs, while the overlap arm's
latency regression reaches 1.7 ms on the mean and 4 ms at p99. Subtracting the
wait from the estimate did not bring the overlap arm inside the blocking arm's
spread.

What lands is the telemetry only. The subtraction is a rejected experiment:
the Metal predictor, its EMA consumers, the CPU-bound admission predicate,
the leads and the input-poll scheduling stay as they were. The presented
latency regression is diagnosed in the
[presented-diagnosis record](../presented-diagnosis/README.md).

## Provenance and method

- Host: Apple M4 Max, macOS 27.2.1, Metal, AC power, `--window-mode
  background`, one online awake display for every launch.
- Probe: telemetry only, source `f59f51907`, Release binary SHA-256
  `09f64e495b0dba52ed2cf4b1f457073f2c6df05b86dd8f26b99b3b525823e572`.
  **Provenance limitation:** the probe tree was dirty. Its manifests list a
  modified `test/CMakeLists.txt` and an untracked estimator header and test
  that no translation unit of this binary included.
- Rejected experiment: source `be333b4cf` (the estimate subtracts each
  frame's drawable wait), Release binary SHA-256
  `bedbf7ef6dd029a05fb749a3186c3b3f8d6b721d8aa6c35bc847b77e784b85a5`. Both
  commits belong to this record's pre-rebase branch and are not on `master`;
  the experiment's exact source change is kept as
  [estimator-be333b4cf.diff](corrected/estimator-be333b4cf.diff).
- Order: blocking then overlap, five pairs per scene, using the exact #5281
  configs and flags (see [Commands](../windowed/README.md#commands)). Three
  experiment pairs (million 2 and 3, CPU-bound 2) recorded `QUIET=breach`
  because another fleet owner used the GPU. Each such pair was discarded
  whole and rerun. Every retained run reports `QUIET=guarded` and
  `RESULT=CLEAN`.
- Per-run JSON: [probe](probe/million-comparison.json),
  [experiment million](corrected/million-comparison.json),
  [experiment CPU-bound](corrected/cpu-comparison.json). Raw reports, logs,
  manifests and summaries sit beside them. Local paths read `<worktree>`,
  `<engine-root>`, `<home>` and `<tmp>`.

## The metrics

- `presented_drawable_wait_ms` is the elapsed time of the frame's own
  `nextDrawable()` call. Population: every steady frame that acquired a
  drawable, whether or not its end event arrived.
- `frame_cpu_work_ms` is computed per frame: that frame's
  `frame_start_to_submit_ms` less that frame's own wait, clamped at zero.
  Population: the steady frames that both acquired a drawable and ended. The
  report prints both sample counts. Run-level rows are never subtracted from
  each other, and no p99 is derived from other p99s.
- A run that acquired no drawable (OFFSCREEN) writes neither row. Absence is
  not a zero reading.
- `frame_cpu_work_ms` is elapsed time, not on-CPU execution time, and it is
  not the sample the Metal predictor reads. The predictor's clock starts in
  `MetalRenderDevice::prepareCpuFrame`, before `prepareInput`, so the input
  wait can remain inside it, and it samples at the top of `present()`, before
  the join on the preceding submission. The profile frame starts in
  `World::gameLoop` and ends at the submission event, after that join.
- The latency rows end at Metal's `gpu-complete` event. That is not a
  measured display scan-out time, even in a presented window.

## Probe: telemetry only, million control

| Round | Arm | `input_to_present_ms` mean | p99 | `frame_start_to_submit_ms` mean | `presented_drawable_wait_ms` mean | p99 | max | samples | `frame_cpu_work_ms` mean | Staged bytes / frame | Steady starts with GPU work | Max in flight | QUIET / clean |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | blocking | 15.065 | 23.768 | 0.430 | 0.010 | 0.022 | 0.027 | 224 | 0.420 | 15776 | 0/224 | 0 | guarded / True |
| 1 | overlap | 16.500 | 27.839 | 2.012 | 0.054 | 0.117 | 0.155 | 224 | 1.957 | 1617333 | 224/224 | 1 | guarded / True |
| 2 | blocking | 15.120 | 23.841 | 0.462 | 0.011 | 0.023 | 0.026 | 224 | 0.450 | 15776 | 0/224 | 0 | guarded / True |
| 2 | overlap | 15.562 | 26.317 | 0.959 | 0.023 | 0.091 | 0.169 | 224 | 0.936 | 1243601 | 219/224 | 1 | guarded / True |
| 3 | blocking | 15.147 | 24.059 | 0.543 | 0.015 | 0.032 | 0.105 | 224 | 0.528 | 15776 | 0/224 | 0 | guarded / True |
| 3 | overlap | 15.467 | 24.317 | 0.740 | 0.018 | 0.043 | 0.047 | 224 | 0.723 | 1786635 | 224/224 | 1 | guarded / True |
| 4 | blocking | 15.125 | 23.730 | 0.478 | 0.011 | 0.020 | 0.021 | 224 | 0.467 | 15776 | 0/224 | 0 | guarded / True |
| 4 | overlap | 15.156 | 23.407 | 0.498 | 0.009 | 0.018 | 0.021 | 224 | 0.489 | 492871 | 206/224 | 1 | guarded / True |
| 5 | blocking | 15.074 | 23.712 | 0.440 | 0.009 | 0.016 | 0.020 | 224 | 0.430 | 15776 | 0/224 | 0 | guarded / True |
| 5 | overlap | 15.182 | 23.488 | 0.507 | 0.009 | 0.021 | 0.025 | 224 | 0.498 | 671145 | 205/224 | 1 | guarded / True |

| Metric | Blocking five-round spread | Overlap five-round mean | Within spread? |
|---|---:|---:|---|
| `input_to_present_ms` mean | 15.065–15.147 ms | 15.573 ms | **No** |
| `input_to_present_ms` p99 | 23.712–24.059 ms | 25.074 ms | **No** |

Overlap steady starts with GPU work, pooled: 1078/1120 (96.25%)
Drawable wait run means: 0.009–0.054 ms

The wait positive-fires on every steady frame (224 samples per run, the
same frames that ended), and each frame's `frame_cpu_work_ms` is its own
`frame_start_to_submit_ms` less its own wait, so the elapsed interval holds
the wait. It is small. The largest overlap run mean is 0.054 ms; even if all
of it were removed from the estimate, the short-mode lead (19% of the
estimate) would move by about 10 µs.

## Rejected experiment: drawable wait excluded from the estimate

These runs measure the experiment binary from
[estimator-be333b4cf.diff](corrected/estimator-be333b4cf.diff), not the code
that lands. They show the subtraction is insufficient; they do not show it is
harmless, or that a small wait cannot move a hysteretic threshold in another
workload. Plan Decision 5 stops on this result, and the subtraction is
removed.

### Million control

| Round | Arm | `input_to_present_ms` mean | p99 | `frame_start_to_submit_ms` mean | `presented_drawable_wait_ms` mean | p99 | max | samples | `frame_cpu_work_ms` mean | Staged bytes / frame | Steady starts with GPU work | Max in flight | QUIET / clean |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | blocking | 15.087 | 23.701 | 0.405 | 0.009 | 0.017 | 0.026 | 224 | 0.395 | 15776 | 0/224 | 0 | guarded / True |
| 1 | overlap | 15.574 | 26.822 | 0.971 | 0.025 | 0.087 | 0.102 | 224 | 0.947 | 661269 | 213/224 | 1 | guarded / True |
| 2 | blocking | 15.069 | 23.612 | 0.400 | 0.009 | 0.019 | 0.023 | 224 | 0.391 | 15776 | 0/224 | 0 | guarded / True |
| 2 | overlap | 16.249 | 27.554 | 1.793 | 0.051 | 0.120 | 0.136 | 224 | 1.742 | 1120486 | 218/224 | 1 | guarded / True |
| 3 | blocking | 15.064 | 23.597 | 0.410 | 0.009 | 0.015 | 0.015 | 224 | 0.401 | 15776 | 0/224 | 0 | guarded / True |
| 3 | overlap | 15.199 | 23.754 | 0.588 | 0.014 | 0.037 | 0.043 | 224 | 0.574 | 408498 | 207/224 | 1 | guarded / True |
| 4 | blocking | 15.156 | 23.953 | 0.451 | 0.010 | 0.019 | 0.023 | 224 | 0.441 | 15776 | 0/224 | 0 | guarded / True |
| 4 | overlap | 16.725 | 27.654 | 2.255 | 0.062 | 0.111 | 0.138 | 224 | 2.193 | 1541726 | 224/224 | 1 | guarded / True |
| 5 | blocking | 15.086 | 23.800 | 0.460 | 0.010 | 0.018 | 0.027 | 224 | 0.450 | 15776 | 0/224 | 0 | guarded / True |
| 5 | overlap | 16.736 | 27.668 | 2.326 | 0.065 | 0.113 | 0.345 | 224 | 2.262 | 1494914 | 224/224 | 1 | guarded / True |

| Metric | Blocking five-round spread | Overlap five-round mean | Within spread? |
|---|---:|---:|---|
| `input_to_present_ms` mean | 15.064–15.156 ms | 16.097 ms | **No** |
| `input_to_present_ms` p99 | 23.597–23.953 ms | 26.690 ms | **No** |

Overlap steady starts with GPU work, pooled: 1086/1120 (96.96%)
Drawable wait run means: 0.009–0.065 ms

### CPU-bound

| Round | Arm | `input_to_present_ms` mean | p99 | `frame_start_to_submit_ms` mean | `presented_drawable_wait_ms` mean | p99 | max | samples | `frame_cpu_work_ms` mean | Staged bytes / frame | Steady starts with GPU work | Max in flight | QUIET / clean |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | blocking | 16.447 | 23.940 | 10.267 | 0.256 | 2.316 | 3.418 | 225 | 10.011 | 148 | 0/225 | 0 | guarded / True |
| 1 | overlap | 15.844 | 24.722 | 9.448 | 0.547 | 3.445 | 3.457 | 225 | 8.901 | 148 | 0/225 | 0 | guarded / True |
| 2 | blocking | 15.763 | 23.717 | 9.492 | 0.534 | 3.448 | 3.474 | 225 | 8.959 | 148 | 0/225 | 0 | guarded / True |
| 2 | overlap | 16.222 | 23.340 | 10.132 | 0.398 | 3.435 | 3.443 | 225 | 9.734 | 148 | 0/225 | 0 | guarded / True |
| 3 | blocking | 16.040 | 23.955 | 9.574 | 0.446 | 3.454 | 3.465 | 225 | 9.128 | 148 | 0/225 | 0 | guarded / True |
| 3 | overlap | 16.659 | 24.560 | 10.664 | 0.091 | 2.272 | 2.279 | 225 | 10.573 | 148 | 0/225 | 0 | guarded / True |
| 4 | blocking | 16.316 | 24.636 | 9.940 | 0.326 | 2.326 | 3.405 | 225 | 9.614 | 148 | 0/225 | 0 | guarded / True |
| 4 | overlap | 15.951 | 23.868 | 9.832 | 0.423 | 3.435 | 3.442 | 225 | 9.408 | 148 | 0/225 | 0 | guarded / True |
| 5 | blocking | 15.822 | 24.663 | 9.451 | 0.507 | 3.436 | 3.465 | 225 | 8.944 | 148 | 0/225 | 0 | guarded / True |
| 5 | overlap | 16.039 | 25.284 | 9.636 | 0.384 | 3.426 | 3.442 | 225 | 9.252 | 148 | 0/225 | 0 | guarded / True |

| Metric | Blocking five-round spread | Overlap five-round mean | Within spread? |
|---|---:|---:|---|
| `input_to_present_ms` mean | 15.763–16.447 ms | 16.143 ms | Yes |
| `input_to_present_ms` p99 | 23.717–24.663 ms | 24.355 ms | Yes |

Overlap steady starts with GPU work, pooled: 0/1125 (0.00%)
Drawable wait run means: 0.091–0.547 ms

Both CPU-bound arms ran the serialized schedule: 0/1125 frames started with
GPU work, and the maximum in flight was 0. Their latency readings compare two
identically scheduled arms, so the "Yes" verdicts say nothing about overlap.
Its larger drawable waits (p99 up to 3.4 ms) belong to serialized frames
filling the swapchain. The overlap estimate never ran on them.

## What the regression correlates with

These are correlations across the ten million overlap runs (probe and
experiment), not established causes:

- Runs whose `frame_cpu_work_ms` mean sits near the blocking value (0.49–0.57
  ms) land inside or near the blocking spread: 15.16–15.20 ms mean, 23.4–23.8
  ms p99. Runs at 0.9–2.3 ms land at 15.6–16.7 ms mean and 26.3–27.8 ms p99.
  The one run between them (probe pair 3, 0.72 ms) reads 15.47 ms mean and
  24.32 ms p99.
- In the slow runs every RENDER system is slower by a similar factor:
  experiment pair 4 reads 4–5× its blocking arm (BuildLightOcclusionGrid
  0.181 → 0.870 ms, SingleVoxelToCanvasFirst 0.088 → 0.430 ms,
  CanvasToFramebuffer 0.032 → 0.153 ms).
- `bufferStagedBytes` rises from 15,776 bytes/frame (blocking) to 0.41–1.79
  MB/frame (overlap).

What these do not establish:

- `frame_cpu_work_ms` is an elapsed run mean, not the predictor's sample (see
  [The metrics](#the-metrics)). The controller compares smoothed CPU and
  submit-to-completion estimates frame by frame. That a run crossing about
  0.77 ms (7% of the roughly 11 ms GPU span, the long-lead entry ratio) moves
  the predictor into long-lead mode, where the lead is 55% of the estimate and
  `prepareInput()` stops deferring the poll, is a hypothesis until per-frame
  predictor values and mode transitions are captured.
- Staging cost and host CPU scheduling are both candidate causes of the
  inflated interval. A uniform slowdown of every system is also the signature
  #5965 measured offscreen on `master`, where some runs start their frames on
  efficiency cores; whether presented runs behave the same is unmeasured.

The overlap arm still kept GPU work in flight on 96–97% of steady frames, with
one frame in flight at most and no skipped frames. #5860 owns the
investigation.

## Final head validation

The final head keeps the telemetry and drops the subtraction. Its readings are
separate from the probe and the rejected experiment above.

- Head: Release binary SHA-256
  `7fc575676c4a0a027713e1b8554072dafa6bd19f9c37b130641fc6d9fb6c31df`, built
  from the telemetry-only source rebased on `master` `77d809911`.
- Parent: `master` `77d809911`, Release binary SHA-256
  `20548d7f65ed7f2c6c37bdfe99f990bdf9828df4748063cb027a8bc2a51efe26`. Each arm
  ran from its own copied exe directory; the staged shaders and scripts are
  identical. Every manifest's `head` field names the measuring worktree's
  commit, not the binary's source, so the binary SHA-256 is the attribution.
- Every retained run reports `QUIET=guarded` and `RESULT=CLEAN`. Six runs that
  recorded `QUIET=breach` (another fleet owner's GPU use) were each rerun at
  once; the other run of the pair was kept.
- Raw reports for the matrix: [final/matrix](final/matrix/), aggregate
  [matrix-comparison.json](final/matrix-comparison.json). The parent/head
  pair sets keep per-run readings and binary fingerprints in
  `final/parent-head-*.json`; their raw reports are not committed.

### Parent/head pairs

Overlap arm (`million-profiling-off.lua`), interleaved parent/head pairs, the
arm order alternating each pair. The deltas are means of per-pair differences
(head − parent), graded one-sided against the committed
[noise bound](../../input-latency/README.md#noise-bound) for the million scene:
0.118 ms latency mean, 0.361 ms p99, 0.160 ms frame. Five-run spreads are not
used: on this host a run's CPU rows are two-valued (#5965), and a five-run
comparison fails a binary against itself too often to grade.

| Set | Pairs | Latency mean, parent → head | Δ mean | p99, parent → head | Δ p99 | Δ frame | Steady starts with GPU work, parent / head | Max in flight | Drawable rows, parent / head |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| Offscreen 0° | 30 | 15.230 → 15.106 | −0.124 | 23.688 → 23.504 | −0.184 | −0.027 | 6712/6720 / 6720/6720 | 1 / 1 | 0 / 0 runs |
| Presented 0° | 60 | 15.347 → 15.352 | +0.005 | 24.101 → 24.165 | +0.064 | +0.030 | 12971/13440 / 13002/13440 | 1 / 1 | 0 / 60 runs |
| Offscreen 45° | 10 | — | — | — | — | +0.003 | 2211/2240 / 2219/2240 | 1 / 1 | 0 / 0 runs |

- Every delta is inside its bound, and every run recorded zero skipped frames,
  mid-frame drains and command-buffer errors.
- The presented set was extended from 30 to 60 pairs. At 30 its p99 delta read
  +0.367 ms against the 0.361 ms bound. The runs whose `frame_start_to_submit`
  mean exceeded 0.7 ms (the slow CPU state) then numbered 14 for the head and 9
  for the parent; in pairs where neither arm was slow, the deltas were −0.031
  ms mean and −0.091 ms p99. At 60 pairs the slow runs number 16 and 15.
- The head's presented drawable-wait run means are 0.008–0.075 ms; the parent
  has no drawable rows. No OFFSCREEN run of either binary writes them.
- At 45° every run of both binaries meets the 1.10 throughput ratio: parent
  1.064–1.083, head 1.069–1.082.

### Offscreen three-scene matrix

The [matrix](../README.md#commands) on the head binary: five blocking/overlap
pairs per scene, in the record's order. Ratio is frame / max(CPU, GPU) per
run.

| Scene | Arm | Frame mean | CPU mean | GPU mean | Per-run ratio range | Latency mean | Latency p99 | Steady starts with GPU work, pairs 1–5 |
|---|---|---:|---:|---:|---:|---:|---:|---|
| Million 45° | blocking | 9.866 | 0.729 | 8.907 | 1.094–1.136 | 13.709 | 20.732 | 0 each |
| Million 45° | overlap | 10.034 | 1.907 | 8.983 | 1.079–1.164 | 15.008 | 22.811 | 223, 223, 224, 224, 223 of 224 |
| Million 0° | blocking | 11.594 | 0.394 | 10.991 | 1.052–1.059 | 14.938 | 23.247 | 0 each |
| Million 0° | overlap | 11.408 | 0.495 | 10.949 | 1.037–1.048 | 15.033 | 23.122 | 224 each of 224 |
| CPU-bound | blocking | 13.372 | 9.361 | 3.018 | 1.417–1.446 | 15.668 | 22.402 | 0 each |
| CPU-bound | overlap | 13.306 | 9.349 | 2.990 | 1.405–1.457 | 15.630 | 22.091 | 0 each, serialized fallback |

| Bound | Reading | Result |
|---|---|---|
| Million 0° latency, overlap − blocking | +0.095 / 0.118 ms mean; −0.125 / 0.361 ms p99 | PASS |
| CPU-bound latency, overlap − blocking | −0.038 / 0.140 ms mean; −0.310 / 2.119 ms p99 | PASS |
| Million overlap steady starts with GPU work ≥ 90% | 223–224 of 224 per run, both poses | PASS |
| Max in flight 1; drains, skipped frames and command-buffer errors 0 | every run | PASS |
| No drawable rows offscreen | 0 of 30 runs | PASS |
| Million 45° overlap ratio ≤ 1.10 in every run | 1.114, 1.147, 1.164, 1.079, 1.081 | **FAIL (3 of 5)** |

The three failing 45° overlap runs read 1.8–2.7 ms of CPU against 1.30–1.34
ms in the two passing runs, and the blocking arm crossed 1.10 in two of its
runs as well. That is the slow CPU state, not a change in the head: the
parent/head 45° pairs above, run about 15 minutes later, met the ratio in all twenty
runs with a +0.003 ms frame delta. The 45° latency rise (+1.30 ms mean) is not
a mandated latency scene; the 2026-12-08 record read +0.67 ms there.

### Unit and parser tests

| Check | Result |
|---|---|
| `fleet-run IrredenEngineTest --gtest_filter='InputLatency*.*:MetalFrameOverlapTest.*:ProfileReport*.*:InputLatencyReport.*:Metal*.*'` | 114 tests in 20 suites passed |
| `fleet-run IrredenEngineTest` | 4635 passed, 2 skipped (platform) |
| `fleet-run IrredenEngineTest` after the null-drawable fix | 4636 passed, 2 skipped (platform); `MetalFrameOverlapTest.ANullDrawableAcquisitionIsASkippedFrameWithNoWaitSample` fails without the fix |
| `python3 -m unittest test_profile_parser test_repeat_profile` in `scripts/perf` | 115 tests OK |

None of this is a latency correction, and it does not complete #5734's
original criteria.
