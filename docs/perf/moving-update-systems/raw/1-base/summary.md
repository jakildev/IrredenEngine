Power source: AC Power (battery 100% to 100%). Host load as each run ended 2.1 to 5.7 on 14 CPUs. Quiet: guarded 15/15. Head: 9d302cb33. Shaders `46d299da004e4cff`, runtime scripts `85a4c4c0e04ff77c`. Release binary `f023f79bd0608a91`.

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0 | 11.57 (11.57–11.57) | 11.57 | 11.62 / 11.87 / 11.99 (225) | 11.99–11.99 | 11.10 (11.10–11.10) | 0.7 (0.7–0.7) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45 | 10.26 (10.26–10.26) | 10.26 | 10.31 / 10.99 / 11.31 (225) | 11.31–11.31 | 8.51 (8.51–8.51) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 1 |
| release-profiling-on-yawsweep | 11.43 (11.43–11.43) | 11.43 | 11.54 / 13.63 / 14.49 (225) | 14.49–14.49 | 9.75 (9.75–9.75) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-yaw0 | 11.45 (11.45–11.45) | 11.45 | 11.49 / 11.55 / 11.59 (225) | 11.59–11.59 | 11.07 (11.07–11.07) | 0.7 (0.7–0.7) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45 | 9.04 (9.04–9.04) | 9.04 | 9.17 / 9.62 / 9.87 (225) | 10.54–10.54 | 7.88 (7.88–7.88) | 0.5 (0.5–0.5) | 45.000 | 51719 / 0 | 1 |
| release-profiling-off-yawsweep | 10.44 (10.44–10.44) | 10.44 | 10.91 / 12.36 / 14.89 (225) | 14.89–14.89 | 9.07 (9.07–9.07) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-blocking-yaw0 | 11.72 (11.72–11.72) | 11.72 | 11.72 / 12.02 / 12.05 (225) | 12.05–12.05 | 11.10 (11.10–11.10) | 0.7 (0.7–0.7) | 0.000 | 0 / 0 | 0 |
| release-profiling-off-blocking-yaw45 | 8.72 (8.72–8.72) | 8.72 | 8.72 / 9.20 / 9.42 (225) | 9.51–9.51 | 7.82 (7.82–7.82) | 0.5 (0.5–0.5) | 45.000 | 51719 / 0 | 0 |
| release-profiling-off-blocking-yawsweep | 9.72 (9.72–9.72) | 9.72 | 9.88 / 11.57 / 14.58 (225) | 14.75–14.75 | 8.78 (8.78–8.78) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 0 |

## Moving population

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0-moving | 18.40 (18.40–18.40) | 18.40 | 16.11 / 16.54 / 16.65 (225) | 33.87–33.87 | 11.30 (11.30–11.30) | 1.1 (1.1–1.1) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45-moving | 19.14 (19.14–19.14) | 19.14 | 17.55 / 22.40 / 22.74 (225) | 28.42–28.42 | 8.69 (8.69–8.69) | 1.1 (1.1–1.1) | 45.000 | 52207 / 0 | 1 |
| release-profiling-on-yawsweep-moving | 16.90 (16.90–16.90) | 16.90 | 14.53 / 15.97 / 16.20 (225) | 36.69–36.69 | 9.96 (9.96–9.96) | 1.0 (1.0–1.0) | 0.000 +358.8 | 101880 / 0 | 1 |
| release-profiling-off-yaw0-moving | 18.62 (18.62–18.62) | 18.62 | 16.18 / 16.55 / 16.71 (225) | 31.01–31.01 | 11.36 (11.36–11.36) | 1.1 (1.1–1.1) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45-moving | 18.12 (18.12–18.12) | 18.12 | 16.83 / 17.47 / 18.42 (225) | 28.67–28.67 | 7.46 (7.46–7.46) | 1.0 (1.0–1.0) | 45.000 | 52390 / 0 | 0 |
| release-profiling-off-yawsweep-moving | 16.45 (16.45–16.45) | 16.45 | 14.26 / 18.65 / 22.03 (225) | 35.05–35.05 | 8.76 (8.76–8.76) | 1.0 (1.0–1.0) | 0.000 +358.8 | 95297 / 0 | 1 |

### Moving minus frozen

| Case | Steady mean delta ms |
|---|---:|
| release-profiling-on-yaw0-moving | +4.49 |
| release-profiling-on-yaw45-moving | +7.24 |
| release-profiling-on-yawsweep-moving | +2.98 |
| release-profiling-off-yaw0-moving | +4.69 |
| release-profiling-off-yaw45-moving | +7.65 |
| release-profiling-off-yawsweep-moving | +3.35 |
