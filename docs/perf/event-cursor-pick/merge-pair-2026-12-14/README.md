# Event-cursor pick: pinned merge-pair qualification

Recorded by Codex (gpt-6-astra), 2026-12-14. This measures the final implementation
merged in [PR #5135](https://github.com/jakildev/IrredenEngine/pull/5135), using
the exact arms required by [A6 on #5002](https://github.com/jakildev/IrredenEngine/issues/5002#issuecomment-7687368749):

- Parent: `69a990038e67b436f013ea77b079e691d33315e5`.
- Head: `75d9d3e2edb990c5ccc0655b34999275dd5d7d74`.
- Separate source and build trees, same host and session. Both contain the
  Metal overlap merge `2baec91a2`; `metal_frame_overlap` remains at its default
  (`true`). Neither the evidence PR's base nor later master is a timing arm.
- Apple M4 Max, 14 CPU cores, macOS 27.2.1, Metal, AC power, offscreen window
  mode. Release, AppleClang 21, `-O3 -DNDEBUG`. Stage profiling is disabled by
  each scene's committed preset; full-frame GPU timestamps remain enabled.

[Build provenance](builds.json) records all six executable hashes and the
Release cache/source identity. The ShapeDebug and PerfGrid hashes still match
their timing manifests during pixel qualification.

## Timing result

Criteria 4 and 5 pass. Each cell is the arithmetic mean of five retained
run-level readings; delta is head minus parent, in milliseconds. A regression
must exceed its bound to fail. Negative deltas are not regressions; these
results do not establish a statistically significant improvement.

| Scene | Metric | Parent | Head | Delta | Allowed regression |
|---|---|---:|---:|---:|---:|
| Light | Input-to-present mean | 10.9638 | 10.5548 | -0.4090 | 1.098 |
| Light | Input-to-present p99 | 16.4138 | 15.5850 | -0.8288 | 1.700 |
| Million | Input-to-present mean | 15.6720 | 15.3286 | -0.3434 | 0.118 |
| Million | Input-to-present p99 | 24.9800 | 24.2234 | -0.7566 | 0.361 |
| CPU-bound | Input-to-present mean | 15.4038 | 15.3996 | -0.0042 | 0.140 |
| CPU-bound | Input-to-present p99 | 22.0468 | 22.1168 | +0.0700 | 2.119 |
| Million | Steady frame mean | 11.7660 | 11.6280 | -0.1380 | 0.160 |
| Million | GPU command-buffer span | 11.0618 | 11.0570 | -0.0048 | 0.031 |

The first seven bounds come from
[the committed input-latency baseline](../../input-latency/README.md#noise-bound).
Per A1, GPU time is `commandBufferSpans`, not `submit_to_present_ms`; its bound
is the largest minus smallest retained parent reading: `11.076 - 11.045 =
0.031 ms`. No bound was widened to match this session's noise.

CPU and GPU means are measured separately:

| Scene | CPU parent/head | GPU parent/head | Steady frame parent/head |
|---|---:|---:|---:|
| Light | 1.8380 / 1.8776 | 4.6706 / 4.2540 | 8.330 / 8.330 |
| Million | 1.1140 / 0.7370 | 11.0618 / 11.0570 | 11.766 / 11.628 |
| CPU-bound | 8.8258 / 8.8362 | 2.9866 / 3.1196 | 12.836 / 12.952 |

CPU is the `frame_start_to_submit_ms` mean. GPU spans cover all 300 valid
frames; latency and steady frame statistics exclude the first 75. Light and
CPU-bound runs have 225 latency samples; million runs have 224 because one
frame is still in flight at shutdown. Every retained run has 300 valid GPU
frames, 300 command buffers, `RESULT=CLEAN`, and `QUIET=guarded`.

These are still-cursor costs. Moving-cursor request-to-dispatch delay was
already measured with overlap enabled in
[the functional qualification](../qualification-2026-12-13.txt) (Debug,
`c31d419da`): 8.383 ms in one ShapeDebug sample, not a latency distribution.
The sample is cited from that 2026-12-13 functional qualification rather than
retained by A6.

## Reproduction and provenance

Build each pinned arm in its own checkout:

```sh
fleet-build --release --target IRShapeDebug IRPerfGrid IRCanvasStress
```

The actual builds ran through detached `fleet-build` jobs. Both terminal
`fleet-jobs wait --timeout 1 <job>` calls returned 0:

```text
fleet-jobs: 20261214T062724Z-build-b63b25 succeeded exit=0
fleet-jobs: 20261214T062831Z-build-dc9b8b succeeded exit=0
```

The first is head; the second is parent, with `IRREDEN_BUILD_DIR` selecting
the parent's independent Release tree. Staged runtime shaders were checked
against each pinned source tree; unused files left by an earlier head-tree
build were removed before measurement. Each manifest records the executable,
shader-tree, runtime-script, and configuration hashes.

Run the following driver once per arm and scene for each round. On the parent,
replace `--release` with `--build-dir <parent-worktree>/build-release`.
The wrapper calls this an explicit "debug tree", but the CMake cache and
manifest both identify it as Release.

```sh
python3 scripts/perf/repeat_profile.py --release --target TARGET --repeats 1 --timeout 120 --output OUTPUT -- SCENE_ARGS
```

| Scene | TARGET | SCENE_ARGS |
|---|---|---|
| Light | IRShapeDebug | `--auto-profile 300 --yaw 0 --zoom 1 --sdf-voxel-scene off --config-preset configs/perf/sdf-off.lua` |
| Million | IRPerfGrid | `--auto-profile 300 --config-preset configs/perf/million-profiling-off.lua --yaw 0 --wave-freeze --no-overlay --pivot-origin` |
| CPU-bound | IRPerfGrid | `--auto-profile 300 --config-preset configs/perf/profiling-off.lua --yaw 0 --no-overlay --pivot-origin --worker-threads 0` |

These are baseline scenes (a)–(c) without changed workload arguments. Both
demos use a 1280×720 game resolution and initial window. Million renders the
100³ voxel-set control, zoom 4, wave frozen; CPU-bound uses the 64³ per-cell
wave with all systems inline. Both PerfGrid scenes retain the committed sun,
AO, light volume, and single emissive light settings. Exact configuration
hashes and workload/entity counts are in the manifests and reports.

The light fixture contains the default voxel-pool/SDF shape rows, LOD and
rotated-shape fixtures, and floor, with one emissive light, AO and sun shadows.
The profile's total entity counts are identical in every retained pair:
251 for light, 1,000,200 for million (1,000,000 workload voxels), and 262,344
for CPU-bound (262,144 workload voxels). Both PerfGrid fixtures use one
emissive light and sun direction `(0.35, 0.85, -0.4)`.

Rounds visit light, million, CPU-bound. Arm order is head/parent in rounds
1, 3 and 5, parent/head in rounds 2 and 4. The first million pair in round 3
was discarded: parent reported `QUIET=breach`, `RESULT=CONTAMINATED`, exit 76.
Both members were repeated as `head-million-3-retry` and
`parent-million-3-retry`; the clean but unpaired original head is excluded.
All 32 attempts are retained under [timing/](timing/), with the 30 accepted
run names and derived values in [qualification.json](qualification.json).
The raw reports preserve per-frame series. Only machine-local path prefixes
were replaced with `<head-worktree>`, `<parent-worktree>`, `<evidence>`, and
`<user-home>`; readings and hashes are unchanged.

## Pixel qualification

All six pinned Release suites pass, with no skipped or failing rows. The
reference preset is named `macos-debug`; each result record independently
identifies its executable build as Release.

| Fixture | Parent checks | Head checks | Paired frame rows | Maximum parent/head delta |
|---|---:|---:|---:|---:|
| IRShapeDebug | 190/190 PASS | 190/190 PASS | 182 | 0 |
| IRCanvasStress | 59/59 PASS | 59/59 PASS | 36 | 0 |
| IRPerfGrid | 63/63 PASS | 63/63 PASS | 63 | 0 |
| CanvasStress nine-yaw | 9 captures, CLEAN | 9 captures, CLEAN | 9 | 0 |

[The six result records](render-runs.json) link the per-row JSON. The suite
pair audit covers 281 frame rows and 31 structural rows:

- 245 frame rows match byte-identical committed references exactly on both
  arms. Their common reference SHA-256 is the transitive equality proof.
- 36 ShapeDebug frame rows have tolerated differences from those references
  on both arms. Their archived captures reproduce each full sweep's recorded
  match percentage, maximum delta and PSNR, and compare directly at maximum
  delta 0. These are inherited reference differences, not failing checks;
  the report does not claim that every reference comparison has delta 0.
- All 31 structural rows have identical metrics after removing only the
  machine-local image path.

[The pair audit](pixel-pair.json) records every row, proof method and hash.
[The published capture pairs](https://github.com/jakildev/IrredenEngine/tree/d52d39f5f1268d2eb7a44904b33d32b1600392d7/docs/pr-screenshots/codex/5002-merge-pair-evidence) retain all 36 nonzero-reference
ShapeDebug pairs and all nine yaw pairs, with decoded RGB hashes, dimensions,
fixture arguments and capture ordering. No reference images were changed.

The nine-yaw commands on both arms returned `RESULT=CLEAN`, exit 0. The
2560×1440 screenshots are RGB-identical in all nine comparisons.
[The yaw record](yaw-pairs.json) preserves each executed `render-compare.py`
command, exit 0, 100% match and maximum delta 0:

```sh
fleet-run --build-dir ARM/build-release IRCanvasStress --frozen-pose 0.47 --sweep-yaw 0 6.2831853 9 --auto-screenshot 6
python3 scripts/render-compare.py PARENT.png HEAD.png --json --per-pixel-tol 0 --threshold-match-pct 100 --threshold-max-delta 0
```

The pinned-tree verifiers ran in the foreground because the detached
`render-verify` job profile rejects `--build-dir`. The available console logs
are under [render/](render/), with trailing whitespace removed; readings and
verdicts are unchanged. Parent CanvasStress's
console exit was not recovered; its complete 59-PASS JSON was preserved.
The verifier emits that record only when all capture passes report clean
completion, and refuses a record after a crash, timeout or missing verdict.
`render-runs.json` records the missing console observation as null rather than
inventing an exit code.

A duplicate head ShapeDebug archive run was stopped with exit 130 after its
needed clean captures were retained. It is not counted as a complete suite;
the original 190-PASS records qualify both arms. Two parent SDF passes were
recaptured cleanly to preserve their images. Every reused image reproduces
its original full-sweep reference metrics. The [archive-repeat status](head-shape-archive-repeat-status.json)
records that exclusion.

The verifier needed a routing correction before these checks: `--build-dir`
previously selected the executable and screenshot search path but was omitted
from the child `fleet-run` command. The build step also ignored it. This PR
passes the selected directory to both operations. The engine binaries and
runtime assets remain those of the pinned commits. The optional `--capture-dir`
archives each clean pass before subsequent passes clear the live screenshots;
the archive tests cover full frames, crops and reference-update runs.

All six initial routing attempts are invalid evidence: the parent had no
default Debug build, while the head launched an older Debug executable and
looked for its screenshots in Release. They are excluded from qualification.
The new four-case routing regression test covers build/no-build and normal/reference-update paths in a directory
containing spaces; all four fail with the old implementation (missing
executable or missing captures).

```sh
python3 -m unittest discover -s scripts/tests -p 'test_render_verify*.py'
python3 scripts/render-verify.py --target TARGET --no-build --build-dir ARM/build-release --capture-dir ARCHIVE --json-out OUTPUT.json
```

The final harness source passes all 132 tests ([terminal output](validation-unit.log));
[the tested source hashes](validated-source-hashes.json) identify both changed files.
`ruff check --fix scripts/` and `ruff check scripts/` pass. The mandatory lighting
trigger check returned 0 and reported no changed path in its trigger surface,
so no lighting image run was required ([author-check output](validation-author.log)).
Its terminal job result was:

```text
fleet-jobs: 20261214T113519Z-light-verify-ebd965 succeeded exit=0
```

## Other criteria

Per A6, criteria 1–3, 6, 7, 9 and 10 use the merged
[PR #5898](https://github.com/jakildev/IrredenEngine/pull/5898) functional
qualification. The current assertion name is
`same_batch_move_press_is_current`. Criterion 7 uses `--legacy-view` for the
yaw-only editor checks, as required by A3. Paced OpenGL execution remains the
explicit residual [#5932](https://github.com/jakildev/IrredenEngine/issues/5932),
verified open during this session.
