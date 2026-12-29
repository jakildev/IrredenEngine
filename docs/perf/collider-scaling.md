# Collider scaling: master's two collision scans

Readings of `COLLISION_NOTE_PLATFORM` (the event scan) and
`COLLISION_RESPONSE` (the response) at 1,000 to 300,000 colliders, taken on
master before any index slice. The keep rules of
[`collision-broad-phase.md`](../design/collision-broad-phase.md) § "The
measurement slice" compare later slices against this table. Every row here
was read on one host, so a rule that compares two readings compares readings
from that host.

| | |
|---|---|
| Host | `darwin-arm64-m4-max-m4-max` (`ir-host-probe --slug`): Apple M4 Max, 14 hardware threads, 10 performance cores, AC power |
| Build | Release (`build-release`). One binary for every response cell (`binary_sha256` `abf094c8…22cc2`) and one for every event-scan cell (`a138c3f1…987a8`) |
| Source | master `be5ce5404` plus this slice's counters and scale scene. The response cells' binary was built from `60f571d17` and the event-scan cells' from `5b0bb4af2`, which adds `endTick`'s rows to the event scan's `rows` counter. The response's source is the same in both |
| Scans read | The contact-buffer event scan (`b9f211c89` and later) and the response's per-body solid scan |
| Command | `python3 scripts/perf/collider_controls.py --release --output <dir>` (subset `table`), then `--subset supported`; the event-scan cells of both subsets as one `--cell` list |
| Runs | 5 per cell, one run per cell per round, forward on odd rounds and reverse on even. Each run is `--auto-profile 600` under its own guarded benchmark quiet window (`QUIET=guarded`); a breached or refused window is set aside and rerun. Only a `RESULT=CLEAN` run is kept, over-cap or measured; any other result stops the pass |

## The scene

`IRCollisionOverlapDemo --scale-stress` lays unit colliders on a lattice at
1.6 blocks, 400 to a 32-block chunk. Every collider carries `C_Velocity3D`,
zero for a non-mover. A mover starts 0.25 blocks from its neighbour's face and
drifts into it at 0.5 blocks a second. Alternate columns drift opposite ways.
Every tenth mover sits midway between two lattice rows, so it reaches the
neighbour ahead of it in both rows.

| Argument | Values |
|---|---|
| `--scale-colliders` | the cell's N |
| `--scale-movers` | M; every (N / M)th lattice collider moves |
| `--scale-static` | non-movers carry `C_Static` (declared); without it they are undeclared |
| `--scale-mode` | `events-all`: every collider listens (`C_ContactEvent`). `events-movers`: only movers listen. `response`: movers are bodies with `C_CollisionResponse` over a floor, and non-movers are solids. `response-packed`: `response` with a mover at every tenth lattice collider until M are placed. `response-sleep`: all 10,000 response bodies rest on the floor and leave the awake tier. `response-bodies`: every collider is a body with `C_BodyContactResponse`, so movers hit other bodies. `events-all-cadence4`, `events-movers-cadence4`, `response-cadence4`: that mode with every chunk in a cadence class that runs every fourth update. `events-movers-chunk-change`: `events-movers` whose first chunk joins that class after update 50 |
| `--worker-threads` | `0` (`w0`, inline-serial) or `-1` (`wauto`, the automatic count) |

The scene switches on fixed-step pacing, so every cell runs exactly one
UPDATE per rendered frame: 600 calls in a 600-frame window. This is the
condition the budget is stated at. Without it, a cell that renders faster
than the 60 Hz step runs fewer updates than frames. On this host's 120 Hz
display the 10,000-collider control read 234 to 274 calls, under the
300-call floor.

At UPDATE tick 100 a scene system prints one line, which the script reads:

```
SCALE_STRESS colliders=<n> movers=<m> touching=<t> resting=<r> hash=<h> <System>.rows=<r> <System>.pairs=<p>
```

A second line, `SCALE_STRESS_TOTALS updates=100 …`, sums the same counters over
the 100 updates, since a classed cell does a class's work only in the updates
the class is due in. `events-movers-chunk-change` also prints
`SCALE_STRESS_CHUNK_CHANGE update=<u> rows=<r> ms=<t> quiet_ms=<q>`: the rows
retagged, and the time from before `ASSIGN_CADENCE_CLASS` to after the
structural flush that ends its group, beside the same step of update 48.

