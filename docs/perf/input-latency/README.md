# Input-to-present latency: the serialized baseline

The `--auto-profile` report's `--- Input latency ---` section
([format](../../../scripts/perf/README.md#read-input-to-present-latency)) times
each rendered frame on the steady clock, from the input it used to its end.
This document is the reading of today's behaviour, Metal's blocking `present()`.
Every later change that overlaps CPU and GPU frames is judged against it.

- **Host:** Apple M4 Max, macOS 26.5.2, Metal, offscreen window mode paced at
  120 Hz, AC power (battery 99 %).
- **Tree:** master `345dbbf25` plus this change. The offscreen pacer fix that
  stops the pacer sleeping after a late frame (`227cadbec`) is in the tree. The
  pacer sleeps after a frame's end, so it never enters that frame's reading,
  but it delays the next frame's poll.
- **Build:** Release, stage profiling off (`profiling_enabled` and
  `gpu_stage_timing` false), 300-frame `--auto-profile` windows. Statistics
  cover the 225 steady frames of each run.
- **End event:** `gpu-complete` in every run: the GPU end of the frame's last
  command buffer, moved onto the steady clock through the host clock. The CPU
  saw each end at most 0.37 ms after it; the mapping error is at most 0.0015 ms.

## Scenes

| Scene | Command (through `repeat_profile.py --release --repeats 1`) | CPU / GPU ms per frame |
|---|---|---:|
| (a) light | `--target IRShapeDebug -- --auto-profile 300 --yaw 0 --zoom 1 --sdf-voxel-scene off --config-preset configs/perf/sdf-off.lua` | 1.91 / 4.36 |
| (b) million control, GPU-bound | `--target IRPerfGrid -- --auto-profile 300 --config-preset configs/perf/million-profiling-off.lua --yaw 0 --wave-freeze --no-overlay --pivot-origin` | 8.51 / 19.14 |
| (c) CPU-bound | `--target IRPerfGrid -- --auto-profile 300 --config-preset configs/perf/profiling-off.lua --yaw 0 --no-overlay --pivot-origin --worker-threads 0` | 9.61 / 4.01 |

CPU is the probe's `frame_start_to_submit_ms` mean and GPU its
`submit_to_present_ms` mean, each averaged over the three rounds. Scene (c) is
IRPerfGrid's own 64³ per-cell-wave scene with every system run inline on the
main thread (`--worker-threads 0`), so the CPU half is the longer one: 9.4 to
9.8 ms against 3.9 to 4.1 ms of GPU in each round.

## Baseline

Three interleaved rounds, a → b → c per round. Every run reported
`QUIET=guarded`, `RESULT=CLEAN`, 225 of 225 steady frames with an end, and one
command buffer per valid frame.

| Scene | Round | `input_to_present_ms` mean | p99 | `cursor_to_present_ms` mean | Frame mean ms | Updates / frame | Load (1 min) |
|---|---:|---:|---:|---:|---:|---:|---:|
| light | 1 | 10.982 | 17.148 | 6.362 | 8.44 | 0.5 | 12.09 |
| light | 2 | 9.884 | 15.701 | 5.329 | 8.34 | 0.5 | 8.06 |
| light | 3 | 10.167 | 15.448 | 5.843 | 8.33 | 0.5 | 5.99 |
| million | 1 | 26.275 | 27.194 | 24.268 | 27.84 | 1.7 | 9.92 |
| million | 2 | 26.297 | 26.940 | 24.334 | 27.83 | 1.7 | 6.77 |
| million | 3 | 26.179 | 26.833 | 24.197 | 27.68 | 1.7 | 5.10 |
| CPU-bound | 1 | 15.770 | 22.580 | 7.306 | 14.21 | 0.9 | 8.71 |
| CPU-bound | 2 | 15.814 | 23.242 | 7.164 | 14.15 | 0.9 | 6.35 |
| CPU-bound | 3 | 15.674 | 24.699 | 7.161 | 13.84 | 0.9 | 5.15 |

## Noise bound

The between-run spread is the largest round minus the smallest. A later
change's delta on a row has to clear that row's spread before it is a finding.
On Apple M4 Max, also compare the report's steady-frame start-core histogram:
repeated 1 ms pacing sleeps can move the main thread onto efficiency cores and
make a latency row belong to a second population. The
[core-placement record](../main-thread-core-placement/README.md) isolates that
state and shows why five-run samples are not enough to grade it.

| Scene | `input_to_present_ms` mean (spread) | p99 (spread) | `cursor_to_present_ms` mean (spread) | Frame mean ms (spread) |
|---|---:|---:|---:|---:|
| light | 10.344 (1.098) | 16.099 (1.700) | 5.845 (1.033) | 8.370 (0.110) |
| million | 26.250 (0.118) | 26.989 (0.361) | 24.266 (0.137) | 27.783 (0.160) |
| CPU-bound | 15.753 (0.140) | 23.507 (2.119) | 7.210 (0.145) | 14.067 (0.370) |

How far these go:

- **The host was busy, not idle.** Other fleet panes were building and
  running, with a one-minute load average of 5 to 12. Each run's own
  quiet guard held (`QUIET=guarded`), which is the verdict the benchmark lease
  gives. Round 1 ran at the highest load and is the light scene's high round.
- **The light scene's spread is the widest mean spread**, about 1.1 ms.
  Its frames run at 120 Hz against 60 Hz fixed updates, so every other frame
  has no poll of its own and keeps the previous frame's, reading one frame
  (8.3 ms) longer. The series alternates (`run-1.txt`, `--- Input to present`),
  and the mean carries that mixture.
- **The million and CPU-bound means are tight**, 0.12 and 0.14 ms. Their p99
  rows are not: the CPU-bound p99 spreads 2.1 ms. A p99 claim needs more than
  three rounds.
- **The pipeline is serialized.** Frame mean is close to CPU plus GPU:
  27.6 against 27.8 ms (million) and 13.6 against 14.1 ms (CPU-bound). Every run
  reports 0 frames in flight at frame start.
- **The light scene's CPU and GPU halves move between rounds by up to 1.2 and
  1.3 ms with a flat frame mean**: offscreen pacing at 120 Hz holds the frame,
  so cost moves between the halves and the pacer's sleep without moving the
  frame.

Reports, summaries and manifests: [`baseline/`](baseline/). The manifests'
`<worktree>` is the measuring pool worktree.

## Positive control

`configs/perf/input-latency-delay-20ms.lua` is `sdf-off.lua` plus
`input_latency_test_delay_ms = 20.0`, a delay between each frame's last OS-event
poll and its RENDER. Light scene, Debug, three interleaved pairs, every run
`QUIET=guarded` with 225 of 225 samples:

| Pair | Without delay, mean ms | With delay, mean ms | Rise ms | Updates / frame without → with |
|---:|---:|---:|---:|---|
| 1 | 10.206 | 28.824 | 18.618 | 0.5 → 1.8 |
| 2 | 10.007 | 28.503 | 18.496 | 0.5 → 1.8 |
| 3 | 9.608 | 28.722 | 19.114 | 0.5 → 1.8 |

Every rise is within 2 ms of the injected 20 ms (mean rise 18.74 ms). The rise
is short of 20 ms because the delayed frames (about 29.7 ms) always run a fixed
update and so always poll: the one-frame stale-poll term in the arm without the
delay (half its frames) is gone. The cursor sample comes after the sleep, so
`cursor_to_present_ms` rises by only 1.3 to 2.0 ms, the extra update work.
Reports: [`positive-control/`](positive-control/).

## The probe adds no submission

`IRPerfGrid --auto-profile 120 --no-overlay`, and the million control at 120
frames, Release, on this change and on its parent `345dbbf25`:

| Fixture | Tree | Valid / attempted frames | Command buffers | Steady frame mean ms |
|---|---|---:|---:|---:|
| default | parent | 120 / 120 | 120 | 8.73 |
| default | this change | 120 / 120 | 120 | 8.55 |
| million | parent | 120 / 120 | 120 | 27.76 |
| million | this change | 120 / 120 | 120 | 27.76 |

One command buffer per valid frame in both trees. The probe reads clocks around
the existing commit and wait; it adds no GPU wait and no submission. Reports:
[`command-buffers/`](command-buffers/).

## A report with the fields

[`report-fields/irperfgrid-debug-120.txt`](report-fields/irperfgrid-debug-120.txt)
is `IRPerfGrid --auto-profile 120 --no-overlay`, Debug: 90 samples for its 90
steady frames, `End event: gpu-complete`, 0 frames in flight, and the
per-frame series after the update-tick series.

## OpenGL: frames in flight

OpenGL lets the CPU run ahead of the GPU. `present()` fences each frame with a
timestamp query, then waits until at most `max_frames_in_flight` presented
frames are unfinished. The default is 1. The OpenGL device reports each frame's
end as `gpu-complete`: the GPU timestamp of the frame's own fence query,
moved onto the steady clock through `glGetInteger64v(GL_TIMESTAMP)` read
between two steady-clock reads. The probe adds no query and no wait; a frame's
end is read when its fence retires.

- **Host:** Windows 10 19045, 32 logical CPUs, AC power, the NVIDIA OpenGL
  host of [`sun-overflowed-tile-query/`](../sun-overflowed-tile-query/README.md).
  Offscreen window mode, which flushes instead of swapping and is not paced.
- **Tree:** `ee09a9aef`, the code of this change before its documentation.
- **Build:** Release, stage profiling off, 300-frame `--auto-profile` windows,
  statistics over the 225 steady frames of each run.
- **Arms:** one binary. The bound comes from a config preset beside each
  scene's own: `configs/perf/million-frames-in-flight-<N>.lua` (scene b) and
  `configs/perf/profiling-off-frames-in-flight-<N>.lua` (scene c), with N 0
  (serialized), 1 and 2. Bound 2 is the queue before this change.
- **Rounds:** five. Each round runs scene b's three arms and then scene c's, with
  the arm order rotated each round. Three runs were contaminated when another
  pane's lease went busy (`QUIET=breach`) and were re-run after their round:
  round 4's scene-c arms 0 and 1, and round 5's scene-b arm 0. All 30 retained runs report
  `QUIET=guarded` and `RESULT=CLEAN`.

The scenes are rows (b) and (c) of [§ Scenes](#scenes). On this host scene (c)
is far more CPU-bound than on Metal. Inline, one fixed update takes about
35 ms, so every frame runs the catch-up cap of 8 updates.

| Scene | CPU / GPU ms per frame (serialized arm) |
|---|---:|
| (b) million control, GPU-bound | 1.75 / 30.16 |
| (c) CPU-bound | 294.96 / 52.28 |

### Three arms

Each cell is the mean of five rounds with its spread (largest round minus
smallest) in brackets. The spread is that row's noise bound.

| Scene | Arm | `input_to_present_ms` mean | p99 | `cursor_to_present_ms` mean | Steady frame mean ms | Updates / frame | Max frames in flight |
|---|---|---:|---:|---:|---:|---:|---:|
| GPU-bound | 0 (serialized) | 31.799 (2.416) | 33.402 (1.824) | 31.732 (2.417) | 32.034 (2.430) | 1.94 | 0 |
| GPU-bound | 1 (shipped) | 61.977 (0.785) | 63.654 (0.834) | 61.907 (0.786) | 31.094 (0.390) | 1.88 | 1 |
| GPU-bound | 2 (before) | 93.366 (0.272) | 95.297 (1.120) | 93.297 (0.260) | 31.184 (0.090) | 1.90 | 2 |
| CPU-bound | 0 (serialized) | 96.106 (5.579) | 112.029 (6.913) | 60.388 (6.568) | 347.360 (3.570) | 8.00 | 0 |
| CPU-bound | 1 (shipped) | 97.517 (9.420) | 111.892 (9.328) | 61.790 (8.487) | 292.826 (11.700) | 8.00 | 1 |
| CPU-bound | 2 (before) | 97.518 (9.208) | 111.711 (4.232) | 62.184 (9.074) | 290.740 (6.720) | 8.00 | 1 |

Readings:

- **GPU-bound: each frame in flight adds one GPU frame of latency.** Arm 1 reads
  30.2 ms above the serialized arm and arm 2 reads 61.6 ms above it. The
  serialized arm's spread is 2.4 ms. The steady frame mean improves by 0.9 ms
  (2.9%). This is the epic's known trap. The CPU half is 1.8 ms, so the next frame
  samples input right after `present()` returns and then queues behind the
  frame still executing.
- **CPU-bound: the bound moves throughput, not latency.** The three arms' latency
  means agree within 1.4 ms, against spreads of 5.6 to 9.4 ms. Serializing
  adds the GPU half to every frame: the frame mean rises 54.5 ms over arm 1.
  The GPU finishes each frame before the next present, so arm 2 never holds a
  second frame (maximum 1).
- **Arm 1 against arm 2**, the rule for landing the bound: no reading is worse
  beyond its noise. GPU-bound latency falls 31.4 ms (mean) and 31.6 ms (p99),
  and the frame mean moves 0.09 ms against spreads of 0.39 and 0.09 ms.
  CPU-bound, the p99 moves 0.18 ms and the frame mean 2.1 ms, against spreads of
  4.2 to 11.7 ms.
- **Before frame-start pacing, bound 1 missed the GPU-bound latency rule.**
  It read 30.2 ms above the serialized arm. The subsequent pacing measurement
  uses contemporary serialized and unpaced bound-one controls.
  [OpenGL frame-start pacing](#opengl-frame-start-pacing)
- **Clock mapping.** The CPU saw each end 0.10 to 0.12 ms after it (mean) where it
  waits on the fence: arm 0, and every GPU-bound arm. Where the end is
  only read at the next frame's `present()` (CPU-bound arms 1 and 2), the CPU sees
  it 230 to 245 ms late. The reading is still the GPU timestamp. The mapping error is at most
  0.78 ms per run, from the `GL_TIMESTAMP` read's round trip, against Metal's
  0.0015 ms.

Reports, summaries and manifests:
[`opengl/frames-in-flight/`](opengl/frames-in-flight/), one directory per
`round-<R>-<scene>-arm<N>`. Their `<worktree>` is the measuring pool worktree.

### Positive control on OpenGL

The [§ Positive control](#positive-control) pairs, light scene, Debug, three
interleaved pairs, at the default bound of 1. Every run reports
`QUIET=guarded` and 224 of 225 samples. The one unended frame is the frame
still in flight when the window closes. The mapping error is at most 1.30 ms.

| Pair | Without delay, mean ms | With delay, mean ms | Rise ms | Updates / frame without → with |
|---:|---:|---:|---:|---|
| 1 | 10.430 | 39.923 | 29.493 | 0.2 → 2.0 |
| 2 | 10.160 | 39.062 | 28.902 | 0.2 → 2.0 |
| 3 | 10.204 | 41.534 | 31.330 | 0.2 → 2.0 |

Every rise exceeds the injected 20 ms. The probe sees the sleep on OpenGL.
The extra 9 to 11 ms is the work behind the sleep. The delayed frames run two
fixed updates each, and their last poll precedes the last update. Also,
`cursor_to_present_ms` rises from 2.8 to 10.4 ms as `submit_to_present_ms` rises
from 0.6 to 7.1 ms. Reports: [`opengl/positive-control/`](opengl/positive-control/).

## OpenGL frame-start pacing

On the million-entity scene, pacing reduced mean input-to-GPU-completion
latency from 36.468 to 19.514 ms at the same one-frame bound. A serialized
frame averaged 19.064 ms. The paced frame took **0.557 ms longer** than the
unpaced frame (3.05%). The predeclared throughput allowance was 0.602 ms,
leaving **0.045 ms of headroom**. GPU timestamps confirmed that the CPU began
work before the preceding frame finished in at least 93.75% of steady frames
in each run. [Scheduling and admission design](../../design/metal-frame-overlap.md)

The [30 run reports, summaries and manifests](opengl/frame-start-pacing/)
are grouped by round, scene and arm. The manifests retain the binary,
shader and runtime script fingerprints and identify the checkout as
`<worktree>`.

### Setup and reproduction

The thirty runs used one Release `IRPerfGrid` binary, based on `69e1af6e2`
plus the pacing change, on Windows 10 build 19045 with 32 logical CPUs and
AC power. Its SHA-256 was
`1b6adf9f730f95b0526ea3bfea738c6f3a1a81cccac01163427065ea2cc36793`.
All runs used offscreen OpenGL with CPU stage profiling and GPU stage timing
disabled. The end event was the GPU timestamp of the frame's existing fence.

Run the following command once per cell, using a distinct output directory
for each round, scene and arm. The OpenGL backend supplies latency fence
timestamps and uses the runner's unsupported-GPU-frame option for the
separate command-buffer timing metric.

```text
python scripts/perf/repeat_profile.py --release --target IRPerfGrid --allow-unsupported-gpu-frame --repeats 1 --timeout 600 --output <directory> -- --auto-profile 300 --config-preset <preset> --yaw 0 --no-overlay --pivot-origin --window-mode offscreen <scene-args>
```

| Scene | Preset under `configs/perf/` | Scene arguments |
|---|---|---|
| Million, GPU-bound | `million-frames-in-flight-<arm>.lua` | `--wave-freeze` |
| CPU-bound | `profiling-off-frames-in-flight-<arm>.lua` | `--worker-threads 0` |

The arm suffixes are `0` for serialized, `1-unpaced` for bound one with
`opengl_frame_pacing = false`, and `1` for the paced default. Run both scenes
in each of five rounds. The million scene went first in odd rounds and the
CPU-bound scene first in even rounds. Within each scene the first round used
serialized, unpaced, paced order. Each subsequent round rotated that list
one place to the left. Each run acquired the benchmark lease and recorded
`QUIET=guarded` and `RESULT=CLEAN`.

### Same-binary comparison

Each cell gives the mean of five run statistics. Parentheses contain the
five-round spread (maximum minus minimum). Wall time and updates per frame
use the 225 frames after the first 75 of 300. CPU is wall time from the
post-pacing frame start to submission, including holds before input polls.
GPU is submission to mapped GPU completion. Both intervals are in ms.

| Scene | Arm | Input mean ms (spread) | Input p99 ms (spread) | Wall mean ms (spread) | CPU ms | GPU ms | Updates/frame | Max in flight |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| Million | Serialized | 19.064 (0.718) | 23.165 (1.734) | 19.175 (0.711) | 1.652 | 17.430 | 1.153 | 0 |
| Million | Unpaced | 36.468 (1.297) | 42.764 (7.656) | 18.246 (0.602) | 1.648 | 34.765 | 1.097 | 1 |
| Million | Paced | 19.514 (0.625) | 23.594 (2.293) | 18.803 (0.698) | 3.132 | 18.107 | 1.127 | 1 |
| CPU-bound | Serialized | 57.416 (3.805) | 82.337 (4.525) | 301.492 (9.987) | 287.566 | 13.814 | 8.000 | 0 |
| CPU-bound | Unpaced | 58.020 (2.422) | 82.569 (7.788) | 286.322 (4.822) | 286.257 | 14.569 | 8.000 | 1 |
| CPU-bound | Paced | 59.281 (1.889) | 83.773 (15.247) | 285.282 (4.685) | 285.215 | 16.006 | 8.000 | 1 |

The paced million arm exceeded serialized input latency by 0.450 ms at the
mean and 0.429 ms at p99, within the respective 0.718 and 1.734 ms spreads.
On the CPU-bound scene the increases were 1.865 and 1.436 ms against
spreads of 3.805 and 4.525 ms. Its paced wall mean was 1.039 ms below the
unpaced mean, within the 4.822 ms spread. These differences use unrounded
run statistics. Every paced CPU-bound run recorded zero frame preparation
delay and zero input hold, and kept the one-frame admission bound.

### Steady overlap and timing witnesses

The million scene recorded 224 steady CPU starts per run. The table shows
the frame times of the two bound-one arms and the paced arm's overlap and
waits. The fence column counts unfinished submissions observed at CPU start.
The timestamp column counts CPU starts strictly earlier than the preceding
GPU end after subtracting that end's clock-mapping error bound. A start
within the uncertainty interval stays in the denominator and contributes
only to the uncertain count.

| Round | Unpaced wall ms | Paced wall ms | Fence overlap | Timestamp overlap | Uncertain | Preparation mean ms | Input hold mean ms |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1 | 18.043 | 18.592 | 213/224 | 212/224 | 1 | 15.331 | 1.563 |
| 2 | 18.029 | 18.602 | 213/224 | 211/224 | 2 | 15.234 | 1.625 |
| 3 | 18.132 | 18.641 | 211/224 | 210/224 | 1 | 15.444 | 1.512 |
| 4 | 18.393 | 18.888 | 213/224 | 212/224 | 1 | 15.298 | 1.889 |
| 5 | 18.631 | 19.290 | 212/224 | 211/224 | 1 | 15.681 | 1.945 |

Pacing was active at all 224 steady million starts in every paced run.
The serialized and unpaced arms recorded zero pacing delay and zero input
hold. The serialized arm showed zero overlap by both measures. All thirty
runs reported 300 presented submissions for 300 rendered frames. The
focused fence tests distinguish nonblocking availability checks from
admission waits.

Of the 224 recorded steady CPU starts on the million scene, 224 had
matching GPU completions when serialized and 223 at bound one. Of the
225 recorded starts on the CPU-bound scene, 225 and 224 had completions,
respectively. At bound one the last submission can still be in flight at
shutdown.

On the paced million scene the per-run maximum clock-mapping error ranged
from 0.0571 to 0.5719 ms. The largest single mapping bound in the million
serialized control was 5.9332 ms in round 4. Each row's spread above comes
from the five run statistics, independently of that timestamp uncertainty.

### Tuning baseline, 2026-12-24

On the million scene pacing passes both latency rows. A paced frame takes
**0.607 ms longer** than an unpaced one, which is an accepted cost: it exceeds
the former 0.144 ms limit, and no schedule tried in the
[sweep](#diagnostic-sweep-2026-12-29) met that limit and both latency limits.
The latency limits count only the frames that ran an update tick; a frame
without one never polls input, so pacing cannot move its latency.

The fifteen runs used one Release binary built at `04c8924f1`, before any
change to the pacing schedule, with the command, presets and rotation above.
Every run recorded `QUIET=guarded` and `RESULT=CLEAN`.
[Reports, summaries and manifests](opengl/frame-start-pacing/2026-12-24-baseline/)

Graded rows. The latency rows cover steady frames with an update tick, and the
wall row covers every steady frame:

| Row | Control | Paced | Rise ms | Limit ms | Result |
|---|---:|---:|---:|---:|---|
| Input mean, against serialized | 16.446 | 16.455 | 0.009 | 0.192 | pass |
| Input p99, against serialized | 18.231 | 18.655 | 0.424 | 0.680 | pass |
| Wall mean, against unpaced | 15.668 | 16.276 | 0.607 | 0.144 (former) | over, accepted |

Each limit is the control arm's five-round spread. Over every steady frame,
reported with no limit on the latency columns:

| Arm | Input mean ms (spread) | Input p99 ms (spread) | Wall mean ms (spread) | Steady frames with no tick |
|---|---:|---:|---:|---:|
| Serialized | 16.747 (0.306) | 32.495 (0.412) | 16.548 (0.197) | 21/1125 |
| Unpaced | 32.130 (0.214) | 46.625 (1.045) | 15.668 (0.144) | 66/1125 |
| Paced | 16.803 (0.102) | 31.965 (0.593) | 16.276 (0.219) | 26/1125 |

`scripts/perf/frame_overlap_records.py` prints both sets of latency readings
for each report: `latency` and `latency_p99` over every steady frame,
`updated_latency` and `updated_latency_p99` over those with a tick, and
`no_update` for the count without one.

Pacing was active on all 225 steady frames of every paced run, and every one
started in short mode. By timestamp, 93.78% to 95.11% of them started before
the preceding GPU end.

**Throughput.** The GPU waits for a submission that arrives after the
preceding frame has ended.

- The mean positive gap from the preceding GPU end to the submission is
  1.308 ms over paced steady frames, and zero on the unpaced arm.
- Frames that overlapped the preceding one carry 94.5% of that gap. The 51
  that missed the overlap carry 5.5%, so missed predictions are not the cost.
- Not all of the gap is idle GPU time. A frame's first GPU command runs
  1.205 ms before its submission is stamped, on average, so the driver has
  already flushed part of the frame.
- The GPU's end-to-end interval grows by about 0.4 ms per ms of gap. It
  averages 15.971 ms in the fifth of frames with the smallest gap (0.459 ms)
  and 16.647 ms in the fifth with the largest (1.912 ms).

**Frames with no tick.** The loop polls OS events only when an update tick is
due. A frame faster than the 16.667 ms tick sometimes has none due, keeps the
previous frame's poll, and so reads one frame older.

| Arm | Frames with a tick, ms | Frames with no tick, ms |
|---|---|---|
| Serialized | 15.802 to 18.642 | 32.221 to 33.850 |
| Unpaced | 29.536 to 34.666 | 45.792 to 48.644 |
| Paced | 15.573 to 20.423 | 31.342 to 33.773 |

The ranges do not overlap within any arm. The all-frame p99 is the third
highest of a run's 224 or 225 samples, so it reads about 32 ms as soon as
three steady frames run no tick. Two of the five serialized runs had exactly
three, so that figure follows the tick count, not the pacing.

### Diagnostic sweep, 2026-12-29

No setting met all three baseline limits, so the schedule did not change. These
are single runs without the quiet guard: they show direction, not exact sizes,
and their reports are not committed.

The change under test released input earlier in short mode, ahead of the
predicted GPU end by a share of the estimated CPU time between the input poll
and the submission. The runs skipped an occlusion-grid rebuild that cost about
6 ms of CPU per frame at the time and has since been removed.

Each figure is a rise in ms over its control, as in the graded rows above. The
limits are 0.192 for the input mean, 0.680 for the input p99 and 0.144 for the
wall mean. Three interleaved rounds:

| Setting | Input mean | Input p99 | Wall mean | Submission gap ms | Steady starts, short / long |
|---|---:|---:|---:|---:|---:|
| Current schedule | 0.401 | 1.108 | 0.398 | 1.113 | 97 / 578 |
| Scale 0.5 | 0.345 | 0.495 | 0.376 | 0.929 | 604 / 71 |
| Scale 0.75 | 0.669 | 2.674 | 0.352 | 0.951 | 305 / 370 |
| Scale 1.0, exec | 0.517 | 1.187 | 0.324 | 0.895 | 83 / 592 |

An earlier single round covered more settings:

| Setting | Input mean | Input p99 | Wall mean |
|---|---:|---:|---:|
| Current schedule | 0.222 | 0.335 | 0.528 |
| Scale 0.25 | 0.267 | 1.238 | 0.206 |
| Scale 0.5 | 0.121 | 1.018 | 0.227 |
| Scale 1.0 | 0.603 | 1.169 | 0.019 |
| Scale 1.0, exec | 0.279 | 0.336 | 0.206 |
| Flush 1 | 2.058 | 4.676 | 1.689 |
| Flush 4 | 0.422 | 0.459 | 0.377 |

`Scale` is the share of that CPU time, `exec` also leaves queue time out of the
GPU estimate, and `flush n` calls `glFlush` after every n compute dispatches.

- **The trade-off.** Scale 1.0 was the only setting within the wall limit, and
  it added 0.603 ms of input latency.
- **The gap is a weak lever.** Narrowing it from 1.113 to 0.929 ms saved
  0.022 ms of frame time.
- **The scene sits on the mode threshold.** The same setting landed on
  different sides of it from run to run. Two scale 0.5 runs that stayed in
  short mode throughout still exceeded both mean limits.
- **Not tried:** other long-mode thresholds, controller steps, or smoothing
  weights.

### Half-CPU load, 2026-12-30

When CPU work is about half the GPU frame, a paced OpenGL frame takes **2.064 ms
longer** than an unpaced one at the 0.55 long-lead share. That cost is accepted.
A larger share shortens the frame, but neither share tried, 0.74 or 0.70, met the
limit on added mean input latency, so the share stays at 0.55. Frame time at this
load is reported and not limited.

The long-lead share is the part of the predicted CPU time that runs before the
predicted GPU end. It is the only code difference between the three matrices. The
scene is the million scene plus a fixed 5.3 ms busy-wait on the CPU
(`configs/perf/million-half-<arm>.lua`). The paced arm's estimates in the 0.55
matrix read 6.586 ms of CPU, about half its GPU frame, and every paced start in
every matrix is in long mode.

Rises are in ms, with each input row's limit in brackets. The input rows cover
steady frames with an update tick and compare with the serialized arm. Their limit
is that arm's five-round spread in the same matrix. The wall row covers every
steady frame and compares with the unpaced arm.

| Matrix | Head | Share | Wall mean | Input mean | Input p99 | Result |
|---|---|---:|---:|---:|---:|---|
| [Baseline](opengl/half-cpu/baseline/) | `bf3ff2e79` | 0.55 | 2.064 | 0.068 (0.139) | 0.318 (0.415) | meets both limits |
| [Share 0.74](opengl/half-cpu/share-74/) | `81fdb5676` | 0.74 | 0.955 | **0.273** (0.173) | 0.428 (0.666) | input mean over by 0.099 |
| [Share 0.70](opengl/half-cpu/share-70/) | `bd932fccc` | 0.70 | 1.016 | **0.486** (0.093) | 0.640 (1.102) | input mean over by 0.393 |

Each matrix ran on the host above, with one Release binary and five interleaved
rounds. All 45 runs are clean and accepted by `capture_evidence.py`. Run the
following once per cell. The arm order starts as serialized, unpaced, paced and
rotates one place to the left each round:

```text
python scripts/perf/repeat_profile.py --build-dir <release-tree> --target IRPerfGrid --quiet-guard --allow-unsupported-gpu-frame --repeats 1 --output <directory> -- --auto-profile 300 --config-preset configs/perf/million-half-<arm>.lua --yaw 0 --no-overlay --pivot-origin --window-mode offscreen --wave-freeze
```

Arm means, with the five-round spread in brackets:

| Share | Arm | Wall mean ms | Input mean ms | Input p99 ms | CPU sample ms | Submit to GPU end ms | Submission gap ms | GPU idle ms | Frames with no tick |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| 0.55 | Serialized | 20.156 (0.175) | 20.006 (0.139) | 20.990 (0.415) | 6.626 | 13.408 | 6.771 | 6.174 | 0/1125 |
| 0.55 | Unpaced | 14.380 (0.085) | 28.661 (0.140) | 30.450 (1.272) | 6.473 | 22.183 | 0.000 | 0.028 | 154/1125 |
| 0.55 | Paced | 16.444 (0.055) | 20.074 (0.060) | 21.308 (0.659) | 6.584 | 13.497 | 2.971 | 0.061 | 19/1125 |
| 0.74 | Serialized | 20.103 (0.184) | 19.959 (0.173) | 20.933 (0.666) | 6.593 | 13.393 | 6.733 | 6.148 | 0/1125 |
| 0.74 | Unpaced | 14.396 (0.116) | 28.696 (0.227) | 30.479 (0.939) | 6.501 | 22.185 | 0.000 | 0.028 | 151/1125 |
| 0.74 | Paced | 15.351 (0.191) | 20.231 (0.322) | 21.362 (0.318) | 6.569 | 13.663 | 1.710 | 0.108 | 87/1125 |
| 0.70 | Serialized | 21.019 (0.100) | 20.856 (0.093) | 22.578 (1.102) | 6.681 | 14.211 | 6.832 | 6.296 | 0/1125 |
| 0.70 | Unpaced | 15.486 (0.248) | 30.888 (0.496) | 33.372 (0.332) | 6.659 | 24.200 | 0.000 | 0.107 | 80/1125 |
| 0.70 | Paced | 16.503 (0.215) | 21.342 (0.335) | 23.218 (1.225) | 6.889 | 14.452 | 2.078 | 0.121 | 19/1125 |

Each run recorded 225 steady starts. The unpaced and paced runs recorded 224 GPU
ends, because the last frame was still in flight when reporting stopped. The
serialized runs recorded 225. The unpaced submit-to-end interval includes queue
time.

- **Each matrix ran its share.** The paced arm's mean submission gap matches the
  CPU work left after the predicted GPU end: 2.971 against 2.963 ms at 0.55, 1.710
  against 1.708 at 0.74, and 2.078 against 2.067 at 0.70.
- **The 0.70 matrix is not directly comparable with the other two.** It was
  captured two days later, on 2027-01-01, and its GPU frames were slower in every
  arm. Its 15 cells ran back to back inside one guarded hold, about 14 s apart,
  where the others opened a guarded window per cell, about 30 s apart. Which of
  these mattered is not known. Each row is graded inside its own matrix.
- **The idle column understates idle time.** The driver flushes a frame's first
  command early, so its begin timestamp does not show the wait that follows.
- **Where the latency comes from differs.** At 0.74, 0.271 ms of the 0.273 ms is
  between submission and GPU end, and input to submission is within 0.002 ms of the
  serialized arm's. At 0.70 that interval accounts for 0.241 ms. The other
  0.245 ms is before submission, where the paced arm's CPU sample is 0.208 ms
  longer.
- **The cause is not established.** In the 0.74 matrix no frame was submitted
  before its predecessor ended, so the rise is not queueing. Submit-to-end there
  averages 13.475 ms in the fifth of paced frames with the widest gap (2.256 ms)
  and 13.894 ms in the fifth with the narrowest (1.166 ms), and the 0.55 matrix
  shows the same trend. The trend does not establish a cause: if the GPU began a
  frame before its submit stamp, a later stamp shortens the interval by arithmetic.

Two diagnostic sweeps chose the shares to try. Their runs are unguarded, their
reports are not committed, and they grade nothing. The first ran with the 0.55 and
0.74 matrices. Shares 0.72 to 0.76 had five interleaved rounds and the others two.
Figures are rises in ms over the same controls:

| Share | Wall mean | Input mean | Input p99 | Submission gap ms |
|---:|---:|---:|---:|---:|
| 0.55 | 2.047 | 0.107 | 0.206 | 3.029 |
| 0.70 | 1.115 | 0.092 | 0.290 | 1.967 |
| 0.72 | 0.975 | 0.200 | 0.338 | 1.872 |
| 0.74 | 0.896 | 0.157 | 0.098 | 1.727 |
| 0.76 | 0.778 | 0.214 | 0.229 | 1.594 |
| 0.80 | 0.582 | 0.221 | 0.870 | 1.335 |
| 0.90 | 0.147 | 0.506 | 1.174 | 0.752 |

The serialized arm's input-mean spread was 0.114 ms over the five-round sweep and
0.037 ms over the two-round one.

The second followed the 0.70 matrix on the same day, with five interleaved rounds
of the serialized arm and three shares, and no unpaced arm:

| Share | Frame mean ms | Input mean rise | Lowest and highest round | Input p99 rise | Submission gap ms |
|---:|---:|---:|---:|---:|---:|
| 0.55 | 17.274 | 0.330 | 0.188 to 0.430 | 0.786 | 3.077 |
| 0.60 | 16.995 | 0.424 | 0.334 to 0.570 | 0.829 | 2.769 |
| 0.65 | 16.702 | 0.436 | 0.336 to 0.584 | 0.803 | 2.381 |

The serialized arm's input-mean spread was 0.119 ms, and every round of every share
was over it. No share above 0.55 was therefore worth a second guarded matrix. The
0.55 share was over it too, although the same schedule met its limit in the
baseline. So the host's state moves this row by more than the limit, and the 0.70
miss does not by itself show how much latency that share adds.

## Not measured here

- **OpenGL presentation time.** A visible OpenGL window also reports
  `gpu-complete`: the end of the frame's GPU work, not the swap's scan-out.
- **Presentation time.** A visible Metal window also reports `gpu-complete`.
  The drawable's presented time arrives later, on a Metal thread, and no
  unattended run has a drawable to exercise it.
