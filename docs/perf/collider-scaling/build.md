- Host: `darwin-arm64-m4-max-m4-max`
- Build type: Release
- Commit: `eab8621e0 (dirty)`
- Profile frames: 600; a cell counts at 300 calls of its system

| Cell | System | Runs | Mean Avg(ms) | Run min–max | One-sided 95% upper bound | Worst dispatch ms | Calls | Entities / Calls |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| events-movers-n100000-m10000-static-w0 | Velocity3D | 5 | 0.0168 | 0.0160–0.0170 | 0.0172 | 0.052 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-w0 | PropagateTransform | 5 | 0.0256 | 0.0250–0.0260 | 0.0261 | 0.241 | 600 | 11029.1 |
| events-movers-n100000-m10000-static-w0 | BuildColliderIndex | 5 | 0.7380 | 0.7360–0.7440 | 0.7412 | 8.293 | 600 | 10899.1 |
| events-movers-n100000-m10000-static-w0 | CollisionNotePlatform | 5 | 178.8330 | 178.6970–179.0320 | 178.9597 | 186.369 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-w0 | DispatchLuaOverlap | 5 | 0.0140 | 0.0140–0.0140 | 0.0140 | 0.034 | 600 | 1.0 |
| events-movers-n100000-m10000-static-wauto | Velocity3D | 5 | 0.0216 | 0.0210–0.0220 | 0.0221 | 0.084 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-wauto | PropagateTransform | 5 | 0.0362 | 0.0340–0.0380 | 0.0379 | 0.155 | 600 | 11029.1 |
| events-movers-n100000-m10000-static-wauto | BuildColliderIndex | 5 | 0.7352 | 0.7300–0.7410 | 0.7396 | 8.153 | 600 | 10899.1 |
| events-movers-n100000-m10000-static-wauto | CollisionNotePlatform | 5 | 179.0762 | 178.7130–179.4260 | 179.3282 | 187.660 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-wauto | DispatchLuaOverlap | 5 | 0.0140 | 0.0140–0.0140 | 0.0140 | 0.025 | 600 | 1.0 |
| events-movers-n300000-m10000-static-w0 | Velocity3D | 5 | 0.0166 | 0.0160–0.0170 | 0.0171 | 0.049 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-w0 | PropagateTransform | 5 | 0.0350 | 0.0340–0.0360 | 0.0357 | 0.664 | 600 | 18928.4 |
| events-movers-n300000-m10000-static-w0 | BuildColliderIndex | 5 | 0.8054 | 0.7960–0.8130 | 0.8113 | 24.550 | 600 | 18798.4 |
| events-movers-n300000-m10000-static-w0 | CollisionNotePlatform | 5 | 178.7206 | 178.5500–178.9150 | 178.8680 | 186.100 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-w0 | DispatchLuaOverlap | 5 | 0.0016 | 0.0010–0.0020 | 0.0021 | 0.008 | 600 | 1.0 |
| events-movers-n300000-m10000-static-wauto | Velocity3D | 5 | 0.0210 | 0.0200–0.0220 | 0.0217 | 0.071 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-wauto | PropagateTransform | 5 | 0.0400 | 0.0380–0.0430 | 0.0420 | 0.436 | 600 | 18928.4 |
| events-movers-n300000-m10000-static-wauto | BuildColliderIndex | 5 | 0.7992 | 0.7840–0.8130 | 0.8112 | 24.541 | 600 | 18798.4 |
| events-movers-n300000-m10000-static-wauto | CollisionNotePlatform | 5 | 178.8020 | 178.5620–179.2580 | 179.0713 | 186.735 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-wauto | DispatchLuaOverlap | 5 | 0.0014 | 0.0010–0.0020 | 0.0019 | 0.006 | 600 | 1.0 |
| events-movers-n100000-m0-static-w0 | Velocity3D | 5 | 0.0010 | 0.0010–0.0010 | 0.0010 | 0.010 | 600 | 0.0 |
| events-movers-n100000-m0-static-w0 | PropagateTransform | 5 | 0.0298 | 0.0260–0.0320 | 0.0324 | 0.199 | 600 | 1231.7 |
| events-movers-n100000-m0-static-w0 | BuildColliderIndex | 5 | 0.0504 | 0.0480–0.0540 | 0.0531 | 7.858 | 600 | 1101.7 |
| events-movers-n100000-m0-static-w0 | CollisionNotePlatform | 5 | 0.0030 | 0.0030–0.0030 | 0.0030 | 0.054 | 600 | 0.0 |
| events-movers-n100000-m0-static-w0 | DispatchLuaOverlap | 5 | 0.0014 | 0.0010–0.0020 | 0.0019 | 0.025 | 600 | 1.0 |
| events-movers-n100000-m0-static-wauto | Velocity3D | 5 | 0.0010 | 0.0010–0.0010 | 0.0010 | 0.009 | 600 | 0.0 |
| events-movers-n100000-m0-static-wauto | PropagateTransform | 5 | 0.0272 | 0.0240–0.0310 | 0.0302 | 0.159 | 600 | 1231.7 |
| events-movers-n100000-m0-static-wauto | BuildColliderIndex | 5 | 0.0478 | 0.0440–0.0550 | 0.0521 | 7.845 | 600 | 1101.7 |
| events-movers-n100000-m0-static-wauto | CollisionNotePlatform | 5 | 0.0024 | 0.0020–0.0030 | 0.0029 | 0.030 | 600 | 0.0 |
| events-movers-n100000-m0-static-wauto | DispatchLuaOverlap | 5 | 0.0014 | 0.0010–0.0020 | 0.0019 | 0.009 | 600 | 1.0 |
| events-movers-n300000-m0-static-w0 | Velocity3D | 5 | 0.0010 | 0.0010–0.0010 | 0.0010 | 0.021 | 600 | 0.0 |
| events-movers-n300000-m0-static-w0 | PropagateTransform | 5 | 0.0380 | 0.0310–0.0430 | 0.0423 | 1.391 | 600 | 9536.9 |
| events-movers-n300000-m0-static-w0 | BuildColliderIndex | 5 | 0.1438 | 0.1260–0.1540 | 0.1543 | 22.143 | 600 | 9406.9 |
| events-movers-n300000-m0-static-w0 | CollisionNotePlatform | 5 | 0.0024 | 0.0020–0.0030 | 0.0029 | 0.025 | 600 | 0.0 |
| events-movers-n300000-m0-static-w0 | DispatchLuaOverlap | 5 | 0.0012 | 0.0010–0.0020 | 0.0016 | 0.044 | 600 | 1.0 |
| events-movers-n300000-m0-static-wauto | Velocity3D | 5 | 0.0010 | 0.0010–0.0010 | 0.0010 | 0.020 | 600 | 0.0 |
| events-movers-n300000-m0-static-wauto | PropagateTransform | 5 | 0.0306 | 0.0240–0.0360 | 0.0351 | 0.455 | 600 | 9536.9 |
| events-movers-n300000-m0-static-wauto | BuildColliderIndex | 5 | 0.1408 | 0.1270–0.1540 | 0.1506 | 23.224 | 600 | 9406.9 |
| events-movers-n300000-m0-static-wauto | CollisionNotePlatform | 5 | 0.0024 | 0.0020–0.0030 | 0.0029 | 0.014 | 600 | 0.0 |
| events-movers-n300000-m0-static-wauto | DispatchLuaOverlap | 5 | 0.0010 | 0.0010–0.0010 | 0.0010 | 0.023 | 600 | 1.0 |