`hash` is FNV-1a over each listener's contact state and each body's resolved
translation and rest flag, in archetype order. A contact names the other
collider by its place in spawn order, so entities and component types
registered before the scene do not move the hash. Lines recorded in
`events.md`, `build.md` and `detection.md` hashed raw entity ids: where
`touching=` is above zero, compare with
[`collider-scaling/detection-lines.md`](collider-scaling/detection-lines.md)
instead. If one of the first two
updates takes longer than 250 ms, the line is printed then with
`over_cap ms=<x>` and the window closes.

A response mode prints a second line, the last update's bodies and tested body
pairs, then the impacts and start-overlap placements since the scene began. All
four are zero unless the mode is `response-bodies`:

```
SCALE_STRESS_BODIES rows=<b> pairs=<p> hits=<h> repairs=<r>
```

**Counters.** Both are held on the system and reset in its `beginTick`. These
are master's scans; § "The detection on the index" defines the event scan's
counters once it queries the index.

- The event scan:
  - `rows` counts a row once per hook that touches it: each listener row walked as the near side of the scan, each listener whose event `endTick` writes, and each listener row `endTick` walks to refresh its previous translation. That is 2L plus the touching listeners.
  - `pairs` is each far row visited for a near row, including those the lower-id rule then drops: L(L-1) for L listeners.
- The response:
  - `rows` is each row its `beginTick` snapshot reads, plus each body.
  - `pairs` is each solid a solid body is tested against.
  - The response ticks across workers, so it keeps one slot per worker and sums them in `endTick`.

## Cells

`Avg(ms)` is the system row's mean per dispatch, including `beginTick`.
Mean, min and max are over the five runs' `Avg(ms)`. The bound is the
one-sided 95% upper bound of that mean (`upper_bound_95`). Worst is the
largest single dispatch in any run. Every measured cell ran 600 calls.

| Cell | System | Mean ms | Min–max ms | Upper bound ms | Worst ms |
|---|---|---:|---:|---:|---:|
| response-n10000-m1000-dynamic-w0 | CollisionResponse | 5.190 | 5.150–5.229 | 5.218 | 6.00 |
| response-n10000-m1000-dynamic-wauto | CollisionResponse | 3.867 | 3.754–4.004 | 3.955 | 8.41 |
| response-n100000-m10000-static-wauto | CollisionResponse | 67.644 | 65.971–69.387 | 69.120 | 83.55 |
| response-n100000-m10000-dynamic-wauto | CollisionResponse | 69.184 | 66.171–73.445 | 72.002 | 90.57 |
| response-n300000-m10000-static-wauto | CollisionResponse | 228.168 | 222.888–235.444 | 233.149 | 275.58 |
| events-all-n1000-m1000-dynamic-w0 | CollisionNotePlatform | 2.569 | 2.155–2.977 | 2.922 | 3.54 |
| events-all-n1000-m1000-dynamic-wauto | CollisionNotePlatform | 2.458 | 2.104–2.878 | 2.763 | 3.22 |
| events-movers-n100000-m10000-static-w0 | CollisionNotePlatform | 179.153 | 178.543–180.190 | 179.762 | 186.76 |
| events-movers-n100000-m10000-static-wauto | CollisionNotePlatform | 178.865 | 178.635–179.082 | 179.044 | 187.48 |
| events-movers-n300000-m10000-static-w0 | CollisionNotePlatform | 178.861 | 178.456–179.893 | 179.418 | 185.05 |
| events-movers-n300000-m10000-static-wauto | CollisionNotePlatform | 178.503 | 178.290–178.830 | 178.714 | 191.95 |

Over the cap. Each of these ran once: the marker closes the run after its
first update.

| Cell | First update ms | Counters |
|---|---:|---|
| response-n100000-m10000-static-w0 | 500.9 | `rows=100000 pairs=900000000` |
| response-n100000-m10000-dynamic-w0 | 510.6 | `rows=100000 pairs=900000000` |
| response-n300000-m10000-static-w0 | 1597.0 | `rows=300000 pairs=2900000000` |
| events-all-n100000-m10000-static-w0 | 17104.5 | `rows=202000 pairs=9999900000` |
| events-all-n100000-m10000-static-wauto | 17118.0 | `rows=202000 pairs=9999900000` |

`events-all` at 10,000 colliders scans the same L(L-1) pairs as
`events-movers` at 100,000 with a tenth moving, so the table times only the
second.

[`collider-scaling/table.md`](collider-scaling/table.md) is the script's full
output for the `table` subset's response cells. It holds every system row
(`Velocity3D`, `PropagateTransform`, `DispatchLuaOverlap`), each cell's
`SCALE_STRESS` lines and the derived readings.
[`collider-scaling/supported.md`](collider-scaling/supported.md) is the same
for the `supported` subset's response cells.
[`collider-scaling/events.md`](collider-scaling/events.md) is the output for
the event-scan cells of both subsets.

