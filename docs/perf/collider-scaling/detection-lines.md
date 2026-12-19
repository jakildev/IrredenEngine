# Detection cells: the `SCALE_STRESS` lines

Read on `darwin-arm64-m4-max-m4-max`, 2026-12-19, Release, once per cell, with
`ir-run --counts-only … --auto-profile 120`. Both trees carry the same
`scale_scene.hpp` and `scale_stress.cpp`, so both print the scene-relative
`hash=`.

- Slice: binary SHA-256 `f50f5de6090839388206a04b3f314833c1e0e321bc35bb8e591a1784ff7de4a0`
- Merge base: `3e3ce3108` with those two files, binary SHA-256 `843959df4d284e6a748a69d534ba0cbe0f72cf8e2a3122e653e0b41f2927e496`

`CollisionScaleSceneTest` (`test/update/collision_scale_scene_test.cpp`) holds
the slice to the merge base's `touching=` and `hash=` in both all-listening
cells, the second at its first update.

## The slice

`collider_controls.py --baseline` reads this table.

| Cell | SCALE_STRESS line |
|---|---|
| events-movers-n10000-m100-static-w0 | `SCALE_STRESS colliders=10000 movers=100 touching=100 resting=0 hash=e62d4374905eb637 CollisionNotePlatform.rows=100 CollisionNotePlatform.pairs=110 BuildColliderIndex.rows=100 BuildColliderIndex.pairs=0` |
| events-movers-n10000-m100-static-wauto | `SCALE_STRESS colliders=10000 movers=100 touching=100 resting=0 hash=e62d4374905eb637 CollisionNotePlatform.rows=100 CollisionNotePlatform.pairs=110 BuildColliderIndex.rows=100 BuildColliderIndex.pairs=0` |
| events-movers-n100000-m1000-static-w0 | `SCALE_STRESS colliders=100000 movers=1000 touching=1000 resting=0 hash=621cc731278ed8ae CollisionNotePlatform.rows=1000 CollisionNotePlatform.pairs=1100 BuildColliderIndex.rows=1000 BuildColliderIndex.pairs=0` |
| events-movers-n100000-m1000-static-wauto | `SCALE_STRESS colliders=100000 movers=1000 touching=1000 resting=0 hash=621cc731278ed8ae CollisionNotePlatform.rows=1000 CollisionNotePlatform.pairs=1100 BuildColliderIndex.rows=1000 BuildColliderIndex.pairs=0` |
| events-movers-n100000-m10000-static-w0 | `SCALE_STRESS colliders=100000 movers=10000 touching=10000 resting=0 hash=6ec6c90f72cc84f7 CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=12000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-movers-n100000-m10000-static-wauto | `SCALE_STRESS colliders=100000 movers=10000 touching=10000 resting=0 hash=6ec6c90f72cc84f7 CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=12000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-movers-n300000-m10000-static-w0 | `SCALE_STRESS colliders=300000 movers=10000 touching=10000 resting=0 hash=1c4bbae9fe527e8b CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=11000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-movers-n300000-m10000-static-wauto | `SCALE_STRESS colliders=300000 movers=10000 touching=10000 resting=0 hash=1c4bbae9fe527e8b CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=11000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-all-n1000-m1000-dynamic-w0 | `SCALE_STRESS colliders=1000 movers=1000 touching=1000 resting=0 hash=5edb0adee3d29af0 CollisionNotePlatform.rows=1000 CollisionNotePlatform.pairs=596 BuildColliderIndex.rows=1000 BuildColliderIndex.pairs=0` |
| events-all-n1000-m1000-dynamic-wauto | `SCALE_STRESS colliders=1000 movers=1000 touching=1000 resting=0 hash=5edb0adee3d29af0 CollisionNotePlatform.rows=1000 CollisionNotePlatform.pairs=596 BuildColliderIndex.rows=1000 BuildColliderIndex.pairs=0` |
| events-all-n100000-m10000-static-w0 | `SCALE_STRESS colliders=100000 movers=10000 touching=20000 resting=0 hash=d47a1640532add8f CollisionNotePlatform.rows=20000 CollisionNotePlatform.pairs=12000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-all-n100000-m10000-static-wauto | `SCALE_STRESS colliders=100000 movers=10000 touching=20000 resting=0 hash=d47a1640532add8f CollisionNotePlatform.rows=20000 CollisionNotePlatform.pairs=12000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |

