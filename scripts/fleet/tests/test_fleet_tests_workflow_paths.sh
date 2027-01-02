#!/usr/bin/env bash
# Tests for .github/workflows/fleet-tests.yml's detector coverage list.
#
# The list includes `scripts/**` because lint_python_registry.py scans that
# whole tree. It also includes subjects outside scripts/ that the fleet suites
# inspect, including the path-filtered workflows discovered by
# test_workflow_paths_sync.sh. T1-T4 exercise the registered list and scan-root
# width; T5 derives the subject population independently and reports omissions.
# T0 pins the workflow's single job and runs its own scripts for every event.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=lib_fleet_workflow_paths.sh
source "$(dirname "$0")/lib_fleet_workflow_paths.sh"
WORKFLOW="$SCRIPT_DIR/.github/workflows/fleet-tests.yml"

# shellcheck source=lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"

if [[ ! -f "$WORKFLOW" ]]; then
    echo "SKIP: workflow under test not found at $WORKFLOW" >&2
    exit 3  # skip status — run_all.sh must not count this as a pass
fi

# The out-of-tree subjects each suite actually needs triggered on.
# fleet_test_subjects.py (T5) names any member this list misses, with the
# referencing suite quoted; add what it reports.
#
# An entry covers a subject exactly, or as a segment-bounded recursive glob —
# so a subject whose suite covers a whole directory is listed as the glob the
# workflow actually carries. The two `**` entries are test_lint_rules_commands.py's
# doc globs, not single files. `docs/agents/**` subsumes
# fleet-state-machine.json (test_fleet_transition.sh),
# fleet-labels-reference.md (test_fleet_labels_check.sh) and
# CLAUDE-BASELINE.md (test_lint_rules_registry.py); the narrower entries
# stay so the ratchet keeps naming those subjects even if the glob is ever
# tightened. `.claude/skills/simplify/**` is test_lint_comment_refs.py's
# Check07Scope subject: that class reads the Check 7 doc and the simplify index
# row and fails when either drops a source class the ratchet counts, so a PR
# that narrows Check 7 alone must still trigger this workflow.
#
# `cmake/run_clang_format_changed_standalone.cmake` and its sibling
# `cmake/run_clang_format_changed.cmake` are two subjects, not one: T1 matches
# an entry as a literal substring of the block and neither string contains the
# other, so the shorter entry does not cover the longer file.
#
# The .github/workflows/ entries are test_workflow_paths_sync.sh's subjects.
# They are the only members whose population is *derived* rather than fixed —
# that suite globs .github/workflows/*.yml and covers whichever files
# declare both a push: and a pull_request: paths: block. A derived subject has
# no path literal for the scan to find, so fleet_test_subjects.py re-derives
# that population itself (same glob, same both-blocks predicate) and checks it
# against this list; test_workflow_paths_sync.sh T6 asserts the two derivations
# agree. T4 in that suite checks the derived set against the workflow's paths:
# blocks and never reads this array, so it is not the registry cross-check.
#
# The long tail below is that sweep's output: every tracked file outside
# scripts/fleet/ that a suite source names, comments and synthetic fixtures
# included. That over-includes on purpose — the cost is an extra CI trigger,
# and the alternative is a silent false clean.
OUT_OF_TREE_SUBJECTS=(
    'engine/tools/bin/**'
    'test/**/*_test.sh'
    'test/CMakeLists.txt'
    '.codex/**'
    'cmake/run_clang_format_changed.cmake'
    'cmake/run_clang_format_changed_standalone.cmake'
    'cmake/ir_clang_format_pin.cmake'
    'requirements-dev.txt'
    '.gitattributes'
    'cmake/ir_quality_tools.cmake'
    'cmake/include_resolution_baseline.txt'
    'cmake/commented_file_baseline.txt'
    'cmake/run_include_resolution_check.cmake'
    'cmake/run_pi_conversion_check.cmake'
    'cmake/write_quality_file_lists.cmake'
    'engine/script/third_party/luajit/resolve_git_ref.cmake'
    'cmake/ir_functions.cmake'
    'cmake/ir_dependency_pins.cmake'
    'cmake/prefab_header_compile_baseline.txt'
    'cmake/prefab_header_expectation.sh'
    'cmake/prefab_header_compile_baseline.txt'
    'cmake/report_prefab_header_compile.cmake'
    'engine/CMakeLists.txt'
    'engine/audio/CMakeLists.txt'
    'engine/audio/patches/**'
    'engine/tools/bin/ir-perf-grid'
    'engine/tools/bin/ir-host-probe'
    'engine/tools/lib/concurrency_helpers.sh'
    'engine/tools/lib/build_tree.py'
    'engine/tools/lib/quiet_window.py'
    'engine/tools/py/ir_build_record.py'
    'engine/tools/py/ir_hardware_probe.py'
    'engine/tools/README.md'
    'docs/agents/fleet-state-machine.json'
    'docs/agents/fleet-labels-reference.md'
    'docs/agents/CLAUDE-BASELINE.md'
    '.claude/rules/**'
    '.claude/skills/simplify/**'
    '.claude/skills/platform-catchup/SKILL.md'
    '.claude/skills/commit-and-push/procedures/pr-body.md'
    '.claude/skills/commit-and-push/procedures/stackable-on.md'
    '.claude/skills/commit-and-push/procedures/native-stack-link.md'
    '.claude/skills/review-pr/procedures/stacked-pr-review.md'
    'docs/agents/**'
    'docs/perf/**'
    'engine/layers.json'
    'scripts/lint_include_layering_baseline.json'
    'scripts/lint_include_weight_baseline.json'
    'scripts/lint_include_weight_table.json'
    '.github/workflows/**'
    '.github/workflows/engine-tests.yml'
    '.github/workflows/format-check.yml'
    '.github/workflows/glsl-front-end.yml'
    '.github/workflows/header-checks.yml'
    '.github/workflows/rules-sweep.yml'
    '.github/workflows/perf-gate.yml'
    '.github/workflows/pr-closes-lint.yml'
    '.github/workflows/comment-refs.yml'
    '.github/workflows/base-ratchets.yml'
    '.github/workflows/dependency-pins.yml'
    'docs/design/cpp-feature-matrix.md'
    'ruff.toml'
    '.clang-format'
    '.claude/agents/review-acceptance.md'
    '.claude/agents/role-merger.md'
    '.claude/commands/role-merger.md'
    '.claude/commands/role-opus-architect.md'
    '.claude/commands/role-opus-reviewer.md'
    '.claude/commands/role-platform-catchup.md'
    '.claude/commands/role-triage.md'
    '.claude/commands/role-worker.md'
    '.claude/settings.json'
    '.claude/skills/commit-and-push/SKILL.md'
    '.claude/skills/optimize/reference/big_wins.md'
    '.claude/skills/simplify/SKILL.md'
    '.fleet/plans/issue-1394.md'
    '.fleet/plans/issue-1596.md'
    '.fleet/plans/issue-1824.md'
    '.fleet/plans/issue-2197.md'
    '.fleet/plans/issue-667.md'
    '.github/workflows/all-checks.yml'
    '.github/workflows/auto-rereview.yml'
    '.github/workflows/fleet-tests.yml'
    '.github/workflows/restack-carry.yml'
    '.gitignore'
    'AGENTS.md'
    'CLAUDE.md'
    'CMakeLists.txt'
    'CMakePresets.json'
    'README.md'
    'cmake/common_cross_domain_include_baseline.txt'
    'cmake/header_using_directive_baseline.cmake'
    'cmake/run_commented_file_check.cmake'
    'cmake/run_common_cross_domain_include_check.cmake'
    'cmake/run_glsl_reserved_word_check.cmake'
    'cmake/run_header_checks_standalone.cmake'
    'cmake/run_header_convention_checks.cmake'
    'cmake/run_header_function_static_check.cmake'
    'cmake/run_header_using_directive_check.cmake'
    'cmake/run_metal_kernel_registry_check.cmake'
    'cmake/run_metal_scratch_consumer_check.cmake'
    'cmake/run_save_inventory_population_check.cmake'
    'cmake/run_test_source_list_check.cmake'
    'cmake/save_inventory_consumer_allowlist.cmake'
    'creations/CLAUDE.md'
    'creations/editors/font_maker/README.md'
    'creations/editors/font_maker/creation.json'
    'creations/editors/voxel_editor/main.cpp'
    'docs/design/claude-md-sharing.md'
    'docs/design/detached-revoxelize-world-light.md'
    'docs/design/skill-sharing.md'
    'docs/design/voxel-occlusion-culling.md'
    'creations/demos/canvas_stress/config.lua'
    'creations/demos/perf_grid/config.lua'
    'creations/demos/perf_grid/configs/perf/million.lua'
    'creations/demos/perf_grid/configs/perf/million-profiling-off.lua'
    'creations/demos/perf_grid/configs/perf/million-profiling-off-blocking.lua'
    'engine/entity/CLAUDE.md'
    'engine/entity/src/archetype.cpp'
    'engine/math/include/irreden/ir_math.hpp'
    'engine/prefabs/irreden/render/sun_face_query_layout.hpp'
    'engine/profile/include/irreden/profile/profile_report.hpp'
    'engine/profile/src/profile_report.cpp'
    'engine/render/include/irreden/render/camera.hpp'
    'engine/render/include/irreden/render/ir_render_types.hpp'
    'engine/script/src/lua_script.cpp'
    'test/math/ir_math_test.cpp'
    'test/profile/profile_report_test.cpp'
    'tools/img_diff/CMakeLists.txt'
    'scripts/perf/**'
    'scripts/tests/run_all.sh'
    'scripts/verify_common.py'
    'test/tools/normalization_test.sh'
    'engine/CLAUDE.md'
    'engine/data/images/irreden_engine_logo_v6_alpha.png'
    'engine/render/CLAUDE.md'
    'engine/render/include/irreden/render/gl_wrap/GL.h'
    'engine/render/include/irreden/render/metal/metal_runtime.hpp'
    'engine/render/src/metal/metal_cocoa_bridge.mm'
    'engine/render/src/metal/metal_pipeline.cpp'
    'engine/render/src/opengl/opengl_shader.cpp'
    'engine/render/src/shaders/generated_metal.json'
    'engine/render/src/shaders/parity_allowlist.json'
    'engine/tools/bin/ir-acquire'
    'engine/tools/bin/ir-build'
    'engine/tools/bin/ir-run'
    'engine/tools/bin/ir-launcher'
    'Irreden.cmd'
    'creations/launcher/config.lua'
    'creations/launcher/install-shortcut.ps1'
    'creations/launcher/irreden.ico'
    'creations/launcher/start-windows.sh'
    'creations/launcher/windows-starter.cs'
    'scripts/launcher-icon.py'
    'engine/tools/concurrency.toml'
    'engine/video/src/metal/video_backend.cpp'
    'engine/video/src/opengl/video_backend.cpp'
    'engine/world/include/irreden/world/save_component_inventory.hpp'
    'scripts/cpp_portability_traps.json'
    'scripts/gcc16_report.py'
    'scripts/lint_comment_refs.py'
    'scripts/lint_cpp_portability.py'
    'engine/prefabs/irreden/render/pipeline_suite_registry.hpp'
    'scripts/lint_creation_pipelines.py'
    'scripts/lint_creation_args.py'
    'scripts/lint_duplicate_functions.py'
    'scripts/lint_instruction_refs.py'
    'scripts/tests/test_lint_creation_pipelines.py'
    'scripts/tests/test_lint_creation_args.py'
    'scripts/lint_include_layering.py'
    'scripts/lint_include_weight.py'
    'scripts/lint_instruction_size.py'
    'scripts/short_checks.py'
    'scripts/lint_instruction_size_baseline.json'
    'scripts/check_cmake_ratchets_against.py'
    'scripts/check_ratchet_baseline_edits.py'
    'scripts/ratchet_registry.py'
    'scripts/tighten_prefab_header_baseline.py'
    'scripts/macos_dock_smoke.py'
    'scripts/ratchet_against.py'
    'scripts/shader_parity_audit.py'
    'scripts/package-smoke.py'
    'scripts/perf/README.md'
    'scripts/perf/capture_evidence.py'
    'scripts/perf/chunk_gate_controls.py'
    'scripts/perf/build_input_census.py'
    'scripts/perf/prefab_header_scope.py'
    'scripts/perf/ci_gate.py'
    'scripts/perf/ci_pair.py'
    'scripts/perf/collider_controls.py'
    'scripts/perf/cross_axis_contact_ao_timing.py'
    'scripts/perf/million_controls.py'
    'scripts/perf/perf_grid_matrix.sh'
    'scripts/perf/repeat_profile.py'
    'scripts/perf/sdf_controls.py'
    'scripts/perf/stage_capture.py'
    'scripts/perf/sun_depth_slab_capture.py'
    'scripts/perf/sun_depth_slab_timing.py'
    'scripts/presentation-verify.py'
    'scripts/gui-verify.py'
    'scripts/light-verify.py'
    'scripts/pipeline-verify.py'
    'scripts/render-verify.py'
    'scripts/verify_common.py'
    'test/catalog/fixtures/root/docs/design/x.md'
)

