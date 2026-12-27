#!/usr/bin/env bash
# Tests for run_all.sh: a stopped run leaves no process it started, and starts no further suite.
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

# Starts sandbox $1's runner the way arm $2 names, sends it TERM once the
# fixture is up, and sets rc to its exit status. The output is in
# $TREE_DIR/runner.out. Before the TERM, each number in $stale becomes a record
# in the runner's directory of a leader or worker.
stale=""
stop_run_of() {
    local stop_args runner_pid i record
    case "$2" in
        timed)   stop_args=(--timeout 600) ;;
        untimed) stop_args=(--timeout 0) ;;
        jobs)    stop_args=(--jobs 2 --timeout 600) ;;
    esac
    TMPDIR="$TREE_DIR/tmp" bash "$1/run_all.sh" "${stop_args[@]}" >"$TREE_DIR/runner.out" 2>&1 &
    runner_pid=$!
    for (( i = 0; i < 600; i++ )); do [[ ! -e "$TREE_DIR/ready" ]] || break; sleep 0.1; done
    for record in $stale; do
        [[ "$record" != child ]] || record=$(tree_pid child)
        : > "$(echo "$TREE_DIR/tmp"/run-all.*/held)/$record"
    done
    kill -TERM "$runner_pid"
    wait "$runner_pid" 2>/dev/null; rc=$?
}

NO_TABLE="stopped without a full process table"
echo "T36: a stopped run leaves nothing it started, whatever its deadline"
for arm in timed untimed jobs; do
    tree_env "$tree_repo" "stop-$arm"
    start_bystander
    stop_run_of "$tree_repo" "$arm"
    assert_eq "$rc" "143" "T36 $arm: the exit status is the signal's"
    [[ -e "$TREE_DIR/termed" ]] && ok "T36 $arm: the child was asked to end first" \
        || bad "T36 $arm: the child was asked to end first"
    assert_eq "$(tree_survivors)" "" "T36 $arm: nothing the suite started survives, the child that ignores TERM included"
    assert_eq "$(left_under "$TREE_DIR/tmp")" "0" "T36 $arm: the runner's directory is removed"
    [[ -z "${TREE_OWN_GROUP:-}" ]] || assert_absent "$(cat "$TREE_DIR/runner.out")" "$NO_TABLE" \
        "T36 $arm: the process table showed that nothing was left"
    end_bystander "T36 $arm:"
done

echo "T36b: with no process table a stop ends the suite's group, and says what it could not check"
d=$(new_repo_sandbox t36b)
mkdir "$TMPROOT/t36b-bin"
printf '#!/bin/sh\nexit 1\n' > "$TMPROOT/t36b-bin/ps"
chmod +x "$TMPROOT/t36b-bin/ps"
printf '#!/usr/bin/env bash\nsleep 60 &\necho "child $!" >> "$TREE_DIR/pids"\n: > "$TREE_DIR/ready"\nwait\n' > "$d/test_group.sh"
commit_sandbox "$d"
for arm in timed jobs; do
    tree_env "$d" "no-table-$arm"
    PATH="$TMPROOT/t36b-bin:$PATH" stop_run_of "$d" "$arm"
    assert_eq "$rc" "143" "T36b $arm: the exit status is the signal's"
    assert_contains "$(cat "$TREE_DIR/runner.out")" "$NO_TABLE" "T36b $arm: the runner says so"
    assert_eq "$(grep -c '^child [0-9]' "$TREE_DIR/pids")" "1" "T36b $arm: control: the child was started"
    assert_eq "$(tree_survivors)" "" "T36b $arm: the suite's child is gone"
done

if anchors_work; then
    echo "T37: a process that lost its parent and left the group ends with a stopped run"
    d=$(new_repo_sandbox t37)
    write_detach_fixture "$d"
    commit_sandbox "$d"
    for arm in timed untimed jobs; do
        tree_env "$d" "detach-$arm"
        start_bystander
        stop_run_of "$d" "$arm"
        assert_eq "$rc" "143" "T37 $arm: the exit status is the signal's"
        assert_eq "$(grep -c '^detached [0-9]' "$TREE_DIR/pids")" "1" "T37 $arm: control: the process was started"
        assert_eq "$(tree_survivors)" "" "T37 $arm: it does not survive"
        end_bystander "T37 $arm:"
    done
