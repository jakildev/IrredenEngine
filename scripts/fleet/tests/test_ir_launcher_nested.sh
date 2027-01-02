#!/usr/bin/env bash
# Tests for ir-launcher's nested checkouts: which of them a session
# fast-forwards, which it leaves as they were, and the branches it offers.
# One function per row, each on its own fixture and lock root.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

# nested_skips <label> <reason> — a session leaves the checkout as it was and
# reports why.
nested_skips() {
    local before
    before=$(nested_state)
    dock_session settle
    assert_eq "$RC" "0" "$1: the session ends normally"
    assert_eq "$(nested_state)" "$before" "$1: the checkout is byte-identical"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" state) $(checkout_field "$STUB_FIX/checkouts-settled-1" reason)" \
        "skipped $2" "$1: the window is told it was skipped and why"
    assert_contains "$(grep ' nested checkout=inner ' "$LAUNCH_LOG" | tail -n 1)" \
        "result=skipped branch=$(git -C "$N" symbolic-ref --quiet --short HEAD 2>/dev/null) before=$(nested_head) after=$(nested_head) reason=$2" \
        "$1: the log names the reason and both revisions"
}

nested_refresh() {
    echo "T16: a nested checkout follows the branch it is on"
    local old line
    dock_fixture nested
    add_nested inner
    old=$(nested_head)
    advance_nested main "nested B"
    dock_session settle
    assert_eq "$RC" "0" "the session ends normally"
    assert_eq "$(nested_head)" "$(origin_head main)" "a clean checkout behind origin is fast-forwarded"
    assert_eq "$(cat "$N/content")" "nested B" "its files are origin's"
    line=$(grep ' nested checkout=inner ' "$LAUNCH_LOG" | tail -n 1)
    assert_contains "$line" "result=advanced branch=main before=$old after=$(origin_head main) reason=none" \
        "the log names the checkout, branch and both revisions"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" checkout) $(checkout_field "$STUB_FIX/checkouts-settled-1" state) $(checkout_field "$STUB_FIX/checkouts-settled-1" revision)" \
        "inner advanced $(origin_head main)" "the window is told the checkout advanced, and to what"
    assert_contains "$(grep ' env n=1 ' "$STUB_FIX/events.log")" \
        "checkouts=build-launcher/checkouts request=build-launcher/checkout-request" \
        "the launcher is given the checkouts file and the request file"
    assert_contains "$(cat "$STUB_FIX/checkouts-settled-1")" "option=main" "the branch is offered"

    dock_session settle
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" state)" "current" "a checkout at origin's revision reads current"

    git -C "$N" switch -q -c feature
    git -C "$N" push -q -u origin feature
    old=$(nested_head)
    advance_nested feature "nested C"
    dock_session settle
    assert_eq "$(nested_branch) $(nested_head)" "feature $(origin_head feature)" \
        "a branch other than origin's default is followed the same way"
    assert_contains "$(grep ' nested checkout=inner ' "$LAUNCH_LOG" | tail -n 1)" \
        "result=advanced branch=feature before=$old after=$(origin_head feature)" "and logged"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" branch) $(checkout_field "$STUB_FIX/checkouts-settled-1" state)" \
        "feature advanced" "and reported"

    advance_nested feature "nested D"
    echo "edited" >> "$N/content"
    nested_skips "a modified file" "checkout has local changes"
    git -C "$N" checkout -q -- content
    echo "new" > "$N/untracked"
    nested_skips "an untracked file" "checkout has local changes"
    rm -f "$N/untracked"
    git -C "$N" switch -q -c local-only
    nested_skips "a branch origin lacks" "branch is not on origin"
    git -C "$N" switch -q --detach
    nested_skips "a detached HEAD" "checkout is not on a branch"
    git -C "$N" switch -q feature
    git -C "$N" commit -q --allow-empty -m "local work"
    nested_skips "diverged history" "local and remote history are not fast-forward compatible"

    git -C "$N" switch -q main
    git -C "$N" commit -q --allow-empty -m "ahead of origin"
    old=$(nested_state)
    dock_session settle
    assert_eq "$(nested_state)" "$old" "a branch ahead of origin is left alone"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" state) $(checkout_field "$STUB_FIX/checkouts-settled-1" reason)" \
        "current branch has commits origin lacks" "and reads current, with the reason"
}

