#!/usr/bin/env bash
# Tests for run_all.sh: what a deadline reports, and that it leaves no process of the suite running.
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

# Prints the row of process role $1 in the timed-out suite's result block $2.
tree_row() { grep -nE "^ *$(tree_pid "$1") " <<<"$2" | head -n 1; }
echo "T35: a suite killed at its deadline is reported with the processes it was running"
for arm in serial jobs; do
    tree_env "$tree_repo" "deadline-$arm"
    start_bystander
    jobs_arg=()
    [[ "$arm" == serial ]] || jobs_arg=(--jobs 2)
    out=$(PATH="$FIXTURE_DIR:$PATH" TMPDIR="$TREE_DIR/tmp" \
        bash "$tree_repo/run_all.sh" ${jobs_arg[@]+"${jobs_arg[@]}"} --timeout 3 2>&1); rc=$?
    assert_eq "$rc" "1" "T35 $arm: the run fails"
    assert_contains "$out" "FAIL  test_tree.sh (timed out after 3s)" "T35 $arm: the suite is reported as timed out"
    block=$(sed -n 's/^      | //p' <<<"$out")
    if [[ -n "${TREE_OWN_GROUP:-}" ]]; then
        assert_eq "$(head -n 1 <<<"$block")" "running at the deadline (pid, parent pid, elapsed, command):" \
            "T35 $arm: the result block opens with the process tree"
        suite_row=$(tree_row suite "$block")
        child_row=$(tree_row child "$block")
        grandchild_row=$(tree_row grandchild "$block")
        if [[ "$child_row" =~ ^[0-9]+:\ *$(tree_pid child)\ +$(tree_pid suite)\ +[^\ ].*\ .*tree-child$ ]]; then
            ok "T35 $arm: the child's row gives its pid, its parent, its age and its command"
        else
            bad "T35 $arm: the child's row gives its pid, its parent, its age and its command ($child_row)"
        fi
        if [[ "$grandchild_row" =~ ^[0-9]+:\ *$(tree_pid grandchild)\ +$(tree_pid child)\ +[^\ ].*\ .*tree-grandchild$ ]]; then
            ok "T35 $arm: ... and so does the grandchild's, from a group of its own"
        else
            bad "T35 $arm: ... and so does the grandchild's, from a group of its own ($grandchild_row)"
        fi
        rows="${suite_row%%:*} ${child_row%%:*} ${grandchild_row%%:*}"
        assert_eq "$rows" "$(tr ' ' '\n' <<<"$rows" | sort -n | tr '\n' ' ' | sed 's/ $//')" \
            "T35 $arm: a parent comes before its children"
        assert_contains "$suite_row" "test_tree.sh" "T35 $arm: the suite itself is the first of them"
    else
        assert_eq "$(head -n 1 <<<"$block")" "running at the deadline: the process table could not be read" \
            "T35 $arm: the result block says that no tree could be read"
    fi
    [[ -e "$TREE_DIR/termed" ]] && ok "T35 $arm: the child was asked to end" || bad "T35 $arm: the child was asked to end"
    [[ -z "${TREE_OWN_GROUP:-}" ]] || assert_absent "$block" "cleanup incomplete" "T35 $arm: nothing was left"
    assert_absent "$block" "tree-late" "T35 $arm: the tree was read before the first signal"
    assert_contains "${block#*tree-child}" "tree suite output" "T35 $arm: the suite's own output follows"
    assert_eq "$(tree_survivors)" "" "T35 $arm: nothing the suite started survives"
    end_bystander "T35 $arm:"
done

echo "T35a: a deadline written with a leading zero is enforced as the decimal it is"
tree_env "$tree_repo" deadline-zero
export TREE_DEADLINE=8
out=$(PATH="$FIXTURE_DIR:$PATH" bash "$tree_repo/run_all.sh" --timeout 08 2>&1); rc=$?
assert_eq "$rc" "1" "T35a the run fails"
assert_contains "$out" "FAIL  test_tree.sh (timed out after 8s)" "T35a the suite is ended at its eighth second"
assert_eq "$(tree_survivors)" "" "T35a nothing the suite started survives"

echo "T35b: with no process table a hung suite is still ended and reported"
d=$(new_sandbox t35b)
printf '#!/usr/bin/env bash\nsleep 60 &\necho $! > "%s/child.pid"\nwait\n' "$d" > "$d/test_hang.sh"
out=$(PATH="$(no_table_bin no-table):$PATH" bash "$d/run_all.sh" --timeout 1 2>&1); rc=$?
assert_eq "$rc" "1" "T35b the run fails"
assert_contains "$out" "      | running at the deadline: the process table could not be read" "T35b the result block says so"
assert_contains "$out" "      | cleanup incomplete: processes this suite started may still run" "T35b ... and that something may be left"
child_pid=$(cat "$d/child.pid" 2>/dev/null)
if [[ -n "$child_pid" ]] && ! kill -0 "$child_pid" 2>/dev/null; then
    ok "T35b the suite's child is gone"
else
    bad "T35b the suite's child is gone (pid '$child_pid')"
    [[ -n "$child_pid" ]] && kill "$child_pid" 2>/dev/null
