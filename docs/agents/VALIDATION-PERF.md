# VALIDATION-PERF.md — perf gates

Part of the [validation index](VALIDATION.md); its rules for citing a
validator apply. Open it for a change to the perf gate, its baselines or a
capture script, or to a per-frame hot path. A row added here also adds its
name to this page's line in the index's area table.

For timing captures, read the first line of `quiet.report` for the verdict.
Under the [quiet-window guarantee](../../engine/tools/README.md#quiet-window-guarantee),
`GUARDED` permits measured activity overlapping seconds [600, 612) after each
runtime launch. Each `exempt` line shows a sample that may include unrelated
work. The guard adds no wait for a young session.

| Validator | Proves | Run | CI |
|---|---|---|---|
| Perf gate | measured frame-time cells against the most recent capture of the head's SKU on the `perf-baseline` branch whose `ref_ms` is within 1.20× of the head's (one slug spans runner classes, #3924), raw except calibration-scaled frame averages for measured classes in `CLASS_MATCH_SCALE_FROM`; report-less cells fail as infrastructure errors. A pull request goes red in three steps: a cell over the threshold against the stored capture, then a base-and-head pair measured on the same runner, then a second pair with the same cell over it. A pull request with no measured code (no build input, no file of the gate itself; `ci_scope.py`) stops after classification | `bash scripts/perf/perf_grid_matrix.sh` then `scripts/perf/compare_perf_runs.py` | perf-gate.yml |
| Perf controls | Gate classification, baseline resolution, exit mapping, writer and normalization | `bash scripts/fleet/tests/run_all.sh --only test_perf_gate_controls.py` | fleet-tests.yml |
| Interleaved stage capture | a PR's speed criterion, per GPU stage: base and head run interleaved over the configurations the plan names, inside one benchmark hold; `IRPerfGrid` configurations use its quick matrix, while `--target <demo> --stage <row>` configurations run one demo cell and fail if the named row is absent; a stage reads moved only when every head round lies outside every base round in every cell, in one direction; author and reviewer ownership follows [Timing captures](#timing-captures) | `python3 scripts/perf/stage_capture.py --base <checkout> --head <checkout> --config <name> [--target <exe>] [--stage <row>]... [--demo-arg <v>]... [--render-env NAME=VALUE]...`; procedure in [`scripts/perf/README.md`](../../scripts/perf/README.md) "Interleaved stage capture" | fleet-tests.yml runs the suite `test_stage_capture.py` |
| Capture evidence | every counted performance record carries a guarded verdict; diagnostics and set-aside records are visible but do not count; ratchet mode grades only new records and changed guard coverage | `python3 scripts/perf/capture_evidence.py <dir>...`; add `--against <ref>` for the ratchet | capture-evidence.yml; fleet-tests.yml runs `test_capture_evidence.py` |
| Perf gate (Windows ship host) | a head's frame-time cells against the hand-seeded `windows-x86_64-*` baseline on `perf-baseline`; cue-only, human- or architect-run | `ir-perf-grid --label <tag>` then `python3 scripts/perf/check_regression.py <baseline_root> <head_dir>` (`--strict-load` for the seed self-check); refresh and compare procedure in [`scripts/perf/README.md`](../../scripts/perf/README.md) (native Windows, fleet quiet) | none (no Windows runner) |
| Perf load gate | on the measured host classes only, a cell whose `load_ref_ms.before` (median of three samples) reaches its host class's threshold against the run floor is informational, never graded; `after` is never read; other hosts, macOS included, never grade on brackets. On the same classes, a regressed cell in `LOCKSTEP_CELLS` whose three listed UPDATE systems all slowed ≥ 1.05×, enough to account for the frame, is informational too, unless the pull request's diff touches what those systems are built from. Classes, thresholds, corpora and limits: [`scripts/perf/README.md`](../../scripts/perf/README.md) "Load gate" | `bash test/tools/normalization_test.sh`, `scripts/perf/tests/test_load_bracket_capture.sh` | fleet-tests.yml |
| Collider scaling | the two collision scans (`COLLISION_NOTE_PLATFORM`, `COLLISION_RESPONSE`) at 1,000 to 300,000 colliders in `IRCollisionOverlapDemo --scale-stress`: per cell, the mean, min, max and one-sided 95% upper bound of each system row's `Avg(ms)`, the scans' `rows=` / `pairs=` counters and the `SCALE_STRESS` line at both worker settings; a cell with no report, no over-cap marker and too few `Calls` is an error. The recorded table is [`docs/perf/collider-scaling.md`](../perf/collider-scaling.md), each row naming its host slug and commit | `python3 scripts/perf/collider_controls.py --release --output <dir> [--subset table\|control] [--cell <name>]`, bare (each run takes its own benchmark lease), on a release tree; suite `test_collider_controls.py` | fleet-tests.yml runs the suite; the measurement is authoring-time |
| Build time | how long one commit builds, per scenario (`configure`, `full`, `noop`, `relink`, `leaf`, `header`): wall and CPU seconds, peak process memory and the objects rebuilt, each in its own benchmark hold in a scratch worktree; a run that rebuilt the wrong number of objects is refused (`noop` and `relink` 0, `leaf` 1, `header` at least 395). Results and the base, head, base, head rule: [`docs/perf/build-time.md`](../perf/build-time.md) | `python3 scripts/perf/build_time.py --quiet-guard --label <name> --output docs/perf/build-time [--scenario <name>]`, bare (each scenario takes its own hold) | fleet-tests.yml runs the suite `test_build_time.py`; the measurement is authoring-time |

## Timing captures

The rule: a worker may run a timing capture that its accepted plan names, on
any host, with the quiet guard enabled for that one command. Only a record
accepted by **Capture evidence** counts; every other outcome is re-run or
reported, never substituted into the criterion. These defaults are owner-
changeable:

- Raise the guard through the capture tool's `--quiet-guard` flag or
  `ir-acquire --quiet-guard benchmark`, never a session-wide export and never
  for a capture absent from the plan. Human and owner-directed architect
  sessions may also run captures; no other dispatched role raises the guard.
- An unguarded profile is a diagnostic. It needs no plan and is not evidence.
- Stop when the host budget is spent, the drain is refused, or quiet status is
  disabled. Do not drop the guard, widen the criterion, or change the switch.
- A reviewer grades the committed or attached record and does not run it again.
- The macOS idle lane remains separate: its clean report is evidence under its
  own host witness, and a `fleet:needs-perf-capture` request belongs to that
  lane until the owner or an architect moves it into a worker's plan.

A plan naming a capture states the tool and complete guarded command; host,
build type, and commit for every side; guarded-run count and expected minutes
of closed dispatch within the budget (or the owner's approval for more); the
reading that passes; and the record destination. One outer hold covers one
record directory: `unknown` runs beneath its `quiet.report` take that verdict.
