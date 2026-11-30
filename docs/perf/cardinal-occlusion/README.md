# Cardinal occlusion probes (issue #4955)

## Final Metal acceptance (2026-11-30 UTC)

Runtime: Codex, GPT-6. Host: Apple M4 Max, macOS, Metal, AC power at
100% charge. The implementation and fixtures tested here are source
`24c3ee47a90f59d594ab4150179716cc8e15e69d`, rebased onto parent
`3b420896e329b885c43628d1a91ed5a76c0ed007`. The parent contains both
`071e45b3f` and `906457d0a`, as amendment A3 requires. The rebased tree
matches the independent merge tree `915bc9bd6cc750c508ec1e0e31f8f71cc83b761e`.
The later evidence commit changes documentation only.

The current-frame depth prepass is exact in the identity fixtures and the
default-on gates pass. The cardinal GPU-envelope reduction meets criterion 7.
Native OpenGL remains explicitly open under #3544; shader twins and the Metal
image-binding contract are present, but source parity is not a GL runtime test.

### Identity, fire and default-on gates

| Check | Result |
|---|---|
| Phase-0 winner census, posted before implementation | 13,369 / 786,156 = 1.7006%; repeated on this source with 60 samples |
| IRPerfGrid settled, all subdivision modes and controls | 63/63, every row 100% match and max delta 0 |
| First rendered frame of 12 motion poses per mode | 36/36 on/off PNG pairs byte-identical; six clean launches |
| Positive fire: NONE | 23,816 chunk-only candidates → 12,591; 47.1% marginal rejection |
| Positive fire: FULL and POSITION_ONLY | 23,816 → 13,076 in each mode; 45.1% marginal rejection |
| Negative fire control, per-voxel refinement disabled | All modes retain 23,816; zero marginal rejection; expected verifier exit 1 |
| Million control, yaw 0, default cull | Visible 91,566 / 786,156 = 11.65%; Feeder 0; SunFaceAdmit 1,000,000 |
| All committed render sets | 404/404 across 13 demos, zero skips |
| `light-verify --if-changed` | All checks PASS |
| `cull-verify.py --no-build` | 12/12 exact poses and freeze guard PASS |
| `feeder-margin-verify.py --no-build` | Four adequacy comparisons: zero changed pixels; liveness: 411,800 changed pixels |
| Release parent/head publication screenshots | 7/7 byte-identical; both full-frame contact sheets inspected |

The motion contact sheets were inspected in all three modes. The initial
FULL/POSITION_ONLY motion frames contain the same thin geometry strip in both
arms; equality does not assert that those views fill the canvas. The complete
render suite uses each existing fixture's thresholds, so its 404 passes are
not a claim that every fixture is byte-exact. No existing reference PNG was
replaced. Seven new FULL labels implement the architect's ruling that FULL
pan views differ from NONE even on plain master.

Terminal job evidence (all `succeeded exit=0`):

| Work | Job |
|---|---|
| Head Debug targets and focused native tests' binary | `20261130T005920Z-build-93b1a3` |
| Head Release IRPerfGrid | `20261130T010121Z-build-bc46c5` |
| Parent Release IRPerfGrid | `20261130T020849Z-build-d85cef` |
| Settled identity | `20261130T010215Z-render-verify-f0bd23` |
| Default render sweep | `20261130T011008Z-render-verify-ecc37c` |
| Lighting | `20261130T020701Z-light-verify-0399bb` |

Six focused native tests passed without skips, including production Metal
compact and winner-count kernels. The fire harness passed 17 tests and the
render harness 127. Shader parity (175 GLSL, 162 Metal, five allowlisted),
standalone headers, Metal registry, scratch/save inventory, GLSL validation,
changed-file clang-format, full scripts Ruff and comment-reference checks
passed. Commands and counts are in the archived `checks.json`.

### Release pairs and noise bounds

Each arm is a separate `scripts/perf/repeat_profile.py --repeats 1` launch
using an immutable Release runtime snapshot. The source checkout matches that
arm so each manifest records its actual clean source SHA. Every accepted run
records AC power, `QUIET=guarded`, a fresh report, `RESULT=CLEAN`, 300 frames,
and valid GPU-envelope samples with no invalid samples. Binary SHA-256:

