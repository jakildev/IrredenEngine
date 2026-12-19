- Host: `darwin-arm64-m4-max-m4-max`
- Build type: Release
- Commit: `b9a357ecc`
- Profile frames: 600; a cell counts at 300 calls of its system

| Cell | System | Runs | Mean Avg(ms) | Run min–max | One-sided 95% upper bound | Worst dispatch ms | Calls | Entities / Calls |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| events-movers-n100000-m10000-static-w0 | Velocity3D | 5 | 0.0340 | 0.0150–0.0430 | 0.0449 | 0.068 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-w0 | PropagateTransform | 5 | 0.0278 | 0.0210–0.0310 | 0.0319 | 0.142 | 600 | 10904.1 |
| events-movers-n100000-m10000-static-w0 | BuildColliderIndex | 5 | 0.8576 | 0.7250–0.9050 | 0.9289 | 9.039 | 600 | 10899.1 |
| events-movers-n100000-m10000-static-w0 | CollisionNotePlatform | 5 | 2.8496 | 2.4640–2.9620 | 3.0565 | 23.449 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-w0 | DispatchLuaOverlap | 5 | 0.2390 | 0.2020–0.2510 | 0.2589 | 0.521 | 600 | 1.0 |
| events-movers-n100000-m10000-static-wauto | Velocity3D | 5 | 0.0284 | 0.0220–0.0330 | 0.0329 | 0.108 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-wauto | PropagateTransform | 5 | 0.0508 | 0.0440–0.0550 | 0.0549 | 0.128 | 600 | 10904.1 |
| events-movers-n100000-m10000-static-wauto | BuildColliderIndex | 5 | 1.0536 | 0.9520–1.1220 | 1.1188 | 9.083 | 600 | 10899.1 |
| events-movers-n100000-m10000-static-wauto | CollisionNotePlatform | 5 | 1.1970 | 1.1350–1.2450 | 1.2416 | 3.592 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-wauto | DispatchLuaOverlap | 5 | 0.2818 | 0.2330–0.3080 | 0.3127 | 0.730 | 600 | 1.0 |
| events-movers-n300000-m10000-static-w0 | Velocity3D | 5 | 0.0300 | 0.0150–0.0390 | 0.0400 | 0.069 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-w0 | PropagateTransform | 5 | 0.0338 | 0.0300–0.0350 | 0.0359 | 0.607 | 600 | 18803.4 |
| events-movers-n300000-m10000-static-w0 | BuildColliderIndex | 5 | 0.9390 | 0.8070–0.9980 | 1.0113 | 28.851 | 600 | 18798.4 |
| events-movers-n300000-m10000-static-w0 | CollisionNotePlatform | 5 | 3.3332 | 3.0640–3.4060 | 3.4768 | 32.541 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-w0 | DispatchLuaOverlap | 5 | 0.0990 | 0.0870–0.1030 | 0.1055 | 0.393 | 600 | 1.0 |
| events-movers-n300000-m10000-static-wauto | Velocity3D | 5 | 0.0312 | 0.0290–0.0330 | 0.0328 | 0.095 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-wauto | PropagateTransform | 5 | 0.0588 | 0.0550–0.0630 | 0.0620 | 0.351 | 600 | 18803.4 |
| events-movers-n300000-m10000-static-wauto | BuildColliderIndex | 5 | 1.1462 | 1.0700–1.1920 | 1.1907 | 29.778 | 600 | 18798.4 |
| events-movers-n300000-m10000-static-wauto | CollisionNotePlatform | 5 | 1.3428 | 1.2590–1.3910 | 1.3903 | 4.988 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-wauto | DispatchLuaOverlap | 5 | 0.1282 | 0.1170–0.1320 | 0.1342 | 0.475 | 600 | 1.0 |
| events-all-n1000-m1000-dynamic-w0 | Velocity3D | 5 | 0.0070 | 0.0050–0.0090 | 0.0088 | 0.041 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-w0 | PropagateTransform | 5 | 0.0254 | 0.0190–0.0320 | 0.0308 | 0.072 | 600 | 1005.0 |
| events-all-n1000-m1000-dynamic-w0 | BuildColliderIndex | 5 | 0.2276 | 0.1450–0.3150 | 0.3021 | 0.737 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-w0 | CollisionNotePlatform | 5 | 0.7562 | 0.5290–1.0130 | 0.9646 | 2.034 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-w0 | DispatchLuaOverlap | 5 | 0.0372 | 0.0250–0.0490 | 0.0462 | 0.156 | 600 | 1.0 |
| events-all-n1000-m1000-dynamic-wauto | Velocity3D | 5 | 0.0274 | 0.0250–0.0290 | 0.0288 | 0.088 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-wauto | PropagateTransform | 5 | 0.0322 | 0.0260–0.0360 | 0.0358 | 0.100 | 600 | 1005.0 |
| events-all-n1000-m1000-dynamic-wauto | BuildColliderIndex | 5 | 0.3152 | 0.2320–0.3620 | 0.3624 | 0.823 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-wauto | CollisionNotePlatform | 5 | 0.4086 | 0.3160–0.4650 | 0.4625 | 2.102 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-wauto | DispatchLuaOverlap | 5 | 0.0508 | 0.0430–0.0550 | 0.0553 | 0.159 | 600 | 1.0 |
| events-all-n100000-m10000-static-w0 | Velocity3D | 5 | 0.0346 | 0.0280–0.0400 | 0.0395 | 0.103 | 600 | 10000.0 |
| events-all-n100000-m10000-static-w0 | PropagateTransform | 5 | 0.0264 | 0.0240–0.0280 | 0.0281 | 0.141 | 600 | 10904.1 |
| events-all-n100000-m10000-static-w0 | BuildColliderIndex | 5 | 0.8160 | 0.7870–0.8310 | 0.8337 | 8.912 | 600 | 10899.1 |
| events-all-n100000-m10000-static-w0 | CollisionNotePlatform | 5 | 3.3268 | 3.2290–3.4040 | 3.3881 | 26.104 | 600 | 10000.0 |
| events-all-n100000-m10000-static-w0 | DispatchLuaOverlap | 5 | 0.4936 | 0.4850–0.5030 | 0.5011 | 1.166 | 600 | 1.0 |
| events-all-n100000-m10000-static-wauto | Velocity3D | 5 | 0.0314 | 0.0280–0.0370 | 0.0349 | 0.096 | 600 | 10000.0 |
| events-all-n100000-m10000-static-wauto | PropagateTransform | 5 | 0.0466 | 0.0440–0.0500 | 0.0488 | 0.146 | 600 | 10904.1 |
| events-all-n100000-m10000-static-wauto | BuildColliderIndex | 5 | 0.9070 | 0.8690–0.9670 | 0.9436 | 8.914 | 600 | 10899.1 |
| events-all-n100000-m10000-static-wauto | CollisionNotePlatform | 5 | 1.8450 | 1.7990–1.9300 | 1.8953 | 5.099 | 600 | 10000.0 |
| events-all-n100000-m10000-static-wauto | DispatchLuaOverlap | 5 | 0.5430 | 0.5200–0.5750 | 0.5634 | 1.279 | 600 | 1.0 |

