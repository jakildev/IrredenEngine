Power source: AC Power (battery 100% to 100%). Host load as each run ended 2.8 to 4.9 on 14 CPUs. Quiet: guarded 15/15. Head: 2da4012c1. Shaders `6b0d36cf661715fa`, runtime scripts `85a4c4c0e04ff77c`. Release binary `7ac8e2a17eba0f33`.

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0 | 12.13 (12.13–12.13) | 12.13 | 12.17 / 12.24 / 12.40 (225) | 12.41–12.41 | 11.13 (11.13–11.13) | 0.7 (0.7–0.7) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45 | 10.46 (10.46–10.46) | 10.46 | 10.52 / 10.71 / 10.80 (225) | 10.80–10.80 | 8.99 (8.99–8.99) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 1 |
| release-profiling-on-yawsweep | 11.76 (11.76–11.76) | 11.76 | 12.00 / 13.00 / 13.76 (225) | 13.76–13.76 | 10.11 (10.11–10.11) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-yaw0 | 12.10 (12.10–12.10) | 12.10 | 12.09 / 12.27 / 12.39 (225) | 12.66–12.66 | 11.08 (11.08–11.08) | 0.7 (0.7–0.7) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45 | 9.01 (9.01–9.01) | 9.01 | 9.04 / 9.20 / 9.44 (225) | 9.44–9.44 | 7.74 (7.74–7.74) | 0.5 (0.5–0.5) | 45.000 | 51719 / 0 | 1 |
| release-profiling-off-yawsweep | 10.31 (10.31–10.31) | 10.31 | 10.53 / 11.90 / 13.38 (225) | 13.38–13.38 | 8.80 (8.80–8.80) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-blocking-yaw0 | 13.87 (13.87–13.87) | 13.87 | 13.88 / 14.39 / 14.79 (225) | 14.80–14.80 | 11.23 (11.23–11.23) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 0 |
| release-profiling-off-blocking-yaw45 | 10.70 (10.70–10.70) | 10.70 | 10.72 / 11.34 / 11.62 (225) | 11.72–11.72 | 7.76 (7.76–7.76) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 0 |
| release-profiling-off-blocking-yawsweep | 11.58 (11.58–11.58) | 11.58 | 11.74 / 13.50 / 16.02 (225) | 16.02–16.02 | 8.66 (8.66–8.66) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 0 |

## Moving population

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0-moving | 18.44 (18.44–18.44) | 18.44 | 16.35 / 16.58 / 16.77 (225) | 29.16–29.16 | 11.43 (11.43–11.43) | 1.1 (1.1–1.1) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45-moving | 21.21 (21.21–21.21) | 21.21 | 20.00 / 22.82 / 23.56 (225) | 30.33–30.33 | 8.75 (8.75–8.75) | 1.2 (1.2–1.2) | 45.000 | 52390 / 0 | 0 |
| release-profiling-on-yawsweep-moving | 20.66 (20.66–20.66) | 20.66 | 18.80 / 25.29 / 26.24 (225) | 35.58–35.58 | 10.18 (10.18–10.18) | 1.2 (1.2–1.2) | 0.000 +358.8 | 91654 / 0 | 1 |
| release-profiling-off-yaw0-moving | 18.58 (18.58–18.58) | 18.58 | 16.31 / 16.72 / 17.51 (225) | 34.96–34.96 | 11.27 (11.27–11.27) | 1.1 (1.1–1.1) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45-moving | 19.24 (19.24–19.24) | 19.24 | 18.00 / 21.44 / 22.05 (225) | 28.17–28.17 | 7.42 (7.42–7.42) | 1.1 (1.1–1.1) | 45.000 | 52390 / 0 | 0 |
| release-profiling-off-yawsweep-moving | 21.38 (21.38–21.38) | 21.38 | 20.49 / 24.18 / 24.99 (225) | 34.03–34.03 | 8.71 (8.71–8.71) | 1.3 (1.3–1.3) | 0.000 +358.8 | 87732 / 0 | 0 |

### Moving minus frozen

| Case | Steady mean delta ms |
|---|---:|
| release-profiling-on-yaw0-moving | +4.18 |
| release-profiling-on-yaw45-moving | +9.48 |
| release-profiling-on-yawsweep-moving | +6.80 |
| release-profiling-off-yaw0-moving | +4.22 |
| release-profiling-off-yaw45-moving | +8.96 |
| release-profiling-off-yawsweep-moving | +9.97 |
