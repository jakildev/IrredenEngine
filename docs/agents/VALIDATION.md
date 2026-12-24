# VALIDATION.md — what proves a change

Index of repository validators. Acceptance criteria name one here or on an area
page; PR evidence records each run. A criterion without one is not done.

| Validator | Proves | Run | CI |
|---|---|---|---|
| Build | the touched target compiles on this host's preset | `fleet-build --target <target>` (`ir-build` canonical; see BUILD.md) | perf-gate.yml builds the perf demos |
| Unit tests | engine behaviour under `test/`, `LuaIntrinsicParity` (codegen/EVAL) | `ctest --test-dir build -R <pattern>` after building `IrredenEngineTest` | engine-tests.yml (`ctest --preset linux-default-tests`) on engine, creations, test, tools and cmake changes |
| Lua run verdict | `IRRun` pass/fail exit status, pre-frame failures included | `fleet-run --timeout 120 IRRunVerdict --verdict-case <case>` or `IRLuaCreationHostFixture` | engine-tests.yml (fixture only) |
| Whitespace | no added whitespace errors | `git diff --check origin/<base>...HEAD` | required whitespace.yml |
| No plan files | no committed plans or PR screenshots | none | required no-plan-files.yml |
| Fleet tool tests | fleet scripts/workflows | focused: `bash scripts/fleet/tests/run_all.sh --only <substring>`; long: `fleet-jobs start fleet-tests [--only <substring>]`, then terminal [wait](FLEET-RUNTIME.md#long-running-jobs) | fleet-tests.yml |
| Positive control | a new fleet suite fails before its fix; paste the count that fails only at the ref | `fleet-positive-control <test-file> <pre-fix-ref>` | authoring-time |
| Fleet-test subjects | every out-of-tree file a fleet suite tests is registered in `OUT_OF_TREE_SUBJECTS` and both `fleet-tests.yml` `paths:` blocks | `python3 scripts/fleet/fleet_test_subjects.py` | fleet-tests.yml |
| Header conventions | header-global and function-local-static bans, non-inline namespace-scope `const std::` containers, anonymous and `*Detail` namespaces, Metal/GLSL registries, resolved `<irreden/...>` includes, standalone prefab headers, save-inventory completeness and consumer census, every tracked `test/**/*.cpp` listed in `IrredenEngineTest`, no fully commented-out source file (shrink-only baseline in `cmake/`), no new cross-domain prefab include from `prefabs/irreden/common/` (shrink-only baseline in `cmake/`), file-scope `using IR...` ratchet | `cmake -DPROJECT_ROOT=$PWD -P cmake/run_header_checks_standalone.cmake`; `fleet-build --target prefab-header-compile` | header-checks.yml; engine-tests.yml |
| Include layering | module edges, orphan engine headers, private includes | `python3 scripts/lint_include_layering.py [--against <ref>]` | include-layering.yml |
| Python lint | ruff rules over `scripts/` | `ruff check scripts/` | python-lint.yml |
| C++ portability | no gcc-13-only C++ feature (matrix §4a) | `python3 scripts/lint_cpp_portability.py [--against <ref>]` | cpp-portability.yml |
| Pi conversions | no hand-written pi or degree/radian conversion outside `engine/math/` | `cmake -DPROJECT_ROOT=$PWD -P cmake/run_pi_conversion_check.cmake` | header-checks.yml |
| Creation size | tracked creation `.cpp` / `.hpp` files stay within 1,000 lines or their shrink-only file and directory budgets, and each creation's count of `IRArgs` argument declarations never rises | `python3 scripts/lint_creation_size.py [--against <ref>]` | creation-size.yml on creation changes |
| Creation manifests | `creation.json` files; roster names in `fleet-run-targets` are CMake targets | `python3 scripts/lint_creation_manifests.py [--build-dir build]` | engine-tests.yml |
| Creation pipelines | no tracked C++ creation file gains a raw stage owned by a pipeline suite or an empty per-entity tick; shrink-only per-file baseline | `python3 scripts/lint_creation_pipelines.py [--against <ref>] [--update-baseline]` | creation-pipelines.yml on creation changes |
| Comment refs | no issue/PR numbers gained in code comments | `python3 scripts/lint_comment_refs.py [--against <ref>]` | comment-refs.yml on every PR, against its first parent |
| Home paths | no personal home-directory paths in tracked text; neutral tokens and hosted CI homes allowed | `python3 scripts/lint_home_paths.py [--against <ref>]`; normalizer: `python3 scripts/portable_paths.py --in-place <path>` | home-paths.yml on every PR; flat in ratchet-tree.yml |
| Duplicate functions | no new body cluster/copy; a stale baseline is a notice | `python3 scripts/lint_duplicate_functions.py [--against <ref>]` | duplicate-functions.yml on every PR |
| Instruction size | no agent-facing instruction file grew past its line or byte budget (line cap × 80); warnings cover 10 lines or 800 bytes; budget raises are printed | `python3 scripts/lint_instruction_size.py [--against <ref> \| --at-wall] [--warn-band <lines>]` | instruction-size.yml on every PR, against its first parent |
| Instruction refs | agent-doc paths, labels, symbols and commands resolve; stale debt is a notice; `lint: ref-ok` suppresses one citation | `python3 scripts/lint_instruction_refs.py [--against <ref>]` | instruction-refs.yml on every PR, against its first parent |
| Format | changed-line clang-format | `fleet-build --target format-changed`; no-configure: `cmake -DPROJECT_ROOT=$PWD [-DCLANG_FORMAT_BIN=<bin>] [-DFORMAT_DIFF_BASE=<commit>] -P cmake/run_clang_format_changed_standalone.cmake` | format-check.yml (pinned) |
| Plan lint | `## Plan` structure + static acceptance checks | `fleet-plan-lint <issue> [--repo game]` | planner-time |
| Tick singletons | no prefab system `tick`/`endTick` gains a singleton-accessor call | `python3 scripts/fleet/lint_tick_singletons.py`; suite `--only tick_singletons` | header-checks.yml on PRs |
| Ratchet baselines | ordinary PRs do not edit debt; stale entries pass; regressions fail; the master-side step alone lowers registered files | `python3 scripts/check_ratchet_baseline_edits.py --base <ref>`; each ratchet flat | `baseline-edits` status plus ratchet-tree.yml |
| All-checks status | one `all-checks` commit status per PR head: `failure` if any other check failed, `pending` while one runs or an always-run workflow has not reported, else `success`; path-filtered workflows that never started do not count; advisory, not required | `python3 scripts/fleet/fleet_checks_aggregate.py --repo <owner/name> --sha <head>` (posts the status; needs `gh` auth) | all-checks.yml on every workflow completion; fleet-tests.yml tests the helper |
| PR-body acceptance lint | each closing issue's criteria have evidence rows before publication | `fleet-pr-body-lint <issue> --body-file .pr-body.md [--repo game]` | fleet-tests.yml |
| PR closes lint | every issue the merge would close (title, every commit message raw, body code-stripped) is declared on a body link line | `fleet-pr-closes-lint --base <branch> --title <t> --body-file .pr-body.md [--repo game]`, or `--pr <N>`; 0 clean, 1 undeclared, 2 unreadable / zero commits | required pr-closes-lint.yml (`closes-lint`) on every push and title/body edit; red is a needs-fix per REVIEWER-PROTOCOL.md |
| Open-PR overlap | trial merges classify ancestry, inherited base conflicts, unsequenced overlap, stale stack bases and issue-blocked competitors | `fleet-pr-overlap --base <branch> [--repo game]` — quote its rows and `VERDICT:` line; 0 clean, 1 overlap or sequenced, 3 block, 2 ungraded | fleet-tests.yml |
| Role/skill contract | every role or skill wrapper answers its shared flow's delta keys, with non-empty role and skill lanes | `fleet-validate-roles --strict --repo-root <engine-root>` | fleet-tests.yml |
| Label state machine | a label transition is a declared edge | `fleet-transition <edge> <N>` | fleet-tests.yml |
| macOS Dock smoke | unattended launches never become Dock apps | `python3 scripts/macos_dock_smoke.py`; needs a macOS GUI session | host-only |
| Dependency pins | FetchContent pins are immutable and match their dependency pages | `python3 scripts/lint_dependency_pins.py` | dependency-pins.yml, unfiltered |
| Rules sweep | a `.claude/rules/` detector over the tree without the `creations/` walker trap | `fleet-rules-sweep --pattern '<regex>' [--glob '<glob>'] [<scope>]` | rules-sweep.yml |

## Area pages

Every other validator is on its area's page beside this file. Open a page
when the change touches its area or a citation names a validator on its line.

| Page | Read when the change touches | Validators |
|---|---|---|
| [VALIDATION-RENDER.md](VALIDATION-RENDER.md) | the render pipeline, a shader, the cull, or a creation's committed reference shots | Render regression; Render watch; Lighting regression; Shader cold compile; Metal shader compile; GLSL front end; Shader counterpart parity; Binding slots; Uniform block uniqueness; Iso depth sum; Cull regression; Per-voxel occlusion cull; Pipeline listing; Pipeline create edges; Harness pass/fail demos; Render metrics |
| [VALIDATION-RENDER-FEATURES.md](VALIDATION-RENDER-FEATURES.md) | one render feature's shader contract or metric (sun shadows, SDF shapes, faces, zoom, LOD, fog) | Finite sun face index coverage; Grazing sun face envelopes; Native query probe fixtures; Raster-only sun depth retention; Native Metal face index bounds; SDF surface contract; Cardinal shape-shadow depth; Per-axis dispatch contract; Fog ceiling compact admission; Face over-brightness; Floor continuity; Yaw lone-frame continuity; Yaw crossing shadow mask; Rotated-view coverage; Visible box geometry; Continuous-zoom placement; Source-face fidelity; Resampled-cell face ownership and sun visibility; GRID destination cells; Mixed private canvas lifecycle; Shadow comparison presence; Authored LOD finite faces; Voxel face shadows; Shape floor-shadow footprint; Analytic sun rays; Spatial shape projection; Torus sample ownership; Sphere shadow receiver; Shadow edge geometry; Shadow pan stability; Shadow shade-only change; Cardinal receiver edge speckles; Detached lighting; Rigid-cube receiver shadow; Source-face early depth; Sun overflow hierarchy; Sun record-pool capacity |
| [VALIDATION-EDITOR-GUI.md](VALIDATION-EDITOR-GUI.md) | the voxel editor, GUI widgets or input routing, or the trixel or native fonts | Editor screen alignment; Camera gesture ownership; Editor Box/Line; Editor shadow return; GUI behaviour; Complete editor session matrix; GUI trixel font art (large and small sets); Native font strikes (Irreden Mono); GUI scale-1 text legibility |
| [VALIDATION-PACKAGING.md](VALIDATION-PACKAGING.md) | a `<target>Package` archive or its runtime closure | Package clean-box smoke; Windows package closure; macOS package closure; Linux package closure |
| [VALIDATION-PERF.md](VALIDATION-PERF.md) | the perf gate, its baselines or a capture script, or a per-frame hot path | Perf gate; Interleaved stage capture; Perf gate (Windows ship host); Perf load gate; Collider scaling |

When citing a validator:

- Use its first-column name and the reading proving it fired ("`cull-verify`
  reports 12/12 PASS"), never "nothing broke".
- Name the host for host-only validators and in the PR evidence.
- Run validators with no CI at authoring time and record their output; the
  reviewer re-runs them.
- Create any fixture or scene the criterion needs.
- For `lint_instruction_size.py`, `lint_instruction_refs.py` and
  `lint_comment_refs.py`, a plan criterion is `--against origin/master` exit 0
  plus a flat clause on affected files, never a flat tree-wide exit 0.

## Harness dependency contract

The `scripts/` render harness is stdlib-only, with one Pillow tier; shader
contract suites also need `c++`. Before adding an import or manifest metric,
read [the contract](VALIDATION-RENDER.md#harness-dependency-contract).

## Default-off features need a positive enabled-path test

A default-OFF render feature needs an ENABLED-path test; default byte identity
proves only that OFF is a no-op. Read [the rule](VALIDATION-RENDER.md#default-off-features-need-a-positive-enabled-path-test).

Add cross-cutting validators here and others to their area page, copying each
first-column name into its area-table row. `test_validation_index.py` enforces
the match. Fleet tools need a neighbouring `tests/test_<name>` suite;
gates need a CI workflow.
