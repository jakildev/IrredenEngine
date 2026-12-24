# Presented-window Metal frame overlap

This record measures the default Metal frame-overlap path in a presented,
background window. The million control kept GPU work in flight on every
eligible steady frame, but its overlap arm's input-latency mean and p99 both
landed above the blocking arm's five-round spread. The CPU-bound arm kept its
mean inside the blocking spread while its p99 landed just above it. The
[drawable-wait record](../drawable-wait/README.md) measures the presented
`nextDrawable()` wait and rejects subtracting it from the CPU estimate as the
correction; the [diagnosis](../presented-diagnosis/README.md) and
[correction](../presented-correction/README.md) records follow it.

## Provenance and method

- Source: `447311c61b976a9cab6deb65e245bb3a97d438e2`.
- Release binary SHA-256:
  `70f95dfe6914fe6518dc5f5852faa82b264c95334da0938a1edf0275e5c22752`.
- Host: Apple M4 Max, 14 CPU cores, 36 GB RAM, macOS 27.2.1, Metal.
- Window: `--window-mode background`; every launch observed one online,
  awake display and one `NSScreen`.
- Order: blocking then overlap, repeated for five pairs per scene. A pair
  contaminated by another fleet owner was discarded in full and rerun.
- Validity: all 20 retained manifests record `quiet=guarded`, `clean=true`,
  Release, the same source commit and the same binary fingerprint. Every
  retained log ends in `QUIET=guarded` and `RESULT=CLEAN`.
- Statistics: each cell is the mean across the five run-level readings, with
  the five-round minimum–maximum in parentheses. The GPU-work share pools the
  eligible steady frames and also gives the per-round percentage spread.

The raw reports, logs, summaries and manifests are under [raw](raw/). The
machine-readable aggregate is [comparison.json](comparison.json).

## Results

| Scene | Arm | Steady frame mean ms | `frame_start_to_submit_ms` mean | `input_to_present_ms` mean | `input_to_present_ms` p99 | Steady starts with GPU work | Max frames in flight | Updates / rendered frame | `skippedFrames` |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Million control | Blocking | 11.660 (11.590–11.720) | 0.447 (0.423–0.477) | 15.042 (15.009–15.078) | 23.465 (23.237–23.620) | 0/1120, 0.00% (0.00–0.00%) | 0 (0–0) | 0.700 (0.700–0.700) | 0.000 (0.000–0.000) |
| Million control | Overlap | 11.594 (11.460–11.790) | 0.907 (0.488–1.471) | 15.457 (15.071–15.993) | 23.968 (23.060–25.172) | 1120/1120, 100.00% (100.00–100.00%) | 1 (1–1) | 0.700 (0.700–0.700) | 0.000 (0.000–0.000) |
| CPU-bound | Blocking | 11.740 (11.260–12.610) | 8.457 (8.142–8.914) | 15.631 (15.516–15.837) | 21.710 (21.536–21.987) | 0/1125, 0.00% (0.00–0.00%) | 0 (0–0) | 0.740 (0.700–0.800) | 0.000 (0.000–0.000) |
| CPU-bound | Overlap | 11.868 (11.460–12.890) | 8.566 (8.390–9.095) | 15.663 (15.565–15.977) | 22.040 (21.681–22.687) | 0/1125, 0.00% (0.00–0.00%) | 0 (0–0) | 0.740 (0.700–0.800) | 0.000 (0.000–0.000) |

The comparison required by #5281 uses the overlap arm's five-round mean
against the minimum and maximum of the blocking arm's five run-level values:

| Scene | Metric | Blocking spread | Overlap mean | Within spread? |
|---|---|---:|---:|---|
| Million control | `input_to_present_ms` mean | 15.009–15.078 ms | 15.457 ms | **No** |
| Million control | `input_to_present_ms` p99 | 23.237–23.620 ms | 23.968 ms | **No** |
| CPU-bound | `input_to_present_ms` mean | 15.516–15.837 ms | 15.663 ms | Yes |
| CPU-bound | `input_to_present_ms` p99 | 21.536–21.987 ms | 22.040 ms | **No** |

The million overlap arm starts 100% of eligible steady frames with GPU work
in flight, exceeding the 90% requirement. Because three latency statements
read no, #5734 records the named presented-window term: `nextDrawable()` waits
inside the interval accumulated into `MetalRenderImpl::m_cpuSeconds`.

## Commands

Million control, repeated in blocking/overlap order for rounds 1–5:

```text
python3 scripts/perf/repeat_profile.py --release --target IRPerfGrid --repeats 1 --timeout 120 --output <blocking-output> -- --auto-profile 300 --config-preset configs/perf/million-profiling-off-blocking.lua --yaw 0 --wave-freeze --no-overlay --pivot-origin --window-mode background
python3 scripts/perf/repeat_profile.py --release --target IRPerfGrid --repeats 1 --timeout 120 --output <overlap-output> -- --auto-profile 300 --config-preset configs/perf/million-profiling-off.lua --yaw 0 --wave-freeze --no-overlay --pivot-origin --window-mode background
```

CPU-bound scene, repeated in blocking/overlap order for rounds 1–5:

```text
python3 scripts/perf/repeat_profile.py --release --target IRPerfGrid --repeats 1 --timeout 120 --output <blocking-output> -- --auto-profile 300 --config-preset configs/perf/profiling-off-blocking.lua --yaw 0 --no-overlay --pivot-origin --worker-threads 0 --window-mode background
python3 scripts/perf/repeat_profile.py --release --target IRPerfGrid --repeats 1 --timeout 120 --output <overlap-output> -- --auto-profile 300 --config-preset configs/perf/profiling-off.lua --yaw 0 --no-overlay --pivot-origin --worker-threads 0 --window-mode background
```
