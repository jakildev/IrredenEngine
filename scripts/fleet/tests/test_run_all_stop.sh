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
# shellcheck source=scripts/fleet/tests/lib_run_all_leftovers.sh
source "$SCRIPT_DIR/lib_run_all_leftovers.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all_detached.sh
source "$SCRIPT_DIR/lib_run_all_detached.sh"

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
no_table=$(no_table_bin no-table)
printf '#!/usr/bin/env bash\nsleep 60 &\necho "child $!" >> "$TREE_DIR/pids"\n: > "$TREE_DIR/ready"\nwait\n' > "$d/test_group.sh"
commit_sandbox "$d"
for arm in timed jobs; do
    tree_env "$d" "no-table-$arm"
    PATH="$no_table:$PATH" stop_run_of "$d" "$arm"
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

if [[ -n "$NATIVE_TOOL" ]]; then
    echo "T37c: a stop ends what a suite left whose leader had ended, for this runner keeps the job's name alive"
    d=$(new_repo_sandbox t37c)
    printf '#!/usr/bin/env bash\nbash "$DETACH_TOOL"\necho "suite $$" >> "$TREE_DIR/pids"\nkill -KILL "$PPID"\nsleep 60\n' > "$d/test_a.sh"
    printf '#!/usr/bin/env bash\n: > "$TREE_DIR/ready"\nsleep 60\n' > "$d/test_b.sh"
    commit_sandbox "$d"
    tree_env "$d" leaderless
    stop_run_of "$d" timed
    assert_eq "$rc" "143" "T37c the exit status is the signal's"
    assert_contains "$(cat "$TREE_DIR/runner.out")" "FAIL  test_a.sh" "T37c control: the leader's end failed its suite"
    assert_eq "$(tree_started | cut -d' ' -f1 | sort | tr '\n' ' ')" "detached native suite " "T37c control: the suite left three processes"
    assert_eq "$(tree_survivors)" "" "T37c none of them survives"

    echo "T37d: a stop that comes while a leader joins its job starts no suite"
    d=$(new_repo_sandbox t37d)
    printf '#!/usr/bin/env bash\n: > "$TREE_DIR/started"\n' > "$d/test_a.sh"
    commit_sandbox "$d"
    slow_join=$(python_bin slow-join '[[ "$3:$4" != join:*.test_* ]] || { : > "$TREE_DIR/ready"; "$REAL_SLEEP" 2; }')
    for arm in timed jobs; do
        tree_env "$d" "joining-$arm"
        PATH="$slow_join:$PATH" stop_run_of "$d" "$arm"
        assert_eq "$rc" "143" "T37d $arm: the exit status is the signal's"
        [[ -e "$TREE_DIR/ready" && ! -e "$TREE_DIR/started" ]] && ok "T37d $arm: the suite did not start" \
            || bad "T37d $arm: the suite did not start"
        assert_eq "$(left_under "$TREE_DIR/tmp")" "0" "T37d $arm: the runner's directory is removed"
    done
fi

if [[ -n "${TREE_OWN_GROUP:-}" ]]; then
    echo "T37b: a stop whose first readings fail still ends what left the suite's group"
    late=$(late_table_bin late 2)
    repos=("$tree_repo")
    ! anchors_work || repos+=("$TMPROOT/t37")
    for d in "${repos[@]}"; do
        for arm in timed untimed jobs; do
            case_name="T37b ${d##*/} $arm:"
            tree_env "$d" "late-${d##*/}-$arm"
            start_bystander
            PATH="$late:$PATH" stop_run_of "$d" "$arm"
            assert_eq "$rc" "143" "$case_name the exit status is the signal's"
            [[ "$(cat "$TREE_DIR/reads")" -gt 2 ]] && ok "$case_name control: there were readings after the failed ones" \
                || bad "$case_name control: there were readings after the failed ones"
            assert_eq "$(tree_survivors)" "" "$case_name nothing survives"
            assert_absent "$(cat "$TREE_DIR/runner.out")" "$NO_TABLE" "$case_name the process table showed that"
            end_bystander "$case_name"
        done
    done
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
        TREE_OWN_GROUP="" PATH="$no_table:$PATH" stop_run_of "$tree_repo" jobs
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

