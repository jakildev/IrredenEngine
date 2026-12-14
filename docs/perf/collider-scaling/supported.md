- Host: `darwin-arm64-m4-max-m4-max`
- Build type: Release
- Commit: `60f571d17 (dirty)`
- Profile frames: 600; a cell counts at 300 calls of its system

| Cell | System | Runs | Mean Avg(ms) | Run min–max | One-sided 95% upper bound | Worst dispatch ms | Calls | Entities / Calls |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| response-n100000-m0-static-w0 | Velocity3D | 5 | 0.0010 | 0.0010–0.0010 | 0.0010 | 0.009 | 600 | 0.0 |
| response-n100000-m0-static-w0 | PropagateTransform | 5 | 0.0244 | 0.0200–0.0260 | 0.0268 | 0.214 | 600 | 1231.7 |
| response-n100000-m0-static-w0 | CollisionResponse | 5 | 1.1178 | 0.7470–1.2330 | 1.3169 | 3.206 | 600 | 0.0 |
| response-n100000-m0-static-wauto | Velocity3D | 5 | 0.0010 | 0.0010–0.0010 | 0.0010 | 0.015 | 600 | 0.0 |
| response-n100000-m0-static-wauto | PropagateTransform | 5 | 0.0240 | 0.0220–0.0260 | 0.0253 | 0.195 | 600 | 1231.7 |
| response-n100000-m0-static-wauto | CollisionResponse | 5 | 1.1490 | 1.0300–1.2660 | 1.2328 | 2.862 | 600 | 0.0 |
| response-n100000-m1000-static-w0 | Velocity3D | 5 | 0.0030 | 0.0030–0.0030 | 0.0030 | 0.012 | 600 | 1000.0 |
| response-n100000-m1000-static-w0 | PropagateTransform | 5 | 0.0134 | 0.0130–0.0140 | 0.0139 | 0.263 | 600 | 2210.0 |
| response-n100000-m1000-static-w0 | CollisionResponse | 5 | 55.2224 | 54.8640–55.7730 | 55.5877 | 76.561 | 600 | 1000.0 |
| response-n100000-m1000-static-wauto | Velocity3D | 5 | 0.0162 | 0.0160–0.0170 | 0.0166 | 0.049 | 600 | 1000.0 |
| response-n100000-m1000-static-wauto | PropagateTransform | 5 | 0.0134 | 0.0130–0.0140 | 0.0139 | 0.246 | 600 | 2210.0 |
| response-n100000-m1000-static-wauto | CollisionResponse | 5 | 35.9312 | 35.7790–36.1190 | 36.0852 | 44.703 | 600 | 1000.0 |
| response-n10000-m100-static-w0 | Velocity3D | 5 | 0.0030 | 0.0030–0.0030 | 0.0030 | 0.014 | 600 | 100.0 |
| response-n10000-m100-static-w0 | PropagateTransform | 5 | 0.0206 | 0.0190–0.0210 | 0.0215 | 0.076 | 600 | 249.3 |
| response-n10000-m100-static-w0 | CollisionResponse | 5 | 1.6630 | 1.6030–1.7130 | 1.7044 | 4.471 | 600 | 100.0 |
| response-n10000-m100-static-wauto | Velocity3D | 5 | 0.0030 | 0.0030–0.0030 | 0.0030 | 0.042 | 600 | 100.0 |
| response-n10000-m100-static-wauto | PropagateTransform | 5 | 0.0202 | 0.0190–0.0210 | 0.0212 | 0.090 | 600 | 249.3 |
| response-n10000-m100-static-wauto | CollisionResponse | 5 | 1.6760 | 1.4670–1.8330 | 1.8173 | 4.503 | 600 | 100.0 |
| events-movers-n100000-m1000-static-w0 | Velocity3D | 5 | 0.0054 | 0.0050–0.0060 | 0.0059 | 0.018 | 600 | 1000.0 |
| events-movers-n100000-m1000-static-w0 | PropagateTransform | 5 | 0.0224 | 0.0180–0.0260 | 0.0251 | 0.235 | 600 | 2210.0 |
| events-movers-n100000-m1000-static-w0 | CollisionNotePlatform | 5 | 2.6202 | 2.3130–2.8330 | 2.8198 | 3.514 | 600 | 1000.0 |
| events-movers-n100000-m1000-static-w0 | DispatchLuaOverlap | 5 | 0.0000 | 0.0000–0.0000 | 0.0000 | 0.007 | 600 | 1.0 |
| events-movers-n100000-m1000-static-wauto | Velocity3D | 5 | 0.0288 | 0.0250–0.0310 | 0.0311 | 0.066 | 600 | 1000.0 |
| events-movers-n100000-m1000-static-wauto | PropagateTransform | 5 | 0.0186 | 0.0150–0.0210 | 0.0207 | 0.120 | 600 | 2210.0 |
| events-movers-n100000-m1000-static-wauto | CollisionNotePlatform | 5 | 2.6806 | 2.3880–2.8700 | 2.8613 | 3.773 | 600 | 1000.0 |
| events-movers-n100000-m1000-static-wauto | DispatchLuaOverlap | 5 | 0.0000 | 0.0000–0.0000 | 0.0000 | 0.002 | 600 | 1.0 |
| events-movers-n10000-m100-static-w0 | Velocity3D | 5 | 0.0038 | 0.0030–0.0040 | 0.0042 | 0.021 | 600 | 100.0 |
| events-movers-n10000-m100-static-w0 | PropagateTransform | 5 | 0.0290 | 0.0260–0.0320 | 0.0310 | 0.080 | 600 | 249.3 |
| events-movers-n10000-m100-static-w0 | CollisionNotePlatform | 5 | 0.0964 | 0.0770–0.1120 | 0.1083 | 0.238 | 600 | 100.0 |
| events-movers-n10000-m100-static-w0 | DispatchLuaOverlap | 5 | 0.0010 | 0.0010–0.0010 | 0.0010 | 0.005 | 600 | 1.0 |
| events-movers-n10000-m100-static-wauto | Velocity3D | 5 | 0.0038 | 0.0030–0.0040 | 0.0042 | 0.030 | 600 | 100.0 |
| events-movers-n10000-m100-static-wauto | PropagateTransform | 5 | 0.0288 | 0.0250–0.0310 | 0.0312 | 0.082 | 600 | 249.3 |
| events-movers-n10000-m100-static-wauto | CollisionNotePlatform | 5 | 0.0962 | 0.0680–0.1080 | 0.1119 | 0.251 | 600 | 100.0 |
| events-movers-n10000-m100-static-wauto | DispatchLuaOverlap | 5 | 0.0010 | 0.0010–0.0010 | 0.0010 | 0.006 | 600 | 1.0 |