| Cell | SCALE_STRESS line |
|---|---|
| events-movers-n100000-m10000-static-w0 | `SCALE_STRESS colliders=100000 movers=10000 touching=10000 resting=0 hash=7360428b23f2ff9f CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=12000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-movers-n100000-m10000-static-wauto | `SCALE_STRESS colliders=100000 movers=10000 touching=10000 resting=0 hash=7360428b23f2ff9f CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=12000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-movers-n300000-m10000-static-w0 | `SCALE_STRESS colliders=300000 movers=10000 touching=10000 resting=0 hash=b38a5b077d0dbbc5 CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=11000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-movers-n300000-m10000-static-wauto | `SCALE_STRESS colliders=300000 movers=10000 touching=10000 resting=0 hash=b38a5b077d0dbbc5 CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=11000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-all-n1000-m1000-dynamic-w0 | `SCALE_STRESS colliders=1000 movers=1000 touching=1000 resting=0 hash=7faa56a8b8e9d859 CollisionNotePlatform.rows=1000 CollisionNotePlatform.pairs=596 BuildColliderIndex.rows=1000 BuildColliderIndex.pairs=0` |
| events-all-n1000-m1000-dynamic-wauto | `SCALE_STRESS colliders=1000 movers=1000 touching=1000 resting=0 hash=7faa56a8b8e9d859 CollisionNotePlatform.rows=1000 CollisionNotePlatform.pairs=596 BuildColliderIndex.rows=1000 BuildColliderIndex.pairs=0` |
| events-all-n100000-m10000-static-w0 | `SCALE_STRESS colliders=100000 movers=10000 touching=20000 resting=0 hash=ffb3a705779e3c67 CollisionNotePlatform.rows=20000 CollisionNotePlatform.pairs=12000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |
| events-all-n100000-m10000-static-wauto | `SCALE_STRESS colliders=100000 movers=10000 touching=20000 resting=0 hash=ffb3a705779e3c67 CollisionNotePlatform.rows=20000 CollisionNotePlatform.pairs=12000 BuildColliderIndex.rows=10000 BuildColliderIndex.pairs=0` |

| Reading | Cell | Value |
|---|---|---|
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n100000-m10000-static | 1.20 |
| SCALE_STRESS line, w0 against wauto | events-movers-n100000-m10000-static | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n300000-m10000-static | 0.96 |
| SCALE_STRESS line, w0 against wauto | events-movers-n300000-m10000-static | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-all-n1000-m1000-dynamic | 0.26 |
| SCALE_STRESS line, w0 against wauto | events-all-n1000-m1000-dynamic | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-all-n100000-m10000-static | 1.10 |
| SCALE_STRESS line, w0 against wauto | events-all-n100000-m10000-static | identical |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m10000-static-w0 | 3.40 ns a row |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n100000-m10000-static-w0 | 9.039 ms, 12 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m10000-static-wauto | 2.84 ns a row |
| Velocity3D Entities / Calls against the movers (10000) | events-movers-n100000-m10000-static | 10000.0 |
| PropagateTransform Entities / Calls | events-movers-n100000-m10000-static | 10904.1 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n100000-m10000-static | 1.2416 ms, over |
| Keep rule 1, CollisionNotePlatform | events-movers-n100000-m10000-static | passes |
| Keep rule 1, BuildColliderIndex | events-movers-n100000-m10000-static | passes (rows=10000, pairs=0) |
| BuildColliderIndex upper bound against the 1.0 ms soft target | events-movers-n100000-m10000-static | 1.1188 ms, over |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n100000-m10000-static-wauto | 9.083 ms, 12 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n300000-m10000-static-w0 | 3.00 ns a row |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n300000-m10000-static-w0 | 28.851 ms, 37 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n300000-m10000-static-wauto | 3.12 ns a row |
| Velocity3D Entities / Calls against the movers (10000) | events-movers-n300000-m10000-static | 10000.0 |
| PropagateTransform Entities / Calls | events-movers-n300000-m10000-static | 18803.4 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n300000-m10000-static | 1.3903 ms, over |
| Keep rule 1, CollisionNotePlatform | events-movers-n300000-m10000-static | passes |
| Keep rule 1, BuildColliderIndex | events-movers-n300000-m10000-static | passes (rows=10000, pairs=0) |
| BuildColliderIndex upper bound against the 1.0 ms soft target | events-movers-n300000-m10000-static | 1.1907 ms, over |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-movers-n300000-m10000-static-wauto | 29.778 ms, 37 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-all-n1000-m1000-dynamic-w0 | 7.00 ns a row |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-all-n1000-m1000-dynamic-wauto | 27.40 ns a row |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-all-n1000-m1000-dynamic | 0.4625 ms, under |
| Keep rule 1, CollisionNotePlatform | events-all-n1000-m1000-dynamic | passes |
| Keep rule 1, BuildColliderIndex | events-all-n1000-m1000-dynamic | passes (rows=1000, pairs=0) |
| BuildColliderIndex upper bound against the 1.0 ms soft target | events-all-n1000-m1000-dynamic | 0.3624 ms, under |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-all-n100000-m10000-static-w0 | 3.46 ns a row |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-all-n100000-m10000-static-w0 | 8.912 ms, 12 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-all-n100000-m10000-static-wauto | 3.14 ns a row |
| Velocity3D Entities / Calls against the movers (10000) | events-all-n100000-m10000-static | 10000.0 |
| PropagateTransform Entities / Calls | events-all-n100000-m10000-static | 10904.1 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-all-n100000-m10000-static | 1.8953 ms, over |
| Keep rule 1, CollisionNotePlatform | events-all-n100000-m10000-static | passes |
| Keep rule 1, BuildColliderIndex | events-all-n100000-m10000-static | passes (rows=10000, pairs=0) |
| BuildColliderIndex upper bound against the 1.0 ms soft target | events-all-n100000-m10000-static | 0.9436 ms, under |
| Burst: BuildColliderIndex worst dispatch, updates until no row settles | events-all-n100000-m10000-static-wauto | 8.914 ms, 12 |
| Largest events-all cell under 1.0 ms | events-all-n1000-m1000-dynamic | 1000 awake movers |
| Keep rule 3, BuildColliderIndex upper bound against events-movers-n100000-m10000-static | events-movers-n300000-m10000-static | 1.1907 / 1.1188 ms = 1.06, passes |
| Keep rule 3, CollisionNotePlatform upper bound against events-movers-n100000-m10000-static | events-movers-n300000-m10000-static | 1.3903 / 1.2416 ms = 1.12, passes |
| Keep rule 3, DispatchLuaOverlap upper bound against events-movers-n100000-m10000-static | events-movers-n300000-m10000-static | 0.1342 / 0.3127 ms = 0.43, passes |
