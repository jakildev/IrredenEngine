#!/usr/bin/env bash
# Tests for run_all.sh: a suite passes only once nothing it started is left running.
#
# Hermetic: every case runs a copy of run_all.sh beside SYNTHETIC fixture
# suites in a temp dir, as test_run_all.sh does.
set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
source "$SCRIPT_DIR/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all.sh
source "$SCRIPT_DIR/lib_run_all.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all_processes.sh
source "$SCRIPT_DIR/lib_run_all_processes.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all_leftovers.sh
source "$SCRIPT_DIR/lib_run_all_leftovers.sh"

echo "T44: a suite passes only when the process table has shown that it left nothing running"
d=$(new_repo_sandbox t44)
no_table=$(no_table_bin no-table)
for result in 0 1 3; do
    write_leftover_suite "$d/test_exit$result.sh" "$result"
done
commit_sandbox "$d"
# $1 = arm, $2 = directory with the arm's ps, rest = runner arguments. The
# survivors are counted before the check that ends them.
passed_run_of() {
    local bin="$2"
    tree_env "$d" "undrained-$1"
    shift 2
    out=$(PATH="$bin:$PATH" bash "$d/run_all.sh" "$@" 2>&1); rc=$?
    lines=$(result_lines "$out")
    left=$(tree_running | wc -l | tr -d ' ')
}
undrained_lines="FAIL  test_exit0.sh (cleanup incomplete)
FAIL  test_exit1.sh (exit 1)
FAIL  test_exit3.sh (cleanup incomplete)"
note="      | cleanup incomplete: processes this suite started may still run"
for arm in timed untimed jobs; do
    case "$arm" in
        timed)   run_args=(--timeout 600) ;;
        untimed) run_args=(--timeout 0) ;;
        jobs)    run_args=(--jobs 2 --timeout 600) ;;
    esac
    OWN_GROUP=1 passed_run_of "$arm" "$no_table" "${run_args[@]}"
    tree_survivors >/dev/null
    assert_eq "$rc" "1" "T44 $arm: the run fails with no process table"
    assert_eq "$lines" "$undrained_lines" "T44 $arm: a passed and a skipped suite both count as failed"
    assert_eq "$(grep -cFx "$note" <<<"$out")" "3" "T44 $arm: each result block says that processes may still run"
    assert_eq "$(grep -cFx '      | the process table could not be read' <<<"$out")" "3" "T44 $arm: ... and why"
    assert_eq "$left" "$(grep -c . "$TREE_DIR/pids")" "T44 $arm: control: what the suites left did still run"
done

# The process this ps adds is in the suite's group and does not end.
real_ps=$(command -v ps || echo false)
if "$real_ps" -ax -o pid= >/dev/null 2>&1; then
    ghost=$(no_table_bin ghost "$real_ps \"\$@\"
echo \"4999999 1 \$($real_ps -o pgid= -p \$\$) S 00:01 Mon Jan  1 00:00:00 2024 will-not-end\"")
    passed_run_of ghost "$ghost" --only exit0
    assert_eq "$rc:$lines" "1:FAIL  test_exit0.sh (cleanup incomplete)" "T44 a process that outlives KILL fails the suite"
    assert_contains "$out" "$note" "T44 the result block says so"
    assert_eq "$(sed -n 's/^      | *4999999 .* //p' <<<"$out")" "will-not-end" "T44 ... and names the process"
    assert_eq "$(tree_survivors)" "" "T44 what could be ended is gone"
else
    echo "T44: the arms that need ps did not run"
fi

if [[ -n "${TREE_OWN_GROUP:-}" ]]; then
    passed_run_of late "$(late_table_bin late 2)" --only exit0
    assert_eq "$rc:$lines" "0:PASS  test_exit0.sh" "T44 a reading that failed twice is made again"
    [[ "$(cat "$TREE_DIR/reads")" -gt 2 ]] && ok "T44 control: there were readings after the failed ones" \
        || bad "T44 control: there were readings after the failed ones"
    assert_eq "$left:$(tree_survivors)" "0:" "T44 ... and the suite's processes are gone"
fi