| Cell | SCALE_STRESS line |
|---|---|
| response-n100000-m0-static-w0 | `SCALE_STRESS colliders=100000 movers=0 touching=0 resting=0 hash=cbf29ce484222325 CollisionResponse.rows=100000 CollisionResponse.pairs=0` |
| response-n100000-m0-static-wauto | `SCALE_STRESS colliders=100000 movers=0 touching=0 resting=0 hash=cbf29ce484222325 CollisionResponse.rows=100000 CollisionResponse.pairs=0` |
| response-n100000-m1000-static-w0 | `SCALE_STRESS colliders=100000 movers=1000 touching=0 resting=0 hash=8dbb88ee2340c9a3 CollisionResponse.rows=100000 CollisionResponse.pairs=99000000` |
| response-n100000-m1000-static-wauto | `SCALE_STRESS colliders=100000 movers=1000 touching=0 resting=0 hash=8dbb88ee2340c9a3 CollisionResponse.rows=100000 CollisionResponse.pairs=99000000` |
| response-n10000-m100-static-w0 | `SCALE_STRESS colliders=10000 movers=100 touching=0 resting=0 hash=fbf1b960a5cd69d4 CollisionResponse.rows=10000 CollisionResponse.pairs=990000` |
| response-n10000-m100-static-wauto | `SCALE_STRESS colliders=10000 movers=100 touching=0 resting=0 hash=fbf1b960a5cd69d4 CollisionResponse.rows=10000 CollisionResponse.pairs=990000` |
| events-movers-n100000-m1000-static-w0 | `SCALE_STRESS colliders=100000 movers=1000 touching=0 resting=0 hash=8fed60f1e1889625 CollisionNotePlatform.rows=1000 CollisionNotePlatform.pairs=999000` |
| events-movers-n100000-m1000-static-wauto | `SCALE_STRESS colliders=100000 movers=1000 touching=0 resting=0 hash=8fed60f1e1889625 CollisionNotePlatform.rows=1000 CollisionNotePlatform.pairs=999000` |
| events-movers-n10000-m100-static-w0 | `SCALE_STRESS colliders=10000 movers=100 touching=0 resting=0 hash=89290f58593c8ea5 CollisionNotePlatform.rows=100 CollisionNotePlatform.pairs=9900` |
| events-movers-n10000-m100-static-wauto | `SCALE_STRESS colliders=10000 movers=100 touching=0 resting=0 hash=89290f58593c8ea5 CollisionNotePlatform.rows=100 CollisionNotePlatform.pairs=9900` |