echo "T41: a stop reaches the suites of a run whose workers take suite slots"
# The runner's own slot covers its first worker; each other worker runs a suite
# in a shell that holds a slot, one shell more between the runner and the suite.
slot_root="$TMPROOT/slotted"
mkdir -p "$slot_root/engine/tools/bin" "$slot_root/engine/tools/lib" "$slot_root/scripts/fleet/tests"
for file in engine/tools/bin/ir-acquire engine/tools/lib/concurrency_helpers.sh engine/tools/concurrency.toml \
    scripts/fleet/suite_slots.sh; do
    cp "$SCRIPT_DIR/../../../$file" "$slot_root/$file"
done
touch "$slot_root/CMakePresets.json"
d=$(new_repo_sandbox slotted/scripts/fleet/tests)
for name in a b; do
    cat > "$d/test_$name.sh" <<EOF
#!/usr/bin/env bash
trap ': > "\$TREE_DIR/termed-$name"; exit 0' TERM
sleep 60 &
echo "child-$name \$!" >> "\$TREE_DIR/pids"
until [[ \$(grep -c '^child-' "\$TREE_DIR/pids") -ge "\$IR_SUITE_SLOTS" ]]; do sleep 0.05; done
ls "\$IR_LOCK_ROOT/suites" | grep -c '^[0-9]' > "\$TREE_DIR/slots"
: > "\$TREE_DIR/ready"
wait
EOF
done
commit_sandbox "$d"
# With one slot the second worker still waits for its own when the stop comes.
for arm in table no-table waiting; do
    tree_env "$d" "slots-$arm"
    slots=2 path="$PATH"
    case "$arm" in
        no-table) path="$no_table:$PATH" ;;
        waiting) slots=1 ;;
    esac
    (
        unset IR_SUITE_HELD IR_HOST_TOML
        export IR_SUITE_SLOTS="$slots" IR_LOCK_ROOT="$TREE_DIR/locks" PATH="$path"
        stop_run_of "$d" jobs
        exit "$rc"
    )
    assert_eq "$?" "143" "T41 $arm: the exit status is the signal's"
    assert_eq "$(grep -c '^child-[ab] [0-9]' "$TREE_DIR/pids")" "$slots" "T41 $arm: control: a suite ran in every slot"
    assert_eq "$(cat "$TREE_DIR/slots" 2>/dev/null)" "$slots" "T41 $arm: control: every slot was taken"
    assert_eq "$(ls "$TREE_DIR" | grep -c '^termed-')" "$slots" "T41 $arm: each of them was asked to end"
    assert_eq "$(tree_survivors)" "" "T41 $arm: nothing a suite started survives"
    [[ "$arm" == no-table || -z "${TREE_OWN_GROUP:-}" ]] || assert_absent "$(cat "$TREE_DIR/runner.out")" "$NO_TABLE" \
        "T41 $arm: the process table showed that nothing was left"
    # Bash reports a shell killed before its turn by its code, which ends so.
    assert_absent "$(cat "$TREE_DIR/runner.out")" "await_stop" "T41 $arm: no shell was ended before its suite"
done

echo "T42: a suite that has passed leaves nothing for the next one, or for a stop, to find"
d=$(new_repo_sandbox t42)
write_leftover_suite "$d/test_a.sh" 0
cat > "$d/test_b.sh" <<'EOF'
#!/usr/bin/env bash
while read -r role pid; do
    ! kill -0 "$pid" 2>/dev/null || echo "$role" >> "$TREE_DIR/left"
done < "$TREE_DIR/pids"
[[ ! -e "$TREE_DIR/natives" ]] || python3 "$NATIVE_TOOL" running "$TREE_DIR/natives" >> "$TREE_DIR/left"
: > "$TREE_DIR/ready"
sleep 60
EOF
printf 'test_a.sh goes first\ntest_b.sh looks for what it left\n' > "$d/serial_suites.txt"
mkdir "$d/fixture"
cp "$tree_repo/fixture/tree-late" "$d/fixture/"
commit_sandbox "$d"
if [[ -z "${TREE_OWN_GROUP:-}" ]]; then
    echo "T42: not run: this host shows no process table"
else
    for arm in timed untimed jobs; do
        tree_env "$d" "passed-$arm"
        start_bystander
        stop_run_of "$d" "$arm"
        assert_eq "$rc" "143" "T42 $arm: the exit status is the signal's"
        assert_contains "$(cat "$TREE_DIR/runner.out")" "PASS  test_a.sh" "T42 $arm: control: the first suite had passed"
        assert_eq "$(grep -cE '^(job|detached) [0-9]' "$TREE_DIR/pids")" "$leftovers" "T42 $arm: control: it left processes running"
        assert_eq "$(cat "$TREE_DIR/left" 2>/dev/null)" "" "T42 $arm: they had ended when the next suite started"
        assert_eq "$(tree_survivors)" "" "T42 $arm: they do not survive the stop"
        end_bystander "T42 $arm:"
    done