| Cell | SCALE_STRESS line |
|---|---|
| events-movers-n100000-m10000-static-w0 | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=46006fa683dc4674 CollisionNotePlatform.rows=22000 CollisionNotePlatform.pairs=99990000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-movers-n100000-m10000-static-wauto | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=46006fa683dc4674 CollisionNotePlatform.rows=22000 CollisionNotePlatform.pairs=99990000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-movers-n300000-m10000-static-w0 | `SCALE_STRESS colliders=300000 movers=10000 touching=0 resting=0 hash=e01f618c1473a125 CollisionNotePlatform.rows=20000 CollisionNotePlatform.pairs=99990000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-movers-n300000-m10000-static-wauto | `SCALE_STRESS colliders=300000 movers=10000 touching=0 resting=0 hash=e01f618c1473a125 CollisionNotePlatform.rows=20000 CollisionNotePlatform.pairs=99990000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-movers-n100000-m0-static-w0 | `SCALE_STRESS colliders=100000 movers=0 touching=0 resting=0 hash=cbf29ce484222325 CollisionNotePlatform.rows=0 CollisionNotePlatform.pairs=0 BuildColliderIndex.rows=0 BuildColliderIndex.pairs=0` |
| events-movers-n100000-m0-static-wauto | `SCALE_STRESS colliders=100000 movers=0 touching=0 resting=0 hash=cbf29ce484222325 CollisionNotePlatform.rows=0 CollisionNotePlatform.pairs=0 BuildColliderIndex.rows=0 BuildColliderIndex.pairs=0` |
| events-movers-n300000-m0-static-w0 | `SCALE_STRESS colliders=300000 movers=0 touching=0 resting=0 hash=cbf29ce484222325 CollisionNotePlatform.rows=0 CollisionNotePlatform.pairs=0 BuildColliderIndex.rows=0 BuildColliderIndex.pairs=0` |
| events-movers-n300000-m0-static-wauto | `SCALE_STRESS colliders=300000 movers=0 touching=0 resting=0 hash=cbf29ce484222325 CollisionNotePlatform.rows=0 CollisionNotePlatform.pairs=0 BuildColliderIndex.rows=0 BuildColliderIndex.pairs=0` |