## Readings on master

These fill the design's "Reading on master" column.

| Target | Reading | Value |
|---|---|---|
| S of at least 5 | `CollisionResponse` `Avg(ms)` w0 over wauto at rule 1's control cell (`response-n10000-m1000-dynamic`) | **1.34** (5.190 / 3.867) |
| | The same at rule 1's cell (`response-n100000-m10000-static`). w0 is over the cap, so this is its first update against wauto's mean | about 7.4 (500.9 / 67.644), one first-update reading |
| | `Velocity3D` w0 over wauto, which bounds the ratio from above only | 0.20 to 0.82: a parallel `Velocity3D` is slower than a serial one in every measured cell |
| A row can be touched inside p | `Velocity3D` `Avg(ms)` over its `Entities` / `Calls` | 1.62 to 3.64 ns a row at 10,000 rows (w0) and 0.92 ns at 100,000 (wauto). At 1,000 rows the fixed dispatch cost dominates: 5.4 ns (w0), 27.0 ns (wauto) |
| Static rows cost nothing | With non-movers declared, `Velocity3D` `Entities` / `Calls` | 10,000.0 for 10,000 movers, at 100,000 and at 300,000 colliders, in both modes |
| | `PropagateTransform` `Entities` / `Calls` | 11,029.1 at 100,000 and 18,928.4 at 300,000. The settling rounds account for the excess over the movers |

The control cell's speedup is bounded by its shape. `PARALLEL_FOR` splits a
node into `kDefaultGrainSize` (512) row chunks, so 1,000 bodies run as two
tasks, and S cannot exceed 2 there. Rule 1's cell, with 10,000 bodies, splits
into 20 chunks.

## Keep rules on master

| # | Cell | Reading on master |
|---|---|---|
| 1 (positive control) | `response-n10000-m1000-dynamic` | **Fails, as required**: `CollisionResponse.rows=10000` for 1,000 movers, `pairs=9000000` against a placeholder bound of 64,000 |
| 1 | `response-n100000-m10000-static` | Fails: `rows=100000`, `pairs=900000000` for 10,000 movers |
| 1 | `events-movers-n100000-m10000-static` | Fails: `rows=22000` against a bound of 12,000, because `endTick` walks every listener again, and `pairs=99990000`. Master's scan never sees a non-listener, so the static colliders add no rows |
| 2 (soft) | `response-n100000-m10000-static`, wauto | Upper bound **69.120 ms**, over the 1.0 ms soft target. The event scan's is 179.044 ms at `events-movers-n100000-m10000-static`. The supported counts are below |
| 3 | `response-n300000-m10000-static`, wauto | 233.149 ms against rule 2's 69.120 ms: 3.37 times, which grows with the static count. The event scan reads 178.714 ms against 179.044 ms (1.00 times), for the same reason as rule 1's row count |
| 4 | `events-all-n1000-m1000-dynamic`, wauto | Upper bound 2.763 ms. The response half of rule 4 is the `--response-stress` scene (2,000 bodies on 40 solids), which this table does not time |
| 5 | every cell | Every pair of lines that can be compared is identical at w0 and wauto (`events-all-n100000-m10000-static` at its first update). The three response pairs above 10,000 colliders cannot be compared: w0 goes over the cap at tick 1 while wauto prints at tick 100 |

### Supported awake-mover count under the 1.0 ms soft target

Rule 2's cell is over the soft target on master, so this records the largest
measured cell that is under it. Each cell ran five times at w0 and at wauto,
with non-movers declared static. The bound is the wauto upper bound.

| Cell | System | Upper bound ms | Under 1.0 ms |
|---|---|---:|---|
| `events-movers-n10000-m100-static` | `CollisionNotePlatform` | 0.111 | yes |
| `events-movers-n100000-m1000-static` | `CollisionNotePlatform` | 2.899 | no |
| `response-n10000-m100-static` | `CollisionResponse` | 1.817 | no |
| `response-n100000-m1000-static` | `CollisionResponse` | 36.085 | no |
| `response-n100000-m0-static` | `CollisionResponse` | 1.233 | no |

- **Event scan:** 100 awake movers, the largest measured cell under 1.0 ms
  (10,000 colliders).
- **Response:** none. With no bodies at all, 100,000 colliders still cost
  1.233 ms (`pairs=0`). That is the `beginTick` snapshot reading every solid
  row, so on master the response's cost floor scales with the static count,
  not the movers.
