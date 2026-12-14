- Host: `darwin-arm64-m4-max-m4-max`
- Build type: Release
- Commit: `60f571d17 (dirty)`
- Profile frames: 600; a cell counts at 300 calls of its system

| Cell | System | Runs | Mean Avg(ms) | Run min–max | One-sided 95% upper bound | Worst dispatch ms | Calls | Entities / Calls |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| response-n10000-m1000-dynamic-w0 | Velocity3D | 5 | 0.0364 | 0.0340–0.0390 | 0.0386 | 0.086 | 600 | 10000.0 |
| response-n10000-m1000-dynamic-w0 | PropagateTransform | 5 | 0.0252 | 0.0210–0.0290 | 0.0286 | 0.056 | 600 | 10130.0 |
| response-n10000-m1000-dynamic-w0 | CollisionResponse | 5 | 5.1896 | 5.1500–5.2290 | 5.2185 | 6.003 | 600 | 1000.0 |
| response-n10000-m1000-dynamic-wauto | Velocity3D | 5 | 0.0444 | 0.0400–0.0470 | 0.0471 | 0.943 | 600 | 10000.0 |
| response-n10000-m1000-dynamic-wauto | PropagateTransform | 5 | 0.0416 | 0.0400–0.0440 | 0.0430 | 0.106 | 600 | 10130.0 |
| response-n10000-m1000-dynamic-wauto | CollisionResponse | 5 | 3.8666 | 3.7540–4.0040 | 3.9548 | 8.406 | 600 | 1000.0 |
| response-n100000-m10000-static-wauto | Velocity3D | 5 | 0.0184 | 0.0180–0.0190 | 0.0189 | 0.074 | 600 | 10000.0 |
| response-n100000-m10000-static-wauto | PropagateTransform | 5 | 0.0488 | 0.0460–0.0510 | 0.0506 | 0.257 | 600 | 11029.1 |
| response-n100000-m10000-static-wauto | CollisionResponse | 5 | 67.6436 | 65.9710–69.3870 | 69.1203 | 83.552 | 600 | 10000.0 |
| response-n100000-m10000-dynamic-wauto | Velocity3D | 5 | 0.0922 | 0.0910–0.0930 | 0.0930 | 0.193 | 600 | 100000.0 |
| response-n100000-m10000-dynamic-wauto | PropagateTransform | 5 | 0.0652 | 0.0620–0.0700 | 0.0684 | 0.155 | 600 | 100130.0 |
| response-n100000-m10000-dynamic-wauto | CollisionResponse | 5 | 69.1844 | 66.1710–73.4450 | 72.0018 | 90.574 | 600 | 10000.0 |
| response-n300000-m10000-static-wauto | Velocity3D | 5 | 0.0198 | 0.0190–0.0200 | 0.0202 | 0.066 | 600 | 10000.0 |
| response-n300000-m10000-static-wauto | PropagateTransform | 5 | 0.0570 | 0.0560–0.0580 | 0.0580 | 0.548 | 600 | 18928.4 |
| response-n300000-m10000-static-wauto | CollisionResponse | 5 | 228.1684 | 222.8880–235.4440 | 233.1489 | 275.577 | 600 | 10000.0 |
| events-all-n1000-m1000-dynamic-w0 | Velocity3D | 5 | 0.0052 | 0.0050–0.0060 | 0.0056 | 0.014 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-w0 | PropagateTransform | 5 | 0.0190 | 0.0160–0.0240 | 0.0226 | 0.045 | 600 | 1130.0 |
| events-all-n1000-m1000-dynamic-w0 | CollisionNotePlatform | 5 | 2.6352 | 2.4060–2.7330 | 2.7606 | 3.564 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-w0 | DispatchLuaOverlap | 5 | 0.0190 | 0.0190–0.0190 | 0.0190 | 0.072 | 600 | 1.0 |
| events-all-n1000-m1000-dynamic-wauto | Velocity3D | 5 | 0.0288 | 0.0260–0.0320 | 0.0311 | 0.087 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-wauto | PropagateTransform | 5 | 0.0174 | 0.0140–0.0200 | 0.0197 | 0.117 | 600 | 1130.0 |
| events-all-n1000-m1000-dynamic-wauto | CollisionNotePlatform | 5 | 2.6660 | 2.5530–2.8000 | 2.7634 | 3.505 | 600 | 1000.0 |
| events-all-n1000-m1000-dynamic-wauto | DispatchLuaOverlap | 5 | 0.0190 | 0.0180–0.0200 | 0.0197 | 0.059 | 600 | 1.0 |
| events-movers-n100000-m10000-static-w0 | Velocity3D | 5 | 0.0160 | 0.0160–0.0160 | 0.0160 | 0.064 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-w0 | PropagateTransform | 5 | 0.0250 | 0.0240–0.0260 | 0.0260 | 0.314 | 600 | 11029.1 |
| events-movers-n100000-m10000-static-w0 | CollisionNotePlatform | 5 | 178.6534 | 178.3650–178.7630 | 178.8098 | 188.216 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-w0 | DispatchLuaOverlap | 5 | 0.0136 | 0.0130–0.0140 | 0.0141 | 0.026 | 600 | 1.0 |
| events-movers-n100000-m10000-static-wauto | Velocity3D | 5 | 0.0200 | 0.0200–0.0200 | 0.0200 | 0.064 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-wauto | PropagateTransform | 5 | 0.0386 | 0.0360–0.0410 | 0.0406 | 0.326 | 600 | 11029.1 |
| events-movers-n100000-m10000-static-wauto | CollisionNotePlatform | 5 | 178.9330 | 178.3920–179.9460 | 179.5084 | 190.127 | 600 | 10000.0 |
| events-movers-n100000-m10000-static-wauto | DispatchLuaOverlap | 5 | 0.0138 | 0.0130–0.0140 | 0.0142 | 0.022 | 600 | 1.0 |
| events-movers-n300000-m10000-static-w0 | Velocity3D | 5 | 0.0166 | 0.0160–0.0170 | 0.0171 | 0.059 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-w0 | PropagateTransform | 5 | 0.0360 | 0.0340–0.0370 | 0.0372 | 1.373 | 600 | 18928.4 |
| events-movers-n300000-m10000-static-w0 | CollisionNotePlatform | 5 | 178.5210 | 178.3990–178.6510 | 178.6167 | 186.357 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-w0 | DispatchLuaOverlap | 5 | 0.0016 | 0.0010–0.0020 | 0.0021 | 0.006 | 600 | 1.0 |
| events-movers-n300000-m10000-static-wauto | Velocity3D | 5 | 0.0212 | 0.0200–0.0220 | 0.0220 | 0.082 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-wauto | PropagateTransform | 5 | 0.0430 | 0.0410–0.0450 | 0.0445 | 0.751 | 600 | 18928.4 |
| events-movers-n300000-m10000-static-wauto | CollisionNotePlatform | 5 | 178.5230 | 178.2720–178.7960 | 178.7289 | 186.245 | 600 | 10000.0 |
| events-movers-n300000-m10000-static-wauto | DispatchLuaOverlap | 5 | 0.0020 | 0.0020–0.0020 | 0.0020 | 0.005 | 600 | 1.0 |