fi

if [[ -n "${TREE_OWN_GROUP:-}" ]]; then
    echo "T35e: a deadline whose first readings fail still shows and ends what left the suite's group"
    late=$(late_table_bin late 2)
    d=$(new_repo_sandbox t35e)
    write_detach_fixture "$d"
    commit_sandbox "$d"
    fixtures=("$tree_repo grandchild tree-grandchild")
    ! anchors_work || fixtures+=("$d detached sleep")
    for fixture in "${fixtures[@]}"; do
        read -r d role shown <<<"$fixture"
        tree_env "$d" "late-$role"
        start_bystander
        out=$(PATH="$late:$FIXTURE_DIR:$PATH" bash "$d/run_all.sh" --timeout 3 2>&1)
        assert_contains "$out" "(timed out after 3s)" "T35e $role: the suite is timed out"
        assert_contains "$(tree_row "$role" "$(sed -n 's/^      | //p' <<<"$out")")" "$shown" "T35e $role: the process is in the tree"
        assert_absent "$out" "cleanup incomplete" "T35e $role: the cleanup was shown"
        assert_eq "$(tree_survivors)" "" "T35e $role: nothing survives"
        end_bystander "T35e $role:"
    done
fi

if anchors_work; then
    echo "T35c: a process that lost its parent and left the group is reported and ended at the deadline"
    d=$(new_repo_sandbox t35c)
    write_detach_fixture "$d"
    commit_sandbox "$d"
    for arm in serial jobs; do
        tree_env "$d" "detach-$arm"
        start_bystander
        jobs_arg=()
        [[ "$arm" == serial ]] || jobs_arg=(--jobs 2)
        out=$(PATH="$FIXTURE_DIR:$PATH" bash "$d/run_all.sh" ${jobs_arg[@]+"${jobs_arg[@]}"} --timeout 3 2>&1)
        assert_contains "$out" "FAIL  test_detach.sh (timed out after 3s)" "T35c $arm: the suite is timed out"
        assert_contains "$(tree_row detached "$(sed -n 's/^      | //p' <<<"$out")")" "sleep 60" \
            "T35c $arm: the process is in the tree"
        if [[ -n "$NATIVE_TOOL" ]]; then
            native=$(sed -E 's|^native ([0-9]+)/.*|\1|' "$TREE_DIR/natives")
            assert_eq "$(sed -nE 's/^      \| +([0-9]+) .*python.* \(Windows pids\)$/\1/p' <<<"$out")" "$native" \
                "T35c $arm: so is the native one, and no other native process"
        fi
        assert_eq "$(tree_survivors)" "" "T35c $arm: it does not survive"
        end_bystander "T35c $arm:"
    done
else
    echo "T35c: not run: this host ties no process to a suite once its parent has ended"
fi

if [[ -n "$NATIVE_TOOL" ]]; then
    echo "T35f: a native program the suite's shell started has one row, and the shell that waits for it none"
    d=$(new_sandbox t35f)
    cat > "$d/test_python.sh" <<'EOF'
#!/usr/bin/env bash
python3 -c 'import sys, time; open(sys.argv[1], "w"); time.sleep(60)' "$TREE_DIR/ready"
EOF
    tree_env "$tree_repo" python
    out=$(PATH="$FIXTURE_DIR:$PATH" bash "$d/run_all.sh" --timeout 3 2>&1)
    assert_contains "$out" "FAIL  test_python.sh (timed out after 3s)" "T35f the suite is timed out"
    assert_eq "$(grep -c 'python3.*time.sleep' <<<"$out")" "1" "T35f the program has a row with its command"
    assert_absent "$out" "(Windows pids)" "T35f nothing is shown as a native process beside it"
    assert_absent "$out" "cleanup incomplete" "T35f nothing was left"
fi

if [[ "$(uname -s)" == Darwin ]] && anchors_work; then
    echo "T35d: a process is taken for a suite's by its own mark alone"
    marked_of() { printf '%s\n' "$@" | python3 -B "$SCRIPT_DIR/suite_anchor.py" marked fleet-test.mark | tr '\n' ' '; }
    sandbox-exec -p '(version 1)(allow default)(deny mach-lookup (global-name "fleet-test.mark"))' sleep 60 &
    with_mark=$!
    sandbox-exec -p '(version 1)(allow default)(deny mach-lookup (global-name "fleet-test.other"))' sleep 60 &
    with_other=$!
    sandbox-exec -p '(version 1)(allow default)(deny mach-lookup)' sleep 60 &
    with_none=$!
    sleep 60 & plain=$!
    true & ended=$!
    wait "$ended"
    for (( i = 0; i < 100; i++ )); do [[ -z "$(marked_of "$with_mark")" ]] || break; sleep 0.05; done
    assert_eq "$(marked_of "$with_mark" "$with_other" "$with_none" "$plain" "$ended" 1)" "$with_mark " \
        "T35d another mark, a sandbox that refuses every name, no sandbox and an ended process do not count"
    kill -KILL "$with_mark" "$with_other" "$with_none" "$plain"
    wait 2>/dev/null
fi

summarize "run_all.sh deadline tests"