nested_offline() {
    echo "T16: a nested fetch that fails changes nothing else"
    local before
    dock_fixture nested-offline
    add_nested inner
    git -C "$N" remote set-url origin "$TMP/missing-nested-remote"
    advance_remote "revision B"
    before=$(nested_state)
    dock_session settle
    assert_eq "$RC" "0" "the session ends normally"
    assert_eq "$(nested_state)" "$before" "the checkout is byte-identical"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" state) $(checkout_field "$STUB_FIX/checkouts-settled-1" reason)" \
        "skipped fetch failed; continuing offline" "the window is told the fetch failed"
    assert_log_fields "the engine refresh" advanced yes ready
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "ready" "the launcher's own update still completes"
    assert_eq "$(cat "$INST/$(current)/scripts/version")" "v2" "and is installed at quit"
}

nested_none() {
    echo "T16: a checkout with no nested checkout"
    dock_fixture nested-none
    mkdir -p "$R/creations/plain" "$R/creations/worktree" "$R/.git/info"
    echo "gitdir: elsewhere" > "$R/creations/worktree/.git"
    echo 'creations/' >> "$R/.git/info/exclude"
    dock_session settle
    assert_eq "$RC" "0" "the session ends normally"
    [[ -f "$R/build-launcher/checkouts" && ! -s "$R/build-launcher/checkouts" ]] \
        && ok "the checkouts file is written empty" || bad "checkouts: $(cat "$R/build-launcher/checkouts" 2>&1)"
    assert_absent "$(cat "$LAUNCH_LOG")" " nested checkout=" "a plain directory and a worktree are not nested checkouts"
}

nested_pruned() {
    echo "T16: a branch origin deleted is neither followed nor offered"
    dock_fixture nested-pruned
    add_nested inner
    git -C "$N" switch -q -c gone
    git -C "$N" push -q -u origin gone
    advance_nested gone "gone B"
    advance_nested stale-remote "stale work"
    git -C "$N" fetch -q origin
    assert_eq "$(git -C "$N" rev-parse refs/remotes/origin/gone)" "$(origin_head gone)" \
        "the checkout has fetched the newer tip of the branch it is on"
    git --git-dir="$N_REMOTE" update-ref -d refs/heads/gone
    git --git-dir="$N_REMOTE" update-ref -d refs/heads/stale-remote
    nested_skips "a branch deleted at origin" "branch is not on origin"
    assert_absent "$(cat "$STUB_FIX/checkouts-settled-1")" "option=stale-remote" \
        "a branch only origin had is no longer offered"
    assert_contains "$(cat "$STUB_FIX/checkouts-settled-1")" "option=gone" \
        "the local branch is still offered"
}

nested_same_name_tag() {
    echo "T16: a tag that shares the branch's name changes nothing"
    dock_fixture nested-tag
    add_nested inner
    git -C "$N" tag main
    git -C "$N" tag origin/main
    git -C "$R" tag master
    git -C "$R" tag origin/master
    advance_nested main "nested B"
    # Where a branch read as `heads/main` would lead.
    advance_nested other "another branch"
    git --git-dir="$N_REMOTE" update-ref refs/heads/heads/main "$(origin_head other)"
    advance_nested topic "topic work"
    advance_remote "revision B"
    dock_session settle
    assert_eq "$(nested_head)" "$(origin_head main)" "the checkout is fast-forwarded to origin's branch, not the tag's namesake"
    assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-1" branch) $(checkout_field "$STUB_FIX/checkouts-settled-1" state)" \
        "main advanced" "the window is told the branch by its own name"
    assert_eq "$(git -C "$R" rev-parse HEAD)" "$(git --git-dir="$REMOTE" rev-parse refs/heads/master)" \
        "the engine checkout is fast-forwarded past its own tags"
    assert_log_fields "the engine refresh" advanced yes ready

    git -C "$N" tag topic main
    switch_request 'checkout=inner\nbranch=topic\n'
    dock_session switch settle
    assert_eq "$(git -C "$N" symbolic-ref HEAD) $(nested_head)" "refs/heads/topic $(origin_head topic)" \
        "a switch creates the branch, not a checkout of the tag"
    switch_request 'checkout=inner\nbranch=main\n'
    dock_session switch settle
    assert_eq "$(git -C "$N" symbolic-ref HEAD) $(nested_head)" "refs/heads/main $(origin_head main)" \
        "and a switch back lands on the branch"
}