if [[ "$(uname -s)" == Darwin ]] && anchors_work; then
    # The runner's own look for an anchor asks for a mark that names no suite.
    mkdir "$TMPROOT/no-marks"
    printf '#!/usr/bin/env bash\n[[ "$*" != *" marked "*.test_* ]] || exit 1\nexec "%s" "$@"\n' \
        "$(command -v python3)" > "$TMPROOT/no-marks/python3"
    chmod +x "$TMPROOT/no-marks/python3"
    passed_run_of no-marks "$TMPROOT/no-marks" --only exit0
    tree_survivors >/dev/null
    assert_absent "$out" "no process anchor" "T44 control: the anchor itself works"
    assert_eq "$rc:$lines" "1:FAIL  test_exit0.sh (cleanup incomplete)" \
        "T44 a table whose marked processes cannot be told fails the suite"
fi

if [[ "$(uname -s)" == Darwin ]]; then
    echo "T45: where macOS refuses ps, the runner reads the process table itself"
    mkdir "$TMPROOT/no-ps"
    printf '#!/bin/sh\nexit 1\n' > "$TMPROOT/no-ps/ps"
    chmod +x "$TMPROOT/no-ps/ps"
    passed_run_of no-ps "$TMPROOT/no-ps" --only exit0
    assert_eq "$rc:$lines" "0:PASS  test_exit0.sh" "T45 the suite passes"
    assert_eq "$(grep -c . "$TREE_DIR/pids")" "$leftovers" "T45 control: it left processes running"
    assert_eq "$left:$(tree_survivors)" "0:" "T45 they are gone"
    (exec -a "two  words" sleep 60) &
    named=$!
    until [[ "$(python3 -B "$SCRIPT_DIR/suite_anchor.py" table | awk -v pid="$named" '$1 == pid && /two  words 60$/')" ]] \
        || ! kill -0 "$named" 2>/dev/null || [[ $((tries = ${tries:-0} + 1)) -gt 50 ]]; do sleep 0.05; done
    row=$(python3 -B "$SCRIPT_DIR/suite_anchor.py" table | awk -v pid="$named" '$1 == pid')
    if "$real_ps" -p "$named" >/dev/null 2>&1; then
        without_age() { awk '{ $4 = $5 = ""; print }'; }
        assert_eq "$(without_age <<<"$row")" \
            "$(LC_ALL=C "$real_ps" -axww -o pid=,ppid=,pgid=,stat=,etime=,lstart=,command= | awk -v pid="$named" '$1 == pid' | without_age)" \
            "T45 a row has the parent, group, start time and command that ps gives"
    else
        assert_contains "$row" "two  words 60" "T45 a row ends with the command"
    fi
    kill -KILL "$named"
    wait "$named" 2>/dev/null
fi

echo "T46: the run says when this host ties no process to a suite"
NO_ANCHOR="no process anchor on this host"
d=$(new_sandbox t46)
fixture_pass "$d" quick
out=$(bash "$d/run_all.sh" --only quick 2>&1)
if anchors_work; then
    assert_absent "$out" "$NO_ANCHOR" "T46 no word of it where the anchor works"
else
    assert_contains "$out" "$NO_ANCHOR" "T46 it does on this host"
fi
no_anchor="$TMPROOT/no-anchor"
mkdir "$no_anchor"
printf '#!/bin/sh\nexit 1\n' > "$no_anchor/sandbox-exec"
printf '#!/usr/bin/env bash\n[[ "${*: -1}" == table ]] || exit 1\nexec "%s" "$@"\n' \
    "$(command -v python3)" > "$no_anchor/python3"
chmod +x "$no_anchor/"*
out=$(PATH="$no_anchor:$PATH" bash "$d/run_all.sh" --only quick 2>&1)
assert_contains "${out%%RUN *}" "$NO_ANCHOR" "T46 with no anchor the run says so before its first suite"

if [[ -n "${TREE_OWN_GROUP:-}" ]]; then
    echo "T47: with no anchor, a process that lost its parent is found while it stays in the suite's group"
    cat > "$d/test_orphan.sh" <<'EOF'
