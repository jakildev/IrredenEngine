#!/usr/bin/env bash
# Tests for ir-launcher refreshing a nested checkout that someone changes by hand
# in the middle of the refresh: at the fetch, and after each of the two checks
# behind it. The change goes through a git on PATH that runs it first.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

# git_acts — a git on PATH that runs $STUB_FIX/act once, just before the
# supervisor's first `$STUB_FIX/act-at` in inner.
git_acts() {
    { printf '#!/usr/bin/env bash\nREAL_GIT="%s"\n' "$REAL_GIT"; cat <<'EOS'; } > "$STUB/git"
F="$STUB_FIX"
if [[ -e "$F/act-at" && " $* " == *" creations/inner "* && " $* " == *" $(cat "$F/act-at") "* ]]; then
    rm -f "$F/act-at"
    "$F/act" "$REAL_GIT" creations/inner >> "$F/act.log" 2>&1
fi
exec "$REAL_GIT" "$@"
EOS
    chmod +x "$STUB/git"
}

# act_by_hand <git command> <script> — what git_acts runs, and before which
# command. The script has git, the checkout as $N and the linked worktree as $W,
# and stops at its first failure; nested_state then goes to $STUB_FIX/acted.
act_by_hand() {
    {
        printf '#!/usr/bin/env bash\nset -e\nREAL="$1" N="$2" W="%s"\ngit() { "$REAL" "$@"; }\n' "$W"
        declare -f nested_branch nested_head nested_state
        printf '%s\nnested_state > "$STUB_FIX/acted"\n' "$2"
    } > "$STUB_FIX/act"
    chmod +x "$STUB_FIX/act"
    rm -f "$STUB_FIX/acted"
    echo "$1" > "$STUB_FIX/act-at"
}
# refresh_acted <label> — one Dock session, in which the change must be made.
refresh_acted() {
    dock_session settle
    [[ -e "$STUB_FIX/acted" ]] && ok "$1: the change was made" || bad "$1: no change was made"
    rm -f "$STUB_FIX/act-at"
}
assert_told() { # <state and reason> <label>
    assert_eq "$(settled 1 state) $(settled 1 reason)" "$1" "$2: the window is told"
}

# moved_fixture <name> — inner on main, and its branch topic one commit behind
# origin's ($at, $tip) in the linked worktree $W.
moved_fixture() {
    dock_fixture "$1"
    add_nested inner
    W="$TMP/$(basename "$R").linked"
    advance_nested topic "topic A"
    at=$(origin_head topic)
    git -C "$N" fetch -q origin
    git -C "$N" worktree add -q "$W" topic 2>/dev/null
    advance_nested topic "topic B"
    tip=$(origin_head topic)
    git_acts
}
# start_follow <label> — inner follows origin's topic at $at, and origin is at $tip.
start_follow() {
    git -C "$W" switch -q topic
    git --git-dir="$N_REMOTE" update-ref refs/heads/topic "$at"
    follow_topic
    assert_eq "$(settled 2 follows) $(nested_head)" "origin $at" "$1: it starts as a follow"
    git --git-dir="$N_REMOTE" update-ref refs/heads/topic "$tip"
}

moved_by_hand() {
    echo "T17: a move by hand while the launcher refreshes ends the following"
    local at tip label act when want
    moved_fixture moved

    # The branch, the followed commit and the local branch are all at $at, so only
    # HEAD's own state tells the move. At `switch` the last check has passed: HEAD
    # then goes to origin's commit, and still no branch is written.
    while IFS='|' read -r when want label act; do
        git -C "$N" switch -q main
        start_follow "$label"
        act_by_hand "$when" "$act"
        refresh_acted "$label"
        assert_eq "$(git -C "$N" rev-parse refs/heads/topic)" "$at" "$label: the local branch stays"
        assert_eq "$(nested_branch) $(nested_head)" "${want%%;*}" "$label: the checkout is where it should be"
        assert_told "${want#*;}" "$label"
    done <<CASES
fetch|topic $at;skipped checkout changed during fetch|onto the branch, at the fetch|git -C "\$W" switch -q --detach; git -C "\$N" switch -q topic
merge-base|topic $at;skipped checkout changed during fetch|onto the branch, after the first check|git -C "\$W" switch -q --detach; git -C "\$N" switch -q topic
switch|(detached) $tip;advanced |onto the branch, after the last check|git -C "\$W" switch -q --detach; git -C "\$N" switch -q topic
fetch|(detached) $at;skipped checkout changed during fetch|away and back, at the fetch|git -C "\$N" switch -q main; git -C "\$N" switch -q --detach $at
merge-base|(detached) $at;skipped checkout changed during fetch|away and back, after the first check|git -C "\$N" switch -q main; git -C "\$N" switch -q --detach $at
fetch|(detached) $tip;advanced |no move|:
CASES

    # A checkout on a branch, moved to a new one at the same commit.
    git -C "$N" switch -q main
    at=$(nested_head)
    advance_nested main "main B"
    label="a new branch, after the first check"
    act_by_hand merge-base 'git -C "$N" switch -q -c mine'
    refresh_acted "$label"
    assert_eq "$(nested_branch) $(nested_head) $(git -C "$N" rev-parse main)" "mine $at $at" \
        "$label: neither branch moves"
    assert_told "skipped checkout changed during fetch" "$label"
    rm -f "$STUB/git"
}

