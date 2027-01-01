#!/usr/bin/env bash
# Tests for ir-launcher's branch switch in a nested checkout: the requests it
# honours or refuses, and a switch during a fast-forward, a build or an update.
# One function per row, each on its own fixture and lock root.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

nested_switch() {
    echo "T16: the launcher switches a nested checkout's branch"
    local before
    dock_fixture nested-switch
    add_nested inner
    advance_nested feature "feature work"
    git -C "$N" fetch -q origin
    git -C "$N" branch -q --track feature origin/feature
    advance_nested remote-only "remote work"

    switch_request 'checkout=inner\nbranch=feature\n'
    dock_session switch settle
    assert_eq "$RC $(launches)" "0 2" "a switch reopens the launcher once and ends with its code"
    assert_eq "$(nested_branch) $(cat "$N/content")" "feature feature work" "the checkout is on the branch asked for"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-2" notice)" "switched inner to feature" \
        "the next window is told the switch happened"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-2" branch)" "feature" "and reads the new branch"
    assert_contains "$(cat "$LAUNCH_LOG")" " switch switched inner to feature" "the switch is logged"
    assert_absent "$(nth_launch 2)" "--update-failed" "the reopened launcher shows no failure"
    dock_session settle
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" notice)" "" "the outcome is shown by one session only"

    switch_request 'checkout=inner\nbranch=remote-only\n'
    dock_session settleswitch settle
    assert_eq "$(nested_branch) $(nested_head)" "remote-only $(origin_head remote-only)" \
        "a branch only origin has is checked out"
    assert_eq "$(git -C "$N" rev-parse --abbrev-ref 'remote-only@{upstream}')" "origin/remote-only" \
        "as a local branch that tracks it"

    switch_request 'checkout=ghost\nbranch=main\n'
    switch_refused "an undiscovered checkout" "refused a branch switch: the request names no nested checkout"
    switch_request 'checkout=../creations/inner\nbranch=main\n'
    switch_refused "a path for a name" "refused a branch switch: the request names no nested checkout"
    switch_request 'checkout=inner\nbranch=nowhere\n'
    switch_refused "an unlisted branch" "refused a branch switch: inner does not offer that branch"
    switch_request 'checkout=inner\nbranch=--orphan\n'
    switch_refused "an option for a branch" "refused a branch switch: inner does not offer that branch"
    switch_request 'checkout=inner\nbranch=remote-only\n'
    switch_refused "the branch it is on" "inner is already on remote-only"
    switch_request 'checkout=inner\n'
    switch_refused "a request with one line" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main\nbranch=feature\n'
    switch_refused "a request with three lines" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main\n\n'
    switch_refused "a blank third line" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main\n\nbranch=feature\n'
    switch_refused "lines after a blank third line" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main\nx'
    switch_refused "an unterminated third line" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main\n\0000'
    switch_refused "a NUL byte after the second line" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=ma\0000in\n'
    switch_refused "a NUL byte inside a name" "ignored a branch switch request that could not be read"
    switch_request 'checkout=inner\nbranch=main'
    switch_refused "an unterminated second line" "ignored a branch switch request that could not be read"
    switch_request 'branch=main\ncheckout=inner\n'
    switch_refused "the two lines swapped" "ignored a branch switch request that could not be read"
    switch_request "checkout=inner\\nbranch=$(printf 'x%.0s' $(seq 1 1100))\\n"
    switch_refused "an oversized request" "ignored a branch switch request that could not be read"
    echo "new" > "$N/untracked"
    switch_request 'checkout=inner\nbranch=main\n'
    switch_refused "a checkout with local changes" \
        "refused to switch inner to main: the checkout has local changes"
    rm -f "$N/untracked"

    before=$(nested_state)
    dock_session 87
    assert_eq "$RC $(launches)" "87 1" "exit 87 with no request is an ordinary failed exit"
    assert_eq "$(nested_state)" "$before" "and switches nothing"

    advance_nested main "main moved"
    switch_request 'checkout=inner\nbranch=main\n'
    set_codes switch 0
    rm -f "$STUB_FIX/uname-darwin"
    launch
    assert_eq "$RC $(launches)" "0 2" "a terminal launch honours a switch"
    assert_eq "$(nested_branch) $(cat "$N/content")" "main nested A" "and does not fetch or fast-forward"
    assert_eq "$(checkout_field "$R/build-launcher/checkouts" state) $(checkout_field "$R/build-launcher/checkouts" reason)" \
        "unknown not checked: a terminal launch does not fetch" "which the window is told"
}