# The registry ratchet's population root (lint_python_registry.py's
# _SCAN_ROOT). Read from the module rather than hardcoded here so widening
# the scan can never silently outgrow the workflow filter that triggers it.
REGISTRY_LINTER="$SCRIPT_DIR/scripts/fleet/lint_python_registry.py"

# missing_subjects <file> — prints one subject missing from the detector's
# coverage list. Empty output means every subject is covered. The list goes to
# grep as a here-string: under `pipefail`, a `printf` still writing when
# `grep -q` finds its match and exits turns that match into a miss.
missing_subjects() {
    local file="$1" entries subject
    entries=$(fleet_coverage_list "$file")
    for subject in "${OUT_OF_TREE_SUBJECTS[@]}"; do
        if [[ "$subject" == .github/workflows/** ]] \
            && grep -qF -- "'.github/workflows/**'" <<<"$entries"; then
            continue
        fi
        grep -qF -- "$subject" <<<"$entries" || echo "$subject"
    done
}

# missing_scan_root <file> <root> — prints `covered` when the detector's
# coverage list does not include the tree's own recursive glob.
missing_scan_root() {
    local file="$1" root="${2%/}" entries
    entries=$(fleet_coverage_list "$file")
    grep -qF -- "'${root}/**'" <<<"$entries" || echo "covered"
}

# suite_job_errors <file> — how the workflow departs from one job that checks
# out both parents of a merge commit, filters only pull requests, and runs the
# suites whatever the event unless the choice was `none`.
suite_job_errors() {
    local file="$1" jobs steps
    jobs=$(awk '/^jobs:$/ { in_jobs=1; next } in_jobs && /^  [A-Za-z0-9_-]+:$/ { print $1 }' "$file")
    [[ "$jobs" == "fleet-tests:" ]] || echo "jobs: $(tr '\n' ' ' <<<"$jobs")"
    if awk '
        /^  push:$/ { in_push=1; next }
        in_push && /^  [A-Za-z0-9_-]+:/ { exit }
        in_push && /^    paths:$/ { found=1 }
        END { exit !found }
    ' "$file"; then
        echo "push-paths"
    fi
    grep -q '^    if: ' "$file" && echo "job-condition"
    grep -q '^      contents: read$' "$file" || echo "contents"
    grep -q '^      pull-requests: read$' "$file" || echo "pull-requests"
    steps=$(grep -E '^          fetch-depth: |^      - uses: dorny/|^        if: |^      - name: ' "$file")
    [[ "$steps" == "$EXPECTED_STEPS" ]] || diff <(printf '%s\n' "$EXPECTED_STEPS") <(printf '%s\n' "$steps")
}
EXPECTED_STEPS="      - name: Checkout
          fetch-depth: 2
      - uses: dorny/paths-filter@v4
        if: github.event_name == 'pull_request'
      - name: Lint Bash builtin pipes to quiet grep
        if: github.event_name != 'pull_request' || steps.filter.outputs.covered == 'true'
      - name: Choose the suites
      - name: Install pinned clang-format
        if: steps.suites.outputs.mode != 'none'
      - name: Run fleet tool tests
        if: steps.suites.outputs.mode != 'none'"

# step_script <file> <step name> — that step's `run: |` text.
step_script() {
    awk -v name="      - name: $2" '
        $0 == name { in_step=1; next }
        in_step && /^      - / { exit }
        in_step && /^        run: \|$/ { in_run=1; next }
        in_run && NF && !/^          / { exit }
        in_run { sub(/^          /, ""); print }
    ' "$1"
}

STEP_TMP=$(mktemp -d)
trap 'rm -rf "$STEP_TMP"' EXIT
mkdir "$STEP_TMP/bin"
# Stands in for the selection tool (python3) and the runner (bash): prints the
# answer under test, or records the runner's arguments.
printf '#!/bin/sh\nprintf "%%b" "$SELECTION"\nexit "$SELECTION_RC"\n' > "$STEP_TMP/bin/python3"
printf '#!/bin/sh\necho "$@"\n' > "$STEP_TMP/bin/bash"
printf '#!/bin/sh\necho 4\n' > "$STEP_TMP/bin/nproc"
chmod +x "$STEP_TMP/bin/"*

# chosen_mode <file> <event> <covered> <selection answer> [selection status]
# prints the mode the workflow's own script writes, or `failed`.
chosen_mode() {
    : > "$STEP_TMP/output"
    step_script "$1" "Choose the suites" > "$STEP_TMP/choose.sh"
    if ! EVENT="$2" COVERED="$3" SELECTION="$4" SELECTION_RC="${5:-0}" CHOSEN="$STEP_TMP/suites.txt" \
         GITHUB_OUTPUT="$STEP_TMP/output" PATH="$STEP_TMP/bin:$PATH" \
         "$BASH" -e "$STEP_TMP/choose.sh" >/dev/null 2>&1; then
        echo "failed"
        return
    fi
    sed -n 's/^mode=//p' "$STEP_TMP/output"
}

# runner_arguments <file> <mode> — how the workflow calls the runner.
runner_arguments() {
    step_script "$1" "Run fleet tool tests" > "$STEP_TMP/run.sh"
    MODE="$2" CHOSEN=/chosen PATH="$STEP_TMP/bin:$PATH" "$BASH" -e "$STEP_TMP/run.sh"
}

echo "T0: one job checks out, filters pull requests, chooses, and runs"
assert_eq "$(suite_job_errors "$WORKFLOW")" "" "fleet-tests.yml is one unconditional job with the expected steps"
assert_eq "$(step_script "$WORKFLOW" "Lint Bash builtin pipes to quiet grep")" \
    "python3 scripts/fleet/lint_quiet_grep_pipes.py" "the lint step scans the whole tree"
MUTATED_SHAPE="$STEP_TMP/shape.yml"
sed "s/^    runs-on: ubuntu-latest$/    if: github.event_name == 'push'\n&/" "$WORKFLOW" > "$MUTATED_SHAPE"
assert_contains "$(suite_job_errors "$MUTATED_SHAPE")" "job-condition" "control fires: a job that can be skipped is reported"
sed 's/^  fleet-tests:$/  changes:\n    runs-on: ubuntu-latest\n&/' "$WORKFLOW" > "$MUTATED_SHAPE"
assert_contains "$(suite_job_errors "$MUTATED_SHAPE")" "jobs: changes: fleet-tests:" "control fires: a second job is reported"
sed 's/^  fleet-tests:$/  suites:/' "$WORKFLOW" > "$MUTATED_SHAPE"
assert_contains "$(suite_job_errors "$MUTATED_SHAPE")" "jobs: suites:" "control fires: a renamed job is reported"
grep -v 'pull-requests: read' "$WORKFLOW" > "$MUTATED_SHAPE"
assert_contains "$(suite_job_errors "$MUTATED_SHAPE")" "pull-requests" "control fires: a missing read permission is reported"
grep -v 'fetch-depth: 2' "$WORKFLOW" > "$MUTATED_SHAPE"
assert_contains "$(suite_job_errors "$MUTATED_SHAPE")" "fetch-depth: 2" "control fires: a checkout without the merge commit's parents is reported"
awk '{ print } /^  push:$/ { print "    paths:"; print "      - scripts/**" }' "$WORKFLOW" > "$MUTATED_SHAPE"
assert_contains "$(suite_job_errors "$MUTATED_SHAPE")" "push-paths" "control fires: an event-level push path filter is reported"

echo "T0b: a push and a manual run execute every suite whatever the filter says"
for event in push workflow_dispatch; do
    for covered in true false ""; do
        assert_eq "$(chosen_mode "$WORKFLOW" "$event" "$covered" 'test_a.sh\n')" "all" \
            "$event with covered='$covered' runs every suite"
    done
done
CONDITIONAL_PUSH="$STEP_TMP/conditional-push.yml"
sed 's/if \[\[ "\$EVENT" == pull_request \]\]; then/if true; then/' "$WORKFLOW" > "$CONDITIONAL_PUSH"
assert_eq "$(chosen_mode "$CONDITIONAL_PUSH" push false 'test_a.sh\n')" "none" \
    "control: with a conditional push arm the same reading is 'none'"
assert_eq "$(runner_arguments "$WORKFLOW" all)" \
    "scripts/fleet/tests/run_all.sh --jobs 4 --check-reads" "every suite, one worker per hardware thread"

echo "T0c: a pull request runs none, the named suites, or all"
assert_eq "$(chosen_mode "$WORKFLOW" pull_request false 'test_a.sh\n')" "none" "no covered file runs no suite"
assert_eq "$(chosen_mode "$WORKFLOW" pull_request true 'test_a.sh\ntest_b.sh\n')" "named" "a narrowed diff runs the named suites"
assert_eq "$(chosen_mode "$WORKFLOW" pull_request true 'ALL: a reason\n')" "all" "an ALL answer runs every suite"
assert_eq "$(chosen_mode "$WORKFLOW" pull_request true '' 2)" "failed" "a selection error fails the step"
assert_eq "$(runner_arguments "$WORKFLOW" named)" \
    "scripts/fleet/tests/run_all.sh --jobs 4 --check-reads --suites /chosen" "the named suites are passed by file"

echo "T1: the real workflow lists every out-of-tree subject in the detector"
real_missing=$(missing_subjects "$WORKFLOW")
assert_eq "$real_missing" "" "fleet-tests.yml: detector covers every out-of-tree subject"

echo "T2: positive control — deleting a subject from the workflow makes the check fail"
MUTATED="$STEP_TMP/mutated.yml"
# Drop every line naming the first subject from both blocks, in a fresh
# temp copy — the real file under test is never touched.
grep -vF "${OUT_OF_TREE_SUBJECTS[0]}" "$WORKFLOW" > "$MUTATED"

mutated_missing=$(missing_subjects "$MUTATED")
assert_contains "$mutated_missing" "${OUT_OF_TREE_SUBJECTS[0]}" \
    "control fires: mutated copy reports the deleted subject missing"
# The mutated copy's OTHER subjects must all still be found — isolates the
# control to the one deleted entry rather than a blanket empty-block bug.
# Looping the whole tail is what keeps the isolation complete as the list
# grows: a single-index assert would leave every later subject unexercised.
if (( ${#OUT_OF_TREE_SUBJECTS[@]} > 1 )); then
    for untouched in "${OUT_OF_TREE_SUBJECTS[@]:1}"; do
        assert_absent "$mutated_missing" "$untouched" \
            "control isolation: untouched $untouched is not reported missing"
    done
fi

echo "T3: restoring the deleted path returns the check to passing (the file itself, untouched, still passes)"
restored_missing=$(missing_subjects "$WORKFLOW")
assert_eq "$restored_missing" "" "fleet-tests.yml: unaffected by the mutated copy, still clean"

echo "T4: the workflow's location filter covers lint_python_registry.py's _SCAN_ROOT"
assert_eq "$(missing_scan_root "$WORKFLOW" scripts)" "" "Bash lint coverage includes scripts/**"
assert_eq "$(missing_scan_root "$WORKFLOW" engine/tools/bin)" "" \
    "Bash lint coverage includes extensionless engine tools"
# Fail rather than skip when the module is gone: T1-T3 have already run
# against a present subject, so exiting 3 here would discard real results,
# and passing silently would be the vacuous pass this guard exists to prevent.
if [[ ! -f "$REGISTRY_LINTER" ]]; then
    bad "registry linter not found at $REGISTRY_LINTER (retire T4 with it)"
else
    SCAN_ROOT=$(sed -n 's/^_SCAN_ROOT[[:space:]]*=[[:space:]]*"\([^"]*\)".*/\1/p' "$REGISTRY_LINTER" | head -1)
    if [[ -z "$SCAN_ROOT" ]]; then
        bad "could not read _SCAN_ROOT from $REGISTRY_LINTER"
    else
        ok "_SCAN_ROOT read from the module under test: $SCAN_ROOT"
        assert_eq "$(missing_scan_root "$WORKFLOW" "$SCAN_ROOT")" "" \
            "fleet-tests.yml: detector covers the registry scan root ($SCAN_ROOT)"

        # Positive control — narrowing the filter back to its earlier,
        # narrower value (scripts/fleet/**) must be reported, in both blocks.
        NARROWED=$(mktemp -t fleet-tests-workflow-narrowed.XXXXXX.yml)
        sed "s|'${SCAN_ROOT%/}/\*\*'|'${SCAN_ROOT%/}/fleet/**'|" "$WORKFLOW" > "$NARROWED"
        narrowed_missing=$(missing_scan_root "$NARROWED" "$SCAN_ROOT")
        assert_contains "$narrowed_missing" "covered" \
            "control fires: narrowed copy reports the detector no longer covering $SCAN_ROOT"
        rm -f "$NARROWED"
    fi
fi

echo "T5: the registry is COMPLETE — every derived subject is covered"
# The one case here that reports a subject the list lacks. Executed, not
# re-implemented: the module is the single copy of the grammar, and
# tests/test_fleet_test_subjects.py is its unit/control suite.
SUBJECTS_CHECK="$SCRIPT_DIR/scripts/fleet/fleet_test_subjects.py"
if [[ ! -f "$SUBJECTS_CHECK" ]]; then
    bad "subject discovery checker not found at $SUBJECTS_CHECK (retire T5 with it)"
else
    subjects_out=$(python3 "$SUBJECTS_CHECK" "$SCRIPT_DIR" 2>&1)
    subjects_rc=$?
    case "$subjects_rc" in
        0) ok "fleet_test_subjects.py: registry covers every derived subject"
           # Print the coverage line so a green run carries its own proof of
           # having scanned something (a zero-finding run over zero sources
           # would otherwise be indistinguishable from a real pass).
           printf '%s\n' "$subjects_out" | head -1 | sed 's/^/        /' ;;
        1) bad "fleet_test_subjects.py reported unregistered subject(s)"
           printf '%s\n' "$subjects_out" | sed 's/^/        /' ;;
        *) bad "fleet_test_subjects.py aborted as a setup error (exit $subjects_rc)"
           printf '%s\n' "$subjects_out" | sed 's/^/        /' ;;
    esac
fi

summarize "fleet-tests.yml workflow path ratchet"
