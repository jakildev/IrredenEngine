# VALIDATION-PERF.md — perf gates

Part of the [validation index](VALIDATION.md); its rules for citing a
validator apply. Open it for a change to the perf gate, its baselines or a
capture script, or to a per-frame hot path. A row added here also adds its
name to this page's line in the index's area table.

| Validator | Proves | Run | CI |
|---|---|---|---|
| Perf gate | measured frame-time cells against the most recent capture of the head's SKU on the `perf-baseline` branch whose `ref_ms` is within 1.20× of the head's (one slug spans runner classes, #3924), raw except calibration-scaled frame averages for measured classes in `CLASS_MATCH_SCALE_FROM`; report-less cells fail as infrastructure errors; the gate's own resolution / exit-mapping / branch-writer logic | `bash scripts/perf/perf_grid_matrix.sh` then `scripts/perf/compare_perf_runs.py`; `python3 scripts/perf/tests/test_baseline_layouts.py`, `scripts/perf/tests/test_baseline_writer.sh`, `bash test/tools/normalization_test.sh` | perf-gate.yml |
| Perf gate (Windows ship host) | a head's frame-time cells against the hand-seeded `windows-x86_64-*` baseline on `perf-baseline`; cue-only, human- or architect-run | `ir-perf-grid --label <tag>` then `python3 scripts/perf/check_regression.py <baseline_root> <head_dir>` (`--strict-load` for the seed self-check); refresh and compare procedure in [`scripts/perf/README.md`](../../scripts/perf/README.md) (native Windows, fleet quiet) | none (no Windows runner) |
| Perf load gate | on the measured host classes only, a cell whose `load_ref_ms.before` (median of three samples) reaches its host class's threshold against the run floor is informational, never graded; `after` is never read; other hosts, macOS included, never grade on brackets. Classes, thresholds, corpora and limits: [`scripts/perf/README.md`](../../scripts/perf/README.md) "Load gate" | `bash test/tools/normalization_test.sh`, `scripts/perf/tests/test_load_bracket_capture.sh` | perf-gate.yml "Gate controls" |
