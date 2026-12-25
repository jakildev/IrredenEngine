Power source: AC Power (battery 81% to 69%). Host load as each run ended 6.8 to 100.8 on 14 CPUs. Quiet: unguarded 30/30. Head: 2b913c23a. Shaders `46d299da004e4cff`, runtime scripts `85a4c4c0e04ff77c`. Release binary `374f8f3b6aa42c7f`.

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0 | 11.55 (11.44–11.67) | 11.67 / 11.44 | 11.59 / 11.94 / 12.08 (450) | 11.88–12.10 | 11.10 (11.01–11.18) | 0.7 (0.7–0.7) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45 | 9.18 (9.18–9.18) | 9.18 / 9.18 | 9.21 / 9.75 / 10.34 (450) | 10.33–10.44 | 8.51 (8.49–8.53) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 1 |
| release-profiling-on-yawsweep | 10.43 (10.41–10.45) | 10.45 / 10.41 | 10.66 / 12.07 / 12.72 (450) | 12.72–12.78 | 9.74 (9.73–9.75) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-yaw0 | 11.60 (11.53–11.67) | 11.67 / 11.53 | 11.65 / 11.89 / 12.00 (450) | 11.85–12.00 | 11.05 (10.97–11.13) | 0.7 (0.7–0.7) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45 | 8.41 (8.33–8.48) | 8.48 / 8.33 | 8.41 / 8.64 / 9.03 (450) | 8.54–9.24 | 7.87 (7.80–7.94) | 0.5 (0.5–0.5) | 45.000 | 51719 / 0 | 1 |
| release-profiling-off-yawsweep | 9.59 (9.48–9.70) | 9.70 / 9.48 | 9.76 / 11.28 / 12.76 (450) | 12.11–12.78 | 8.98 (8.88–9.07) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-blocking-yaw0 | 11.81 (11.69–11.93) | 11.93 / 11.69 | 11.82 / 12.28 / 12.49 (450) | 12.32–12.81 | 11.05 (10.96–11.13) | 0.7 (0.7–0.7) | 0.000 | 0 / 0 | 0 |
| release-profiling-off-blocking-yaw45 | 8.93 (8.88–8.98) | 8.98 / 8.88 | 8.90 / 9.47 / 9.98 (450) | 9.80–10.07 | 7.82 (7.77–7.87) | 0.5 (0.5–0.5) | 45.000 | 51719 / 0 | 0 |
| release-profiling-off-blocking-yawsweep | 10.04 (9.96–10.11) | 10.11 / 9.96 | 10.21 / 11.97 / 15.09 (450) | 14.69–15.09 | 8.88 (8.82–8.94) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 0 |

## Moving population

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0-moving | 28.27 (27.67–28.88) | 27.67 / 28.88 | 26.76 / 30.65 / 33.60 (450) | 39.49–63.05 | 11.35 (11.33–11.38) | 1.6 (1.6–1.7) | 0.000 | 0 / 0 | 0 |
| release-profiling-on-yaw45-moving | 24.37 (21.60–27.13) | 27.13 / 21.60 | 23.09 / 32.03 / 34.97 (450) | 42.98–42.99 | 8.70 (8.48–8.91) | 1.4 (1.2–1.6) | 45.000 | 52390 / 0 | 0 |
| release-profiling-on-yawsweep-moving | 24.16 (21.11–27.21) | 27.21 / 21.11 | 22.77 / 31.37 / 36.70 (450) | 41.99–53.98 | 10.02 (10.02–10.03) | 1.4 (1.2–1.6) | 0.000 +358.8 | 102574 / 0 | 1 |
| release-profiling-off-yaw0-moving | 27.23 (26.09–28.38) | 28.38 / 26.09 | 25.92 / 30.41 / 32.50 (450) | 31.86–44.64 | 11.19 (11.11–11.28) | 1.6 (1.5–1.7) | 0.000 | 0 / 0 | 0 |
| release-profiling-off-yaw45-moving | 21.46 (21.21–21.71) | 21.21 / 21.71 | 20.01 / 25.55 / 28.17 (450) | 39.03–41.36 | 7.68 (7.63–7.73) | 1.2 (1.2–1.2) | 45.000 | 52390 / 0 | 0 |
| release-profiling-off-yawsweep-moving | 23.04 (21.55–24.53) | 24.53 / 21.55 | 22.04 / 28.92 / 31.81 (450) | 46.05–49.24 | 8.71 (8.65–8.78) | 1.4 (1.3–1.4) | 0.000 +358.8 | 85027 / 0 | 0 |

### Moving minus frozen

| Case | Steady mean delta ms |
|---|---:|
| release-profiling-on-yaw0-moving | +15.18 |
| release-profiling-on-yaw45-moving | +13.88 |
| release-profiling-on-yawsweep-moving | +12.11 |
| release-profiling-off-yaw0-moving | +14.27 |
| release-profiling-off-yaw45-moving | +11.60 |
| release-profiling-off-yawsweep-moving | +12.28 |
