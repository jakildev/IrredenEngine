# lua_perf_grid config parity: perf capture

`IRLuaPerfGrid` now reads the `perf_grid` config table, so its scene changes
from spacing 2 / wave amplitude 6 to the `IRPerfGrid` scene (spacing 1 /
amplitude 5). This directory holds the before/after `--target both` captures:
a fresh `IRLuaPerfGrid` baseline, with `IRPerfGrid` as the unchanged control.

## Method

- Host `darwin-arm64-m4-max-m4-max` (M4 Max, `macos-debug`, Metal), on AC
  power, display awake. Every cell log reads `Discovered 1 display` and
  `paced at 120 Hz`.
- Arms: `pre` = `1fb4811a1` (master, the change's parent) and `post` =
  `a6abbe3b9` (the change). Both arms were built in one worktree with
  `fleet-build --target ir_ref_bench / IRPerfGrid / IRLuaPerfGrid`.
- `ir-perf-grid --target both` uses the default 12-cell matrix at 300
  frames per cell for each target. Rounds were interleaved as pre, post,
  pre, post. Only exit-0 runs were kept. Retries replaced four other runs:
  three exited 76 (`QUIET-BREACH`, renamed `.contaminated` by the tool) and
  one exited 75.
- Each directory holds the run's `manifest.json` plus one `profile_report`
  per cell. Run logs are not included.

| dir | sha | started (UTC) | `ref_ms` |
|---|---|---|---|
| `pre-r1` | `1fb4811a1` | 2026-12-10T19:18:48Z | 59.49 |
| `post-r1` | `a6abbe3b9` | 2026-12-10T19:22:16Z | 59.30 |
| `pre-r2` | `1fb4811a1` | 2026-12-10T19:28:37Z | 59.60 |
| `post-r2` | `a6abbe3b9` | 2026-12-10T19:34:55Z | 61.42 |

## Results

- **Matched cells:** `scripts/perf/lua_cpp_parity.py <dir>` reports
  `matched cells: 12   cpp-only: 0   lua-only: 0` for all four runs.
- **`IRPerfGrid` control:** `check_regression.py`, with `pre-r1` as the
  seed baseline, passes on the C++ rows of both `post` runs. The worst
  mean frame-avg delta is -2.5%, against a 10% bound. Visible voxels per
  cell agree within 10. Same-commit `pre-r2` against `pre-r1` also passes.
- **`IRLuaPerfGrid` moves by design:** the visible-voxel counts now equal
  the `IRPerfGrid` counts cell for cell. Only `zoom=8,sub_mode=full` moves
  frame avg past the 10% bound: it goes from 10.91 to 13.68 ms (+25.4%),
  the same as the C++ cell at 13.55 ms. The parity ratio for that cell
  goes from 0.81x to 1.01x. Before the change, the Lua scene drew about
  half as many visible voxels at zoom 8.

Frame avg is present-paced at 120 Hz over a 4–9 ms GPU envelope. The
`IRPerfGrid` envelope moves -10% to +15% between arms, though its code did
not change, so the GPU column below is for information and is not graded.


### IRPerfGrid

| cell | frame avg pre (r1, r2) | frame avg post (r1, r2) | Δ mean | GPU envelope pre → post | visible voxels pre → post |
|---|---|---|---|---|---|
| `zoom=1,sub_mode=full` | 10.80 (10.77, 10.84) | 10.87 (10.97, 10.76) | +0.6% | 4.95 → 4.45 (-10%) | 36658 → 36659 |
| `zoom=1,sub_mode=none` | 10.88 (11.01, 10.76) | 10.85 (10.98, 10.72) | -0.3% | 4.22 → 4.53 (+7%) | 30569 → 30568 |
| `zoom=1,sub_mode=position_only` | 10.95 (10.71, 11.19) | 11.07 (11.21, 10.93) | +1.1% | 4.19 → 3.97 (-5%) | 36661 → 36665 |
| `zoom=2,sub_mode=full` | 10.77 (10.76, 10.79) | 10.80 (10.78, 10.82) | +0.2% | 4.30 → 4.95 (+15%) | 28988 → 28993 |
| `zoom=2,sub_mode=none` | 11.00 (10.87, 11.14) | 10.73 (10.73, 10.72) | -2.5% | 4.26 → 4.48 (+5%) | 30565 → 30565 |
| `zoom=2,sub_mode=position_only` | 10.90 (11.08, 10.72) | 10.79 (10.86, 10.73) | -1.0% | 4.25 → 4.52 (+6%) | 36659 → 36661 |
| `zoom=4,sub_mode=full` | 10.78 (10.80, 10.75) | 10.73 (10.73, 10.73) | -0.4% | 5.13 → 5.14 (+0%) | 28286 → 28291 |
| `zoom=4,sub_mode=none` | 10.80 (10.75, 10.86) | 10.85 (10.89, 10.81) | +0.4% | 4.62 → 4.29 (-7%) | 28919 → 28922 |
| `zoom=4,sub_mode=position_only` | 10.78 (10.72, 10.83) | 11.00 (11.11, 10.88) | +2.0% | 4.83 → 4.56 (-6%) | 35336 → 35338 |
| `zoom=8,sub_mode=full` | 13.48 (13.41, 13.56) | 13.55 (13.55, 13.55) | +0.5% | 9.02 → 9.04 (+0%) | 40628 → 40631 |
| `zoom=8,sub_mode=none` | 10.79 (10.74, 10.84) | 10.91 (10.98, 10.85) | +1.2% | 4.75 → 4.82 (+2%) | 19319 → 19310 |
| `zoom=8,sub_mode=position_only` | 10.92 (10.87, 10.97) | 11.00 (11.01, 10.98) | +0.7% | 4.56 → 4.59 (+1%) | 27710 → 27704 |

Worst mean frame-avg delta: -2.5%.

### IRLuaPerfGrid

| cell | frame avg pre (r1, r2) | frame avg post (r1, r2) | Δ mean | GPU envelope pre → post | visible voxels pre → post |
|---|---|---|---|---|---|
| `zoom=1,sub_mode=full` | 11.09 (10.94, 11.23) | 10.98 (10.79, 11.18) | -0.9% | 4.26 → 4.28 (+0%) | 64299 → 36661 |
| `zoom=1,sub_mode=none` | 11.16 (11.12, 11.20) | 10.96 (10.75, 11.17) | -1.8% | 3.92 → 3.82 (-2%) | 61172 → 30573 |
| `zoom=1,sub_mode=position_only` | 11.14 (11.15, 11.13) | 11.02 (10.77, 11.28) | -1.0% | 3.39 → 3.75 (+11%) | 64283 → 36662 |
| `zoom=2,sub_mode=full` | 11.15 (11.10, 11.20) | 10.82 (10.79, 10.86) | -2.9% | 4.15 → 5.18 (+25%) | 57638 → 28993 |
| `zoom=2,sub_mode=none` | 11.16 (11.05, 11.27) | 10.82 (10.88, 10.77) | -3.0% | 4.02 → 4.30 (+7%) | 56964 → 30569 |
| `zoom=2,sub_mode=position_only` | 11.12 (11.16, 11.09) | 11.27 (11.40, 11.13) | +1.3% | 3.63 → 3.98 (+10%) | 60253 → 36669 |
| `zoom=4,sub_mode=full` | 11.19 (11.05, 11.33) | 10.83 (10.77, 10.89) | -3.2% | 4.40 → 4.95 (+12%) | 37527 → 28284 |
| `zoom=4,sub_mode=none` | 10.86 (10.93, 10.79) | 11.02 (11.00, 11.04) | +1.5% | 4.31 → 4.67 (+8%) | 26949 → 28935 |
| `zoom=4,sub_mode=position_only` | 10.96 (10.85, 11.08) | 10.91 (10.77, 11.06) | -0.5% | 4.52 → 4.78 (+6%) | 30956 → 35336 |
| `zoom=8,sub_mode=full` | 10.91 (10.90, 10.91) | 13.68 (13.67, 13.69) | +25.4% | 4.62 → 8.97 (+94%) | 19423 → 40634 |
| `zoom=8,sub_mode=none` | 11.02 (10.83, 11.21) | 11.07 (11.08, 11.06) | +0.5% | 3.90 → 4.32 (+11%) | 10981 → 19302 |
| `zoom=8,sub_mode=position_only` | 10.94 (10.98, 10.90) | 11.01 (10.96, 11.05) | +0.6% | 3.93 → 4.61 (+17%) | 13976 → 27705 |

Worst mean frame-avg delta: +25.4%.
