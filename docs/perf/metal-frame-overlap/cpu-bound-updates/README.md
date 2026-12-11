# CPU-bound frames that run a fixed update: blocking present vs kept overlap

Metal's `present()` waits for the frame it just committed whenever the CPU
estimate is at least the submit-to-completion estimate. The parent record
justifies that wait by one mechanism: at scene (c), overlap lowers updates per
rendered frame, so more rendered frames run no fixed update and reuse the
previous frame's input poll. This record measures whether the wait still pays
for itself on a CPU-bound frame that runs at least one fixed update.

The kept-overlap arm sets the measurement-only
`WorldConfig::metal_cpu_bound_overlap`. With it on, a frame classified
CPU-bound skips both the post-commit wait in `present()` and the input-poll
spin in `prepareInput()`; the classification, the GPU-longer pacing and the
estimators are unchanged. It defaults to false, and only the two
`*-cpu-bound-overlap.lua` perf presets set it.

## Result

| Scene | Steady frame mean, blocking → kept | `input_to_present_ms` mean, blocking → kept | `input_to_present_ms` p99, blocking → kept |
|---|---:|---:|---:|
| Fixture (≥1 update/frame) | 25.650 → 16.626 ms (−9.024) | 22.441 → 22.675 ms (+0.234) | 23.234 → 23.439 ms (+0.205) |
| Scene (c), control | 13.092 → 9.796 ms (−3.296) | 15.550 → 16.755 ms (+1.205) | 22.514 → 22.444 ms (−0.070) |

- **Control reproduces.** At scene (c), kept overlap's `input_to_present_ms`
  mean exceeds blocking by 1.205 ms against the blocking arm's 0.550 ms
  spread. Every kept-overlap round (16.190–17.309 ms) reads above every
  blocking round (15.327–15.877 ms). Steady frames with zero updates rise from
  50.2 to 93.2 of 225. This is the recorded mechanism.
- **Fixture verdict.** Kept overlap's `input_to_present_ms` mean (22.675 ms)
  is **outside** the blocking arm's five-round range, 22.368–22.558 ms. All
  five kept-overlap rounds (22.580–22.733 ms) read above the blocking maximum;
  the mean rises by 0.234 ms. Its p99 (23.439 ms) is **within** the blocking
  range, 22.944–24.181 ms. The steady frame mean falls by 9.024 ms (−35%),
  from 39 to 60 rendered frames per second.
- **The recorded cause does not arise at the fixture.** Steady frames with
  zero fixed updates read 0 in every blocking round and 0.4 of 225 on average
  under kept overlap (two frames in one round). The 0.234 ms rise is therefore
  not the zero-update reuse that scene (c) shows; this record does not
  identify its source.
- Because the mean reading is outside the blocking range, the condition for
  proposing a predicate keyed on zero-update frames is not met, and no
  follow-up was filed.

## Table

Each cell is the five-round mean of the per-run values, with the spread
(largest round minus smallest) in parentheses. Steady statistics drop the
leading quarter (75 of 300 frames). "Full window" covers all 300 frames.

### Fixture: million per-cell wave, live, `--worker-threads 6`

| Reading | Blocking | Kept overlap |
|---|---:|---:|
| Steady frame mean (ms) | 25.650 (0.440) | 16.626 (0.140) |
| `input_to_present_ms` mean | 22.441 (0.190) | 22.675 (0.153) |
| `input_to_present_ms` p99 | 23.234 (1.237) | 23.439 (0.564) |
| Updates per rendered frame, full window | 1.569 (0.030) | 0.982 (0.007) |
| Updates per rendered frame, steady | 1.540 (0.027) | 0.998 (0.009) |
| Steady frames with zero updates (of 225) | 0.0 (0) | 0.4 (2) |
| Steady frames starting with GPU work in flight (of 225) | 0 (0) | 225 (0) |
| `frame_start_to_submit_ms` mean | 13.829 (0.406) | 11.015 (0.239) |
| `submit_to_present_ms` mean | 11.669 (0.082) | 11.665 (0.117) |
| GPU `commandBufferSpans` mean | 11.228 (0.044) | 11.222 (0.065) |

### Scene (c): 64³ per-cell wave, `--worker-threads 0`

| Reading | Blocking | Kept overlap |
|---|---:|---:|
| Steady frame mean (ms) | 13.092 (1.380) | 9.796 (0.430) |
| `input_to_present_ms` mean | 15.550 (0.550) | 16.755 (1.119) |
| `input_to_present_ms` p99 | 22.514 (0.516) | 22.444 (4.056) |
| Updates per rendered frame, full window | 0.809 (0.067) | 0.611 (0.020) |
| Updates per rendered frame, steady | 0.785 (0.084) | 0.586 (0.027) |
| Steady frames with zero updates (of 225) | 50.2 (15) | 93.2 (6) |
| Steady frames starting with GPU work in flight (of 225) | 0 (0) | 181.0 (39) |
| `frame_start_to_submit_ms` mean | 8.977 (0.797) | 8.033 (0.571) |
| `submit_to_present_ms` mean | 3.588 (0.772) | 4.425 (0.665) |
| GPU `commandBufferSpans` mean | 3.119 (0.664) | 4.125 (0.727) |