## The merge base

| Cell (merge base) | SCALE_STRESS line |
|---|---|
| `events-movers-n10000-m100-static-w0` | `SCALE_STRESS colliders=10000 movers=100 touching=0 resting=0 hash=89290f58593c8ea5 CollisionNotePlatform.rows=200 CollisionNotePlatform.pairs=9900 BuildColliderIndex.rows=100 BuildColliderIndex.pairs=0` |
| `events-movers-n10000-m100-static-wauto` | `SCALE_STRESS colliders=10000 movers=100 touching=0 resting=0 hash=89290f58593c8ea5 CollisionNotePlatform.rows=200 CollisionNotePlatform.pairs=9900 BuildColliderIndex.rows=100 BuildColliderIndex.pairs=0` |
| `events-movers-n100000-m1000-static-w0` | `SCALE_STRESS colliders=100000 movers=1000 touching=0 resting=0 hash=8fed60f1e1889625 CollisionNotePlatform.rows=2000 CollisionNotePlatform.pairs=999000 BuildColliderIndex.rows=1000 BuildColliderIndex.pairs=0` |
| `events-movers-n100000-m1000-static-wauto` | `SCALE_STRESS colliders=100000 movers=1000 touching=0 resting=0 hash=8fed60f1e1889625 CollisionNotePlatform.rows=2000 CollisionNotePlatform.pairs=999000 BuildColliderIndex.rows=1000 BuildColliderIndex.pairs=0` |
| `events-movers-n100000-m10000-static-w0` | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=7be8eec60ebea25d CollisionNotePlatform.rows=22000 CollisionNotePlatform.pairs=99990000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| `events-movers-n100000-m10000-static-wauto` | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=7be8eec60ebea25d CollisionNotePlatform.rows=22000 CollisionNotePlatform.pairs=99990000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| `events-movers-n300000-m10000-static-w0` | `SCALE_STRESS colliders=300000 movers=10000 touching=0 resting=0 hash=e01f618c1473a125 CollisionNotePlatform.rows=20000 CollisionNotePlatform.pairs=99990000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| `events-movers-n300000-m10000-static-wauto` | `SCALE_STRESS colliders=300000 movers=10000 touching=0 resting=0 hash=e01f618c1473a125 CollisionNotePlatform.rows=20000 CollisionNotePlatform.pairs=99990000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| `events-all-n1000-m1000-dynamic-w0` | `SCALE_STRESS colliders=1000 movers=1000 touching=1000 resting=0 hash=5edb0adee3d29af0 CollisionNotePlatform.rows=3000 CollisionNotePlatform.pairs=999000 BuildColliderIndex.rows=1000 BuildColliderIndex.pairs=0` |
| `events-all-n1000-m1000-dynamic-wauto` | `SCALE_STRESS colliders=1000 movers=1000 touching=1000 resting=0 hash=5edb0adee3d29af0 CollisionNotePlatform.rows=3000 CollisionNotePlatform.pairs=999000 BuildColliderIndex.rows=1000 BuildColliderIndex.pairs=0` |
| `events-all-n100000-m10000-static-w0` | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=7cdd6dd502cc2b79 CollisionNotePlatform.rows=202000 CollisionNotePlatform.pairs=9999900000 BuildColliderIndex.rows=100000 BuildColliderIndex.pairs=0 over_cap ms=17460.2` |
| `events-all-n100000-m10000-static-wauto` | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=7cdd6dd502cc2b79 CollisionNotePlatform.rows=202000 CollisionNotePlatform.pairs=9999900000 BuildColliderIndex.rows=100000 BuildColliderIndex.pairs=0 over_cap ms=17369.5` |
