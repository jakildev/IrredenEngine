Power source: AC Power (battery 100% to 100%). Host load as each run ended 2.4 to 3.9 on 14 CPUs. Quiet: guarded 15/15. Head: 0f2592018. Shaders `6b0d36cf661715fa`, runtime scripts `85a4c4c0e04ff77c`. Release binary `e602cf89f4099e27`.

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0 | 13.92 (13.92–13.92) | 13.92 | 13.94 / 14.60 / 15.04 (225) | 15.04–15.04 | 11.27 (11.27–11.27) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45 | 10.70 (10.70–10.70) | 10.70 | 10.93 / 11.36 / 11.55 (225) | 11.55–11.55 | 8.94 (8.94–8.94) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 1 |
| release-profiling-on-yawsweep | 12.46 (12.46–12.46) | 12.46 | 12.77 / 14.01 / 15.41 (225) | 15.41–15.41 | 10.19 (10.19–10.19) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-yaw0 | 14.06 (14.06–14.06) | 14.06 | 14.11 / 16.21 / 16.63 (225) | 16.63–16.63 | 11.25 (11.25–11.25) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45 | 9.35 (9.35–9.35) | 9.35 | 9.38 / 9.61 / 9.72 (225) | 9.80–9.80 | 7.72 (7.72–7.72) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 1 |
| release-profiling-off-yawsweep | 10.79 (10.79–10.79) | 10.79 | 11.07 / 12.61 / 13.21 (225) | 13.21–13.21 | 8.77 (8.77–8.77) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-blocking-yaw0 | 13.86 (13.86–13.86) | 13.86 | 13.85 / 14.34 / 14.87 (225) | 14.87–14.87 | 11.22 (11.22–11.22) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 0 |
| release-profiling-off-blocking-yaw45 | 10.66 (10.66–10.66) | 10.66 | 10.65 / 11.23 / 11.90 (225) | 11.90–11.90 | 7.75 (7.75–7.75) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 0 |
| release-profiling-off-blocking-yawsweep | 11.64 (11.64–11.64) | 11.64 | 11.79 / 13.36 / 16.39 (225) | 17.05–17.05 | 8.75 (8.75–8.75) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 0 |

## Moving population

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0-moving | 18.47 (18.47–18.47) | 18.47 | 16.29 / 16.55 / 16.67 (225) | 29.30–29.30 | 11.38 (11.38–11.38) | 1.1 (1.1–1.1) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45-moving | 21.40 (21.40–21.40) | 21.40 | 20.17 / 23.29 / 23.60 (225) | 31.58–31.58 | 8.75 (8.75–8.75) | 1.2 (1.2–1.2) | 45.000 | 52390 / 0 | 0 |
| release-profiling-on-yawsweep-moving | 21.03 (21.03–21.03) | 21.03 | 19.36 / 25.56 / 26.11 (225) | 36.28–36.28 | 10.19 (10.19–10.19) | 1.2 (1.2–1.2) | 0.000 +358.8 | 95430 / 0 | 1 |
| release-profiling-off-yaw0-moving | 20.28 (20.28–20.28) | 20.28 | 18.66 / 27.16 / 28.21 (225) | 42.11–42.11 | 11.42 (11.42–11.42) | 1.2 (1.2–1.2) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45-moving | 20.16 (20.16–20.16) | 20.16 | 19.02 / 23.03 / 23.79 (225) | 27.48–27.48 | 7.53 (7.53–7.53) | 1.2 (1.2–1.2) | 45.000 | 52390 / 0 | 0 |
| release-profiling-off-yawsweep-moving | 21.35 (21.35–21.35) | 21.35 | 20.44 / 24.53 / 25.10 (225) | 34.68–34.68 | 8.72 (8.72–8.72) | 1.2 (1.2–1.2) | 0.000 +358.8 | 90533 / 0 | 0 |

### Moving minus frozen

| Case | Steady mean delta ms |
|---|---:|
| release-profiling-on-yaw0-moving | +2.35 |
| release-profiling-on-yaw45-moving | +9.25 |
| release-profiling-on-yawsweep-moving | +6.59 |
| release-profiling-off-yaw0-moving | +4.55 |
| release-profiling-off-yaw45-moving | +9.63 |
| release-profiling-off-yawsweep-moving | +9.37 |