changed_by_hand() {
    echo "T18: a change by hand is seen up to the last check, and git itself keeps work after it"
    local at tip main_at main_tip start when why label act refs
    moved_fixture changed
    main_at=$(nested_head)
    advance_nested main "main B"
    main_tip=$(origin_head main)
    git -C "$N" switch -q -c ahead
    git -C "$N" commit -q --allow-empty -m "only here"
    git -C "$N" switch -q main

    # At `merge-base` the last check is still to come. At `switch`, for a followed
    # checkout, and at `merge`, for one on a branch, it has passed.
    while IFS='|' read -r start when why label act; do
        git -C "$N" bisect reset >/dev/null 2>&1
        git -C "$N" config --unset merge.autoStash
        git -C "$N" switch -q -f main
        git -C "$N" reset -q --hard "$main_at"
        git -C "$N" clean -fdq
        if [[ "$start" == "follows" ]]; then
            git --git-dir="$N_REMOTE" update-ref refs/heads/main "$main_at"
            start_follow "$label"
        fi
        git --git-dir="$N_REMOTE" update-ref refs/heads/main "$main_tip"
        act_by_hand "$when" "$act"
        refresh_acted "$label"
        assert_eq "$(nested_state)" "$(cat "$STUB_FIX/acted")" \
            "$label: HEAD, every branch and every file stay as they were left"
        assert_told "skipped $why" "$label"
    done <<'CASES'
follows|merge-base|checkout changed during fetch|followed, a new file before the last check|echo "by hand" > "$N/local.txt"
branch|merge-base|checkout changed during fetch|on a branch, a new file before the last check|echo "by hand" > "$N/local.txt"
follows|merge-base|checkout changed during fetch|followed, a bisect before the last check|git -C "$N" bisect start
follows|switch|fast-forward failed|followed, an edit to an incoming file after the last check|echo "by hand" >> "$N/content"
branch|merge|fast-forward failed|on a branch, an edit to an incoming file after the last check|echo "by hand" >> "$N/content"
branch|merge|fast-forward failed|on a branch with merge.autoStash, an edit to an incoming file after the last check|git -C "$N" config merge.autoStash true; echo "by hand" >> "$N/content"
branch|merge|fast-forward failed|on a branch, put on one with a commit origin lacks after the last check|git -C "$N" switch -q ahead
CASES

    label="on a branch with --squash in its merge options"
    git -C "$N" switch -q main
    git -C "$N" config branch.main.mergeOptions --squash
    act_by_hand merge :
    refresh_acted "$label"
    assert_eq "$(nested_branch) $(nested_head) $(git -C "$N" status --porcelain)" "main $main_tip " \
        "$label: the branch itself advances, and the tree is clean"
    assert_told "advanced " "$label"
    git -C "$N" config --unset branch.main.mergeOptions
    git -C "$N" reset -q --hard "$main_at"

    label="stated limit (#7236): on a branch, put on a new one at the same commit after the last check"
    git -C "$N" switch -q main
    refs=$(git -C "$N" for-each-ref --format='%(refname) %(objectname)' refs/heads)
    act_by_hand merge 'git -C "$N" switch -q -c mine'
    refresh_acted "$label"
    assert_eq "$(nested_branch) $(git -C "$N" rev-parse refs/heads/main)" "mine $main_at" \
        "$label: the first branch stays at its commit"
    assert_eq "$(git -C "$N" rev-parse refs/heads/mine)" "$main_tip" "$label: the new one goes to origin's commit"
    assert_eq "$(git -C "$N" for-each-ref --format='%(refname) %(objectname)' refs/heads | grep -v '^refs/heads/mine ')" \
        "$refs" "$label: no other branch moves"
    assert_told "advanced " "$label"
    rm -f "$STUB/git"
}

run_dock_rows moved_by_hand changed_by_hand

assert_no_launcher_left

summarize "ir-launcher moved checkout tests"