- Parent: `aa22e0d3d6b3d1b66139852e7917e5f319eb616d80f60e1072e70df59a319e9b`
- Head: `9fdbb99ba8f7cba909916dc2732d53d56544f8f52e9143132dbfccbc8791b867`

For the cardinal scene, five batches each contain three interleaved
parent/head pairs: **15 pairs, 30 runs**. Yaw 45 and the moving 64³ default
scene each have five pairs. All 50 accepted runs are retained. The
[per-batch GPU table](metal-acceptance-2026-11-30-gpu-pairs.md) gives each
arm's median and mean for A3. These medians are across run-average GPU
envelopes, not individual GPU-frame samples; the profile report exposes
GPU average/min/max, not a per-frame median. Single-run control batches
therefore have equal median and mean.

| Scene | Parent GPU mean / median ms | Head GPU mean / median ms | Parent / head frame mean ms | Frame mean ratio |
|---|---:|---:|---:|---:|
| Million, yaw 0 | 18.186 / 17.536 | 10.996 / 11.008 | 18.816 / 11.645 | 0.619 |
| Million, yaw 45 | 7.741 / 7.752 | 8.134 / 7.772 | 8.638 / 9.044 | 1.047 |
| Moving 64³, zoom 1, overlay on | 4.201 / 4.246 | 4.133 / 3.952 | 9.058 / 8.996 | 0.993 |

At yaw 0, the paired mean GPU reduction is **7.189 ms** (paired SD
2.291 ms). Its one-sided 95% lower bound is **6.147 ms**, using
`mean(reduction) - t(0.95, 14) * sd / sqrt(15)`. Treating the five batch
means as the independent observations gives a lower bound of **5.802 ms**.
Both meet the required positive bound and the paired mean exceeds 4.0 ms.
One guarded parent run was slow (27.120 ms frame, 26.476 ms GPU envelope);
it is retained in every aggregate. The cardinal frame mean improves 38.1%.

For no regression, frame mean/p50/p95/p99 and steady-frame mean all pass
the 1.10 point-ratio limit. The largest ratio is 1.078 at yaw-45 frame p99
(9.308 → 10.038 ms); the moving-scene maximum is 1.005 at frame p99
(12.418 → 12.484 ms). No variance fallback is used for a frame row.
The [comparison JSON](metal-acceptance-2026-11-30.json) contains every
`base_runs`/`head_runs` array, paired SD and confidence calculation.

The million arguments were:

```text
--config-preset configs/perf/million-profiling-off.lua --wave-freeze --no-overlay --pivot-origin --auto-profile 300 --yaw 0
--config-preset configs/perf/million-profiling-off.lua --wave-freeze --no-overlay --pivot-origin --auto-profile 300 --yaw 0.785398163
```

The small-scene arguments were exactly
`--grid-size 64 --zoom 1 --auto-profile 300`: moving wave and overlay on.
The issue-specific Release matrix replaces the generic optimization matrix
for this acceptance pass; no further runtime changes were made after these
measurements.

Three contaminated launches are excluded and retained: one optional parent
stage diagnostic and two timing attempts. A head breach caused both arms of
that pair to be excluded and repeated; a parent breach caused its incomplete
pair to be repeated. Only guard verdicts caused exclusions. No clean outlier
was removed and no guard was disabled.

### Optimization review and reproducible artifacts

The clean 60-frame head stage diagnostic measures GPU stage 1 at 4.370 ms,
election at 0.522 ms, stage 2 at 0.513 ms and sun faces at 3.101 ms. Stage 1
and sun faces remain the largest individually measured stages. The sum of
instrumented stage windows exceeds the independently measured GPU envelope;
it is not used to reconstruct frame time. The retained post-raster Hi-Z
system costs 0.011 ms CPU per call, but its GPU cost is not separately
isolated. This pass leaves that public system intact and claims no additional
optimization from removing it.

The [raw evidence archive](metal-acceptance-2026-11-30.tar.gz) contains the
reports, manifests, accepted and excluded logs, motion and publication hashes,
terminal job records, check record and analysis script. It excludes binaries,
CMake caches and raw image files. Extract it under `build/` to restore
`build/4955-evidence/`, then run:

```sh
python3 build/4955-evidence/analyze_pairs.py
```

The historical checkpoints below describe earlier sources and blocked
attempts; they are not the final acceptance results above.

## Historical preliminary probes

