#!/usr/bin/env bash
# Tests for ir-launcher's Dock sessions: the window opens before the update,
# and a remote, a build or a copy that fails never costs the user the window.
# One function per row, each on its own fixture and lock root.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

dock_window_first() {
    echo "T14: the window opens before the build, which waits without holding slots"
    local rc
    dock_fixture window-first
    advance_remote "revision B"
    hold_slots 11
    set_codes hold
    : > "$STUB_FIX/cmake.log"
    start_supervisor
    wait_for "$STUB_FIX/launcher-up" 50 && ok "the launcher starts within 5 s of a launch whose build must wait" \
        || bad "the launcher did not start within 5 s"
    wait_until 150 has_descendant "$S" "ir-acquire cpu 4 " \
        && ok "the background build asks for 4 of 14 slots" || bad "no 4-slot request below the supervisor"
    assert_eq "$(launcher_builds)" "0" "no build ran before the window"
    rc=0
    "$R/engine/tools/bin/ir-acquire" --timeout 5 cpu 2 -- true 2>/dev/null || rc=$?
    assert_eq "$rc" "0" "a two-slot request is granted while the launcher build waits"
    assert_contains "$(nth_launch 1)" "jobs=10 status=[state=checking installed=$(git -C "$R" rev-parse HEAD~1) " \
        "the launcher gets the other 10 slots and a status naming the installed revision"
    release_slots
    wait_until 150 status_is ready && ok "the status reaches ready with the window still open" \
        || bad "status: $(cat "$STATUS")"
    assert_contains "$(cat "$STUB_FIX/cmake.log")" "-j4 --target IRLauncher" "the build runs with the jobs it acquired"
    assert_contains "$(nth_launch 1)" "dir=$(current) " "current still names the open copy"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 100
    assert_eq "$RC" "0" "a normal quit exits 0"
    assert_eq "$(cat "$INST/$(current)/scripts/version")" "v2" "a normal quit leaves current on the new copy"
    assert_eq "$(grep -c ' launch n=' "$STUB_FIX/events.log")" "1" "a normal quit reopens nothing"
}

dock_hanging_remote() {
    echo "T14: a remote that hangs delays nothing"
    local before
    dock_fixture hanging-remote
    hang_remote
    set_codes hold
    start_supervisor
    wait_for "$STUB_FIX/launcher-up" 50 && ok "the launcher starts within 5 s" || bad "the launcher waited for the remote"
    wait_until 100 has_descendant "$S" "sleep 299" || bad "the fetch is not running"
    before=$(descendants "$S")
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 100
    assert_eq "$RC" "0" "quitting cancels the fetch"
    assert_eq "$(still_alive $before)" "" "nothing of the session outlives the quit"
}

dock_cancel() {
    echo "T14: quitting during the build cancels it"
    local before old
    dock_fixture cancel
    old=$(current)
    advance_remote "revision B"
    touch "$STUB_FIX/build-hold"
    set_codes hold
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the background build never started"
    before=$(descendants "$S")
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 100
    assert_eq "$RC" "0" "the supervisor exits with the launcher's code"
    assert_eq "$(still_alive $before)" "" "the build is gone"
    assert_eq "$(current)" "$old" "current keeps the old copy"
    assert_contains "$(cat "$LAUNCH_LOG")" "outcome state=cancelled" "the cancelled update is logged"
}

dock_update_while_building() {
    echo "T14: Update pressed while the build runs finishes that build"
    dock_fixture update-early
    advance_remote "revision B"
    touch "$STUB_FIX/build-hold"
    set_codes hold86 0
    : > "$STUB_FIX/cmake.log"
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the background build never started"
    touch "$STUB_FIX/launcher-release"
    wait_for "$STUB_FIX/notice-up" 100 && ok "a notice covers the wait" || bad "no notice while the build finishes"
    touch "$STUB_FIX/build-release"
    supervisor_rc 200
    assert_eq "$RC" "0" "the session ends with the reopened copy's code"
    assert_contains "$(nth_launch 2)" "ver=v2" "the new copy reopens"
    assert_eq "$(launcher_builds)" "1" "no second build starts"
}

dock_broken_copy() {
    echo "T14: a broken installed copy is replaced"
    dock_fixture broken
    advance_remote "revision B"
    set_codes 1 0
    launch --app-supervise
    assert_eq "$RC" "0" "the session ends with the new copy's code"
    assert_contains "$(nth_launch 2)" "ver=v2" "the new copy is installed and opened"
    assert_eq "$(cat "$STUB_FIX/launches")" "2" "it is opened once"
    assert_contains "$(cat "$STUB_FIX/events.log")" "notice-closed" "the notice is gone"

    dock_fixture broken-twice
    advance_remote "revision B"
    set_codes 1 1 0
    launch --app-supervise
    assert_eq "$RC $(cat "$STUB_FIX/launches")" "1 2" "a new copy that fails too ends the session"
}

dock_first_build() {
    echo "T14: the first build shows a notice"
    local open build closed before
    new_fixture first-build
    touch "$STUB_FIX/uname-darwin"
    setup_remote
    set_codes 0
    launch --app-supervise
    assert_eq "$RC" "0" "the first launch builds, installs and opens"
    open=$(grep -n ' notice-open ' "$STUB_FIX/events.log" | head -n 1 | cut -d: -f1)
    build=$(grep -n -- "--build .* --target IRLauncher" "$STUB_FIX/events.log" | head -n 1 | cut -d: -f1)
    closed=$(grep -n ' notice-closed' "$STUB_FIX/events.log" | head -n 1 | cut -d: -f1)
    if [[ -n "$open" && -n "$build" && -n "$closed" ]] && (( open < build && build < closed )); then
        ok "the notice opens before the build and closes after it"
    else
        bad "notice open=$open build=$build closed=$closed"
    fi

    new_fixture first-stop
    touch "$STUB_FIX/uname-darwin" "$STUB_FIX/build-hold"
    setup_remote
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the first build never started"
    wait_for "$STUB_FIX/notice-up" 100 || bad "no notice"
    before=$(descendants "$S")
    touch "$STUB_FIX/notice-stop"
    supervisor_rc 100
    assert_eq "$RC" "0" "Stop ends the launch"
    assert_eq "$(still_alive $before)" "" "Stop ends the build"
    assert_eq "$(current)" "<none>" "a stopped first build installs nothing"

    new_fixture first-no-notice
    touch "$STUB_FIX/uname-darwin" "$STUB_FIX/notice-fail"
    setup_remote
    set_codes 0
    launch --app-supervise
    assert_eq "$RC $(cat "$STUB_FIX/launches")" "0 1" "a notice that cannot be shown does not stop the build"
}

dock_staged_survives() {
    echo "T14: a staged copy outlives an interrupted supervisor"
    local built
    dock_fixture staged
    advance_remote "revision B"
    set_codes hold
    start_supervisor
    wait_until 200 status_is ready || bad "the update was never staged"
    kill -TERM "$S"
    supervisor_rc 100
    built=$(builds)
    set_codes settle
    launch --app-supervise
    assert_contains "$(nth_launch 1)" "ver=v2" "the next launch opens the staged copy"
    assert_eq "$(builds)" "$built" "without another build"
}

run_dock_rows dock_window_first \
    dock_hanging_remote \
    dock_cancel \
    dock_update_while_building \
    dock_broken_copy \
    dock_first_build \
    dock_staged_survives

assert_no_launcher_left

summarize "ir-launcher Dock session tests"
