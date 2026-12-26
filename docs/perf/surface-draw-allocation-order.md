# Why the surface draw costs more in grid allocation order

At the million 45° pose, zoom 4, the GPU stage `perAxisSurfaceFb` costs about
2.0 ms when voxels are allocated in grid order and 0.6 ms when the same voxels
are allocated in scattered order.

**The cause is the sun shadow record pool, not the draw.** The pool is about 21
times too small for this pose. In grid order a few sun tiles still keep all
their records, and receivers on those tiles run an exact shadow search in the
fragment shader. In scattered order almost no tile keeps all its records, so
every receiver takes the cheap answer from the sampled shadow map. Scattered
order is not the better order: it is cheap because it lost its exact answers.

**The engine no longer runs those searches at this pose.** When demand reaches 8
times the pool's ceiling, every receiver answers from the sampled shadow map
([exact stand-down](../design/sun-face-index-capacity.md#exact-stand-down)).
This pose asks for 21.5 times the ceiling, so it stands down in both orders.
Every reading below predates that change and explains why it was made.

## The control

`chunk_gate_controls.py --sun-record-capacity N` holds the pool at `N` records
in every case. At 8 records every occupied tile loses records in both orders,
so no receiver runs an exact search. The allocation order does not change.

```bash
python3 scripts/perf/chunk_gate_controls.py --tree build-release --profiling on \
    --output <fresh directory>
# and again with --sun-record-capacity 8, then --sun-record-capacity 4194304
```

`perAxisSurfaceFb` in the two zoom-4 frozen cases, exclusive GPU ms:

| Pool | Shadow answers | Grid order | Scattered order | Gap |
|---|---|---:|---:|---:|
| Default (stops at 131,072 records) | exact on a few tiles in grid order | 1.958 | 0.586 | 1.372 |
| Held at 8 records | sampled everywhere | 0.580 | 0.576 | 0.004 |
| 4,194,304, room for every record | from complete records everywhere | 16.861 | 37.105 | −20.244 |

With the pool held at 8, the GPU envelope of the grid case falls from 8.727 to
7.310 ms. With room for every record, grid order is the cheaper order.

Release tree on master `647f5adac` plus the new option, Apple M4 Max, macOS
27.2.1, Metal, AC power, 60 frames, one run per cell. The host was shared and
the runs were not quiet-guarded. Every run ended clean, with 808,564 survivors
in each zoom-4 case and no dropped overflow entries. Reports and manifests:
[default](surface-draw-allocation-order/release-default/),
[8 records](surface-draw-allocation-order/release-pool-8/),
[4,194,304 records](surface-draw-allocation-order/release-pool-4194304/).

## The mechanism

Each sun-facing voxel face asks for one record. When the pool is full, every
sun tile the refused face overlaps is marked as having lost a record, and a
marked tile answers from the sampled layers
([policy](../design/sun-face-index-capacity.md#record-pool-exhaustion)). Faces
ask in allocation order:

| | Grid order | Scattered order |
|---|---:|---:|
| Records requested | 2,822,592 | 3,000,000 |
| Occupied sun tiles | 6,535 | 6,557 |
| Tiles that lost a record | 6,243 | 6,555 |
| Tiles that kept every record | 292 | 2 |

Grid order fills the pool from one compact region, which leaves whole tiles
intact. Scattered order spreads the same losses over the scene.

The shader's own counters show the search. These are the
`SUN-QUERY-PROBE` lines, from a Debug tree because Release compiles logs out:

```
grid       cascades=345185 indexed=67606 candidates=4049601 face_misses=3766145 shape_candidates=0 blocked=40154 first_blocker_visits=1231481 exhausted=27452 incomplete=277579 outside=0 valid=1
scattered  cascades=345185 indexed=0 candidates=0 face_misses=0 shape_candidates=0 blocked=0 first_blocker_visits=0 exhausted=0 incomplete=345185 outside=0 valid=1
```

`cascades` counts shadow lookups, `indexed` the lookups answered by an exact
search, and `candidates` the faces those searches tested. Both orders make
345,185 lookups. Grid order answers 67,606 of them by testing about 4 million
faces, roughly 60 each, and scattered order answers none that way. The
candidate count moves by about 1% between runs, because which records survive
depends on GPU thread order. The other two repeat exactly.

Both runs used the arguments of the zoom-4 frozen cases with
`--auto-profile 200`, `IR_PERAXIS_VISIBILITY_PREPASS=1` and
`IR_PERAXIS_VISIBILITY_STATS=1`. Raw lines:
[debug-counters.txt](surface-draw-allocation-order/debug-counters.txt). The
counters slow the stage, so take only counts from such a run.

## What the 1.4 ms buys

Each row compares a capture with the grid-order render whose pool holds every
record. A byte matches when it is within 8 of the reference.

| Capture | Matching bytes | Largest difference |
|---|---:|---:|
| Grid order, default pool | 95.72% | 51 |
| Grid order, 8 records | 95.56% | 51 |
| Scattered order, default pool | 95.56% | 51 |
| Scattered order, every record held | 100% (byte-identical) | 0 |

The exact searches bring the image 0.16 percentage points closer to the
complete render. Compared directly, grid order at the default pool and at 8
records differ in 0.16% of bytes, by at most 48.

Two controls check the method. A repeat of the default grid capture is
byte-identical. Scattered order at the default pool is byte-identical to both
orders at 8 records, so the exact searches are the only thing that makes the
two orders render differently.

The captures are 2560×1440 from the same Debug tree, made with
`--auto-profile 40 --capture-frame 30 --sun-face-index-probe` and compared by
`scripts/render-compare.py`. Every comparison, capture hash and tile count is
in [image-comparison.json](surface-draw-allocation-order/image-comparison.json).

## Limits

This is one pose on one host. The page makes no claim about other yaws or
zooms, the moving wave, or OpenGL. The matrix reports include zoom-16 and
moving cases because the controller always runs all six; they were not
analysed here.