| Reading | Cell | Value |
|---|---|---|
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n100000-m10000-static | 0.78 |
| SCALE_STRESS line, w0 against wauto | events-movers-n100000-m10000-static | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n300000-m10000-static | 0.79 |
| SCALE_STRESS line, w0 against wauto | events-movers-n300000-m10000-static | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n100000-m0-static | 1.00 |
| SCALE_STRESS line, w0 against wauto | events-movers-n100000-m0-static | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n300000-m0-static | 1.00 |
| SCALE_STRESS line, w0 against wauto | events-movers-n300000-m0-static | identical |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m10000-static-w0 | 1.68 ns a row |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n100000-m10000-static-w0 | 8.293 ms, 12 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m10000-static-wauto | 2.16 ns a row |
| Velocity3D Entities / Calls against the movers (10000) | events-movers-n100000-m10000-static | 10000.0 |
| PropagateTransform Entities / Calls | events-movers-n100000-m10000-static | 11029.1 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n100000-m10000-static | 179.3282 ms, over |
| Keep rule 1 on master | events-movers-n100000-m10000-static | fails: rows=22000 > 12000, pairs=99990000 > 640000 |
| Keep rule 1, BuildColliderIndex | events-movers-n100000-m10000-static | passes (rows=10000, pairs=0) |
| BuildColliderIndex upper bound against the 1.0 ms soft target | events-movers-n100000-m10000-static | 0.7396 ms, under |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n100000-m10000-static-wauto | 8.153 ms, 12 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n300000-m10000-static-w0 | 1.66 ns a row |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n300000-m10000-static-w0 | 24.550 ms, 37 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n300000-m10000-static-wauto | 2.10 ns a row |
| Velocity3D Entities / Calls against the movers (10000) | events-movers-n300000-m10000-static | 10000.0 |
| PropagateTransform Entities / Calls | events-movers-n300000-m10000-static | 18928.4 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n300000-m10000-static | 179.0713 ms, over |
| Keep rule 1 on master | events-movers-n300000-m10000-static | fails: rows=20000 > 10000, pairs=99990000 > 640000 |
| Keep rule 1, BuildColliderIndex | events-movers-n300000-m10000-static | passes (rows=10000, pairs=0) |
| BuildColliderIndex upper bound against the 1.0 ms soft target | events-movers-n300000-m10000-static | 0.8112 ms, under |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n300000-m10000-static-wauto | 24.541 ms, 37 |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n100000-m0-static-w0 | 7.858 ms, 14 |
| Velocity3D Entities / Calls against the movers (0) | events-movers-n100000-m0-static | 0.0 |
| PropagateTransform Entities / Calls | events-movers-n100000-m0-static | 1231.7 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n100000-m0-static | 0.0029 ms, under |
| Keep rule 1 on master | events-movers-n100000-m0-static | passes |
| Keep rule 1, BuildColliderIndex | events-movers-n100000-m0-static | passes (rows=0, pairs=0) |
| BuildColliderIndex upper bound against the 1.0 ms soft target | events-movers-n100000-m0-static | 0.0521 ms, under |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n100000-m0-static-wauto | 7.845 ms, 14 |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n300000-m0-static-w0 | 22.143 ms, 38 |
| Velocity3D Entities / Calls against the movers (0) | events-movers-n300000-m0-static | 0.0 |
| PropagateTransform Entities / Calls | events-movers-n300000-m0-static | 9536.9 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n300000-m0-static | 0.0029 ms, under |
| Keep rule 1 on master | events-movers-n300000-m0-static | passes |
| Keep rule 1, BuildColliderIndex | events-movers-n300000-m0-static | passes (rows=0, pairs=0) |
| BuildColliderIndex upper bound against the 1.0 ms soft target | events-movers-n300000-m0-static | 0.1506 ms, under |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n300000-m0-static-wauto | 23.224 ms, 38 |
| Largest events-movers cell under 1.0 ms | events-movers-n100000-m0-static | 0 awake movers |
| Keep rule 3, BuildColliderIndex upper bound against events-movers-n100000-m10000-static | events-movers-n300000-m10000-static | 0.8112 / 0.7396 ms = 1.10, passes |
| SCALE_STRESS line against the baseline | events-movers-n100000-m10000-static-w0 | identical apart from the build's counters |
| SCALE_STRESS line against the baseline | events-movers-n100000-m10000-static-wauto | identical apart from the build's counters |
| SCALE_STRESS line against the baseline | events-movers-n300000-m10000-static-w0 | identical apart from the build's counters |
| SCALE_STRESS line against the baseline | events-movers-n300000-m10000-static-wauto | identical apart from the build's counters |
