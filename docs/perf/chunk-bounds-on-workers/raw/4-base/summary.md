Power source: AC Power (battery 100% to 100%). Host load as each run ended 2.5 to 3.6 on 14 CPUs. Quiet: guarded 15/15. Head: 2da4012c1. Shaders `6b0d36cf661715fa`, runtime scripts `85a4c4c0e04ff77c`. Release binary `7ac8e2a17eba0f33`.

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0 | 12.46 (12.46–12.46) | 12.46 | 12.56 / 12.74 / 12.81 (225) | 12.81–12.81 | 11.14 (11.14–11.14) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45 | 10.43 (10.43–10.43) | 10.43 | 10.53 / 10.71 / 10.81 (225) | 10.88–10.88 | 8.95 (8.95–8.95) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 1 |
| release-profiling-on-yawsweep | 11.18 (11.18–11.18) | 11.18 | 11.36 / 12.40 / 13.24 (225) | 13.25–13.25 | 9.86 (9.86–9.86) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-yaw0 | 12.69 (12.69–12.69) | 12.69 | 12.71 / 12.93 / 12.98 (225) | 12.99–12.99 | 11.13 (11.13–11.13) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45 | 9.02 (9.02–9.02) | 9.02 | 9.04 / 9.21 / 9.25 (225) | 9.25–9.25 | 7.77 (7.77–7.77) | 0.5 (0.5–0.5) | 45.000 | 51719 / 0 | 1 |
| release-profiling-off-yawsweep | 9.98 (9.98–9.98) | 9.98 | 10.15 / 11.41 / 12.26 (225) | 12.26–12.26 | 8.76 (8.76–8.76) | 0.6 (0.6–0.6) | 0.000 +358.8 | 103760 / 0 | 1 |
| release-profiling-off-blocking-yaw0 | 13.82 (13.82–13.82) | 13.82 | 13.82 / 14.22 / 14.30 (225) | 14.32–14.32 | 11.27 (11.27–11.27) | 0.8 (0.8–0.8) | 0.000 | 0 / 0 | 0 |
| release-profiling-off-blocking-yaw45 | 10.63 (10.63–10.63) | 10.63 | 10.62 / 11.11 / 11.32 (225) | 11.39–11.39 | 7.77 (7.77–7.77) | 0.6 (0.6–0.6) | 45.000 | 51719 / 0 | 0 |
| release-profiling-off-blocking-yawsweep | 11.68 (11.68–11.68) | 11.68 | 11.84 / 13.53 / 16.52 (225) | 16.52–16.52 | 8.72 (8.72–8.72) | 0.7 (0.7–0.7) | 0.000 +358.8 | 103760 / 0 | 0 |

## Moving population

| Case | Frame mean ms (round range) | Per-round means ms | Steady mean / p95 / p99 ms (frames pooled) | All-frame p99 ms | GPU frame envelope ms | Updates / frame | Yaw deg | Overflow max entries / dropped | Max frames in flight |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|
| release-profiling-on-yaw0-moving | 25.36 (25.36–25.36) | 25.36 | 25.42 / 40.19 / 50.14 (225) | 52.03–52.03 | 15.24 (15.24–15.24) | 1.5 (1.5–1.5) | 0.000 | 0 / 0 | 1 |
| release-profiling-on-yaw45-moving | 21.56 (21.56–21.56) | 21.56 | 20.57 / 24.08 / 35.35 (225) | 36.00–36.00 | 8.66 (8.66–8.66) | 1.3 (1.3–1.3) | 45.000 | 52390 / 0 | 0 |
| release-profiling-on-yawsweep-moving | 20.41 (20.41–20.41) | 20.41 | 18.66 / 25.09 / 26.07 (225) | 34.77–34.77 | 10.21 (10.21–10.21) | 1.2 (1.2–1.2) | 0.000 +358.8 | 97526 / 0 | 1 |
| release-profiling-off-yaw0-moving | 22.72 (22.72–22.72) | 22.72 | 21.96 / 27.04 / 27.31 (225) | 29.06–29.06 | 15.10 (15.10–15.10) | 1.3 (1.3–1.3) | 0.000 | 0 / 0 | 1 |
| release-profiling-off-yaw45-moving | 19.77 (19.77–19.77) | 19.77 | 18.83 / 22.65 / 34.97 (225) | 35.81–35.81 | 7.41 (7.41–7.41) | 1.1 (1.1–1.1) | 45.000 | 52390 / 0 | 0 |
| release-profiling-off-yawsweep-moving | 21.55 (21.55–21.55) | 21.55 | 20.82 / 24.65 / 25.36 (225) | 32.90–32.90 | 9.00 (9.00–9.00) | 1.3 (1.3–1.3) | 0.000 +358.8 | 97527 / 0 | 0 |

### Moving minus frozen

| Case | Steady mean delta ms |
|---|---:|
| release-profiling-on-yaw0-moving | +12.86 |
| release-profiling-on-yaw45-moving | +10.04 |
| release-profiling-on-yawsweep-moving | +7.30 |
| release-profiling-off-yaw0-moving | +9.25 |
| release-profiling-off-yaw45-moving | +9.79 |
| release-profiling-off-yawsweep-moving | +10.67 |
