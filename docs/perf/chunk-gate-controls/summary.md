# Chunk-gate readings: generated tables

Printed by `readings.py` from the reports [cases.json](cases.json) lists. Times are ms.

## Runs

| Runs | Tree | Launched by | Sun record pool | Frames | Manifest | Quiet guard | One-minute load | Reports |
|---|---|---|---|---:|---|---|---|---|
| P | `f766c6241` | IRPerfGrid through `fleet-run --counts-only` | default | 60 and 300 | no | none raised | not recorded | `raw/unmanifested/f766c6241` |
| M1, M2 | `2b913c23a` | `million_controls.py --motion all --rounds 2` | default | 300 | yes | unguarded | 6.8 to 100.8 | `../million-moving-attribution/raw` |
| S1 | `4b43fe292` | IRPerfGrid launched directly | default | 60 | no | none raised | not recorded | `raw/unmanifested/4b43fe292-1` |
| S2 | `4b43fe292` | IRPerfGrid launched directly | default | 60 | no | none raised | not recorded | `raw/unmanifested/4b43fe292-2` |
| D | `647f5adac` | `chunk_gate_controls.py --profiling on` | default | 60 | yes | unguarded | 10.6 to 53.5 | `../surface-draw-allocation-order/release-default` |
| C8 | `647f5adac` | `chunk_gate_controls.py --profiling on` | 8 | 60 | yes | unguarded | 10.8 to 45.1 | `../surface-draw-allocation-order/release-pool-8` |
| C4M | `647f5adac` | `chunk_gate_controls.py --profiling on` | 4,194,304 | 60 | yes | unguarded | 9.3 to 12.6 | `../surface-draw-allocation-order/release-pool-4194304` |

## Reading 1: the hierarchy

| Arm | Run | `vs1_chunk_gate` ms per frame | Longest call ms | Frames | Same scope, stage profiling off |
|---|---|---:|---:|---:|---:|
| million control, 45°, frozen | M1 | 0.061 | 0.141 | 300 | 0.060 |
| million control, 45°, frozen | M2 | 0.060 | 0.068 | 300 | 0.059 |
| million control, sweep, frozen | P | 0.096 | 3.385 | 300 | — |
| million control, sweep, frozen | M1 | 0.092 | 2.495 | 300 | 0.092 |
| million control, sweep, frozen | M2 | 0.093 | 2.495 | 300 | 0.092 |
| grid order, zoom 4, frozen | P | 0.061 | 0.151 | 60 | — |
| grid order, zoom 4, frozen | S1 | 0.065 | 0.069 | 60 | — |
| grid order, zoom 4, frozen | S2 | 0.065 | 0.078 | 60 | — |
| grid order, zoom 4, frozen | D | 0.065 | 0.074 | 60 | — |
| grid order, zoom 4, frozen | C8 | 0.064 | 0.074 | 60 | — |
| grid order, zoom 4, frozen | C4M | 0.064 | 0.068 | 60 | — |
| grid order, zoom 16, frozen | P | 0.063 | 0.077 | 60 | — |
| grid order, zoom 16, frozen | S1 | 0.067 | 0.079 | 60 | — |
| grid order, zoom 16, frozen | S2 | 0.067 | 0.071 | 60 | — |
| grid order, zoom 16, frozen | D | 0.067 | 0.077 | 60 | — |
| grid order, zoom 16, frozen | C8 | 0.067 | 0.072 | 60 | — |
| grid order, zoom 16, frozen | C4M | 0.069 | 0.081 | 60 | — |
| scattered order, zoom 4, frozen | S1 | 0.064 | 0.070 | 60 | — |
| scattered order, zoom 4, frozen | S2 | 0.065 | 0.096 | 60 | — |
| scattered order, zoom 4, frozen | D | 0.065 | 0.079 | 60 | — |
| scattered order, zoom 4, frozen | C8 | 0.062 | 0.070 | 60 | — |
| scattered order, zoom 4, frozen | C4M | 0.071 | 0.171 | 60 | — |
| scattered order, zoom 16, frozen | S1 | 0.064 | 0.070 | 60 | — |
| scattered order, zoom 16, frozen | S2 | 0.064 | 0.073 | 60 | — |
| scattered order, zoom 16, frozen | D | 0.065 | 0.076 | 60 | — |
| scattered order, zoom 16, frozen | C8 | 0.064 | 0.074 | 60 | — |
| scattered order, zoom 16, frozen | C4M | 0.063 | 0.071 | 60 | — |

Highest deciding value: 0.096 ms against a floor of 0.3 ms. No arm reaches the floor in any run.

