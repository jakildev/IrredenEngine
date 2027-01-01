Power source: AC Power (battery 100% to 100%). Host load as each run ended 2.4 to 3.4 on 14 CPUs. Quiet: guarded 15/15. Head: 702740d28. Shaders `6b0d36cf661715fa`, runtime scripts `85a4c4c0e04ff77c`. Release binary `b1d24ecb62d7f45a`.

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0 | 12.52 (12.52–12.52) | 12.52 | 12.57 / 12.80 / 12.88 (225) | 12.88–12.88 | 11.14 (11.14–11.14) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45 | 10.36 (10.36–10.36) | 10.36 | 10.38 / 10.79 / 10.94 (225) | 10.94–10.94 | 8.95 (8.95–8.95) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 1 |
| release-profiling-on-yawsweep | 11.72 (11.72–11.72) | 11.72 | 11.96 / 12.98 / 13.26 (225) | 13.26–13.26 | 10.12 (10.12–10.12) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-yaw0 | 12.08 (12.08–12.08) | 12.08 | 12.11 / 12.35 / 12.57 (225) | 12.57–12.57 | 11.07 (11.07–11.07) | 0.7 (0.7–0.7) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45 | 8.97 (8.97–8.97) | 8.97 | 8.99 / 9.12 / 9.19 (225) | 9.23–9.23 | 7.73 (7.73–7.73) | 0.5 (0.5–0.5) | 45.000 | 51719 / 0 | 1 |
| release-profiling-off-yawsweep | 10.27 (10.27–10.27) | 10.27 | 10.50 / 11.90 / 12.36 (225) | 12.36–12.36 | 8.80 (8.80–8.80) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-blocking-yaw0 | 13.91 (13.91–13.91) | 13.91 | 13.88 / 14.28 / 14.74 (225) | 14.86–14.86 | 11.25 (11.25–11.25) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 0 |
| release-profiling-off-blocking-yaw45 | 10.63 (10.63–10.63) | 10.63 | 10.66 / 11.20 / 11.51 (225) | 11.51–11.51 | 7.76 (7.76–7.76) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 0 |
| release-profiling-off-blocking-yawsweep | 11.96 (11.96–11.96) | 11.96 | 12.19 / 13.68 / 15.24 (225) | 15.24–15.24 | 9.04 (9.04–9.04) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 0 |

## Moving population

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0-moving | 17.13 (17.13–17.13) | 17.13 | 15.43 / 16.07 / 16.37 (225) | 27.54–27.54 | 11.39 (11.39–11.39) | 1.0 (1.0–1.0) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45-moving | 14.35 (14.35–14.35) | 14.35 | 12.21 / 13.80 / 14.17 (225) | 25.88–25.88 | 8.52 (8.52–8.52) | 0.8 (0.8–0.8) | 45.000 | 52390 / 0 | 1 |
| release-profiling-on-yawsweep-moving | 15.88 (15.88–15.88) | 15.88 | 14.04 / 15.37 / 15.45 (225) | 33.99–33.99 | 9.92 (9.92–9.92) | 0.9 (0.9–0.9) | 0.000 +358.8 | 96392 / 0 | 1 |
| release-profiling-off-yaw0-moving | 16.90 (16.90–16.90) | 16.90 | 15.29 / 16.04 / 16.24 (225) | 27.44–27.44 | 11.26 (11.26–11.26) | 1.0 (1.0–1.0) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45-moving | 13.44 (13.44–13.44) | 13.44 | 11.09 / 12.83 / 13.59 (225) | 27.29–27.29 | 7.56 (7.56–7.56) | 0.8 (0.8–0.8) | 45.000 | 52390 / 0 | 1 |
| release-profiling-off-yawsweep-moving | 15.03 (15.03–15.03) | 15.03 | 13.38 / 18.52 / 24.86 (225) | 32.07–32.07 | 8.63 (8.63–8.63) | 0.9 (0.9–0.9) | 0.000 +358.8 | 88871 / 0 | 1 |

### Moving minus frozen

| Case | Steady mean delta ms |
|---|---:|
| release-profiling-on-yaw0-moving | +2.86 |
| release-profiling-on-yaw45-moving | +1.83 |
| release-profiling-on-yawsweep-moving | +2.09 |
| release-profiling-off-yaw0-moving | +3.18 |
| release-profiling-off-yaw45-moving | +2.10 |
| release-profiling-off-yawsweep-moving | +2.88 |
