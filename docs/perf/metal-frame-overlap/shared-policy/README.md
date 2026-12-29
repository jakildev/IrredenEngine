# Metal on the shared frame-start policy: guarded capture

Does moving Metal's frame-start scheduling onto `FrameStartPacing` change its
timing? No: all six readings at the two million-voxel poses are within their
bounds, and all three at the CPU-bound scene meet their rule.

`python3 analyze.py` prints every table here from `raw/`, and exits 1 if a
graded row is over.

## What ran

- Parent `b8614d919`, head `830997163`, each a clean checkout with a Release
  `IRPerfGrid`, on the macOS fleet host (Apple M4 Max), 2026-12-29.
- `../presented-correction/run_matrix.sh`, unmodified, one hold of
  `ir-acquire --quiet-guard benchmark` per batch. 300 frames per run, the first
  75 excluded, arm order rotating by round, no retries.
- All 130 runs are clean. All three holds read `GUARDED`
  (`raw/<batch>/quiet.report`); a manifest inside a hold reads `unknown`.
- `raw/<batch>/host-state.txt` has the CPU idle share before each run: 77.0% to
  95.2%.

## Million voxels: head minus parent, 30 pairs, ms

| Pose | Reading | Bound | Mean ± standard error | Grade |
|---|---|---:|---:|---|
| 0° | steady frame mean | 0.160 | −0.103 ± 0.049 | met |
| 0° | latency mean | 0.118 | −0.042 ± 0.028 | met |
| 0° | latency p99 | 0.361 | −0.158 ± 0.144 | met |
| 58.31° | steady frame mean | 0.160 | −0.011 ± 0.019 | met |
| 58.31° | latency mean | 0.118 | +0.001 ± 0.034 | met |
| 58.31° | latency p99 | 0.361 | −0.147 ± 0.077 | met |

Latency is `input_to_present_ms`. The second pose is `--yaw 45`, in radians.

## Overlap on the head

| Reading | Bound | Observed |
|---|---|---|
| Steady 0° frames that start with GPU work in flight | at least 90% | 6310 of 6750 (93.48%); lowest run 91.11% |
| The same at the CPU-bound scene | 0 | 0 of 1125 |
| Most frames in flight | 1 | 1 at both million poses |
| Mid-frame drains | none new | 0 in all 130 runs |

The parent reads 94.40% on the first row, with the same lowest run.

## CPU-bound scene: 5 pairs, ms

The rule: the head's reading, the mean of its five runs, is at most the highest
of the parent's five runs.

| Reading | Head, mean of five | Parent's highest | Grade |
|---|---:|---:|---|
| steady frame mean | 13.430 | 13.960 | met |
| latency mean | 15.759 | 15.835 | met |
| latency p99 | 22.480 | 23.417 | met |

Reported beside it, with no limit:

- **Single head runs above the parent's highest:** 0, 2 and 0, in table order.
  This count is not the rule. Of the 252 ways to relabel these ten runs, 196
  (77.8%) put a single run over on some reading; the rule itself is over in 30
  (11.9%).
- **The scheduler holds no frame here.** All 1125 steady frames in each arm are
  joined: the device waited for the previous frame before starting the next.
- **Paired, head minus parent** is +0.108 ± 0.410 on the frame mean,
  +0.083 ± 0.142 on the latency mean and +0.038 ± 0.398 on the p99. The
  committed CPU-bound bounds are 0.370, 0.140 and 2.119. Five pairs are too few
  to grade against them.
