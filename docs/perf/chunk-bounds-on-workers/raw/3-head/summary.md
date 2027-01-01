Power source: AC Power (battery 100% to 100%). Host load as each run ended 2.1 to 3.7 on 14 CPUs. Quiet: guarded 15/15. Head: 702740d28. Shaders `6b0d36cf661715fa`, runtime scripts `85a4c4c0e04ff77c`. Release binary `b1d24ecb62d7f45a`.

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0 | 13.11 (13.11–13.11) | 13.11 | 13.34 / 14.64 / 14.76 (225) | 14.76–14.76 | 11.87 (11.87–11.87) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45 | 10.40 (10.40–10.40) | 10.40 | 10.41 / 10.74 / 10.84 (225) | 10.93–10.93 | 8.98 (8.98–8.98) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 1 |
| release-profiling-on-yawsweep | 11.71 (11.71–11.71) | 11.71 | 11.92 / 12.76 / 13.20 (225) | 13.20–13.20 | 10.12 (10.12–10.12) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-yaw0 | 16.51 (16.51–16.51) | 16.51 | 17.22 / 18.51 / 18.96 (225) | 18.96–18.96 | 15.63 (15.63–15.63) | 1.0 (1.0–1.0) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45 | 9.08 (9.08–9.08) | 9.08 | 9.12 / 9.36 / 9.41 (225) | 9.44–9.44 | 7.82 (7.82–7.82) | 0.5 (0.5–0.5) | 45.000 | 51719 / 0 | 1 |
| release-profiling-off-yawsweep | 10.25 (10.25–10.25) | 10.25 | 10.47 / 11.57 / 11.87 (225) | 11.87–11.87 | 8.77 (8.77–8.77) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-blocking-yaw0 | 13.64 (13.64–13.64) | 13.64 | 13.62 / 13.94 / 14.08 (225) | 14.26–14.26 | 11.06 (11.06–11.06) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 0 |
| release-profiling-off-blocking-yaw45 | 10.64 (10.64–10.64) | 10.64 | 10.62 / 11.21 / 11.61 (225) | 11.62–11.62 | 7.77 (7.77–7.77) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 0 |
| release-profiling-off-blocking-yawsweep | 11.65 (11.65–11.65) | 11.65 | 11.82 / 13.40 / 14.39 (225) | 14.39–14.39 | 8.78 (8.78–8.78) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 0 |

## Moving population

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0-moving | 18.20 (18.20–18.20) | 18.20 | 16.97 / 24.70 / 30.18 (225) | 31.62–31.62 | 12.84 (12.84–12.84) | 1.1 (1.1–1.1) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45-moving | 14.30 (14.30–14.30) | 14.30 | 12.10 / 13.48 / 13.54 (225) | 28.08–28.08 | 8.55 (8.55–8.55) | 0.8 (0.8–0.8) | 45.000 | 52390 / 0 | 1 |
| release-profiling-on-yawsweep-moving | 16.92 (16.92–16.92) | 16.92 | 14.85 / 22.82 / 29.51 (225) | 37.75–37.75 | 9.95 (9.95–9.95) | 1.0 (1.0–1.0) | 0.000 +358.8 | 101880 / 0 | 1 |
| release-profiling-off-yaw0-moving | 17.61 (17.61–17.61) | 17.61 | 16.17 / 19.76 / 23.78 (225) | 27.63–27.63 | 12.15 (12.15–12.15) | 1.0 (1.0–1.0) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45-moving | 13.38 (13.38–13.38) | 13.38 | 11.06 / 12.68 / 12.73 (225) | 27.12–27.12 | 7.61 (7.61–7.61) | 0.8 (0.8–0.8) | 45.000 | 52390 / 0 | 1 |
| release-profiling-off-yawsweep-moving | 15.25 (15.25–15.25) | 15.25 | 13.64 / 20.75 / 32.35 (225) | 36.24–36.24 | 8.64 (8.64–8.64) | 0.9 (0.9–0.9) | 0.000 +358.8 | 89900 / 0 | 1 |

### Moving minus frozen

| Case | Steady mean delta ms |
|---|---:|
| release-profiling-on-yaw0-moving | +3.64 |
| release-profiling-on-yaw45-moving | +1.69 |
| release-profiling-on-yawsweep-moving | +2.93 |
| release-profiling-off-yaw0-moving | -1.04 |
| release-profiling-off-yaw45-moving | +1.93 |
| release-profiling-off-yawsweep-moving | +3.17 |
