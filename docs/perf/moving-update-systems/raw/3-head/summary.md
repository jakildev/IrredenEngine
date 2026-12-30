Power source: AC Power (battery 100% to 100%). Host load as each run ended 2.5 to 4.4 on 14 CPUs. Quiet: guarded 15/15. Head: 0f2592018. Shaders `6b0d36cf661715fa`, runtime scripts `85a4c4c0e04ff77c`. Release binary `e602cf89f4099e27`.

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0 | 13.16 (13.16–13.16) | 13.16 | 12.95 / 14.44 / 14.67 (225) | 14.67–14.67 | 11.21 (11.21–11.21) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45 | 10.87 (10.87–10.87) | 10.87 | 10.87 / 11.37 / 11.59 (225) | 11.65–11.65 | 9.01 (9.01–9.01) | 0.7 (0.7–0.7) | 45.000 | 51719 / 0 | 1 |
| release-profiling-on-yawsweep | 11.92 (11.92–11.92) | 11.92 | 12.03 / 13.87 / 14.54 (225) | 14.54–14.54 | 10.07 (10.07–10.07) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-yaw0 | 13.67 (13.67–13.67) | 13.67 | 13.58 / 16.27 / 16.58 (225) | 16.81–16.81 | 11.19 (11.19–11.19) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45 | 9.07 (9.07–9.07) | 9.07 | 8.99 / 9.41 / 9.71 (225) | 9.76–9.76 | 7.74 (7.74–7.74) | 0.5 (0.5–0.5) | 45.000 | 51719 / 0 | 1 |
| release-profiling-off-yawsweep | 10.67 (10.67–10.67) | 10.67 | 10.87 / 11.93 / 13.52 (225) | 13.52–13.52 | 8.77 (8.77–8.77) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-blocking-yaw0 | 14.01 (14.01–14.01) | 14.01 | 14.03 / 14.84 / 15.22 (225) | 15.22–15.22 | 11.40 (11.40–11.40) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 0 |
| release-profiling-off-blocking-yaw45 | 10.70 (10.70–10.70) | 10.70 | 10.72 / 11.34 / 11.68 (225) | 11.68–11.68 | 7.77 (7.77–7.77) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 0 |
| release-profiling-off-blocking-yawsweep | 11.77 (11.77–11.77) | 11.77 | 11.98 / 13.93 / 16.30 (225) | 16.31–16.31 | 8.74 (8.74–8.74) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 0 |

## Moving population

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0-moving | 19.02 (19.02–19.02) | 19.02 | 16.66 / 17.37 / 19.07 (225) | 30.69–30.69 | 11.43 (11.43–11.43) | 1.1 (1.1–1.1) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45-moving | 21.75 (21.75–21.75) | 21.75 | 20.65 / 24.28 / 24.93 (225) | 31.13–31.13 | 8.76 (8.76–8.76) | 1.3 (1.3–1.3) | 45.000 | 52390 / 0 | 0 |
| release-profiling-on-yawsweep-moving | 23.51 (23.51–23.51) | 23.51 | 22.63 / 26.32 / 27.27 (225) | 36.56–36.56 | 10.11 (10.11–10.11) | 1.4 (1.4–1.4) | 0.000 +358.8 | 94789 / 0 | 0 |
| release-profiling-off-yaw0-moving | 18.91 (18.91–18.91) | 18.91 | 16.55 / 17.15 / 17.45 (225) | 30.37–30.37 | 11.43 (11.43–11.43) | 1.1 (1.1–1.1) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45-moving | 19.68 (19.68–19.68) | 19.68 | 18.51 / 21.96 / 22.53 (225) | 30.97–30.97 | 7.42 (7.42–7.42) | 1.1 (1.1–1.1) | 45.000 | 52390 / 0 | 0 |
| release-profiling-off-yawsweep-moving | 24.36 (24.36–24.36) | 24.36 | 24.33 / 31.74 / 32.30 (225) | 36.13–36.13 | 9.24 (9.24–9.24) | 1.4 (1.4–1.4) | 0.000 +358.8 | 97526 / 0 | 0 |

### Moving minus frozen

| Case | Steady mean delta ms |
|---|---:|
| release-profiling-on-yaw0-moving | +3.71 |
| release-profiling-on-yaw45-moving | +9.78 |
| release-profiling-on-yawsweep-moving | +10.60 |
| release-profiling-off-yaw0-moving | +2.97 |
| release-profiling-off-yaw45-moving | +9.51 |
| release-profiling-off-yawsweep-moving | +13.46 |
