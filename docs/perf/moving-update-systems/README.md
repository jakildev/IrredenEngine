# UPDATE systems when a million entities move: the capture after #6580 and #6633

When a million entities move, one fixed update costs about 0.65 ms less than it
did, 14 to 15% in both poses. Every head run is below every base run in both
poses, which is the reading #6532's plan calls repeatably lower.

| UPDATE systems, ms per update, moving | 1 base | 2 head | 3 head | 4 base |
|---|---:|---:|---:|---:|
| Yaw 0, stage profiling off | 4.66 | 3.99 | 3.93 | 6.93 |
| Yaw 0, stage profiling on | 4.48 | 3.75 | 3.94 | 8.38 |
| Sweep, stage profiling off | 4.53 | 3.84 | 4.12 | 4.68 |
| Sweep, stage profiling on | 4.62 | 4.04 | 3.86 | 4.62 |

The columns are in the order the captures ran. Base is `9d302cb33`. Head is
`0f2592018`, the commit of #6633 on `master`, which also holds #6580. The
profiling-off rows are the `UPDATE systems, ms per update` row of
`breakdown.py`, the row the plan grades. The profiling-on rows are the same
quantity from the second run of each arm, so each pose has four head runs and
four base runs.

- **Sweep.** Head reads 3.84 to 4.12 ms and base 4.53 to 4.68 ms.
- **Yaw 0.** Head reads 3.75 to 3.99 ms. Capture 1 of base reads 4.48 and
  4.66 ms. Capture 4 of base ran two fixed updates a frame and reads 6.93 and
  8.38 ms (see the last section), so the gain quoted above rests on capture 1.

The 0.65 ms compares the mean of the four head runs of a pose with the mean of
its base runs: 3.90 against 4.57 ms at yaw 0, and 3.97 against 4.61 ms on the
sweep.

## The four systems

| ms per call, moving, stage profiling off | 1 base | 2 head | 3 head | 4 base |
|---|---:|---:|---:|---:|
| `FogRevealEval`, yaw 0 | 1.800 | 1.225 | 1.195 | 3.847 |
| `FogRevealEval`, sweep | 1.708 | 1.182 | 1.323 | 1.746 |
| `PropagateTransform`, yaw 0 | 1.040 | 0.973 | 0.948 | 1.246 |
| `PropagateTransform`, sweep | 1.084 | 0.914 | 0.949 | 1.080 |
| `PeriodicIdlePositionOffset`, yaw 0 | 0.891 | 0.868 | 0.876 | 0.928 |
| `PeriodicIdlePositionOffset`, sweep | 0.925 | 0.854 | 0.882 | 0.921 |
| `PeriodicIdle`, yaw 0 | 0.890 | 0.886 | 0.871 | 0.882 |
| `PeriodicIdle`, sweep | 0.773 | 0.858 | 0.929 | 0.889 |

Each call walks 1,000,000 entities (1,000,006 for `PropagateTransform`), in
287 to 604 calls a run.

- `FogRevealEval` is 23 to 34% lower per call. The headless reading in the
  [attribution record](../million-moving-attribution/README.md) went from 1.70
  to 1.26 ms.
- `PropagateTransform` is 6 to 16% lower.
- `PeriodicIdlePositionOffset` is 2 to 8% lower.
- `PeriodicIdle` shows no gain. At yaw 0 the runs are within 0.02 ms of each
  other. On the sweep the two base runs are 0.12 ms apart and both head runs
  lie inside or above them.

At yaw 0 these compare head with capture 1.

## Frames and updates per frame, recorded and not graded

| Moving, stage profiling off | 1 base | 2 head | 3 head | 4 base |
|---|---:|---:|---:|---:|
| Fixed updates per frame, yaw 0 | 1.09 | 1.19 | 1.10 | 2.01 |
| Fixed updates per frame, sweep | 0.96 | 1.25 | 1.43 | 0.99 |
| Frame, ms, yaw 0 | 18.62 | 20.28 | 18.91 | 34.12 |
| Frame, ms, sweep | 16.45 | 21.35 | 24.36 | 17.00 |
| Rest of `BuildLightOcclusionGrid`, ms per frame, sweep | 0.20 | 1.75 | 2.25 | 0.20 |