| Reading | Cell | Value |
|---|---|---|
| Speedup S, CollisionResponse Avg(ms) w0 / wauto | response-n100000-m0-static | 0.97 |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | response-n100000-m0-static | 1.00 |
| SCALE_STRESS line, w0 against wauto | response-n100000-m0-static | identical |
| Speedup S, CollisionResponse Avg(ms) w0 / wauto | response-n100000-m1000-static | 1.54 |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | response-n100000-m1000-static | 0.19 |
| SCALE_STRESS line, w0 against wauto | response-n100000-m1000-static | identical |
| Speedup S, CollisionResponse Avg(ms) w0 / wauto | response-n10000-m100-static | 0.99 |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | response-n10000-m100-static | 1.00 |
| SCALE_STRESS line, w0 against wauto | response-n10000-m100-static | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n100000-m1000-static | 0.19 |
| SCALE_STRESS line, w0 against wauto | events-movers-n100000-m1000-static | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n10000-m100-static | 1.00 |
| SCALE_STRESS line, w0 against wauto | events-movers-n10000-m100-static | identical |
| Velocity3D Entities / Calls against the movers (0) | response-n100000-m0-static | 0.0 |
| PropagateTransform Entities / Calls | response-n100000-m0-static | 1231.7 |
| CollisionResponse upper bound against the 1.0 ms soft target | response-n100000-m0-static | 1.2328 ms, over |
| Keep rule 1 on master | response-n100000-m0-static | fails: rows=100000 > 0 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | response-n100000-m1000-static-w0 | 3.00 ns a row |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | response-n100000-m1000-static-wauto | 16.20 ns a row |
| Velocity3D Entities / Calls against the movers (1000) | response-n100000-m1000-static | 1000.0 |
| PropagateTransform Entities / Calls | response-n100000-m1000-static | 2210.0 |
| CollisionResponse upper bound against the 1.0 ms soft target | response-n100000-m1000-static | 36.0852 ms, over |
| Keep rule 1 on master | response-n100000-m1000-static | fails: rows=100000 > 1000, pairs=99000000 > 64000 |
| Velocity3D Entities / Calls against the movers (100) | response-n10000-m100-static | 100.0 |
| PropagateTransform Entities / Calls | response-n10000-m100-static | 249.3 |
| CollisionResponse upper bound against the 1.0 ms soft target | response-n10000-m100-static | 1.8173 ms, over |
| Keep rule 1 on master | response-n10000-m100-static | fails: rows=10000 > 100, pairs=990000 > 6400 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m1000-static-w0 | 5.40 ns a row |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m1000-static-wauto | 28.80 ns a row |
| Velocity3D Entities / Calls against the movers (1000) | events-movers-n100000-m1000-static | 1000.0 |
| PropagateTransform Entities / Calls | events-movers-n100000-m1000-static | 2210.0 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n100000-m1000-static | 2.8613 ms, over |
| Keep rule 1 on master | events-movers-n100000-m1000-static | fails: pairs=999000 > 64000 |
| Velocity3D Entities / Calls against the movers (100) | events-movers-n10000-m100-static | 100.0 |
| PropagateTransform Entities / Calls | events-movers-n10000-m100-static | 249.3 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n10000-m100-static | 0.1119 ms, under |
| Keep rule 1 on master | events-movers-n10000-m100-static | fails: pairs=9900 > 6400 |
| Largest events-movers cell under 1.0 ms | events-movers-n10000-m100-static | 100 awake movers |
