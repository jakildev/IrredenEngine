#!/usr/bin/env bash
# Tests for a signal to ir-launcher's Dock supervisor: everything it started
# ends at each stage of an update, and a fast-forward is never cut short.
# One function per row, each on its own fixture and lock root.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

# stop_case <stage> <SIG> <rc>
stop_case() {
    local stage="$1" sig="$2" want="$3" before rc
    dock_fixture "stop-$stage-$sig"
    set_codes hold
    case "$stage" in
        refresh) hang_remote ;;
        lock) advance_remote "revision B"; hold_slots 11 ;;
        build) advance_remote "revision B"; touch "$STUB_FIX/build-hold" ;;
        launcher) set_codes build ;;
    esac
    start_supervisor
    wait_for "$STUB_FIX/launcher-up" 100
    case "$stage" in
        refresh) wait_until 100 has_descendant "$S" "sleep 299" ;;
        lock) wait_until 150 has_descendant "$S" "ir-acquire cpu 4 " ;;
        build) wait_for "$STUB_FIX/build-up" 150 ;;
        launcher) wait_for "$STUB_FIX/launcher-build" 100 && wait_until 150 status_is current ;;
    esac || bad "$sig in $stage: the stage was never reached"
    before=$(descendants "$S")
    kill -"$sig" "$S"
    supervisor_rc 100
    assert_eq "$RC" "$want" "$sig in $stage: the supervisor ends"
    [[ -n "$before" ]] || bad "$sig in $stage: nothing was running"
    assert_eq "$(still_alive $before)" "" "$sig in $stage: no process is left"
    assert_eq "$(lock_holder)" "none" "$sig in $stage: the launcher lock is free"
    rc=0
    IR_CPU_BUDGET=14 "$R/engine/tools/bin/ir-acquire" --timeout 5 \
        cpu "$([[ "$stage" == lock ]] && echo 3 || echo 14)" -- true 2>/dev/null || rc=$?
    assert_eq "$rc" "0" "$sig in $stage: every slot it wanted is free"
    [[ "$stage" != lock ]] || release_slots
}

dock_nothing_survives() {
    echo "T14: a signal ends everything the supervisor started"
    local stage
    for stage in refresh lock build launcher; do
        stop_case "$stage" TERM 143
        stop_case "$stage" INT 130
    done
}

dock_signal_in_merge() {
    echo "T14: a signal never interrupts the fast-forward"
    local i
    dock_fixture merge
    git -C "$R" config filter.slow.clean cat
    git -C "$R" config filter.slow.smudge "sh -c 'sleep 0.1; cat'"
    mkdir -p "$R/.git/info"
    echo '*.slow filter=slow' > "$R/.git/info/attributes"
    for (( i = 0; i < 12; i++ )); do echo "file $i" > "$REMOTE_WORK/f$i.slow"; done
    git -C "$REMOTE_WORK" add .
    advance_remote "slow files"
    set_codes hold
    start_supervisor
    # The second of the twelve files: the tree is part new, part old.
    wait_for "$R/f1.slow" 150 || bad "the fast-forward never started"
    kill -TERM "$S"
    supervisor_rc 150
    assert_eq "$RC" "143" "the supervisor ends"
    assert_eq "$(git -C "$R" status --porcelain)" "" "the checkout is clean"
    assert_eq "$(git -C "$R" rev-parse HEAD)" "$(git --git-dir="$REMOTE" rev-parse master)" \
        "the fast-forward completed"
}

run_dock_rows dock_nothing_survives dock_signal_in_merge

assert_no_launcher_left

summarize "ir-launcher Dock stop tests"
