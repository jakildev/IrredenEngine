#!/usr/bin/env bash
# Tests for run_all.sh --jobs: several workers report what one worker does,
# each in its own clone of the commit, and a suite that changes a checkout is
# named.
#
# Hermetic: every case runs a copy of run_all.sh beside SYNTHETIC fixture
# suites in a temp dir, as test_run_all.sh does.
set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
source "$SCRIPT_DIR/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all.sh
source "$SCRIPT_DIR/lib_run_all.sh"

echo "T24: four workers give the results one worker gives"
d=$(new_repo_sandbox t24)
fixture_pass "$d" alpha
fixture_skip "$d" skippy
printf '#!/usr/bin/env bash\necho "  FAIL: cannot read $0"\nexit 1\n' > "$d/test_broken.sh"
printf 'raise SystemExit("ERROR: " + __file__)\n' > "$d/test_pybroken.py"
printf '#!/usr/bin/env bash\nsleep 30\n' > "$d/test_hang.sh"
commit_sandbox "$d"
out_1=$(bash "$d/run_all.sh" --jobs 1 --timeout 2 2>&1); rc_1=$?
out_4=$(bash "$d/run_all.sh" --jobs=4 --timeout 2 2>&1); rc_4=$?
assert_eq "$rc_1 $rc_4" "1 1" "T24 the same exit status"
assert_eq "$(result_lines "$out_4")" "$(result_lines "$out_1")" "T24 the same result line for every suite"
assert_eq "$(result_lines "$out_4" | wc -l | tr -d ' ')" "5" "T24 one result line per suite"
assert_eq "$(annotation_of "$out_4")" "$(annotation_of "$out_1")" \
    "T24 the same annotation, although two failures print the path they ran from"
assert_contains "$(annotation_of "$out_4")" "test_broken.sh@" "T24 the annotation names a failed suite"
assert_absent "$(annotation_of "$out_4")" "test_broken.sh@?" "T24 its identity is read under four workers"
for summary in "$out_1" "$out_4"; do
    assert_contains "$summary" "5 suite(s) — 1 passed, 3 failed, 1 skipped" "T24 the same tally"
done
assert_eq "$(bash "$d/run_all.sh" --list --jobs 4)" "$(bash "$d/run_all.sh" --list)" \
    "T24 --list is the same with and without --jobs"
assert_absent "$out_1" "wall" "T24 one worker prints no wall time"
assert_absent "$out_1" "nproc" "T24 one worker prints no worker count"
assert_contains "$out_4" "4 worker(s)" "T24 the log gives the worker count"
if grep -qE '^run_all.sh: nproc [0-9]+, ' <<<"$out_4"; then ok "T24 the log gives nproc"; else bad "T24 the log gives nproc"; fi
if grep -qE '^FAIL  test_broken\.sh \(exit 1\) \(wall [0-9]+s\)$' <<<"$out_4"; then
    ok "T24 the wall time follows the closing bracket the master reading parses"
else
    bad "T24 the wall time follows the closing bracket the master reading parses"
fi
if grep -qE '1 skipped — wall [0-9]+s$' <<<"$out_4"; then ok "T24 the summary gives the total"; else bad "T24 the summary gives the total"; fi

echo "T25: --jobs usage errors, and the default timeout doubles"
for bad_jobs in 0 -1 two 1.5 ""; do
    bash "$d/run_all.sh" --jobs="$bad_jobs" >/dev/null 2>&1; rc=$?
    assert_eq "$rc" "2" "T25 --jobs='$bad_jobs' is a usage error"
