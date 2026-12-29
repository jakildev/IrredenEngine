# Chunk bounds rebuilt on the job workers: the moving-million capture

When a million entities move, the two scopes that rebuild every voxel chunk's
bounds cost about a seventh of what they did. Both captures of the change are
below both captures of its base in both scopes, which is the reading #6533's
plan calls faster.

| Moving arm, ms per frame | 1 base | 2 head | 3 head | 4 base |
|---|---:|---:|---:|---:|
| `vs1_chunk_gate`, yaw 0 | 2.60 | 0.39 | 0.36 | 2.79 |
| `BuildLightOcclusionGrid::Refresh`, sweep | 2.27 | 0.33 | 0.34 | 2.36 |
| `vs1_chunk_gate`, sweep | 0.09 | 0.07 | 0.07 | 0.10 |
| `BuildLightOcclusionGrid::Refresh`, yaw 0 | 0.04 | 0.03 | 0.03 | 0.05 |
| Frame, sweep | 21.39 | 15.03 | 15.25 | 21.55 |
| Frame, yaw 0 | 18.58 | 16.91 | 17.61 | 22.73 |

The columns are in the order the captures ran. Head is `702740d28`, the commit
of #6635 on `master`, and base is its parent `2da4012c1`. The first two rows are
the ones the plan grades; the next two show that each scope is small in the
other pose on both sides.

The frame rows are recorded and not graded:

- **Sweep.** The frame fell by 6.1 to 6.5 ms, and the graded scope accounts for
  1.9 to 2.0 ms of that. Fixed updates per frame fell from 1.25 and 1.26 to
  0.87 and 0.89, which took the UPDATE systems row from 4.87 and 4.64 ms to
  3.74 and 3.94 ms. The breakdown's remainder fell by 3.3 to 3.4 ms, and this
  record does not explain it.
- **Yaw 0.** Two runs carry a GPU row about 4 ms above their neighbours (see
  the last section), so the frame row is not read as a gain here.

## Rebuild work and visibility

| Reading | 1 base | 2 head | 3 head | 4 base | Plan's limit | Read |
|---|---:|---:|---:|---:|---|---|
| Cull bound slots rebuilt per frame, moving, yaw 0 | 1,015,501.65 | 1,015,462.40 | 1,015,471.79 | 1,015,358.29 | within 0.1% | 0.014% apart |
| Cull bound slots rebuilt per frame, moving, sweep | 991,248.85 | 991,248.00 | 991,249.71 | 991,249.71 | within 0.1% | under 0.001% apart |
| `Visible` average, frozen, yaw 0 | 91,566.0 | 91,566.0 | 91,566.0 | 91,566.0 | equal | equal |
| `Visible` average, frozen, sweep | 798,068.7 | 798,068.7 | 798,068.7 | 798,068.7 | within 0.1% | equal |
| `Visible` average, moving, sweep | 798,328.1 | 798,479.2 | 798,533.5 | 798,352.0 | within 0.1% | 0.026% apart |
| `Visible` average, moving, yaw 0 | 93,864.7 | 93,630.8 | 93,744.8 | 93,735.4 | within 0.1% | **0.25% apart, outside the limit** |

Rebuilt slot counts agree within 0.1% in both poses. Frozen visibility matches,
and the moving sweep falls within tolerance. **Moving yaw 0 remains
inconclusive.** Its 0.25% spread exceeds the plan's 0.1% limit.

- The two base captures are 0.14% apart by themselves, and the two head
  captures 0.12%. Capture 3 (head) lies between the two base captures.
- The plan set 0.1% from two rounds of one binary that differed by 0.04%. In
  these four runs, each 300 frames long, the scene advanced by 324, 300, 319
  and 448 fixed updates, so each run averaged a different stretch of the
  motion.

These averages cannot isolate a change in culling from a change in the motion
sampled. A controlled comparison would sample base and head at the same fixed
update indices. The serial and worker comparisons in `ChunkBoundsEvictionTest`
cover criterion 1 separately.

The owner decided this on 2026-12-29 (#6533): the `Visible` average of a moving
arm is recorded and not graded, and equal culling rests on that suite and on
the cull and render checks that merged with the change.

## Runs

- Command for each capture, run from one checkout at `f3a9f704e` against the
  tree's own build:
  `python3 scripts/perf/million_controls.py --tree <tree>/build-release --motion all --rounds 1 --quiet-guard --output <dir>`
- Apple M4 Max, 14 CPUs, Metal, Release, AC power, battery at 100%, 300 frames a
  run. 2026-12-29, 18:40:20Z to 18:52:45Z, in the order base, head, head, base.
  The four calls used 744 s of the host's quiet budget.
- Each call launched 15 runs. All 60 read `RESULT=CLEAN` and `QUIET=guarded`.
  One-minute load was 2.1 to 4.9 for the runs kept here.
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
python3 docs/perf/million-moving-attribution/breakdown.py docs/perf/chunk-bounds-on-workers/raw/1-base
grep '^Visible' docs/perf/chunk-bounds-on-workers/raw/*/release-profiling-on-yaw*/round-1/run-1.txt
python3 scripts/perf/capture_evidence.py docs/perf/chunk-bounds-on-workers
```

The first prints the scope, frame and counter rows of one capture, from the
`Moving` column. The last accepts all 32 kept runs as guarded.

## What did not go to plan

- **One script drove both trees.** The plan runs the command from each
  checkout. Here one newer checkout ran it against each tree's `build-release`,
  so both sides were launched by the same script, with the quiet guard on. Its
  `--dry-run` launch plan matched the older script's for all 15 cases.
- **A first attempt was voided.** At 16:37Z a leased fleet session read busy
  inside the hold and the first call ended on `QUIET=breach` (#6981). Nothing
  from that attempt is used.
- **The moving `Visible` reading at yaw 0 is outside its limit,** as the
  section above records.
- **Two runs carry a GPU row about 4 ms above their neighbours.** Capture 4's
  moving arm at yaw 0 reads 15.10 ms against 11.26 to 12.15 ms in the other
  three, and capture 3's frozen arm at yaw 0 reads 15.63 ms against 11.07 to
  11.13 ms. Both read `guarded`. The graded scopes are CPU time and differ by a
  factor of seven, far more than this.