# slow_nested — origin's main gains twelve files that take 0.1 s each to
# check out in $N.
slow_nested() {
    local i
    git -C "$N" config filter.slow.clean cat
    git -C "$N" config filter.slow.smudge "sh -c 'sleep 0.1; cat'"
    mkdir -p "$N/.git/info"
    echo '*.slow filter=slow' > "$N/.git/info/attributes"
    git -C "$N_WORK" fetch -q origin
    git -C "$N_WORK" checkout -q -B main origin/main
    for (( i = 0; i < 12; i++ )); do echo "file $i" > "$N_WORK/f$i.slow"; done
    git -C "$N_WORK" add .
    git -C "$N_WORK" commit -qm "slow files"
    git -C "$N_WORK" push -q origin main
}

nested_signal_in_merge() {
    echo "T16: neither a signal nor a switch interrupts a nested fast-forward"
    dock_fixture nested-merge
    add_nested inner
    slow_nested
    set_codes hold
    start_supervisor
    # The second of the twelve files: the tree is part new, part old.
    wait_for "$N/f1.slow" 150 || bad "the nested fast-forward never started"
    kill -TERM "$S"
    supervisor_rc 150
    assert_eq "$RC" "143" "signal: the supervisor ends"
    assert_eq "$(git -C "$N" status --porcelain)" "" "signal: the checkout is clean"
    assert_eq "$(nested_branch) $(nested_head)" "main $(origin_head main)" "signal: the fast-forward completed"

    dock_fixture nested-merge-switch
    add_nested inner
    advance_nested feature "feature work"
    git -C "$N" fetch -q origin
    slow_nested
    switch_request 'checkout=inner\nbranch=feature\n'
    set_codes holdswitch settle
    start_supervisor
    wait_for "$N/f1.slow" 150 || bad "the nested fast-forward never started"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 300
    assert_eq "$RC $(launches)" "0 2" "switch: the launcher reopens once"
    assert_eq "$(git -C "$N" rev-parse refs/heads/main)" "$(origin_head main)" "switch: the fast-forward completed first"
    assert_eq "$(nested_branch) $(nested_head) $(git -C "$N" status --porcelain)" "feature $(origin_head feature) " \
        "switch: then the checkout moved to the branch, clean"
}

nested_switch_while_updating() {
    echo "T16: a switch while the launcher updates"
    local before old built
    dock_fixture nested-switch-build
    add_nested inner
    advance_nested feature "feature work"
    old=$(current)
    advance_remote "revision B"
    touch "$STUB_FIX/build-hold"
    switch_request 'checkout=inner\nbranch=feature\n'
    set_codes holdswitch settle
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the background build never started"
    before=$(descendants "$S")
    # The held build keeps waiting; the reopened launcher's does not.
    rm -f "$STUB_FIX/build-hold"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 300
    assert_eq "$RC $(launches)" "0 2" "during the build: the launcher reopens once"
    assert_eq "$(still_alive $before)" "" "during the build: the build is gone"
    assert_contains "$(cat "$LAUNCH_LOG")" "outcome state=cancelled reason=a branch switch was requested" \
        "during the build: the cancelled update is logged"
    assert_contains "$(nth_launch 2)" "dir=$old " "during the build: the reopened launcher is the old copy"
    assert_eq "$(nested_branch)" "feature" "during the build: the checkout is on the branch"
    assert_eq "$(cat "$INST/$(current)/scripts/version")" "v2" "during the build: the reopened session updates the launcher"

    dock_fixture nested-switch-staged
    add_nested inner
    advance_nested feature "feature work"
    advance_remote "revision B"
    switch_request 'checkout=inner\nbranch=feature\n'
    set_codes holdswitch settle
    start_supervisor
    wait_until 200 status_is ready || bad "the update was never staged"
    built=$(builds)
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 300
    assert_eq "$RC $(launches)" "0 2" "with a staged copy: the launcher reopens once"
    assert_contains "$(nth_launch 2)" "ver=v2" "with a staged copy: the reopened launcher is the new copy"
    assert_eq "$(builds)" "$built" "with a staged copy: nothing is built again"
    assert_eq "$(nested_branch)" "feature" "with a staged copy: the checkout is on the branch"
}

run_dock_rows nested_switch nested_signal_in_merge nested_switch_while_updating

assert_no_launcher_left

summarize "ir-launcher nested switch tests"