done
bash "$d/run_all.sh" --jobs >/dev/null 2>&1; rc=$?
assert_eq "$rc" "2" "T25 --jobs with no value is a usage error"
bash "$d/run_all.sh" --check-reads >/dev/null 2>&1; rc=$?
assert_eq "$rc" "2" "T25 --check-reads needs clones to watch"
out=$(FLEET_TEST_HOST=linux bash "$d/run_all.sh" --jobs 2 --only alpha 2>&1)
assert_contains "$(timeout_line "$out")" "per-suite timeout 240s (default, doubled for --jobs)" "T25 the default doubles"
out=$(FLEET_TEST_HOST=linux bash "$d/run_all.sh" --jobs 2 --only alpha --timeout 45 2>&1)
assert_contains "$(timeout_line "$out")" "per-suite timeout 45s (--timeout)" "T25 --timeout stays literal"
printf 'edit\n' >> "$d/tracked"
out=$(bash "$d/run_all.sh" --jobs 2 2>&1); rc=$?
assert_eq "$rc" "2" "T25 a dirty checkout is refused: the clones would test something else"
assert_contains "$out" "uncommitted changes" "T25 the refusal says why"
out=$(bash "$d/run_all.sh" --jobs 1 --only alpha 2>&1); rc=$?
assert_eq "$rc" "0" "T25 one worker still accepts a dirty checkout"

echo "T25b: a suite beside others can still trap SIGINT and SIGQUIT"
d=$(new_repo_sandbox t25b)
cat > "$d/test_trap.sh" <<'EOF'
#!/usr/bin/env bash
trap 'caught_int=yes' INT
trap 'caught_quit=yes' QUIT
kill -INT $$
kill -QUIT $$
[[ $caught_int == yes && $caught_quit == yes ]]
EOF
fixture_pass "$d" alpha
commit_sandbox "$d"
no_anchor=$(no_anchor_bin)
for mode in default no-anchor; do
    runner_path=$PATH
    [[ $mode == default ]] || runner_path="$no_anchor:$PATH"
    out_1=$(PATH="$runner_path" bash "$d/run_all.sh" 2>&1)
    out_2=$(PATH="$runner_path" bash "$d/run_all.sh" --jobs 2 2>&1)
    assert_eq "$(result_lines "$out_2")" "$(result_lines "$out_1")" "T25b $mode two workers and one worker agree"
    assert_contains "$out_1" "PASS  test_trap.sh" "T25b $mode serial traps both signals"
    assert_contains "$out_2" "PASS  test_trap.sh" "T25b $mode parallel traps both signals"
    if [[ $mode == no-anchor ]]; then
        assert_contains "$out_1" "no process anchor" "T25b serial runs without an anchor"
        assert_contains "$out_2" "no process anchor" "T25b parallel runs without an anchor"
    fi
done

echo "T25c: each suite runs once where two racing mkdir calls can both succeed"
d=$(new_repo_sandbox t25c)
mkdir "$TMPROOT/t25c-bin"
printf '#!/bin/sh\n/bin/mkdir "$@" 2>/dev/null\nexit 0\n' > "$TMPROOT/t25c-bin/mkdir"
chmod +x "$TMPROOT/t25c-bin/mkdir"
for name in a b c d e f; do
    printf '#!/usr/bin/env bash\necho %s >> "$RUN_LOG"\nsleep 0.2\n' "$name" > "$d/test_$name.sh"
done
commit_sandbox "$d"
out=$(RUN_LOG="$TMPROOT/t25c-runs" PATH="$TMPROOT/t25c-bin:$PATH" bash "$d/run_all.sh" --jobs 4 2>&1)
assert_eq "$(sort "$TMPROOT/t25c-runs" | tr '\n' ' ')" "a b c d e f " "T25c no suite was claimed twice"

echo "T26: the suites in serial_suites.txt run alone, after the others"
d=$(new_repo_sandbox t26)
for name in par_a par_b par_c ser_a ser_b; do
    printf '#!/usr/bin/env bash\necho "start %s" >> "$ORDER_LOG"\nsleep 0.6\necho "end %s" >> "$ORDER_LOG"\n' \
        "$name" "$name" > "$d/test_$name.sh"
done
printf '# comment\n\ntest_ser_a.sh  reads the wall clock\ntest_ser_b.sh  # reads the wall clock\n' > "$d/serial_suites.txt"
commit_sandbox "$d"
out=$(ORDER_LOG="$TMPROOT/order" bash "$d/run_all.sh" --jobs 3 2>&1); rc=$?
assert_eq "$rc" "0" "T26 the run passes"
order=$(cat "$TMPROOT/order")
assert_eq "$(tail -n 4 "$TMPROOT/order" | tr '\n' ' ')" \
    "start ser_a end ser_a start ser_b end ser_b " "T26 listed suites come last and never overlap"
