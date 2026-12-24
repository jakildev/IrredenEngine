# Presented overlap correction: long lead qualified by the latest CPU sample

This record grades the change that qualifies Metal's long-lead mode with the
latest CPU sample as well as the smoothed estimate. The
[presented-diagnosis record](../presented-diagnosis/README.md) measured the
state it targets: a frame that runs on an efficiency core inflates the
estimate, and the estimate then holds the long lead.

The qualifier ships as a **bounded improvement with stated limits** (owner
decision of 2026-12-23 on
[#5734](https://github.com/jakildev/IrredenEngine/issues/5734)). In a
presented window it shortened the slow state and lowered its latency cost. It
does not stop the state from starting.

## Result

| Question | Reading | Grade |
|---|---|---|
| Presented million: is a slow run shorter and cheaper on the head? | 69–82 of 225 steady frames in long lead and +0.32 to +0.50 ms over the round's blocking run, against the parent's 193–225 and +0.83 to +1.53 ms | Met |
| Presented million: head overlap minus blocking, 60 rounds | Latency mean +0.123 ± 0.036 ms against a 0.118 ms bound; the other three latency rows are within theirs | **Over by 0.005 ms** |
| Presented CPU-bound: head minus parent, 10 rounds | All rows within; 0 of 2,250 frames start with GPU work in flight in every arm | Met |
| Offscreen million 0°, million `--yaw 45` and CPU-bound: head minus parent | All rows within; at most one frame in flight, no drains, no drawable-wait row | Met |

## Limits

1. **A head run can still be slow and in long lead after the warm-up.** Four
   of 60 presented head runs were slow, against three of 60 on the parent. An
   efficiency-core frame's own sample (about 1.75 ms in the diagnosis record)
   is above the long-lead threshold, so the latest sample agrees with the
   estimate until the scheduler puts a frame back on a performance core.
2. **The qualifier does not bound how long the state lasts.** Offscreen at 0°,
   head round 12 started 88% of its steady frames on efficiency cores and kept
   all 225 in long lead. No parent run in that batch was slow. The shorter slow
   runs above are four presented runs, not a guarantee.
3. **The all-frame latency mean is 0.005 ms over its bound at 60 rounds.** The
   overage is well inside one standard error (0.036 ms), but the grade is the
   reading. Item 2 of the latency contract in
   [#4997](https://github.com/jakildev/IrredenEngine/issues/4997) therefore
   stays unmet for the presented million scene. The parent, whose overlap arm
   is the schedule without the qualifier, reads +0.176 ± 0.048 ms on the same
   row.
4. **The gain is confined to rounds where the slow state occurred.** All seven
   presented slow runs fall in rounds 1–30. In rounds 31–60 the head and the
   parent read alike against blocking: +0.121 ± 0.040 and +0.096 ± 0.044 ms.
   Head minus parent over all 60 rounds is −0.052 ± 0.054 ms.
5. **It does not act at the matrix's second pose.** With `--yaw 45` both arms
   stay in long lead for every steady frame, and both have slow runs (head 7,
   parent 8 of 30).

What remains of the latency gap belongs to
[#5964](https://github.com/jakildev/IrredenEngine/issues/5964). Main-thread
placement is recorded in
[main-thread core placement](../../main-thread-core-placement/README.md).

## Capture

- Two Release `IRPerfGrid` binaries built from clean trees: the exact parent
  `fcfed9d0f` (SHA-256 `ced1dc5636b3…`) and the head `31c462422`
  (`a06b1eabb1a5…`).
- The shipped commit is that head rebased, with the qualifier's own hunk
  unchanged. On master the pacing sleep has since become a loop that sleeps to
  the same deadline, in one slice by default. The captures predate that loop.
- Apple M4 Max (10 performance and 4 efficiency cores), macOS 27.2.1, AC power,
  300 frames per run with the first 75 excluded.
- The second offscreen pose uses the [matrix's command](../README.md#commands),
  `--yaw 45`. The flag takes radians, so the pose is 58.31°, as every manifest
  in `raw/offscreen-45/` records. Both arms render it.
- Arms: `parent-overlap` and `head-overlap` run the shipping default;
  `head-blocking` sets `metal_frame_overlap = false`.
- [`run_matrix.sh`](run_matrix.sh) is the capture host's runner without its
  host-specific fleet checks. The arm order rotates by round, and no run is
  retried.
- [`raw/`](raw/) holds every run's report and manifest, with local paths
  replaced by placeholders. Driver logs and derived summaries are left out.

### Host state

The quiet guard is off on this host by the owner's ruling of 2026-12-18, so
every run records `quiet: unknown` and none claims a guarded verdict. Each
batch ran under one `ir-acquire benchmark` hold. All 364 runs exited 0 with
`RESULT=CLEAN`. [`host-state.txt`](host-state.txt) has the load, the CPU sample
taken before each run and the fleet agents up when it ended.

| Batch | Start to end (UTC) | Runs | CPU idle before a run | Runs ending with a fleet agent up |
|---|---|---:|---:|---:|
| phase0 | 2026-12-19T07:22:24Z to 07:25:52Z | 24 | 85.0–95.9% | 0 |
| presented-million | 2026-12-19T07:29:14Z to 07:42:12Z | 90 | 76.9–96.7% | 2 |
| presented-million-ext | 2026-12-20T07:42:52Z to 07:55:47Z | 90 | 79.9–95.5% | 4 |
| presented-cpu | 2026-12-20T07:57:49Z to 08:01:34Z | 30 | 84.2–95.5% | 0 |
| offscreen-0 | 2026-12-20T08:03:36Z to 08:12:14Z | 60 | 74.4–95.9% | 31 |
| offscreen-45 | 2026-12-20T08:14:15Z to 08:22:46Z | 60 | 81.9–95.9% | 4 |
| offscreen-cpu | 2026-12-20T08:24:48Z to 08:26:02Z | 10 | 91.7–95.2% | 0 |

Rounds 10–17 of the presented million batch were disturbed: the steady frame
mean rose in all three arms. They stay in every grade, and the table below also
reads the rounds outside them.

The slow state needs an idle host. An earlier 12-pair capture with fleet work
running had no slow run in 24 (posted on #5734 on 2026-12-19); it is not part
of this corpus.

## Phase 0: does the lever act?

Twelve presented pairs. The parent had one slow run (round 1: 84% of steady
starts on efficiency cores, 225 of 225 frames in long lead). The head had none,
and 2,699 of its 2,700 steady frames started with GPU work in flight.

## Presented million, 60 rounds

Rounds 31–60 are the one extension the plan allowed, so the 60-round column is
the grade. A fresh-input frame ran a fixed update and presents its own poll.

| Arm | Runs | Slow runs | Steady frames in long lead | Latency mean | p99 | Fresh mean | Fresh p99 | Stale mean | Update share | Steady frame mean | GPU-work starts |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| parent-overlap | 60 | 3 | 933 | 15.339 | 24.616 | 11.986 | 12.719 | 23.683 | 0.7121 | 11.860 | 12953/13500 (95.95%) |
| head-overlap | 60 | 4 | 419 | 15.286 | 24.323 | 11.914 | 12.610 | 23.534 | 0.7090 | 11.818 | 13053/13500 (96.69%) |
| head-blocking | 60 | 0 | 0 | 15.163 | 24.327 | 11.807 | 12.328 | 23.657 | 0.7161 | 11.936 | 0/13500 (0.00%) |

Every run kept at most one frame in flight, with no drains or skipped frames.

Head overlap minus head blocking, paired by round, in ms (mean ± standard
error):

| Reading | Bound | Rounds 1–60 | Rounds 1–30 | Rounds 31–60 | Outside 10–17 | Grade |
|---|---:|---:|---:|---:|---:|---|
| All frames, latency mean | 0.118 | +0.123 ± 0.036 | +0.126 ± 0.060 | +0.121 ± 0.040 | +0.098 ± 0.029 | **over by 0.005** |
| All frames, latency p99 | 0.361 | −0.004 ± 0.165 | +0.048 ± 0.287 | −0.056 ± 0.169 | −0.043 ± 0.123 | within |
| Fresh-input frames, latency mean | 0.118 | +0.107 ± 0.075 | +0.094 ± 0.131 | +0.120 ± 0.074 | +0.059 ± 0.052 | within |
| Fresh-input frames, latency p99 | 0.361 | +0.282 ± 0.122 | +0.337 ± 0.223 | +0.227 ± 0.106 | +0.243 ± 0.092 | within |

Parent overlap minus the same blocking arm, rounds 1–60: +0.176 ± 0.048 (mean)
and +0.289 ± 0.233 ms (p99) on all frames, +0.179 ± 0.088 and +0.391 ± 0.144 ms
on fresh-input frames. Three of its four rows are over their bounds.

Slow runs, more than 5% of steady frames starting on an efficiency core:

| Arm | Round | Efficiency-core starts | Steady frames in long lead | First short-lead frame | Latency mean | Minus the round's blocking run |
|---|---:|---:|---:|---:|---:|---:|
| parent-overlap | 8 | 90% | 225/225 | none | 16.198 | +1.132 |
| parent-overlap | 15 | 59% | 193/225 | 268 | 16.802 | +1.534 |
| parent-overlap | 25 | 89% | 225/225 | none | 16.199 | +0.831 |
| head-overlap | 8 | 27% | 82/225 | 42 | 15.393 | +0.328 |
| head-overlap | 16 | 16% | 70/225 | 14 | 15.584 | +0.497 |
| head-overlap | 19 | 21% | 69/225 | 136 | 15.421 | +0.353 |
| head-overlap | 21 | 10% | 76/225 | 138 | 15.337 | +0.323 |

## Controls: head minus parent

Paired by round, in ms, each against its committed noise bound.

| Batch | Rounds | Latency mean / bound | p99 / bound | Steady frame mean / bound | Head steady frames starting with GPU work in flight | Max in flight | Drains |
|---|---:|---:|---:|---:|---:|---:|---:|
| Presented CPU-bound | 10 | +0.028 ± 0.061 / 0.140 | +0.161 ± 0.224 / 2.119 | +0.033 ± 0.180 / 0.370 | 0/2250 | 0 | 0 |
| Offscreen million 0° | 30 | −0.020 ± 0.058 / 0.118 | −0.186 ± 0.246 / 0.361 | −0.104 ± 0.079 / 0.160 | 6371/6750 (94.39%) | 1 | 0 |
| Offscreen million `--yaw 45` (58.31°) | 30 | +0.050 ± 0.036 / 0.118 | +0.103 ± 0.123 / 0.361 | +0.035 ± 0.025 / 0.160 | 6640/6750 (98.37%) | 1 | 0 |
| Offscreen CPU-bound | 5 | −0.023 ± 0.048 / 0.140 | −0.320 ± 0.067 / 2.119 | −0.124 ± 0.091 / 0.370 | 0/1125 | 0 | 0 |

No offscreen report carries a `presented_drawable_wait_ms` row (0 of 130), and
every presented report does (234 of 234).

## Reproduce the tables

```bash
python3 docs/perf/metal-frame-overlap/presented-correction/analyze.py
python3 docs/perf/metal-frame-overlap/presented-correction/analyze.py --details
```

The analyzer refuses a run whose commit, binary hash, scene, window mode, yaw
or config preset is not the one its folder names, a report whose per-frame
rows do not match its timed frames or its own latency row, and a corpus with a
missing run. `--details` adds one row per run; `--json <path>` writes every
reading.