nested_options_cap() {
    echo "T16: a request may name only a branch the window offers"
    local i shown
    dock_fixture nested-cap
    add_nested inner
    for i in $(seq 1 25); do
        GIT_COMMITTER_DATE="2001-01-$(printf '%02d' "$i")T00:00:00Z" \
            git -C "$N" commit-tree -m "b$i" "$(git -C "$N" write-tree)" > "$STUB_FIX/oid"
        git -C "$N" branch "b$i" "$(cat "$STUB_FIX/oid")"
    done
    switch_request 'checkout=inner\nbranch=b2\n'
    switch_refused "a real branch past the offered ones" "refused a branch switch: inner does not offer that branch"
    shown=$(grep '^option=' "$STUB_FIX/checkouts-settled-2")
    assert_eq "$(printf '%s\n' "$shown" | wc -l | tr -d ' ') $(printf '%s\n' "$shown" | sed -n '1p;$p' | tr '\n' ' ')" \
        "24 option=main option=b3 " "24 are offered, the current one first and the oldest left out"
    switch_request 'checkout=inner\nbranch=b3\n'
    dock_session switch settle
    assert_eq "$(nested_branch)" "b3" "the last one offered can be switched to"
}

# track_upstream <branch> — origin's <branch>, created from main when origin
# has none, starts tracking local.cfg.
track_upstream() {
    git -C "$N_WORK" fetch -q origin
    if git -C "$N_WORK" show-ref --verify --quiet "refs/remotes/origin/$1"; then
        git -C "$N_WORK" checkout -q -B "$1" "origin/$1"
    else
        git -C "$N_WORK" checkout -q -B "$1" origin/main
    fi
    echo "theirs" > "$N_WORK/local.cfg"
    git -C "$N_WORK" add local.cfg
    git -C "$N_WORK" commit -qm "track local.cfg"
    git -C "$N_WORK" push -q origin "$1"
}

nested_ignored() {
    echo "T16: an ignored local file survives a refresh and a switch"
    local before
    dock_fixture nested-ignored
    add_nested inner
    mkdir -p "$N/.git/info"
    echo 'local.cfg' >> "$N/.git/info/exclude"
    echo "mine" > "$N/local.cfg"
    assert_eq "$(git -C "$N" status --porcelain --untracked-files=normal)" "" \
        "git status does not show the ignored file"

    track_upstream tracked
    git -C "$N" fetch -q origin
    before=$(nested_state)
    switch_request 'checkout=inner\nbranch=tracked\n'
    dock_session switch settle
    assert_eq "$RC $(launches)" "0 2" "a switch onto a branch that tracks the file reopens the launcher once"
    assert_eq "$(nested_state)" "$before" "the switch leaves the file, the index, HEAD and the branches as they were"
    assert_eq "$(cat "$N/local.cfg")" "mine" "the ignored file keeps its content"
    assert_contains "$(checkout_field "$STUB_FIX/checkouts-settled-2" notice)" \
        "refused to switch inner to tracked: it would replace the ignored file local.cfg" \
        "the next window is told the switch was refused"

    track_upstream main
    nested_skips "an ignored file origin now tracks" "fast-forward failed"
    assert_eq "$(cat "$N/local.cfg")" "mine" "the ignored file keeps its content"

    rm -f "$N/local.cfg"
    dock_session settle
    assert_eq "$(nested_head) $(cat "$N/local.cfg")" "$(origin_head main) theirs" \
        "with the file gone the same refresh advances"
}

run_dock_rows nested_refresh nested_offline nested_none nested_pruned nested_same_name_tag \
    nested_options_cap nested_ignored

assert_no_launcher_left

summarize "ir-launcher nested checkout tests"