assert_eq "$(head -n 3 "$TMPROOT/order" | cut -d' ' -f1 | sort -u)" "start" \
    "T26 control: the unlisted suites did overlap"
printf 'test_ghost.sh  gone\n' > "$d/serial_suites.txt"
out=$(bash "$d/run_all.sh" --jobs 2 2>&1); rc=$?
assert_eq "$rc" "2" "T26 a name that is not a suite is an error"
assert_contains "$out" "names undiscovered suite 'test_ghost.sh'" "T26 it names the entry"
printf 'test_ser_a.sh\n' > "$d/serial_suites.txt"
out=$(bash "$d/run_all.sh" --jobs 2 2>&1); rc=$?
assert_eq "$rc" "2" "T26 a missing reason is an error"
assert_contains "$out" "gives no reason for 'test_ser_a.sh'" "T26 it names the entry with no reason"
assert_eq "$(bash "$RUNNER" --jobs 2 --list 2>&1)" "$(bash "$RUNNER" --list 2>&1)" \
    "T26 the committed serial list names discovered suites, each with a reason"
for name in test_quiet_window.sh test_ir_run_result_reporting.sh; do
    if grep -q "^$name " "$SCRIPT_DIR/serial_suites.txt"; then ok "T26 $name runs alone"; else bad "T26 $name runs alone"; fi
done

echo "T27: four workers still name the suite that changed its checkout"
for kind in head branch file; do
    d=$(new_repo_sandbox "t27$kind")
    case "$kind" in
        head)   mutation='git -c user.email=t@example.invalid -c user.name=T commit -q --allow-empty -m moved' ;;
        branch) mutation='git checkout -q -b elsewhere' ;;
        file)   mutation='printf mutation >> tracked' ;;
    esac
    for name in a_beside c_beside d_beside; do
        printf '#!/usr/bin/env bash\nsleep 1\n' > "$d/test_$name.sh"
    done
    printf '#!/usr/bin/env bash\n%s\n' "$mutation" > "$d/test_b_mutator.sh"
    fixture_pass "$d" z_late
    commit_sandbox "$d"
    before="$(git -C "$d" rev-parse HEAD) $(git -C "$d" symbolic-ref HEAD) $(git -C "$d" status --porcelain)"
    out=$(bash "$d/run_all.sh" --jobs 4 2>&1); rc=$?
    assert_eq "$rc" "1" "T27 $kind: the run fails"
    assert_contains "$out" "FAIL  test_b_mutator.sh (mutated host worktree)" "T27 $kind: the culprit is named"
    assert_eq "$(annotation_of "$out")" \
        "::error title=fleet-tests failed suites::test_b_mutator.sh@host-worktree-mutation" \
        "T27 $kind: the annotation holds the culprit alone"
    assert_contains "$out" "PASS  test_a_beside.sh" "T27 $kind: a suite beside it finishes and is not blamed"
    assert_absent "$out" "RUN   test_z_late.sh" "T27 $kind: no further suite starts"
    after="$(git -C "$d" rev-parse HEAD) $(git -C "$d" symbolic-ref HEAD) $(git -C "$d" status --porcelain)"
    assert_eq "$after" "$before" "T27 $kind: the checkout the clones came from is untouched"
done

echo "T28: a change to the original checkout fails the run with no suite blamed"
d=$(new_repo_sandbox t28)
printf '#!/usr/bin/env bash\nprintf mutation >> "$ORIGINAL/tracked"\n' > "$d/test_escape.sh"
commit_sandbox "$d"
out=$(ORIGINAL="$d" bash "$d/run_all.sh" --jobs 2 2>&1); rc=$?
assert_eq "$rc" "1" "T28 the run fails"
assert_contains "$out" "PASS  test_escape.sh" "T28 its own clone is clean"
assert_eq "$(annotation_of "$out")" \
    "::error title=fleet-tests failed suites::run_all.sh@host-worktree-mutation" "T28 the runner names itself"

summarize "run_all.sh --jobs tests"
