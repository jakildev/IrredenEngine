# Metal perf_grid capture of master, with its noise bound

The recorded Metal capture that the single-source shader epic gates on
(`docs/design/single-source-shaders.md` § "The decision the spike must
answer", item 1). It is a pair of back-to-back default-matrix runs of one
clean `origin/master` commit on one macOS host, and the frame-time noise
measured between them.

noise bound: 4%

## Host and commit

| | |
|---|---|
| host slug | `darwin-arm64-m4-max-m4-max` (`host.json`) |
| hardware | Apple M4 Max, 14 cores, 36 GB |
| OS | macOS 27.2.1 (Darwin 27.2.0), on AC power |
| commit | `2ed93c669e734a9a095cd9290f6a24dddfcf3190` (`origin/master`), `git_dirty` false in both manifests |
| build | `macos-debug` preset; `IRPerfGrid` and `ir_ref_bench` built by `fleet-build` |
| matrix | default: 12 cells of `IRPerfGrid`, 300 frames each |
| calibration | cached median `ref_ms` 60.892; baseline run 60.91, selfcheck run 60.49 |
| display | every cell log reads `Discovered 1 display monitors` and `paced at 120 Hz` |

## Commands

From the worktree at that commit:

```bash
fleet-build --target ir_ref_bench
fleet-build --target IRPerfGrid
ir-host-probe --refresh
caffeinate -d -i ir-perf-grid --label baseline     # 2026-12-10T03:27:50Z – 03:29:15Z
caffeinate -d -i ir-perf-grid --label selfcheck    # 2026-12-10T03:29:20Z – 03:30:45Z
```

`caffeinate` keeps the display awake: with the display asleep the offscreen
loop never advances, or falls back to 60 Hz pacing without saying so.

Both runs held the guarded quiet window, and every cell is `RESULT=CLEAN`.
An earlier baseline attempt at 03:16Z was marked contaminated by the guard
(`QUIET-BREACH`: one session ended mid-run and two parkers did not cover the
window). `ir-perf-grid` set that run aside before any reading was taken, so
both committed runs are the first guarded pair. No pair was picked from
several.

Each run directory is the `ir-perf-grid` output without `*.log` and
`.cell_marker`; `host.json` is the manifests' `calibration.host_fingerprint`
(identical in both runs).

## Self-check

```bash
mkdir -p <scratch>/seed
cp -R docs/perf/single-source-shaders/2ed93c669/baseline <scratch>/seed/darwin-arm64-m4-max-m4-max
python3 scripts/perf/check_regression.py --strict-load <scratch>/seed docs/perf/single-source-shaders/2ed93c669/selfcheck
```

Exit 0, with:

```
check_regression: PASS — no cells regressed (raw, load_factor 0.99×).
```

All 12 cells were graded: the slugs match, and no cell is load-flagged. A
macOS slug is never load-classified, so `--strict-load` grades the pair raw
at the 10% threshold, and the self-check is the only load detector on this
host.

## Per-cell frame timing

`python3 scripts/perf/compare_perf_runs.py docs/perf/single-source-shaders/2ed93c669/baseline docs/perf/single-source-shaders/2ed93c669/selfcheck`,
frame timing section (baseline → selfcheck, ms):

| cell | avg | p99 |
|------|-----|-----|
| `target=IRPerfGrid,zoom=1,sub_mode=full,sub_base=1` | 10.75 → 10.97 (+2.0%) | 11.40 → 12.44 (+9.1%) |
| `target=IRPerfGrid,zoom=1,sub_mode=none,sub_base=1` | 10.87 → 10.78 (-0.8%) | 15.71 → 11.56 (-26.4%) ↓ |
| `target=IRPerfGrid,zoom=1,sub_mode=position_only,sub_base=1` | 11.16 → 10.80 (-3.2%) | 19.17 → 12.59 (-34.3%) ↓ |
| `target=IRPerfGrid,zoom=2,sub_mode=full,sub_base=1` | 10.77 → 10.86 (+0.8%) | 12.32 → 13.60 (+10.4%) ⚠ |
| `target=IRPerfGrid,zoom=2,sub_mode=none,sub_base=1` | 10.68 → 10.70 (+0.2%) | 11.25 → 11.38 (+1.2%) |
| `target=IRPerfGrid,zoom=2,sub_mode=position_only,sub_base=1` | 10.84 → 10.84 (+0.0%) | 11.59 → 23.87 (+106.0%) ⚠ |
| `target=IRPerfGrid,zoom=4,sub_mode=full,sub_base=1` | 10.76 → 10.77 (+0.1%) | 11.96 → 11.01 (-7.9%) ↓ |
| `target=IRPerfGrid,zoom=4,sub_mode=none,sub_base=1` | 10.74 → 10.82 (+0.7%) | 11.06 → 12.37 (+11.8%) ⚠ |
| `target=IRPerfGrid,zoom=4,sub_mode=position_only,sub_base=1` | 10.83 → 10.81 (-0.2%) | 12.95 → 15.14 (+16.9%) ⚠ |
| `target=IRPerfGrid,zoom=8,sub_mode=full,sub_base=1` | 13.33 → 13.47 (+1.1%) | 15.57 → 26.64 (+71.1%) ⚠ |
| `target=IRPerfGrid,zoom=8,sub_mode=none,sub_base=1` | 10.80 → 10.85 (+0.5%) | 15.61 → 19.62 (+25.7%) ⚠ |
| `target=IRPerfGrid,zoom=8,sub_mode=position_only,sub_base=1` | 10.84 → 11.07 (+2.1%) | 19.54 → 26.07 (+33.4%) ⚠ |

The largest frame `avg` difference is 3.23% (`zoom=1,sub_mode=position_only`,
11.16 → 10.80 ms), rounded up to the 4% bound. The ⚠ and ↓ marks are the
comparison script's 10% / 5% markers on `p99`. The gate does not grade `p99`.

## How a later head is read against this

On a host with the same slug, run three back-to-back default matrices: base,
base again, then head. The reading counts only when the repeat sits inside
the 4% bound. When it does, every frame `avg` cell of the head must also sit
inside the bound.

## Limits of the bound

- It covers frame `avg` only. Same-commit `p99` moved by up to 106%, and the
  GPU frame envelope (the comparison's "GPU frame timing" section) by up to
  22% (`zoom=1,sub_mode=none`, 4.222 → 5.157 ms). Neither is a bounded signal
  on this host from one pair.
- The frames are paced at 120 Hz, and every cell averages 10.7–13.5 ms of
  frame time against a GPU envelope of 3.6–9.0 ms. A kernel change that
  moves GPU time without pushing a frame past its present slot may not move
  frame `avg` at all, so a head inside the bound is not proof that its GPU
  work is unchanged.
- The bound is one pair on one day. `ref_ms` is sampled once per run, before
  the first cell, and the per-cell `load_ref_ms` brackets do not see
  GPU-only contention on macOS.