- **Line comparison:** in all five cells the w0 and wauto lines are identical.

## The index build

`BUILD_COLLIDER_INDEX` (`engine/prefabs/irreden/update/collider_index.hpp`)
read on the same host, in a release tree built from this slice's
`eab8621e0` (`binary_sha256` `36081f40…b4eb3`; the tree's only uncommitted
paths were untracked files outside the build). The command was
`collider_controls.py --release --baseline docs/perf/collider-scaling/table.md
--baseline docs/perf/collider-scaling/events.md` over the `build` and `burst`
subsets' eight cells, five runs each.
[`collider-scaling/build.md`](collider-scaling/build.md) is the full output.
No scan reads the index yet, so the scans' rows are still master's.

| Cell | Mean ms | Min–max ms | Upper bound ms | Worst ms | Updates until no row settles |
|---|---:|---:|---:|---:|---:|
| events-movers-n100000-m10000-static-w0 | 0.7380 | 0.7360–0.7440 | 0.7412 | 8.29 | 12 |
| events-movers-n100000-m10000-static-wauto | 0.7352 | 0.7300–0.7410 | 0.7396 | 8.15 | 12 |
| events-movers-n300000-m10000-static-w0 | 0.8054 | 0.7960–0.8130 | 0.8113 | 24.55 | 37 |
| events-movers-n300000-m10000-static-wauto | 0.7992 | 0.7840–0.8130 | 0.8112 | 24.54 | 37 |
| events-movers-n100000-m0-static-w0 | 0.0504 | 0.0480–0.0540 | 0.0531 | 7.86 | 14 |
| events-movers-n100000-m0-static-wauto | 0.0478 | 0.0440–0.0550 | 0.0521 | 7.85 | 14 |
| events-movers-n300000-m0-static-w0 | 0.1438 | 0.1260–0.1540 | 0.1543 | 22.14 | 38 |
| events-movers-n300000-m0-static-wauto | 0.1408 | 0.1270–0.1540 | 0.1506 | 23.22 | 38 |

| # | Cell | Reading |
|---|---|---|
| 1 | both cells with 10,000 movers | Passes: `BuildColliderIndex.rows=10000`, the movers, with nothing settling at tick 100; `pairs=0`, since a build tests no pairs |
| 2 (soft) | `events-movers-n100000-m10000-static`, wauto | **0.7396 ms**, under the 1.0 ms target |
| 3 | `events-movers-n300000-m10000-static`, wauto | 0.8112 ms against 0.7396 ms: 1.10 times, passes |
| 5 | every cell | w0 and wauto lines identical in all four pairs. The two cells with movers match `events.md`'s recorded lines apart from the build's counters; the burst cells have no recorded line |
| Burst | `events-movers-n*-m0-static` | Every collider declared static at once. The worst dispatch is the first, which files them all: 7.9 ms at 100,000 and 22 to 23 ms at 300,000. The settling tier drains in 14 and 38 updates, at 8,192 promotions a round; the mean is that burst spread over 600 calls |

## The detection on the index

`COLLISION_NOTE_PLATFORM` with every awake collider querying the collider
index across workers. Its counters then read:

- `rows`: each awake collider, each other row the index build visited when the
  detection ran the build itself, and each listener without an awake record
  whose event was written (a static listener touched or released).
- `pairs`: each candidate pair swept.

Counts read on `darwin-arm64-m4-max-m4-max` with
`ir-run --counts-only … IRCollisionOverlapDemo`, Release, once per cell at w0
and once at wauto; the two lines are identical in every cell. "Base" is the
same cell on `3e3ce3108`, the commit this slice was built on.

| Cell | `rows=` | `pairs=` | `touching=` | Base `rows=` | Base `pairs=` | Base `touching=` |
|---|---:|---:|---:|---:|---:|---:|
| events-movers-n10000-m100-static | 100 | 110 | 100 | 200 | 9900 | 0 |
| events-movers-n100000-m1000-static | 1000 | 1100 | 1000 | 2000 | 999000 | 0 |
| events-movers-n100000-m10000-static | 10000 | 12000 | 10000 | 22000 | 99990000 | 2000 |
| events-movers-n300000-m10000-static | 10000 | 11000 | 10000 | 20000 | 99990000 | 0 |
| events-all-n1000-m1000-dynamic | 1000 | 596 | 1000 | 3000 | 999000 | 1000 |
| events-all-n100000-m10000-static, tick 100 | 20000 | 12000 | 20000 | over the cap | — | — |
| events-all-n100000-m10000-static, first update | 100000 | 1000 | 2000 | 202000 | 9999900000 | 2000 |

