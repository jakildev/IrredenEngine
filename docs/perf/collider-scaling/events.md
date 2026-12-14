- Host: `darwin-arm64-m4-max-m4-max`
- Build type: Release
- Commit: `5b0bb4af2`
- Profile frames: 600; a cell counts at 300 calls of its system

| Cell | System | Runs | Mean Avg(ms) | Run min–max | One-sided 95% upper bound | Worst dispatch ms | Calls | Entities / Calls |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| events-all-n1000-m1000-dynamic-w0 | Velocity3D | 5 | 0.0054 | 0.0050–0.0060 | 0.0059 | 0.028 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-w0 | PropagateTransform | 5 | 0.0202 | 0.0180–0.0220 | 0.0219 | 0.048 | 600 | 1130.0 |
| events-all-n1000-m1000-dynamic-w0 | CollisionNotePlatform | 5 | 2.5686 | 2.1550–2.9770 | 2.9224 | 3.538 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-w0 | DispatchLuaOverlap | 5 | 0.0184 | 0.0160–0.0200 | 0.0201 | 0.054 | 600 | 1.0 |
| events-all-n1000-m1000-dynamic-wauto | Velocity3D | 5 | 0.0270 | 0.0250–0.0290 | 0.0285 | 0.265 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-wauto | PropagateTransform | 5 | 0.0174 | 0.0170–0.0180 | 0.0179 | 0.048 | 600 | 1130.0 |
| events-all-n1000-m1000-dynamic-wauto | CollisionNotePlatform | 5 | 2.4584 | 2.1040–2.8780 | 2.7628 | 3.222 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-wauto | DispatchLuaOverlap | 5 | 0.0182 | 0.0170–0.0200 | 0.0194 | 0.054 | 600 | 1.0 |
| events-movers-n100000-m10000-static-w0 | Velocity3D | 5 | 0.0162 | 0.0160–0.0170 | 0.0166 | 0.056 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-w0 | PropagateTransform | 5 | 0.0250 | 0.0240–0.0260 | 0.0257 | 0.137 | 600 | 11029.1 |
| events-movers-n100000-m10000-static-w0 | CollisionNotePlatform | 5 | 179.1528 | 178.5430–180.1900 | 179.7616 | 186.755 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-w0 | DispatchLuaOverlap | 5 | 0.0138 | 0.0130–0.0150 | 0.0146 | 0.047 | 600 | 1.0 |
| events-movers-n100000-m10000-static-wauto | Velocity3D | 5 | 0.0208 | 0.0200–0.0220 | 0.0218 | 0.109 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-wauto | PropagateTransform | 5 | 0.0360 | 0.0340–0.0390 | 0.0378 | 0.444 | 600 | 11029.1 |
| events-movers-n100000-m10000-static-wauto | CollisionNotePlatform | 5 | 178.8652 | 178.6350–179.0820 | 179.0444 | 187.482 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-wauto | DispatchLuaOverlap | 5 | 0.0134 | 0.0130–0.0140 | 0.0139 | 0.027 | 600 | 1.0 |
| events-movers-n300000-m10000-static-w0 | Velocity3D | 5 | 0.0166 | 0.0160–0.0170 | 0.0171 | 0.040 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-w0 | PropagateTransform | 5 | 0.0354 | 0.0340–0.0370 | 0.0365 | 1.127 | 600 | 18928.4 |
| events-movers-n300000-m10000-static-w0 | CollisionNotePlatform | 5 | 178.8606 | 178.4560–179.8930 | 179.4177 | 185.047 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-w0 | DispatchLuaOverlap | 5 | 0.0014 | 0.0010–0.0020 | 0.0019 | 0.011 | 600 | 1.0 |
| events-movers-n300000-m10000-static-wauto | Velocity3D | 5 | 0.0202 | 0.0200–0.0210 | 0.0206 | 0.068 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-wauto | PropagateTransform | 5 | 0.0402 | 0.0380–0.0420 | 0.0418 | 0.440 | 600 | 18928.4 |
| events-movers-n300000-m10000-static-wauto | CollisionNotePlatform | 5 | 178.5032 | 178.2900–178.8300 | 178.7141 | 191.950 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-wauto | DispatchLuaOverlap | 5 | 0.0012 | 0.0010–0.0020 | 0.0016 | 0.006 | 600 | 1.0 |
| events-movers-n100000-m1000-static-w0 | Velocity3D | 5 | 0.0050 | 0.0030–0.0060 | 0.0062 | 0.023 | 600 | 1000.0 |
| events-movers-n100000-m1000-static-w0 | PropagateTransform | 5 | 0.0198 | 0.0130–0.0240 | 0.0243 | 0.378 | 600 | 2210.0 |
| events-movers-n100000-m1000-static-w0 | CollisionNotePlatform | 5 | 2.5958 | 2.2690–2.9200 | 2.8963 | 6.113 | 600 | 1000.0 |
| events-movers-n100000-m1000-static-w0 | DispatchLuaOverlap | 5 | 0.0004 | 0.0000–0.0010 | 0.0009 | 0.003 | 600 | 1.0 |
| events-movers-n100000-m1000-static-wauto | Velocity3D | 5 | 0.0250 | 0.0150–0.0280 | 0.0304 | 0.076 | 600 | 1000.0 |
| events-movers-n100000-m1000-static-wauto | PropagateTransform | 5 | 0.0174 | 0.0140–0.0190 | 0.0194 | 0.129 | 600 | 2210.0 |
| events-movers-n100000-m1000-static-wauto | CollisionNotePlatform | 5 | 2.6720 | 2.2590–2.8550 | 2.8990 | 6.109 | 600 | 1000.0 |
| events-movers-n100000-m1000-static-wauto | DispatchLuaOverlap | 5 | 0.0000 | 0.0000–0.0000 | 0.0000 | 0.009 | 600 | 1.0 |
| events-movers-n10000-m100-static-w0 | Velocity3D | 5 | 0.0046 | 0.0040–0.0050 | 0.0051 | 0.023 | 600 | 100.0 |
| events-movers-n10000-m100-static-w0 | PropagateTransform | 5 | 0.0308 | 0.0270–0.0340 | 0.0333 | 0.299 | 600 | 249.3 |
| events-movers-n10000-m100-static-w0 | CollisionNotePlatform | 5 | 0.1008 | 0.0830–0.1170 | 0.1124 | 0.253 | 600 | 100.0 |
| events-movers-n10000-m100-static-w0 | DispatchLuaOverlap | 5 | 0.0010 | 0.0010–0.0010 | 0.0010 | 0.025 | 600 | 1.0 |
| events-movers-n10000-m100-static-wauto | Velocity3D | 5 | 0.0048 | 0.0040–0.0050 | 0.0052 | 0.056 | 600 | 100.0 |
| events-movers-n10000-m100-static-wauto | PropagateTransform | 5 | 0.0322 | 0.0280–0.0370 | 0.0353 | 0.110 | 600 | 249.3 |
| events-movers-n10000-m100-static-wauto | CollisionNotePlatform | 5 | 0.1002 | 0.0860–0.1160 | 0.1105 | 0.339 | 600 | 100.0 |
| events-movers-n10000-m100-static-wauto | DispatchLuaOverlap | 5 | 0.0010 | 0.0010–0.0010 | 0.0010 | 0.024 | 600 | 1.0 |