Per-round values are in [comparison.json](comparison.json). Positive fire:
every blocking run reads 0/225 steady frames starting with GPU work in
flight; kept overlap reads 225/225 in every fixture round and 157–196/225
(69.8–87.1%) at scene (c).

## Fixture choice (phase 0)

The fixture must run at least 1.0 updates per rendered frame under the
blocking arm with `frame_start_to_submit_ms` above `submit_to_present_ms`.
One blocking-arm probe per worker setting, same binary, `million-profiling-off.lua`
with a live wave:

| `--worker-threads` | Updates/frame, steady | Updates/frame, full | CPU (`frame_start_to_submit`) ms | GPU (`submit_to_present`) ms | Steady frame ms | Quiet | Qualifies |
|---|---:|---:|---:|---:|---:|---|---|
| default | 0.991 | 1.123 | 9.800 | 11.643 | 16.47 | guarded | no: GPU-bound |
| 0 | 8.000 | 7.977 | 223.461 | 17.930 | 241.56 | guarded | yes, at the cap of 8 |
| 1 | 8.000 | 7.977 | 150.952 | 13.584 | 164.69 | guarded | yes, at the cap of 8 |
| 2 | 3.773 | 3.813 | 51.076 | 11.639 | 62.86 | guarded | yes |
| 3 | 2.400 | 2.423 | 28.311 | 11.552 | 39.99 | guarded | yes |
| 4 | 1.978 | 2.000 | 21.326 | 11.533 | 32.99 | breach | yes (probe only) |
| 5 | 1.693 | 1.733 | 16.393 | 11.674 | 28.22 | guarded | yes |
| 6 | 1.538 | 1.573 | 13.905 | 11.568 | 25.61 | guarded | yes |
| 7 | 1.476 | 1.503 | 12.751 | 11.681 | 24.59 | guarded | yes, by 1.07 ms |
| 8 | 1.249 | 1.330 | 11.409 | 11.652 | 20.74 | guarded | no: GPU-bound |

The inline configuration sits at the update cap, as predicted, so it was not
used. Six workers was chosen over seven: seven runs 1.476 updates per frame
against six's 1.538, but its CPU half leads the GPU half by only 1.07 ms in a
single probe, and the criterion must hold in every one of five rounds. Six
leads by 2.3 ms, and held in all five (13.64–14.04 ms CPU against
11.62–11.70 ms GPU; 1.529–1.556 steady updates per frame).

## Method and provenance

- Apple M4 Max, macOS, Metal, offscreen 120 Hz pacing, AC power.
- Release `build-release`, stage profiling off. One binary for every run,
  phase 0 included: SHA-256
  `c55be8f06dd8e3da531fb0d795c6cb9fc46a7d32d5aaac30f50403c740915928`, built
  from `7cf7bd675`. Each manifest's `head` is that commit, and its `changes`
  lists only untracked scratch files, so the committed presets are the arms'
  record. Each manifest's `command` names its preset.
- Five rounds, each in the order fixture blocking, fixture kept overlap,
  scene (c) blocking, scene (c) kept overlap. Each run took its own benchmark
  lease. Every graded run reads `QUIET=guarded` and `RESULT=CLEAN`, exit 0.
  Five runs read `QUIET=breach` / `RESULT=CONTAMINATED` and were discarded and
  rerun in place: fixture blocking 1 (twice), fixture blocking 5, scene (c)
  kept overlap 3 and scene (c) blocking 5. Discarded runs are not committed.
- Updates per rendered frame and zero-update frames come from each report's
  "Update ticks (per frame, in order)" series. The latency statistics are the
  report's steady `input_to_present_ms` lines (end event: GPU completion).
- [raw/](raw/) holds each run's manifest, log, report and summary under
  `raw/<fixture|cpu>/<blocking|overlap><1-5>/`, plus `raw/phase0/<w…>/`. Only
  absolute local paths were replaced with `<worktree>`, `<engine-root>` or
  `<home>`.

## Commands

The fixture (blocking, then kept overlap):

```bash
python3 scripts/perf/repeat_profile.py --release --target IRPerfGrid --repeats 1 --timeout 400 --output <output> -- --auto-profile 300 --config-preset configs/perf/million-profiling-off.lua --yaw 0 --no-overlay --pivot-origin --worker-threads 6
python3 scripts/perf/repeat_profile.py --release --target IRPerfGrid --repeats 1 --timeout 400 --output <output> -- --auto-profile 300 --config-preset configs/perf/million-profiling-off-cpu-bound-overlap.lua --yaw 0 --no-overlay --pivot-origin --worker-threads 6
```

Scene (c) (blocking, then kept overlap):

```bash
python3 scripts/perf/repeat_profile.py --release --target IRPerfGrid --repeats 1 --timeout 400 --output <output> -- --auto-profile 300 --config-preset configs/perf/profiling-off.lua --yaw 0 --no-overlay --pivot-origin --worker-threads 0
python3 scripts/perf/repeat_profile.py --release --target IRPerfGrid --repeats 1 --timeout 400 --output <output> -- --auto-profile 300 --config-preset configs/perf/profiling-off-cpu-bound-overlap.lua --yaw 0 --no-overlay --pivot-origin --worker-threads 0
```

There is no windowed arm. In a presented window the CPU estimate includes the
drawable wait, which is being changed separately, so a windowed reading would
grade an estimate in flux.