| # | Reading |
|---|---|
| 1 | Passes at `events-movers-n100000-m10000-static`: 10,000 rows for 10,000 movers, and 12,000 pairs against a bound of 640,000 |
| 5, worker count | Passes: w0 and wauto print the same line in all six cells |
| 5, only movers listen | `touching=` and `hash=` move, as the rule allows: every mover now meets the static neighbour ahead of it, which does not listen |
| 5, every collider listens | Passes: `touching=` and `hash=` equal the merge base's. `5edb0adee3d29af0` at 1,000 colliders at tick 100, and `7cdd6dd502cc2b79` at the first update of 100,000, the only update the base prints, since it stops there over the cap. `CollisionScaleSceneTest` pins both |

Every line of both trees is in
[`collider-scaling/detection-lines.md`](collider-scaling/detection-lines.md).

### Response keep rule 1

At `response-n100000-m10000-static`, keep rule 1 passes for the response:
both inline (`w0`) and automatic-worker (`wauto`) runs report
`CollisionResponse.rows=10000 CollisionResponse.pairs=11000` and
`hash=bd0be656c71878a5`. That is 10,000 rows for 10,000 movers and 11,000
pairs against the 640,000-pair bound.

Taken on 2026-12-24 from master `b0713823a`, Release, on
`darwin-arm64-m4-max-m4-max`:

```
ir-run --release --counts-only IRCollisionOverlapDemo --scale-stress --scale-mode response --scale-colliders 100000 --scale-movers 10000 --scale-static --worker-threads <0 or -1> --auto-profile 130
```

### The timed keep rules

Read on `darwin-arm64-m4-max-m4-max`, 2026-12-19, from two Release trees: the
slice at `b9a357ecc` (`binary_sha256` `00ee1930…9682a`) and master at
`909fbfa8a` (`6ccc8aed…9bbc6d`), the parent of the index build's merge. The
quiet guard was off, so all 160 runs are `QUIET=unguarded`, unlike the
`QUIET=guarded` readings on master above. Each run held its own benchmark
lease, and every one is `RESULT=CLEAN`.

| # | Cells | Command |
|---|---|---|
| 2 and 3 | `events-movers-n100000-m10000-static`, `events-movers-n300000-m10000-static` | `python3 scripts/perf/collider_controls.py --build-dir <slice build-release> --subset detection-index --output <fresh-dir>` |
| 4 | `events-all-n1000-m1000-dynamic`, wauto, three arms | `python3 scripts/perf/collider_controls.py --build-dir <slice build-release> --rule4-master-build-dir <master build-release> --rule4-cell detection --output <fresh-dir>` |

[`collider-scaling/detection.md`](collider-scaling/detection.md) is the first
command's full output, five runs a cell.
[`collider-scaling/detection-rule4.md`](collider-scaling/detection-rule4.md)
is the second's, with every run of every arm.

Upper bounds of `Avg(ms)`, wauto:

| System | 100,000 colliders | 300,000 colliders | Rule 3 ratio, limit 1.25 |
|---|---:|---:|---:|
| `CollisionNotePlatform` | 1.2416 | 1.3903 | 1.12 |
| `DispatchLuaOverlap` | 0.3127 | 0.1342 | 0.43 |
| `BuildColliderIndex` | 1.1188 | 1.1907 | 1.06 |

Rule 4 runs 40 alternating rounds of master, the slice and master again. A
run's value is the `CollisionNotePlatform` row's `Min(ms)`:

| Arm | Runs | Mean `Min(ms)` | Over master | Mean `Total(ms) / Calls` |
|---|---:|---:|---:|---:|
| master | 40 | 1.651175 | 1 | 2.675776 |
| slice | 40 | 0.098475 | 0.060 | 0.431228 |
| master-2 | 40 | 1.654200 | 1.002 | 2.675844 |

| # | Reading |
|---|---|
| 2 (soft) | `CollisionNotePlatform` is **over** the 1.0 ms target at 1.2416 ms (3.0565 ms at w0). `DispatchLuaOverlap` is under it at 0.3127 ms |
| 3 | Passes for both rows, at 1.12 and 0.43 |
| 4 | Passes: the slice reads 0.060 times master, against a limit of 1.10. The second master arm puts the noise at this cell at 1.002. The slice also runs `BuildColliderIndex` here, at 0.339 ms a call, so detection and build together are 0.771 ms a call against master's 2.676 ms |