The sweep without its cardinal frames:

| Run | Frames | Cardinal frames | All frames | Longest call | Other frames, at least | Other frames, at most |
|---|---:|---:|---:|---:|---:|---:|
| P | 300 | 4 | 0.096 | 3.385 | 0.052 | 0.097 |
| M1 | 300 | 4 | 0.092 | 2.495 | 0.060 | 0.093 |
| M2 | 300 | 4 | 0.093 | 2.495 | 0.061 | 0.094 |

## Reading 2: storage order

| Run | Grid `BuildLightOcclusionGrid::Refresh` | Scattered | Difference | Grid slots rebuilt per frame | Scattered | Grid ns per slot | Scattered ns per slot |
|---|---:|---:|---:|---:|---:|---:|---:|
| S1 | 1.792 | 2.505 | +0.713 | 726,618 | 1,000,000 | 2.47 | 2.50 |
| S2 | 1.850 | 2.633 | +0.783 | 726,618 | 1,000,000 | 2.55 | 2.63 |
| D | 2.032 | 2.464 | +0.432 | 726,618 | 1,000,000 | 2.80 | 2.46 |
| C8 | 1.705 | 2.889 | +1.184 | 726,618 | 1,000,000 | 2.35 | 2.89 |
| C4M | 1.736 | 2.358 | +0.622 | 726,618 | 1,000,000 | 2.39 | 2.36 |

Middle value of the differences: 0.713 ms against a floor of 0.5 ms. At or above the floor in 4 of 5 runs.

| Run | Grid position bytes per frame | Scattered | Ratio |
|---|---:|---:|---:|
| S1 | 11,624,737 | 16,000,000 | 1.38 |
| S2 | 11,624,737 | 16,000,000 | 1.38 |
| D | 11,624,737 | 16,000,000 | 1.38 |
| C8 | 11,624,737 | 16,000,000 | 1.38 |
| C4M | 11,624,737 | 16,000,000 | 1.38 |

Highest ratio: 1.38 against the 2 the plan asked for.

| Pair | Run | Grid steady frame ms | Scattered | Difference | Grid GPU envelope | Scattered | Grid pacer sleep | Scattered | Grid fixed updates per frame | Scattered |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| zoom 16, moving | S1 | 26.02 | 38.45 | +12.43 | 8.10 | 8.69 | 0.00 | 0.00 | 1.90 | 2.37 |
| zoom 16, moving | S2 | 50.77 | 51.71 | +0.94 | 8.76 | 8.37 | 0.00 | 0.00 | 3.10 | 3.27 |
| zoom 16, moving | D | 31.19 | 27.08 | -4.11 | 8.03 | 9.41 | 0.00 | 0.00 | 2.12 | 1.92 |
| zoom 16, moving | C8 | 18.02 | 45.33 | +27.31 | 8.11 | 8.82 | 0.00 | 0.00 | 1.22 | 2.95 |
| zoom 16, moving | C4M | 26.93 | 32.49 | +5.56 | 13.09 | 20.65 | 0.00 | 0.00 | 1.80 | 2.17 |
| zoom 16, frozen | S1 | 8.35 | 8.42 | +0.08 | 5.99 | 5.72 | 4.02 | 2.86 | 0.50 | 0.50 |
| zoom 16, frozen | S2 | 8.34 | 8.78 | +0.43 | 4.98 | 6.36 | 4.28 | 3.05 | 0.50 | 0.53 |
| zoom 16, frozen | D | 8.38 | 8.90 | +0.52 | 6.11 | 6.60 | 4.17 | 2.98 | 0.50 | 0.55 |
| zoom 16, frozen | C8 | 8.39 | 8.78 | +0.40 | 6.69 | 6.31 | 3.83 | 2.96 | 0.52 | 0.53 |
| zoom 16, frozen | C4M | 12.48 | 20.27 | +7.79 | 12.26 | 19.93 | 0.19 | 0.12 | 0.77 | 1.27 |
| zoom 4, frozen | S1 | 9.06 | 9.11 | +0.05 | 8.71 | 7.84 | 1.20 | 2.99 | 0.57 | 0.58 |
| zoom 4, frozen | S2 | 9.18 | 9.12 | -0.06 | 8.77 | 7.83 | 1.04 | 3.04 | 0.58 | 0.58 |
| zoom 4, frozen | D | 9.11 | 9.17 | +0.06 | 8.73 | 7.81 | 0.83 | 2.70 | 0.57 | 0.58 |
| zoom 4, frozen | C8 | 8.46 | 8.97 | +0.51 | 7.31 | 7.71 | 3.81 | 3.00 | 0.50 | 0.57 |
| zoom 4, frozen | C4M | 27.62 | 52.22 | +24.59 | 27.01 | 49.15 | 0.14 | 0.12 | 1.68 | 3.10 |