#!/usr/bin/env bash
(sleep 60 & echo "orphan $!" >> "$TREE_DIR/pids")
: > "$TREE_DIR/ready"
sleep 50
EOF
    tree_env "$d" orphan
    out=$(PATH="$no_anchor:$tree_repo/fixture:$PATH" bash "$d/run_all.sh" --only orphan --timeout 3 2>&1)
    assert_contains "$out" "FAIL  test_orphan.sh (timed out after 3s)" "T47 the suite is timed out"
    assert_contains "$(sed -n "s/^      | *$(tree_pid orphan) //p" <<<"$out")" "sleep 60" "T47 the process is in the tree"
    assert_eq "$(tree_survivors)" "" "T47 it does not survive"
fi

if [[ -n "${TREE_OWN_GROUP:-}" ]]; then
    echo "T48: with no anchor, a process stays the suite's when the runner has ended its parent"
    d=$(new_repo_sandbox t48)
    # The holder is in the suite's group and its child is not. The holder ends at
    # the first TERM. The child outlives it, and once its parent is gone it stops
    # the runner, if the case asks for that.
    cat > "$d/test_holder.sh" <<'EOF'
#!/usr/bin/env bash
bash "$FIXTURE_DIR/holder" &
until [[ -e "$TREE_DIR/ready" ]]; do "$REAL_SLEEP" 0.05; done
[[ "$HOLDER_SUITE" == ends ]] || wait
EOF
    mkdir "$d/fixture"
    cp "$tree_repo/fixture/sleep" "$d/fixture/"
    cat > "$d/fixture/holder" <<'EOF'
#!/usr/bin/env bash
echo "holder $$" >> "$TREE_DIR/pids"
set -m
bash "$FIXTURE_DIR/held" "$$" &
wait
EOF
    cat > "$d/fixture/held" <<'EOF'
#!/usr/bin/env bash
echo "held $$" >> "$TREE_DIR/pids"
on_term() {
    trap '' TERM
    while kill -0 "$1" 2>/dev/null; do "$REAL_SLEEP" 0.02; done
    : > "$TREE_DIR/orphaned"
    [[ -z "$HOLDER_STOPS" ]] || kill -TERM "$(cat "$TREE_DIR/runner.pid")"
}
trap 'on_term "$1"' TERM
: > "$TREE_DIR/ready"
for (( i = 0; i < 300; i++ )); do "$REAL_SLEEP" 0.2; done
EOF
    commit_sandbox "$d"
    # $1 = whether the suite `ends` or `hangs`, $2 = `stops` when the runner is to
    # be stopped, $3 = serial or jobs.
    holder_run_of() {
        local args=(--timeout 3) runner_pid
        [[ "$1" == hangs ]] || args=(--timeout 600)
        [[ "$3" == serial ]] || args+=(--jobs 2)
        tree_env "$d" "holder-$1-${2:-runs}-$3"
        # Written by the runner's own process before it becomes the runner.
        HOLDER_SUITE="$1" HOLDER_STOPS="$2" PATH="$no_anchor:$FIXTURE_DIR:$PATH" bash -c \
            'echo "$$" > "$TREE_DIR/runner.pid"; exec bash "$@"' _ "$d/run_all.sh" "${args[@]}" \
            > "$TREE_DIR/runner.out" 2>&1
        rc=$?
        out=$(cat "$TREE_DIR/runner.out")
    }
    for arm in serial jobs; do
        for suite in hangs ends; do
            case_name="T48 $arm, a stop while a suite that $suite is being ended:"
            holder_run_of "$suite" stops "$arm"
            [[ -e "$TREE_DIR/orphaned" ]] && ok "$case_name control: the process was asked to end, and lost its parent" \
                || bad "$case_name control: the process was asked to end, and lost its parent"
            assert_eq "$rc" "143" "$case_name the exit status is the signal's"
            assert_eq "$(tree_survivors)" "" "$case_name nothing survives"
        done
        holder_run_of ends "" "$arm"
        assert_eq "$rc:$(result_lines "$out")" "0:PASS  test_holder.sh" "T48 $arm: a suite that ends by itself passes"
        assert_eq "$(tree_survivors)" "" "T48 $arm: ... and nothing it started survives"
    done
fi

summarize "run_all.sh drain tests"
