Power source: AC Power (battery 100% to 100%). Host load as each run ended 2.7 to 3.9 on 14 CPUs. Quiet: guarded 15/15. Head: 9d302cb33. Shaders `46d299da004e4cff`, runtime scripts `85a4c4c0e04ff77c`. Release binary `f023f79bd0608a91`.

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0 | 12.64 (12.64–12.64) | 12.64 | 12.57 / 13.90 / 14.12 (225) | 14.39–14.39 | 11.16 (11.16–11.16) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45 | 10.34 (10.34–10.34) | 10.34 | 10.33 / 11.10 / 11.30 (225) | 11.30–11.30 | 8.55 (8.55–8.55) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 1 |
| release-profiling-on-yawsweep | 11.78 (11.78–11.78) | 11.78 | 12.02 / 14.03 / 15.39 (225) | 15.39–15.39 | 9.81 (9.81–9.81) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-yaw0 | 13.55 (13.55–13.55) | 13.55 | 13.71 / 13.88 / 13.97 (225) | 13.97–13.97 | 13.21 (13.21–13.21) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45 | 9.29 (9.29–9.29) | 9.29 | 9.37 / 9.90 / 10.16 (225) | 10.16–10.16 | 8.00 (8.00–8.00) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 1 |
| release-profiling-off-yawsweep | 10.84 (10.84–10.84) | 10.84 | 11.03 / 12.81 / 15.03 (225) | 15.03–15.03 | 9.12 (9.12–9.12) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-blocking-yaw0 | 13.13 (13.13–13.13) | 13.13 | 13.33 / 13.79 / 13.94 (225) | 13.93–13.93 | 12.42 (12.42–12.42) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 0 |
| release-profiling-off-blocking-yaw45 | 8.84 (8.84–8.84) | 8.84 | 8.79 / 9.38 / 9.89 (225) | 10.12–10.12 | 7.79 (7.79–7.79) | 0.5 (0.5–0.5) | 45.000 | 51719 / 0 | 0 |
| release-profiling-off-blocking-yawsweep | 9.90 (9.90–9.90) | 9.90 | 10.08 / 11.64 / 15.25 (225) | 15.25–15.25 | 8.81 (8.81–8.81) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 0 |

## Moving population

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0-moving | 38.31 (38.31–38.31) | 38.31 | 39.97 / 88.60 / 108.01 (225) | 111.40–111.40 | 11.73 (11.73–11.73) | 2.3 (2.3–2.3) | 0.000 | 0 / 0 | 0 |
| release-profiling-on-yaw45-moving | 19.52 (19.52–19.52) | 19.52 | 18.12 / 22.89 / 23.81 (225) | 30.75–30.75 | 8.67 (8.67–8.67) | 1.1 (1.1–1.1) | 45.000 | 52390 / 0 | 1 |
| release-profiling-on-yawsweep-moving | 17.13 (17.13–17.13) | 17.13 | 14.71 / 16.01 / 16.13 (225) | 41.52–41.52 | 10.11 (10.11–10.11) | 1.0 (1.0–1.0) | 0.000 +358.8 | 99662 / 0 | 1 |
| release-profiling-off-yaw0-moving | 34.12 (34.12–34.12) | 34.12 | 35.48 / 70.39 / 81.31 (225) | 82.71–82.71 | 12.46 (12.46–12.46) | 2.0 (2.0–2.0) | 0.000 | 0 / 0 | 0 |
| release-profiling-off-yaw45-moving | 18.54 (18.54–18.54) | 18.54 | 17.31 / 18.70 / 22.07 (225) | 29.77–29.77 | 7.55 (7.55–7.55) | 1.1 (1.1–1.1) | 45.000 | 52390 / 0 | 0 |
| release-profiling-off-yawsweep-moving | 17.01 (17.01–17.01) | 17.01 | 14.86 / 19.63 / 23.80 (225) | 35.57–35.57 | 8.87 (8.87–8.87) | 1.0 (1.0–1.0) | 0.000 +358.8 | 98467 / 0 | 1 |

### Moving minus frozen

| Case | Steady mean delta ms |
|---|---:|
| release-profiling-on-yaw0-moving | +27.40 |
| release-profiling-on-yaw45-moving | +7.79 |
| release-profiling-on-yawsweep-moving | +2.68 |
| release-profiling-off-yaw0-moving | +21.77 |
| release-profiling-off-yaw45-moving | +7.94 |
| release-profiling-off-yawsweep-moving | +3.83 |