The head of this pair has longer frames on the sweep than its base, so it runs
more fixed updates per frame. 31 other commits lie between the two, and the
plan grades the cost of one update for that reason. The render row above is
one place the two sides differ. The base of the
[chunk-bounds record](../chunk-bounds-on-workers/README.md) is a later commit
than this head and reads 21.4 to 21.6 ms on the sweep, like capture 2 here;
that change took the frame to 15.0 to 15.3 ms.

## Runs

- Command for each capture, run from one checkout at `f3a9f704e` against the
  tree's own build:
  `python3 scripts/perf/million_controls.py --tree <tree>/build-release --motion all --rounds 1 --quiet-guard --output <dir>`
- Apple M4 Max, 14 CPUs, Metal, Release, AC power, battery at 100%, 300 frames a
  run. 2026-12-30, 01:37:43Z to 01:46:06Z, in the order base, head, head, base.
- Each call launched 15 runs. All 60 read `RESULT=CLEAN` and `QUIET=guarded`.
  No fleet session was running during the hold. One-minute load was 2.1 to 5.7
  for the runs kept here.
- [raw/](raw/) holds, for each capture, the eight run directories the readings
  use: yaw 0 and the sweep, frozen and moving, stage profiling off and on. Each
  has the report, the log and the manifest. `cases.json`, `summary.md` and
  `gpu-summary.md` are the tool's own output for all 15 cases of the call. The
  seven other cases of each call (the 45° arms and the blocking arms) ran and
  are not kept.
- Local paths in the logs and manifests read `<capture-root>` and
  `<host-checkout>`.

To read the tables again:

```bash
python3 docs/perf/million-moving-attribution/breakdown.py docs/perf/moving-update-systems/raw/1-base
awk '$1=="UPDATE" && NF==9 {t+=$3; if($7>c)c=$7} END{printf "%.2f\n", t/c}' \
    docs/perf/moving-update-systems/raw/1-base/release-profiling-on-yaw0-moving/round-1/run-1.txt
grep -E '^UPDATE +(FogRevealEval|PropagateTransform|PeriodicIdle(PositionOffset)?) ' \
    docs/perf/moving-update-systems/raw/*/release-profiling-off-yaw*-moving/round-1/run-1.txt
python3 scripts/perf/capture_evidence.py docs/perf/moving-update-systems
```

The first prints one capture's rows from the `Moving` column. The second
prints the profiling-on figure of one arm: the time of all UPDATE systems over
the number of updates. The third prints the per-system rows, whose second
number is ms per call. The last accepts all 32 kept runs as guarded.

## What did not go to plan

- **One script drove both trees.** The plan runs the command from each
  checkout. Here one newer checkout ran it against each tree's `build-release`,
  so both sides were launched by the same script, with the quiet guard on. Its
  `--dry-run` launch plan matched the base tree's own script for all 15 cases.
- **Four calls of one round.** The plan's command runs two rounds in one call.
  Interleaving base and head takes one call a capture, so each side ran two
  calls of one round.
- **Capture 4 ran two fixed updates a frame at yaw 0.** Both moving runs of
  that arm did: 2.01 and 2.26 updates per frame and frames of 34.12 and
  38.31 ms, against 1.08 to 1.19 updates and 18.4 to 20.3 ms in the other
  three captures. A `FogRevealEval` call cost 3.85 and 5.31 ms there. Both runs
  read `guarded` and `CLEAN`, at one-minute loads of 3.1 and 3.9. This record
  does not explain why the arm ran that way or why a call costs more when it
  does. The same arm of the chunk-bounds record's fourth capture also ran
  long, at 22.73 ms.