- zoom 16, moving: scattered is 0.5 ms or more above grid in every run: no.
- zoom 16, frozen: scattered is 0.5 ms or more above grid in every run: no.
- zoom 4, frozen: scattered is 0.5 ms or more above grid in every run: no.

## Reading 3: dispatch width

| Run | Sun record pool | Frozen `voxelCompact` exclusive ms | Frozen GPU envelope | Moving `voxelCompact` exclusive ms | Moving GPU envelope |
|---|---|---:|---:|---:|---:|
| P | default | 0.151 | 6.19 | 0.437 | 8.51 |
| S1 | default | 0.129 | 5.99 | 0.409 | 8.10 |
| S2 | default | 0.105 | 4.98 | 0.434 | 8.76 |
| D | default | 0.131 | 6.11 | 0.426 | 8.03 |
| C8 | 8 | 0.150 | 6.69 | 0.452 | 8.11 |
| C4M | 4,194,304 | 0.116 | 12.26 | 0.212 | 13.09 |

Frozen: 0.105 to 0.151 ms against a floor of 0.3 ms. Moving: 0.212 to 0.452 ms.

## Per arm

Runs at the default sun record pool only. A cell is the middle value, with the range when the runs differ.

| Arm | Runs | Frame mean, profiling off | Frame p99, profiling off | Steady frame mean (this and the rest: profiling on) | First frame | Fixed updates per frame | GPU envelope | Pacer sleep | `vs1_chunk_gate` | `BuildLightOcclusionGrid::Refresh` | `voxelCompact` | `perAxisSurfaceFb` |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| million control, 45°, frozen | M1, M2 | 8.41 (8.33 to 8.48) | 8.89 (8.54 to 9.24) | 9.21 | 1.0 (0.9 to 1.1) | 0.55 | 8.51 (8.49 to 8.53) | 0.00 | 0.060 (0.060 to 0.061) | 0.000 | 0.214 (0.212 to 0.216) | 1.988 (1.964 to 2.013) |
| million control, sweep, frozen | P, M1, M2 | 9.59 (9.48 to 9.70) | 12.45 (12.11 to 12.78) | 10.66 (10.66 to 10.80) | 3.2 (3.1 to 4.3) | 0.63 (0.63 to 0.64) | 9.75 (9.73 to 9.82) | 0.00 | 0.093 (0.092 to 0.096) | 0.000 | 0.225 (0.214 to 0.226) | 1.903 (1.874 to 1.966) |
| grid order, zoom 4, frozen | P, S1, S2, D | not on record | not on record | 9.12 (9.06 to 9.18) | 10.1 (10.0 to 10.4) | 0.57 (0.57 to 0.58) | 8.72 (8.71 to 8.77) | 1.05 (0.83 to 1.20) | 0.065 (0.061 to 0.065) | 0.000 | 0.230 (0.210 to 0.253) | 1.955 (1.926 to 2.008) |
| grid order, zoom 16, frozen | P, S1, S2, D | not on record | not on record | 8.36 (8.34 to 8.38) | 8.3 (8.3 to 8.4) | 0.50 (0.50 to 0.52) | 6.05 (4.98 to 6.19) | 4.10 (3.90 to 4.28) | 0.067 (0.063 to 0.067) | 0.000 | 0.130 (0.105 to 0.151) | 0.308 (0.246 to 0.316) |
| scattered order, zoom 4, frozen | S1, S2, D | not on record | not on record | 9.12 (9.11 to 9.17) | 11.0 (10.7 to 11.2) | 0.58 | 7.83 (7.81 to 7.84) | 2.99 (2.70 to 3.04) | 0.065 (0.064 to 0.065) | 0.000 | 0.249 (0.248 to 0.263) | 0.586 (0.585 to 0.590) |
| scattered order, zoom 16, frozen | S1, S2, D | not on record | not on record | 8.78 (8.42 to 8.90) | 9.2 (8.4 to 9.8) | 0.53 (0.50 to 0.55) | 6.36 (5.72 to 6.60) | 2.98 (2.86 to 3.05) | 0.064 (0.064 to 0.065) | 0.000 | 0.206 (0.193 to 0.218) | 0.279 (0.241 to 0.292) |
| grid order, zoom 16, moving | P, S1, S2, D | not on record | not on record | 28.60 (23.94 to 50.77) | 362.9 (357.8 to 423.2) | 2.01 (1.73 to 3.10) | 8.31 (8.03 to 8.76) | 0.00 | 0.074 (0.068 to 0.083) | 1.821 (1.754 to 2.032) | 0.430 (0.409 to 0.437) | 0.881 (0.854 to 0.920) |
| scattered order, zoom 16, moving | S1, S2, D | not on record | not on record | 38.45 (27.08 to 51.71) | 362.9 (355.0 to 378.5) | 2.37 (1.92 to 3.27) | 8.69 (8.37 to 9.41) | 0.00 | 0.069 | 2.505 (2.464 to 2.633) | 0.258 (0.249 to 0.277) | 0.351 (0.346 to 0.368) |
| million control, 45°, moving | M1, M2 | 21.46 (21.21 to 21.71) | 40.20 (39.03 to 41.36) | 23.09 (19.87 to 26.31) | 350.5 (347.6 to 353.3) | 1.42 (1.25 to 1.58) | 8.70 (8.48 to 8.91) | 0.00 | 0.068 (0.063 to 0.072) | 2.407 (2.229 to 2.584) | 0.297 (0.286 to 0.308) | 1.611 (1.547 to 1.675) |
| million control, sweep, moving | M1, M2 | 23.04 (21.55 to 24.53) | 47.64 (46.05 to 49.24) | 22.77 (19.51 to 26.02) | 308.0 (300.6 to 315.4) | 1.41 (1.23 to 1.59) | 10.02 (10.02 to 10.03) | 0.00 | 0.097 (0.094 to 0.100) | 2.406 (2.316 to 2.497) | 0.253 (0.252 to 0.253) | 1.766 (1.736 to 1.797) |