| Cell | SCALE_STRESS line |
|---|---|
| response-n10000-m1000-dynamic-w0 | `SCALE_STRESS colliders=10000 movers=1000 touching=0 resting=0 hash=29c8aae86bd8b028 CollisionResponse.rows=10000 CollisionResponse.pairs=9000000` |
| response-n10000-m1000-dynamic-wauto | `SCALE_STRESS colliders=10000 movers=1000 touching=0 resting=0 hash=29c8aae86bd8b028 CollisionResponse.rows=10000 CollisionResponse.pairs=9000000` |
| response-n100000-m10000-static-w0 | `SCALE_STRESS colliders=100000 movers=10000 touching=0 resting=0 hash=74263be443bbfe01 CollisionResponse.rows=100000 CollisionResponse.pairs=900000000 over_cap ms=500.9` |
| response-n100000-m10000-static-wauto | `SCALE_STRESS colliders=100000 movers=10000 touching=0 resting=0 hash=bd0be656c71878a5 CollisionResponse.rows=100000 CollisionResponse.pairs=900000000` |
| response-n100000-m10000-dynamic-w0 | `SCALE_STRESS colliders=100000 movers=10000 touching=0 resting=0 hash=74263be443bbfe01 CollisionResponse.rows=100000 CollisionResponse.pairs=900000000 over_cap ms=510.6` |
| response-n100000-m10000-dynamic-wauto | `SCALE_STRESS colliders=100000 movers=10000 touching=0 resting=0 hash=bd0be656c71878a5 CollisionResponse.rows=100000 CollisionResponse.pairs=900000000` |
| response-n300000-m10000-static-w0 | `SCALE_STRESS colliders=300000 movers=10000 touching=0 resting=0 hash=b4b388bc4740458d CollisionResponse.rows=300000 CollisionResponse.pairs=2900000000 over_cap ms=1597.0` |
| response-n300000-m10000-static-wauto | `SCALE_STRESS colliders=300000 movers=10000 touching=0 resting=0 hash=9c4ab489f05174f9 CollisionResponse.rows=300000 CollisionResponse.pairs=2900000000` |
| events-all-n1000-m1000-dynamic-w0 | `SCALE_STRESS colliders=1000 movers=1000 touching=1000 resting=0 hash=27c79b49d1986b09 CollisionNotePlatform.rows=1000 CollisionNotePlatform.pairs=999000` |
| events-all-n1000-m1000-dynamic-wauto | `SCALE_STRESS colliders=1000 movers=1000 touching=1000 resting=0 hash=27c79b49d1986b09 CollisionNotePlatform.rows=1000 CollisionNotePlatform.pairs=999000` |
| events-movers-n100000-m10000-static-w0 | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=46006fa683dc4674 CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=99990000` |
| events-movers-n100000-m10000-static-wauto | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=46006fa683dc4674 CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=99990000` |
| events-movers-n300000-m10000-static-w0 | `SCALE_STRESS colliders=300000 movers=10000 touching=0 resting=0 hash=e01f618c1473a125 CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=99990000` |
| events-movers-n300000-m10000-static-wauto | `SCALE_STRESS colliders=300000 movers=10000 touching=0 resting=0 hash=e01f618c1473a125 CollisionNotePlatform.rows=10000 CollisionNotePlatform.pairs=99990000` |
| events-all-n100000-m10000-static-w0 | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=4febd4b00142a880 CollisionNotePlatform.rows=100000 CollisionNotePlatform.pairs=9999900000 over_cap ms=17073.4` |
| events-all-n100000-m10000-static-wauto | `SCALE_STRESS colliders=100000 movers=10000 touching=2000 resting=0 hash=4febd4b00142a880 CollisionNotePlatform.rows=100000 CollisionNotePlatform.pairs=9999900000 over_cap ms=17220.3` |

| Reading | Cell | Value |
|---|---|---|
| Speedup S, CollisionResponse Avg(ms) w0 / wauto | response-n10000-m1000-dynamic | 1.34 |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | response-n10000-m1000-dynamic | 0.82 |
| SCALE_STRESS line, w0 against wauto | response-n10000-m1000-dynamic | identical |
| SCALE_STRESS line, w0 against wauto | response-n100000-m10000-static | not comparable: one setting is over the cap at its first update (500.9 ms), the other prints at tick 100 |
| SCALE_STRESS line, w0 against wauto | response-n100000-m10000-dynamic | not comparable: one setting is over the cap at its first update (510.6 ms), the other prints at tick 100 |
| SCALE_STRESS line, w0 against wauto | response-n300000-m10000-static | not comparable: one setting is over the cap at its first update (1597.0 ms), the other prints at tick 100 |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-all-n1000-m1000-dynamic | 0.18 |
| SCALE_STRESS line, w0 against wauto | events-all-n1000-m1000-dynamic | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n100000-m10000-static | 0.80 |
| SCALE_STRESS line, w0 against wauto | events-movers-n100000-m10000-static | identical |
| Speedup S, Velocity3D Avg(ms) w0 / wauto | events-movers-n300000-m10000-static | 0.78 |
| SCALE_STRESS line, w0 against wauto | events-movers-n300000-m10000-static | identical |
| SCALE_STRESS line, w0 against wauto | events-all-n100000-m10000-static | identical at the first update |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | response-n10000-m1000-dynamic-w0 | 3.64 ns a row |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | response-n10000-m1000-dynamic-wauto | 4.44 ns a row |
| CollisionResponse upper bound against the 1.0 ms soft target | response-n10000-m1000-dynamic | 3.9548 ms, over |
| Keep rule 1 on master | response-n10000-m1000-dynamic | fails: rows=10000 > 1000, pairs=9000000 > 64000 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | response-n100000-m10000-static-wauto | 1.84 ns a row |
| Velocity3D Entities / Calls against the movers (10000) | response-n100000-m10000-static | 10000.0 |
| PropagateTransform Entities / Calls | response-n100000-m10000-static | 11029.1 |
| CollisionResponse upper bound against the 1.0 ms soft target | response-n100000-m10000-static | 69.1203 ms, over |
| Keep rule 1 on master | response-n100000-m10000-static | fails: rows=100000 > 10000, pairs=900000000 > 640000 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | response-n100000-m10000-dynamic-wauto | 0.92 ns a row |
| CollisionResponse upper bound against the 1.0 ms soft target | response-n100000-m10000-dynamic | 72.0018 ms, over |
| Keep rule 1 on master | response-n100000-m10000-dynamic | fails: rows=100000 > 10000, pairs=900000000 > 640000 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | response-n300000-m10000-static-wauto | 1.98 ns a row |
| Velocity3D Entities / Calls against the movers (10000) | response-n300000-m10000-static | 10000.0 |
| PropagateTransform Entities / Calls | response-n300000-m10000-static | 18928.4 |
| CollisionResponse upper bound against the 1.0 ms soft target | response-n300000-m10000-static | 233.1489 ms, over |
| Keep rule 1 on master | response-n300000-m10000-static | fails: rows=300000 > 10000, pairs=2900000000 > 640000 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-all-n1000-m1000-dynamic-w0 | 5.20 ns a row |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-all-n1000-m1000-dynamic-wauto | 28.80 ns a row |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-all-n1000-m1000-dynamic | 2.7634 ms, over |
| Keep rule 1 on master | events-all-n1000-m1000-dynamic | fails: pairs=999000 > 64000 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m10000-static-w0 | 1.60 ns a row |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n100000-m10000-static-wauto | 2.00 ns a row |
| Velocity3D Entities / Calls against the movers (10000) | events-movers-n100000-m10000-static | 10000.0 |
| PropagateTransform Entities / Calls | events-movers-n100000-m10000-static | 11029.1 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n100000-m10000-static | 179.5084 ms, over |
| Keep rule 1 on master | events-movers-n100000-m10000-static | fails: pairs=99990000 > 640000 |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n300000-m10000-static-w0 | 1.66 ns a row |
| Row floor, Velocity3D Avg(ms) / (Entities / Calls) | events-movers-n300000-m10000-static-wauto | 2.12 ns a row |
| Velocity3D Entities / Calls against the movers (10000) | events-movers-n300000-m10000-static | 10000.0 |
| PropagateTransform Entities / Calls | events-movers-n300000-m10000-static | 18928.4 |
| CollisionNotePlatform upper bound against the 1.0 ms soft target | events-movers-n300000-m10000-static | 178.7289 ms, over |
| Keep rule 1 on master | events-movers-n300000-m10000-static | fails: pairs=99990000 > 640000 |
| Keep rule 1 on master | events-all-n100000-m10000-static | fails: rows=100000 > 12000, pairs=9999900000 > 640000 |