- **Supported awake-mover count:** 1,000, at `events-all-n1000-m1000-dynamic`
  (0.4625 ms). It is the only cell of this capture under 1.0 ms, and no cell
  between 1,000 and 10,000 movers was timed.
- **`DispatchLuaOverlap` at rule 4's cell** reads 0.054 ms a call in the slice
  against 0.019 ms in both master arms. The rule does not grade it.
- **`BuildColliderIndex` against § "The index build":** 1.1188 ms here, 0.7396 ms
  there. `Velocity3D`, which this slice does not touch, also reads higher
  (0.0284 against 0.0216 ms mean, wauto), so the two captures are not
  comparable row for row. Rules 3 and 4 each compare readings from one session.

## Collision sleep control

Read on `darwin-arm64-m4-max-m4-max` from this slice's release tree, twice per
worker setting. This is a count and determinism control, not a timing matrix:
10,000 floor-resting response bodies first prove that both systems visit all
awake rows, then prove that promotion removes every sleeper from both walks.

| Workers | Before promotion | After promotion |
|---|---|---|
| w0 | `CollisionResponse.rows=10000 BuildColliderIndex.rows=10000` | `resting=10000 hash=eb5e9b522c01ed71 CollisionResponse.rows=0 BuildColliderIndex.rows=0` |
| wauto | `CollisionResponse.rows=10000 BuildColliderIndex.rows=10000` | `resting=10000 hash=eb5e9b522c01ed71 CollisionResponse.rows=0 BuildColliderIndex.rows=0` |

Both repeats produced the same row counts and hash in each setting, and w0
matched wauto.

## Cadence classes

A cadence-4 cell is its twin with every chunk of the scene in class 1 at
cadence 4 (`setChunkClass`, `setCadenceClass`). The chunk-change cell starts
with no chunk in a class and puts the first one in after update 50. Both run
`PROPAGATE_CHUNK_MEMBERSHIP` and `ASSIGN_CADENCE_CLASS`.

Counts read on `darwin-arm64-m4-max-m4-max`, 2026-12-19, with
`ir-run --release --counts-only IRCollisionOverlapDemo …`, Release, once per
cell at w0 and once at wauto; the two lines are identical in every cell. `rows`
and `pairs` are the counted system's over the first 100 updates, from
`SCALE_STRESS_TOTALS`.

| Cell | `rows` | Twin `rows` | `pairs` | Twin `pairs` | `hash=`, cell and twin |
|---|---:|---:|---:|---:|---|
| events-all-cadence4-n1000-m1000-dynamic | 28000 | 100000 | 16688 | 59600 | `5edb0adee3d29af0` |
| events-movers-cadence4-n100000-m10000-static | 280000 | 1000000 | 226000 | 881000 | `6ec6c90f72cc84f7` |
| response-cadence4-n100000-m10000-static | 280000 | 1000000 | 198000 | 781000 | `bd0be656c71878a5` |

- **Rows:** the 28 sampled updates are the first four, which run before a row
  can take its tag, and the 24 updates from 8 to 100 the class is due in.
- **Calls:** over the 600-update window the class rows read 149 calls each
  (`Velocity3D[1]`, `CollisionNotePlatform[1]`, `CollisionResponse[1]`), and
  each visits every mover on each call. The class 0 row keeps its 600 calls
  and visits the movers in the first four updates only.
- **Which row holds the cost:** `CollisionNotePlatform` tests the pairs of
  every due class in its class 0 dispatch, so a cell's detection cost is the
  sum of the system's rows. `collider_controls.py` sums them.
- **State:** each cell ends update 100 in its twin's state, contacts included.
- **Chunk change:** `events-movers-chunk-change-n100000-m10000-static` prints
  `SCALE_STRESS_CHUNK_CHANGE update=52 rows=40`: the chunk's 40 movers change
  class in the first update the new class is due in, and its 360 static rows
  stay.

Every other cell of the recorded subsets prints the line it printed before
cadence classes: the event and burst cells against their recorded lines, the
response and sleep cells against a run of the merge base, `d2b9c4fa2`.

### The timed readings

