#!/usr/bin/env bash
# Tests for what ir-launcher's Dock sessions record: every decision in the log
# and the status file, the build's CPU share, and the revision a copy is
# stamped with.
# One function per row, each on its own fixture and lock root.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

dock_log_and_status() {
    echo "T14: every decision is on disk and a stale copy says so"
    local old size
    dock_fixture log-skipped
    old=$(git -C "$R" rev-parse HEAD)
    git -C "$R" commit -q --allow-empty -m "local revision"
    touch "$R/untracked-local"
    set_codes settle
    launch --app-supervise
    assert_contains "$(nth_launch 1)" "statusfile=build-launcher/launch-status" \
        "the launcher is given the status file"
    assert_eq "$(status_field "$STUB_FIX/settled" state) $(status_field "$STUB_FIX/settled" installed)" \
        "skipped $old" "a skipped update names the installed revision"
    assert_eq "$(status_field "$STUB_FIX/settled" reason)" "checkout has local changes" "and the reason"
    assert_log_fields "skipped refresh" skipped no skipped

    dock_fixture log-update
    advance_remote "revision B"
    set_codes settle
    launch --app-supervise
    assert_log_fields "refresh and update" advanced yes installed
    set_codes settle
    launch --app-supervise
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "current" "an up-to-date copy reads current"

    dock_fixture log-failed
    advance_remote "revision B"
    touch "$STUB_FIX/build-fail"
    set_codes settle
    launch --app-supervise
    assert_log_fields "failed update" advanced yes failed

    dock_fixture banner-argument
    set_codes 0
    launch --app-supervise
    assert_absent "$(nth_launch 1)" "--update-failed" "a current copy gets no banner argument"
    git -C "$R" commit -q --allow-empty -m "local revision"
    touch "$R/untracked-local"
    set_codes 0
    launch --app-supervise
    assert_contains "$(nth_launch 1)" "--supervised --update-failed build-launcher/launch.log" \
        "one that is behind gets it, with the launch log"
    touch "$STUB_FIX/build-fail"
    set_codes 86 0
    launch --app-supervise
    assert_contains "$(nth_launch 2)" "--supervised --update-failed build-launcher/update.log" \
        "and after a failed update, with the build log"

    dock_fixture log-bound
    yes "2026-01-01T00:00:00Z 1 note filler" | head -c 300000 > "$LAUNCH_LOG"
    launch --update
    size=$(wc -c < "$LAUNCH_LOG" | tr -d ' ')
    (( size > 100000 && size < 262144 )) && ok "the log is cut, not emptied" || bad "launch.log is $size bytes"
    assert_contains "$(head -n 1 "$LAUNCH_LOG")" "2026-01-01T00:00:00Z 1 note filler" "it starts at a whole line"
    set_codes hold
    start_supervisor
    wait_for "$STUB_FIX/launcher-up" 100
    launch --app-supervise
    assert_eq "$RC" "1" "a second Dock launch is refused"
    assert_contains "$(cat "$LAUNCH_LOG")" "outcome state=refused" "and the refusal is logged"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 150
}

dock_build_share() {
    echo "T14: the launcher build's share of the CPU budget"
    new_fixture share
    IR_CPU_BUDGET=14 launch --update
    IR_CPU_BUDGET=4 launch --update
    IR_CPU_BUDGET=1 launch --update
    IR_CPU_BUDGET=14 IR_BUILD_JOBS=2 launch --update
    assert_eq "$(sed -n 's/.* -j\([0-9]*\) --target IRLauncher$/\1/p' "$STUB_FIX/cmake.log" | tr '\n' ' ')" \
        "4 2 1 2 " "4 at budget 14, 2 at 4, 1 at 1, and an explicit IR_BUILD_JOBS wins"
    dock_fixture share-window
    set_codes 0
    IR_CPU_BUDGET=14 IR_BUILD_JOBS=2 launch --app-supervise
    assert_contains "$(nth_launch 1)" "jobs=2 " "an explicit IR_BUILD_JOBS reaches a Build in the window"
}

dock_source_moves() {
    echo "T14: a copy is stamped with the revision it was built from"
    local built
    dock_fixture moving
    built=$(git -C "$R" rev-parse HEAD)
    touch "$STUB_FIX/build-hold"
    "$LAUNCHER" --update > "$STUB_FIX/update.out" 2>&1 &
    S=$!
    wait_for "$STUB_FIX/build-up" 150 || bad "the build never started"
    git -C "$R" commit -q --allow-empty -m "moved during the build"
    touch "$STUB_FIX/build-release"
    supervisor_rc 150
    assert_eq "$RC" "0" "the update completes"
    assert_eq "$(cat "$INST/$(current)/irreden-source-revision")" "$built" "the stamp is the revision before the build"

    rm -f "$STUB_FIX/build-hold" "$R/build-launcher/Makefile"
    launch --update
    assert_eq "$RC" "0" "a tree whose configure was cut short is configured again"
}

run_dock_rows dock_log_and_status dock_build_share dock_source_moves

assert_no_launcher_left

summarize "ir-launcher Dock record tests"