| Cell | SCALE_STRESS line |
|---|---|
| events-all-n1000-m1000-dynamic-w0 | `SCALE_STRESS colliders=1000 movers=1000 touching=1000 resting=0 hash=27c79b49d1986b09 CollisionNotePlatform.rows=3000 CollisionNotePlatform.pairs=999000` |
| events-all-n1000-m1000-dynamic-wauto | `SCALE_STRESS colliders=1000 movers=1000 touching=1000 resting=0 hash=27c79b49d1986b09 CollisionNotePlatform.rows=3000 CollisionNotePlatform.pairs=999000` |
| events-movers-n100000-m10000-static-w0 | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=46006fa683dc4674 CollisionNotePlatform.rows=22000 CollisionNotePlatform.pairs=99990000` |
| events-movers-n100000-m10000-static-wauto | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=46006fa683dc4674 CollisionNotePlatform.rows=22000 CollisionNotePlatform.pairs=99990000` |
| events-movers-n300000-m10000-static-w0 | `SCALE_STRESS colliders=300000 movers=10000 touching=0 resting=0 hash=e01f618c1473a125 CollisionNotePlatform.rows=20000 CollisionNotePlatform.pairs=99990000` |
| events-movers-n300000-m10000-static-wauto | `SCALE_STRESS colliders=300000 movers=10000 touching=0 resting=0 hash=e01f618c1473a125 CollisionNotePlatform.rows=20000 CollisionNotePlatform.pairs=99990000` |
| events-all-n100000-m10000-static-w0 | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=4febd4b00142a880 CollisionNotePlatform.rows=202000 CollisionNotePlatform.pairs=9999900000 over_cap ms=17104.5` |
| events-all-n100000-m10000-static-wauto | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=4febd4b00142a880 CollisionNotePlatform.rows=202000 CollisionNotePlatform.pairs=9999900000 over_cap ms=17118.0` |
| events-movers-n100000-m1000-static-w0 | `SCALE_STRESS colliders=100000 movers=1000 touching=0 resting=0 hash=8fed60f1e1889625 CollisionNotePlatform.rows=2000 CollisionNotePlatform.pairs=999000` |
| events-movers-n100000-m1000-static-wauto | `SCALE_STRESS colliders=100000 movers=1000 touching=0 resting=0 hash=8fed60f1e1889625 CollisionNotePlatform.rows=2000 CollisionNotePlatform.pairs=999000` |
| events-movers-n10000-m100-static-w0 | `SCALE_STRESS colliders=10000 movers=100 touching=0 resting=0 hash=89290f58593c8ea5 CollisionNotePlatform.rows=200 CollisionNotePlatform.pairs=9900` |
| events-movers-n10000-m100-static-wauto | `SCALE_STRESS colliders=10000 movers=100 touching=0 resting=0 hash=89290f58593c8ea5 CollisionNotePlatform.rows=200 CollisionNotePlatform.pairs=9900` |