The [capture](https://github.com/jakildev/IrredenEngine/pull/6146#issuecomment-7881028489)
was taken on `darwin-arm64-m4-max-m4-max`, 2026-12-20, from Release trees of
the slice at `7a8649d20` and, for rule 4, of master at `909fbfa8a`. The quiet
guard was off and agent sessions were running. Each run held its own benchmark
lease, and every counted run is `RESULT=CLEAN`. The unedited reports are linked
from the capture.

```
python3 scripts/perf/collider_controls.py --release --output <fresh-dir> --subset cadence --repeats 5
```

Mean `Avg(ms)` an update over five runs, with the lowest and highest run:

| Cell | Workers | Row | Twin | Cadence 4 | Ratio | Ranges overlap at a quarter |
|---|---|---|---:|---:|---:|---|
| events-all-cadence4-n1000-m1000-dynamic | w0 | detection | 0.3314 (0.2910–0.4080) | 0.1100 (0.0975–0.1393) | 0.33 | yes |
| | w0 | index build | 0.0796 (0.0710–0.1020) | 0.0270 (0.0220–0.0350) | 0.34 | yes |
| | wauto | detection | 0.1454 (0.1340–0.1840) | 0.0660 (0.0506–0.1211) | 0.45 | no |
| | wauto | index build | 0.0854 (0.0760–0.1170) | 0.0344 (0.0250–0.0700) | 0.40 | yes |
| events-movers-cadence4-n100000-m10000-static | w0 | detection | 2.7214 (2.6270–2.8250) | 1.2002 (1.1598–1.2723) | 0.44 | no |
| | w0 | index build | 0.8098 (0.7700–0.8460) | 0.2670 (0.2550–0.2870) | 0.33 | no |
| | wauto | detection | 1.0164 (0.9100–1.3210) | 0.6722 (0.5739–0.8723) | 0.66 | no |
| | wauto | index build | 0.8366 (0.7980–0.8940) | 0.2964 (0.2570–0.4180) | 0.35 | no |
| response-cadence4-n100000-m10000-static | w0 | response | 2.3062 (2.2200–2.4770) | 0.7891 (0.6871–0.9686) | 0.34 | no |
| | w0 | index build | 0.8176 (0.7960–0.8550) | 0.2756 (0.2340–0.3560) | 0.34 | no |
| | wauto | response | 1.2436 (1.0950–1.4700) | 0.3480 (0.3210–0.3927) | 0.28 | yes |
| | wauto | index build | 0.8270 (0.8040–0.8660) | 0.2664 (0.2500–0.3130) | 0.32 | no |

"Ranges overlap at a quarter" says whether a quarter of the twin's run range
meets the cadence-4 row's.

- **A cadence-4 row costs 0.28 to 0.66 of its twin, median 0.34, not a
  quarter.** The ranges overlap in 4 of the 12 rows, and in all 12 even the
  lowest cadence-4 run is above a quarter of the twin's mean. The owner
  [accepted these readings](https://github.com/jakildev/IrredenEngine/issues/5676#issuecomment-8013631238)
  on 2026-12-23: the quarter applies to the calls and the mover visits, and no
  ratio of times is a pass mark.
- **The index build at 100,000 colliders** does 0.32 of the twin's counted row
  work over 600 updates: 154 samples of 10,000 movers against 600, and the same
  539,440 rows of static colliders settling in both cells.
- **The detection and the response** visit the movers in 153 of 600 updates
  (0.255): the four before a row takes its tag, and the 149 class calls.
- **The response's other cost** is in those same updates. The four before the
  tag, whose first is the most expensive of the run, cost 0.054 of the twin's
  total at w0 and 0.020 at wauto. Each class call then costs 16% (w0) or 5%
  (wauto) more than the twin's mean call.
- **The detection's other cost** at this slice was mostly in the update that
  tests the slow class: its contact merge, and one entity lookup per touched
  listener in `endTick`. The update after it, which carries the standing
  contacts over, cost 0.02 to 0.08 of the twin averaged over the interval. PR
  #6448 later changed that bookkeeping: `endTick` answers a listener that is
  still on its mover row from the row, without looking the entity up, and an
  update that adds no pending contact derives the pair order from its contacts
  instead of sorting the pairs again. § "The detection before and after PR
  #6448" has its readings.

The detection's split is from a
[separate probe](https://github.com/jakildev/IrredenEngine/issues/5676#issuecomment-7882369705)
of this slice, not from the capture: the demo's scene without rendering or Lua,
Release, six rounds a cell, on a host in use. At 100,000 colliders and wauto,
in ms an update:

| Step | Twin, every update | Cadence 4, the update that tests | Cadence 4, the update after |
|---|---:|---:|---:|
| Find contacts | 0.30 | 0.36 | 0.00 |
| Merge contacts | 0.34 | 0.73 | 0.24 |
| Group contacts and finish events | 0.06 | 0.45 | 0.00 |
| Total | 0.70 | 1.54 | 0.24 |

| Keep rule | Detection | Response |
|---|---|---|
| 2 (soft), 1.0 ms at 100,000 colliders, wauto | **Over**, 1.0721 ms | **Over**, 1.1600 ms |
| 3, 300,000 against 100,000 colliders, limit 1.25 | Passes, 1.12 | **Fails**, 1.77 |
| 4, slice over master's mean `Min(ms)`, limit 1.10 | Passes, 0.036 | **Fails**, 3.828 |

- **Index build:** rule 3 passes in both subsets, at 1.06 and 1.10.
- **The response failures are older than cadence classes.** Rule 4's cell reads
  1.076 at the commit before the sleep merge and 4.109 at the sleep merge,
  `d2b9c4fa2`. The owner
  [decided](https://github.com/jakildev/IrredenEngine/issues/5676#issuecomment-7882077576)
  that they do not hold this slice. #6195 carries the fix.
- **Supported awake-mover count:** 1,000 for the detection at cadence 1
  (`events-all-n1000-m1000-dynamic`, 0.1729 ms). At cadence 4 it is 10,000 for
  both systems (detection 0.7887 ms, response 0.3800 ms, at 100,000 colliders).
  This capture timed no response cell with fewer than 10,000 movers at cadence 1.

### The detection before and after PR #6448

The [capture](https://github.com/jakildev/IrredenEngine/issues/6477#issuecomment-8189899614)
was taken on `darwin-arm64-m4-max-m4-max`, 2026-12-29, from Release trees of
`a1b23e2a6` (before) and `d3e538c29` (after), which differ by that PR alone. One
quiet-guard hold covered both and reads `GUARDED`, and every counted run is
`RESULT=CLEAN`. `detection` mean `Avg(ms)` an update over five runs, with the
lowest and highest run:

| Cell | Workers | Commit | Twin | Cadence 4 | Ratio |
|---|---|---|---:|---:|---:|
| events-all-cadence4-n1000-m1000-dynamic | w0 | `a1b23e2a6` | 1.2928 (1.1870–1.4210) | 0.3933 (0.3441–0.4183) | 0.304 |
| | | `d3e538c29` | 1.1620 (0.9410–1.3020) | 0.3969 (0.3374–0.4419) | 0.342 |
| | wauto | `a1b23e2a6` | 0.5258 (0.4370–0.6020) | 0.1707 (0.1070–0.2259) | 0.325 |
| | | `d3e538c29` | 0.5404 (0.4650–0.5990) | 0.1730 (0.1581–0.1918) | 0.320 |
| events-movers-cadence4-n100000-m10000-static | w0 | `a1b23e2a6` | 3.1214 (3.0300–3.2840) | 2.4060 (1.9943–2.6349) | 0.771 |
| | | `d3e538c29` | 3.0772 (2.9000–3.2360) | 2.1265 (1.7284–2.4293) | 0.691 |
| | wauto | `a1b23e2a6` | 1.6702 (1.4310–1.8450) | 1.8517 (1.7009–2.1483) | 1.109 |
| | | `d3e538c29` | 1.6582 (1.3820–1.8430) | 1.3329 (1.2531–1.5067) | 0.804 |

- **At 100,000 colliders and wauto** the cadence-4 detection fell from 1.85 to
  1.33 ms, and the two run ranges do not meet. At w0 it fell from 2.41 to
  2.13 ms, inside overlapping ranges.
- **At 1,000 colliders** the cadence-4 mean moved by under 0.01 ms. The w0 ratio
  rose with a lower twin mean.
- **One row the PR did not touch also moved:** the index build of the movers
  cadence-4 cell at wauto read 0.70 ms before and 0.90 ms after, in run ranges
  that do not meet. The cause was not measured.
- **Do not compare these with the 2026-12-20 table.** The trees differ, that
  capture ran unguarded on a host in use, and the `events-all` w0 twin read
  0.33 ms there against 1.29 ms on `a1b23e2a6` here. The cause was not measured.

## Reading it again

Re-read a subset on a release tree, on a quiet host:

```
python3 scripts/perf/collider_controls.py --release --output <fresh-dir> [--subset table|control|supported|build|burst|response-index|detection-index|sleep|cadence] [--cell <name>]... [--baseline <recorded table>]...
```

`--baseline` (repeatable: `table.md`, `events.md`) compares each cell's
`SCALE_STRESS` line with the recorded line for the same cell, ignoring the
index build's counters.

`--list` prints the full grid of 216 cells. `--resume` continues a directory
and keeps every round it finished. `--resummarize` rebuilds `summary.md` from
the kept runs. Record the new rows with their host slug and commit, and
compare only readings from one host.