fi

echo "T43: a stop leaves out the runner's own shells, and nothing that only has the number of one"
eval "$(sed -n '/^owned_processes() ($/,/^)$/p' "$RUNNER")"
# The table of a run whose worker (11) has a shell (12) that holds a suite slot
# for the leader (13) of a suite (14). The suite's child (15) has the number of
# a shell that ended.
shown=$(
    work="$TMPROOT/t43" anchor=none
    mkdir -p "$work/held"
    touch "$work/held/"{11,12,13,15}
    ps() {
        local row
        for row in "$$ 1" "$(cat "$work/rows.reader") $$" "11 $$" "12 11" "13 12" "14 13" "15 14"; do
            echo "$row ${row%% *} S 00:01 Mon Jan  1 00:00:00 2024 fixture"
        done
    }
    owned_processes shell "$work/rows" mark || echo unread
    cut -f1 "$work/rows" | tr '\n' ' '
)
assert_eq "$shown" "14 15 " "T43 the suite and its child are the only ones to end"
# These tables have the POSIX form on every host. Native Windows, whose own has
# another form, has no sessions to look up for them.
[[ -z "$NATIVE_TOOL" ]] || python3() { [[ "$3" == members ]] && cat > /dev/null; }
# A suite's earlier readings named process 20 and the groups 21, 23 and 25. By now
# 20 and 21 are the numbers of other processes, 21 with a child (22) in its group.
# Group 23 lost its head and kept a member (24), and group 25 is gone.
reading_of() (  # $1 = the process or group that `kill -0` still finds
    ANCHOR_TOOL="$SCRIPT_DIR/suite_anchor.py"
    exists="$1" work="$TMPROOT/t43-reused$1" anchor=none
    mkdir -p "$work/held" "$work/owned/test_a.sh"
    printf '%s\n' "20/Sun_Jan_1_00:00:00_2023" "24/Mon_Jan_1_00:00:00_2024" > "$work/owned/test_a.sh/rows.seen"
    printf '%s\n' 21 23 25 > "$work/owned/test_a.sh/rows.groups"
    kill() { [[ "$*" == "-0 -- $exists" ]]; }
    ps() {
        local row
        for row in "$$ 1 $$" "$(cat "$work/rows.reader") $$ $$" "20 1 20" "21 1 21" "22 21 21" "24 1 23"; do
            echo "$row S 00:01 Mon Jan  1 00:00:00 2024 fixture"
        done
    }
    owned_processes shell "$work/rows" mark || echo "unread "
    [[ ! -e "$work/rows" ]] || cut -f1 "$work/rows" | tr '\n' ' '
)
assert_eq "$(reading_of none)" "24 " "T43 a number that has passed on is not the suite's, a group without its head is"
assert_eq "$(reading_of -25)" "unread " "T43 a table without the last member of a group that exists is not a reading"

reused_group() (
    ANCHOR_TOOL="$SCRIPT_DIR/suite_anchor.py"
    work="$TMPROOT/t43-replacement" anchor=none
    mkdir -p "$work/held"
    kill() { return 1; }
    ps() {
        echo "$$ 1 $$ S 00:01 Mon Jan 1 00:00:00 2024 runner"
        echo "$(cat "$work/rows.reader") $$ $$ S 00:01 Mon Jan 1 00:00:00 2024 reader"
        case "$stage" in
            original) echo "21 $$ 21 S 00:01 Mon Jan 1 00:00:00 2024 suite" ;;
            replacement) echo "21 1 21 S 00:01 Mon Jan 1 01:00:00 2024 other"
                         echo "22 21 21 S 00:01 Mon Jan 1 01:00:01 2024 child" ;;
            orphan) echo "22 1 21 S 00:01 Mon Jan 1 01:00:01 2024 child" ;;
        esac
    }
    for stage in "$@"; do
        owned_processes shell "$work/rows" mark || echo unread
        echo "$stage:$(cut -f1 "$work/rows"):$(cat "$work/rows.groups")"
    done
)
assert_eq "$(reused_group original replacement orphan)" $'original:21:21\nreplacement::\norphan::' \
    "T43 the replacement head retires the saved group even after that head exits"
assert_eq "$(reused_group original orphan)" $'original:21:21\norphan::' \
    "T43 a headless group with no evidence of continuity is not owned"

summarize "run_all.sh stop tests"