These are preliminary Metal reports from an Apple M4 Max on AC power,
2026-11-16. Both accepted runs exited cleanly with `QUIET=guarded` under
`fleet-run`. They do **not** satisfy the final paired-performance or image
identity gates. A prior contaminated run was excluded.

## Phase 0

Source: `49605bbe460e1075b7236b269aab7c7c4a215efa` (winner census on
`345dbbf251fe6b78a2e5af80c0c24479493d664f`). Release IRPerfGrid:

```sh
fleet-run --release --timeout 60 IRPerfGrid --config-preset configs/perf/million.lua --auto-profile 60 --yaw 0 --wave-freeze --no-overlay --count-voxel-winners
```

`phase0-winner-census.txt` records 59 completed samples: 786,156 admitted
candidates and 13,369 distinct winners each time (1.7006%). The feasibility
count gate passes. The diagnostic forces election and adds a census kernel;
its timing rows are **not** a performance baseline. The count result was
[posted before implementation](https://github.com/jakildev/IrredenEngine/issues/4955#issuecomment-6920265321).

## Prototype probe

```sh
fleet-run --release --timeout 60 IRPerfGrid --config-preset configs/perf/million.lua --auto-profile 60 --yaw 0 --wave-freeze --no-overlay --occlusion-cull
```

`prototype-cull-probe.txt` is an early dirty-tree probe of the current-frame
implementation. It recorded 91,566 admitted election/color candidates
(11.65% of the 786,156 baseline); stage 1 still processes the full candidate
list. It is retained for diagnosis, not as final-head acceptance evidence:
there is no exact source/binary fingerprint for this prototype and no paired
control. Re-run on the committed head, collect image identity and the five
interleaved 300-frame Release pairs before claiming the performance gate.

## Current-master replay (2026-11-17)

The prototype was replayed on `44955ae9fc42a5877f885d284ab5914b5a6c1138`
as `c74ed7b958e254df02088be7c1bfdb18423534cf`. The replay preserves the
rotating-path tested-placement latch and stand-down, static-resident fixture,
and fog settings that landed after the prototype's original base.

The Debug build of IRPerfGrid, IRShapeDebug and IrredenEngineTest succeeded
(`20261117T221339Z-build-c4443c`); a second build of IRCanvasStress, IRFogDemo
and IRLightingSdfBlocker succeeded (`20261117T222647Z-build-4b99fa`). Six
focused native tests passed with no skips and `RESULT=CLEAN`, including the
production Metal compact and winner-count kernels. Shader parity and header
checks passed. The fire harness's 17 tests and core render harness's 96 tests
passed. Six additional demo-argument mock tests fail on both this tree and
the base: their subprocess mock records the macOS display preflight as a
demo launch.

The candidate identity job `20261117T221900Z-render-verify-b3194e` completed
all 63 checks, **53 passing and 10 failing**. Its table is retained in
`metal-resume-identity-2026-11-17.txt`. No reference images were changed:

- All NONE and POSITION_ONLY cull-off/on rows matched the existing reference
  exactly, as did the NONE chunk-only control.
- FULL's `zoom4_pan` and `zoom4_rot_pan` differ from the NONE references in
  both arms, with matching aggregate metrics. This does not yet prove the
  arms are identical. Capture the base's FULL frames under new labels rather
  than overwrite the existing NONE references.
- Both static-cycle arms fail their three rotated rows. Their cardinal rows
  pass. The cull-off control needed to distinguish a regression from baseline
  drift could not run; the earlier host preflight used an existing binary
  and is not a rebuilt base control.

The next control launch reported `Discovered 0 display monitors` and
`com.apple.hiservices-xpcservice` connection errors:

```sh
fleet-run IRPerfGrid --auto-screenshot 48 --mode voxel_set --no-overlay --subdivision-mode none --wave-freeze --static-cycle --no-static --no-occlusion-cull > /tmp/pool-7-4955-static-off.log 2>&1
```

No captures or clean-exit result were produced by that control. The launch
was not retried. Process inspection (`ps -axo pid,ppid,command`) and a single
attempt to terminate the logged child (`kill -TERM 15703`) were denied with
`operation not permitted`. The handoff records the still-unconfirmed child
cleanup; this is an environment/permissions block, not passing evidence.

The replay also encountered an overlap with PR #5131's GLSL helper insertion
beside the replaced occlusion comment. Retaining the accurate common comment
prefix allows both shader bodies to three-way merge while retaining both
mechanisms. The full publication overlap gate still needs a final-head run.

## Current-master identity replay (2026-11-29)

Source `5fde2b038d5670c10d5343134adc7a2950cb816e` replays the prototype on
`c8891cc956d8e6e7238f6d074f4bc93ef38fb180`. The merged per-axis dispatch
helper and current-frame occlusion function both remain present. The rebased
tree equals the independent three-way merge tree. Runtime: Codex,
GPT-6 Astra; host: Apple M4 Max, macOS, Metal, Debug.

The architect's subsequent same-host base/off/on control established that
FULL needs its own reference labels. Seven new `full_*` references were
captured on this rebased source with the cull disabled; no existing PNG was
replaced. The static-cycle reference repair is already in the new base.
The settled command was:

```sh
fleet-jobs start render-verify --name 4955-settled -- --target IRPerfGrid --no-build
```

Terminal wait: `20261129T224727Z-render-verify-961953 succeeded exit=0`.
**All 63 checks pass at 100% match, max delta 0**, including NONE, FULL,
POSITION_ONLY, the NONE chunk-only arm, and both static-cycle arms.

Each mode also ran both arms of the following capture, with `MODE` expanded
to `none`, `full`, or `position_only` and `CULL` expanded to
`--no-occlusion-cull` or `--occlusion-cull`:

```sh
fleet-run IRPerfGrid --auto-screenshot 10 --mode voxel_set --no-overlay --wave-freeze --subdivision-mode MODE --occlusion-motion CULL
```

All six launches exited 0 with `RESULT=CLEAN`. All **36 on/off PNG pairs are
byte-identical**: twelve poses per mode, including the first frame after the
large jump, zoom changes and cardinal snaps. The full-frame contact sheet
was visually inspected. Frames are 2560×1440 for a 1280×720 canvas.
`metal-motion-2026-11-29.json` records every SHA-256 pair;
`metal-identity-2026-11-29-logs.tar.gz` retains the six capture logs, settled
verifier log and terminal job records. Debug IRPerfGrid binary SHA-256:
`154d9da1fcabb6988aad74f87868589250da1db0b13d58332f9a1e5e22fa4060`.

The Debug build jobs `20261129T222955Z-build-53fd55`,
`20261129T224741Z-build-91de31`, and `20261129T225201Z-build-ad41a7`, plus
Release IRPerfGrid job `20261129T225003Z-build-046def`, all reached terminal
`succeeded exit=0`. Six focused native census/compact tests passed with no
skips. The fire harness's 17 unit tests and render harness's 127 unit tests
passed. Shader parity, standalone headers, Metal registry, GLSL validation
and affected-script Ruff checks passed. These do not replace native fire or
performance acceptance.

Two later operations were blocked:

```sh
python3 scripts/occlusion-fire-verify.py --no-build
```

The first arm waited through the 600-second benchmark queue bound, then
returned `QUIET-REFUSED 896d1d39-4670-415a-987a-76e661a1e2ae pid=50166
state=busy age=3444s`, `QUIET=refused`, and
`RESULT=HOST-NOT-QUIET exe=IRPerfGrid exit=75`; the verifier exited 1.
That witness belongs to another worker. This establishes no fire result.

```sh
fleet-jobs start render-verify --name 4955-defaults -- --all --json-out /private/tmp/fleet-pool-4/4955/default-render-results.json
```

The fleet job policy rejected the output path with exit 2:
`fleet-jobs: --json-out value '/private/tmp/fleet-pool-4/4955/default-render-results.json' is not allowed`.
No job was created and this blocked operation was not retried.

## Historical validation handoff

Earlier, on November 16, the display slept before image verification. Detached job
`20261116T153050Z-render-verify-3f76d6` and the post-wake-attempt job
`20261116T153144Z-render-verify-f66495` both exited 69 before capture:
`CoreGraphics online=1 awake=0 NSScreen=1; the engine will discover 0 monitors`.
No reference image was updated by those attempts. The November 29 captures
ran with the Aqua display awake; the former display block is resolved.

At that checkpoint only the settled and first-frame motion gates were complete.
The final Metal acceptance section above supersedes its remaining native
validation and performance handoff. OpenGL native coverage remains pending on
its own host (#3544).