else
    echo "T37: not run: this host ties no process to a suite once its parent has ended"
fi

echo "T38: a stopped --jobs run starts no further suite"
d=$(new_repo_sandbox t38)
for name in a b; do
    cat > "$d/test_$name.sh" <<EOF
#!/usr/bin/env bash
trap "exit 0" TERM
: > "\$TREE_DIR/up-$name"
for (( i = 0; i < 600; i++ )); do sleep 0.1; done
EOF
done
for name in c d; do printf '#!/usr/bin/env bash\n: > "$TREE_DIR/late-start"\n' > "$d/test_$name.sh"; done
commit_sandbox "$d"
tree_env "$d" gate
bash "$d/run_all.sh" --jobs 2 >/dev/null 2>&1 &
runner_pid=$!
for (( i = 0; i < 600; i++ )); do [[ ! -e "$TREE_DIR/up-a" || ! -e "$TREE_DIR/up-b" ]] || break; sleep 0.1; done
kill -TERM "$runner_pid"
wait "$runner_pid" 2>/dev/null; rc=$?
assert_eq "$rc" "143" "T38 the exit status is the signal's"
[[ -e "$TREE_DIR/up-a" && -e "$TREE_DIR/up-b" ]] && ok "T38 control: both workers had a suite" \
    || bad "T38 control: both workers had a suite"
[[ ! -e "$TREE_DIR/late-start" ]] && ok "T38 the suites that were waiting never start" \
    || bad "T38 the suites that were waiting never start"

echo "T39: a record left by an ended worker neither ends an unrelated group nor hides a suite's process"
for arm in timed untimed jobs no-table; do
    tree_env "$tree_repo" "stale-$arm"
    set -m
    sleep 60 &
    stranger=$!
    set +m
    stale="$stranger child"
    if [[ "$arm" == no-table ]]; then
        TREE_OWN_GROUP="" PATH="$TMPROOT/t36b-bin:$PATH" stop_run_of "$tree_repo" jobs
    else
        stop_run_of "$tree_repo" "$arm"
    fi
    stale=""
    assert_eq "$rc" "143" "T39 $arm: the exit status is the signal's"
    kill -0 "$stranger" 2>/dev/null && ok "T39 $arm: the unrelated group still runs" \
        || bad "T39 $arm: the unrelated group still runs"
    [[ -e "$TREE_DIR/termed" ]] && ok "T39 $arm: the child with a stale record was asked to end" \
        || bad "T39 $arm: the child with a stale record was asked to end"
    assert_eq "$(tree_survivors)" "" "T39 $arm: nothing the suite started survives"
    kill -KILL "$stranger" 2>/dev/null
    wait "$stranger" 2>/dev/null
done

echo "T40: a stop is complete only when the last reading of the process table was empty"
eval "$(sed -n '/^end_owned() {$/,/^}$/p' "$RUNNER")"
# Each letter of $readings is one reading: p a process, e none, x no table.
drain_of() (
    readings="$1" seen=""
    sleep() { :; }
    kill() { :; }
    owned_processes() {
        local reading="${readings:0:1}"
        readings="${readings:1}"
        seen="$seen$reading"
        case "$reading" in
            p) printf '1\t1/x\trow\n' > "$2" ;;
            e) : > "$2" ;;
            *) return 1 ;;
        esac
    }
    owned_processes shell "$TMPROOT/t40.rows" mark || { echo "failed $seen"; exit; }
    if end_owned shell "$TMPROOT/t40.rows" mark 60; then echo "ended $seen"; else echo "failed $seen"; fi
)
wrong="" drains=0
for a in p e x; do for b in p e x; do for c in p e x; do for d in p e x; do for e in p e x; do
    drains=$((drains + 1))
    end=$(drain_of "$a$b$c$d${e}ee")
    # The second empty reading in a row, or an unreadable table, ends it.
    want=$(sed -E 's/^((p|ep)*(ee|e?x)).*/\1/' <<<"$a$b$c$d${e}ee")
    [[ "$want" == *x ]] && want="failed $want" || want="ended $want"
    [[ "$end" == "$want" ]] || wrong="$wrong $a$b$c$d$e:'$end'"
done; done; done; done; done
assert_eq "$drains" "243" "T40 control: every order of five readings was tried"
assert_eq "$wrong" "" "T40 no order ends with a process in its last reading"

summarize "run_all.sh stop tests"