| Arm | Chunks admitted per frame | Tested | Total | Slots per survivor | Position bytes per frame | Cull slots rebuilt per frame |
|---|---:|---:|---:|---:|---:|---:|
| million control, 45°, frozen | 3,426 | 3,907 | 3,907 | 1.085 | 0 | 0 |
| million control, sweep, frozen | 3,829 | 3,907 | 3,907 | 1.228 | 0 | 13,333 |
| grid order, zoom 4, frozen | 3,426 | 3,907 | 3,907 | 1.085 | 0 | 0 |
| grid order, zoom 16, frozen | 1,690 | 3,907 | 3,907 | 3.777 | 0 | 0 |
| scattered order, zoom 4, frozen | 3,907 | 3,907 | 3,907 | 1.237 | 0 | 0 |
| scattered order, zoom 16, frozen | 3,907 | 3,907 | 3,907 | 8.733 | 0 | 0 |
| grid order, zoom 16, moving | 1,687 | 3,907 | 3,907 | 3.746 (3.745 to 3.754) | 11,624,737 | 726,618 |
| scattered order, zoom 16, moving | 3,907 | 3,907 | 3,907 | 8.685 (8.675 to 8.710) | 16,000,000 | 1,000,000 |
| million control, 45°, moving | 3,426 | 3,907 | 3,907 | 1.085 | 15,056,978 | 941,061 |
| million control, sweep, moving | 3,829 | 3,907 | 3,907 | 1.228 | 15,856,413 (15,856,370 to 15,856,456) | 991,251 (991,249 to 991,252) |

## Spread between runs

Runs at the default sun record pool only; the other two pool sizes change the GPU's work on purpose.

| Arm | Steady frame mean per run, ms | Furthest from the middle value |
|---|---|---:|
| million control, 45°, frozen | M1 9.21, M2 9.21 | 0% |
| million control, sweep, frozen | P 10.80, M1 10.66, M2 10.66 | 1% |
| grid order, zoom 4, frozen | P 9.13, S1 9.06, S2 9.18, D 9.11 | 1% |
| grid order, zoom 16, frozen | P 8.38, S1 8.35, S2 8.34, D 8.38 | 0% |
| scattered order, zoom 4, frozen | S1 9.11, S2 9.12, D 9.17 | 1% |
| scattered order, zoom 16, frozen | S1 8.42, S2 8.78, D 8.90 | 4% |
| grid order, zoom 16, moving | P 23.94, S1 26.02, S2 50.77, D 31.19 | 77% **outside 15%** |
| scattered order, zoom 16, moving | S1 38.45, S2 51.71, D 27.08 | 34% **outside 15%** |
| million control, 45°, moving | M1 26.31, M2 19.87 | 14% |
| million control, sweep, moving | M1 26.02, M2 19.51 | 14% |
