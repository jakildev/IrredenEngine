# VALIDATION-RENDER.md — render gates

Part of the [validation index](VALIDATION.md); its rules for citing a
validator apply. Open it for a change to the render pipeline, a shader, the
cull, or a creation's committed reference shots, and before adding a harness
import or a default-off render feature. A row added here also adds its name to
this page's line in the index's area table.

| Validator | Proves | Run | CI |
|---|---|---|---|
| Render regression | a demo or editor's shots match committed references; manifests are discovered under `creations/demos/` and `creations/editors/`; a master-red row the PR did not move is graded per [AUTHOR-PIPELINE.md](AUTHOR-PIPELINE.md) § "Acceptance evidence"; SDF-silhouette movers use the [confinement rule](../design/sdf-receiver-geometry.md#sdf-silhouette-reference-movers-and-confinement); under `--all` a manifest's `sweep_backends` names the presets it gates — an undeclared preset reads `OUT-OF-SCOPE` (not run, non-failing), a declared one with no reference set reads `ERROR` | `render-verify` skill; `python3 scripts/render-verify.py --target <Creation>` (ignores `sweep_backends`; also the only path that blesses a new preset's set); `python3 scripts/render-verify.py --all [--json-out <path> \| --record-control \| --against-control]` | render-harness-tests.yml tests the harness itself |
| Render watch | the macOS master sweep schedules once, records valid controls, configures its build tree before the first sweep, keeps one red-row tracker, and reports red/failed/build-failed/overdue state | `bash scripts/fleet/tests/run_all.sh --only render_watch` and `bash scripts/fleet/tests/run_all.sh --only fleet_health` | fleet-tests.yml |
| Lighting regression | lighting-demo domain assertions and committed images remain valid after any non-Markdown engine, lighting-demo, render-harness, or build-system change; the author-side executor and inherited-row policy are in [AUTHOR-PIPELINE.md](AUTHOR-PIPELINE.md) § "Build and run" | `python3 scripts/light-verify.py --if-changed` (needs a display; image baselines currently exist for `macos-debug`) | render-harness-tests.yml tests the trigger and harness hermetically |
| Shader cold compile | every top-level GLSL program compiles and links cold (unique nonce, so the driver's disk cache misses) within the per-program budget, default 5 s | `python3 scripts/shader-compile-verify.py [--budget <s>] [<program>...]` (native Windows only; no other engine GL context live) | render-harness-tests.yml tests selection, include resolution and nonce placement hermetically |
| Metal shader compile | every top-level Metal program compiles through the runtime include resolver and `newLibrary`; zero programs and a missing Metal device fail | `python3 scripts/metal-shader-compile.py [--shader-dir <dir>]` (macOS only) | render-harness-tests.yml tests the wrapper hermetically |
| GLSL front end | every top-level GLSL program, include-flattened, is accepted by `glslangValidator` in OpenGL mode (stage from the `c_`/`v_`/`f_`/`g_` prefix); zero programs and a missing front end fail | `python3 scripts/glsl_front_end_lint.py [--shader-dir <dir>]` (needs `glslangValidator` on `PATH`) | glsl-front-end.yml on `engine/render/src/shaders/**` PRs and master pushes, with a planted-program control; its suite runs in render-harness-tests.yml |
| Shader counterpart parity | every top-level GLSL file has its Metal counterpart and every Metal file its GLSL one (`c_`/`ir_` by name, `v_`/`f_`/`g_` to a bare `.metal`), or a reasoned entry in `parity_allowlist.json`; a stale entry fails. A shared include has neither: a Metal file includes `../ir_X.glsl` after `ir_glsl_dialect.metal`, so it must not grow a Metal twin back, include a twinned file, or use an MSL-only reserved word (each fails). An `ir_X` pair still written twice needs a `twins` entry; one the base lacks fails unless its `blocker` is confirmed in the GLSL text | `python3 scripts/shader_parity_audit.py --against origin/master` | shader-parity.yml on `engine/render/src/shaders/**` PRs and master pushes; its suite runs in render-harness-tests.yml |
| Binding slots | every physical GLSL buffer/uniform block binding and Metal buffer parameter matches its named `kBufferIndex_*` constant, including recursively resolved aliases, and the committed manifest is an exact inventory | `python3 scripts/tests/test_render_binding_slots.py` | render-harness-tests.yml |
| Cull regression | the live cull drops no on-screen content, and the freeze that check rests on is actually engaged | `python3 scripts/cull-verify.py` (needs a GL/Metal host) | none for the harness; render-harness-tests.yml runs its freeze-guard assertion arms hermetically |
| Per-voxel occlusion cull | identity: cull-off, chunk+per-voxel and chunk-only render byte-identical to the `perf_grid` reference set; fire: the per-voxel refine reduces the visible count independently in every subdivision mode | `python3 scripts/render-verify.py --target IRPerfGrid` (NONE, FULL and POSITION_ONLY) and `python3 scripts/occlusion-fire-verify.py` — both, never one alone (needs a GL/Metal host) | render-harness-tests.yml runs the fire gate's marginal / exit-code arms and the manifest `demo_args` threading hermetically |
| Pipeline listing | a creation registers the same stages in the same order, created in the same order: per event `IDENTICAL`, `CREATE-ORDER` (each moved create rank printed; safe only while every `kCreateEdges` edge in `engine/prefabs/irreden/render/pipeline_suite_registry.hpp` runs forward) or `FAIL` (a stage added, dropped or reordered); the runs also count the one-shot `LIT-CANVAS` warning | `python3 scripts/pipeline-verify.py --target <Creation> --record` before the change, `python3 scripts/pipeline-verify.py --target <Creation>` after it (capture and interactive configurations; debug build) | render-harness-tests.yml runs the comparator suite hermetically |
| Pipeline create edges | `kCreateEdges` in `pipeline_suite_registry.hpp` equals the edges re-derived from the `kWorldRender` stages' `create()` bodies: a `getNamedResource` of a resource another row's `create()` makes; a missing or stale edge fails | `python3 scripts/lint_pipeline_create_edges.py`; suite `scripts/tests/test_lint_pipeline_create_edges.py` | header-checks.yml; the suite in render-harness-tests.yml |
| Harness pass/fail demos | each creation that judges itself prints its own verdict and needs no reference image: `IRSceneReset` (every reset/rebuild cycle returns the world to baseline with no entity or voxel-pool leak), `IRPersistRoundtrip` (save, reset, load and seed round-trips every voxel set with an idempotent pool), `IRChunkStreamingSmoke` (chunk disk persistence and residency round-trip; a clean chunk writes no file), `IRDetachedProbe` (detached-canvas band presence, orientation and placement parity, and implicit-GRID parity under `--probe-assert`), `IRRepositionStress` (the entity store survives the full tick horizon of per-frame repositioning, with `--stale-probe` locking the dead-id lookup contract) | `ir-run IRSceneReset --auto-screenshot 5`, and the same for `IRPersistRoundtrip` and `IRChunkStreamingSmoke` (the shot also shows the post-run scene renders; needs a GL/Metal host); `ir-run IRDetachedProbe --auto-screenshot 5 --probe-assert` (needs a GL/Metal host); `ir-run --timeout 120 IRRepositionStress [--drive=column\|lookup\|node] [--churn] [--stale-probe]` (headless, about 60 s). Reading: `IRSceneReset`, `IRPersistRoundtrip` and `IRChunkStreamingSmoke` log `PASSED` (`[scene_reset] All N reset/rebuild cycles PASSED`, `[persist_roundtrip] ALL round-trip assertions PASSED`, `[chunk_smoke] All smoke tests PASSED`) with no `FAILED` line — grep the log, since `--auto-screenshot` can end the run before `main` returns its failure-count exit code; `IRDetachedProbe` exits 0 and every `[detached-probe-assert]`, `[detached-probe-parity]` and `DOMAIN-STATE` line reads `result=PASS`; `IRRepositionStress` exits 0 with `[reposition_stress] PASSED <N> ticks clean` on stderr | none |
| Render metrics | shadow, silhouette, coverage, jitter, clip, AO staircase and six-angle cross-axis contact, depth-tier, feeder-margin, pivot readings | `python3 scripts/<metric>-verify.py` / `scripts/render-*-metric.py`; contact: paired `IRShapeDebug --ao-contact-probe` lit/AO captures at yaw 0/15/30/45/60/75 scored with `python3 scripts/render-ao-staircase-metric.py <ao.png> --lit <lit.png> --min-occluded-px 1` | none |

## Harness dependency contract

The render harness under `scripts/` is stdlib-only. The exception tier is the
files listed in `scripts/tests/test_harness_dependency_contract.py`, which may
import `PIL` and nothing else third-party; that suite is the list of record and
derives the real importer set from the source, so an unregistered dependency
fails there. `render-verify`, the comparator, `verify_common`, every
`*-verify.py`, and every metric a committed manifest names are never eligible —
the gating path must run on a bare host. A host without Pillow runs the
exception tier with `python3 -m pip install pillow`; CI pins the version in
`render-harness-tests.yml`. Shader contract suites also require `c++`: a host
without it reports the suite as skipped, and the CI workflow rejects that
result. `run_all.sh` prints each suite's test count, so a suite that skipped or
never ran reads differently from one that passed.

## Default-off features need a positive enabled-path test

Render features routinely default OFF (priority 0, a mode flag off, an opt-in
branch) to preserve byte-identity — but byte-identity at default only proves the
OFF path is a no-op, never that the feature works. Author a test that
exercises the **ENABLED** path (a `--depth-probe`/`-assert` reading, a demo shot
with the flag ON) and confirms the effect end-to-end (CPU author → GPU upload →
shader output). A CPU-authored field uploaded only on a specific path (the
per-frame binding-6 voxel upload, not a detached-revoxelize bake) can silently
never reach the shader, and a "compiles + byte-identical at default" merge ships
a feature that does not function in its actual use case.