| Reading | Cell | Value |
|---|---|---|
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-all-n1000-m1000-dynamic | 0.20 |
| SCALE_STRESS line, w0 against wauto | events-all-n1000-m1000-dynamic | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n100000-m10000-static | 0.78 |
| SCALE_STRESS line, w0 against wauto | events-movers-n100000-m10000-static | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n300000-m10000-static | 0.82 |
| SCALE_STRESS line, w0 against wauto | events-movers-n300000-m10000-static | identical |
| SCALE_STRESS line, w0 against wauto | events-all-n100000-m10000-static | identical at the first update |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n100000-m1000-static | 0.20 |
| SCALE_STRESS line, w0 against wauto | events-movers-n100000-m1000-static | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n10000-m100-static | 0.96 |
| SCALE_STRESS line, w0 against wauto | events-movers-n10000-m100-static | identical |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-all-n1000-m1000-dynamic-w0 | 5.40 ns a row |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-all-n1000-m1000-dynamic-wauto | 27.00 ns a row |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-all-n1000-m1000-dynamic | 2.7628 ms, over |
| Keep rule 1 on master | events-all-n1000-m1000-dynamic | fails: rows=3000 > 2000, pairs=999000 > 64000 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m10000-static-w0 | 1.62 ns a row |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m10000-static-wauto | 2.08 ns a row |
| Velocity3D Entities / Calls against the movers (10000) | events-movers-n100000-m10000-static | 10000.0 |
| PropagateTransform Entities / Calls | events-movers-n100000-m10000-static | 11029.1 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n100000-m10000-static | 179.0444 ms, over |
| Keep rule 1 on master | events-movers-n100000-m10000-static | fails: rows=22000 > 12000, pairs=99990000 > 640000 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n300000-m10000-static-w0 | 1.66 ns a row |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n300000-m10000-static-wauto | 2.02 ns a row |
| Velocity3D Entities / Calls against the movers (10000) | events-movers-n300000-m10000-static | 10000.0 |
| PropagateTransform Entities / Calls | events-movers-n300000-m10000-static | 18928.4 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n300000-m10000-static | 178.7141 ms, over |
| Keep rule 1 on master | events-movers-n300000-m10000-static | fails: rows=20000 > 10000, pairs=99990000 > 640000 |
| Keep rule 1 on master | events-all-n100000-m10000-static | fails: rows=202000 > 12000, pairs=9999900000 > 640000 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m1000-static-w0 | 5.00 ns a row |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m1000-static-wauto | 25.00 ns a row |
| Velocity3D Entities / Calls against the movers (1000) | events-movers-n100000-m1000-static | 1000.0 |
| PropagateTransform Entities / Calls | events-movers-n100000-m1000-static | 2210.0 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n100000-m1000-static | 2.8990 ms, over |
| Keep rule 1 on master | events-movers-n100000-m1000-static | fails: rows=2000 > 1000, pairs=999000 > 64000 |
| Velocity3D Entities / Calls against the movers (100) | events-movers-n10000-m100-static | 100.0 |
| PropagateTransform Entities / Calls | events-movers-n10000-m100-static | 249.3 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n10000-m100-static | 0.1105 ms, under |
| Keep rule 1 on master | events-movers-n10000-m100-static | fails: rows=200 > 100, pairs=9900 > 6400 |
| Largest events-movers cell under 1.0 ms | events-movers-n10000-m100-static | 100 awake movers |
