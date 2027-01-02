#!/usr/bin/env bash
# Tests for the branches ir-launcher offers in a nested checkout: their order
# and cap, origin's default branch, and the choices it marks as refused, each of
# which the supervisor must then refuse too. One function per row, each on its
# own fixture and lock root.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

# commit_at <text> <date> — a commit of $N's current files with that time.
commit_at() {
    GIT_COMMITTER_DATE="$2" git -C "$N" commit-tree -m "$1" "$(git -C "$N" write-tree)"
}
offered() { sed -n 's/^option=//p' "$STUB_FIX/checkouts-settled-$1" | tr '\n' ' '; }
settled() { checkout_field "$STUB_FIX/checkouts-settled-$1" "$2"; }
fact() {
    awk -v want="option=$2" -v fact="option_$3=" '
        /^option=/ { on = ($0 == want) }
        on && index($0, fact) == 1 { print substr($0, length(fact) + 1) }' "$STUB_FIX/checkouts-settled-$1"
}

offers_order() {
    echo "T18: branches are offered newest first, local and origin's together"
    local i expected="" day
    dock_fixture offers-order
    add_nested inner
    git -C "$N" remote set-head origin main
    for i in $(seq 1 26); do
        day="2030-01-$(printf '%02d' "$i")T00:00:00Z"
        git -C "$N" branch "b$i" "$(commit_at "b$i" "$day")"
    done
    # One name on both sides, newer at origin; two names at one time; one name
    # only origin has, newest of all.
    git -C "$N" push -q origin "$(commit_at "b1 at origin" 2030-02-02T00:00:00Z):refs/heads/b1"
    git -C "$N" branch tie-b "$(commit_at tie 2030-02-01T00:00:00Z)"
    git -C "$N" branch tie-a "$(commit_at tie 2030-02-01T00:00:00Z)"
    git -C "$N" push -q origin "$(commit_at fresh 2030-03-01T00:00:00Z):refs/heads/fresh"
    dock_session settle
    for (( i = 26; i >= 7; i-- )); do expected+="b$i "; done
    assert_eq "$(offered 1)" "fresh b1 tie-a tie-b $expected" \
        "24 are offered: origin's newest first, a name once, ties by name, the oldest left out"
    assert_eq "$(fact 1 b1 time) $(fact 1 b1 tip) $(fact 1 b1 differs)" "1896220800 local 1" \
        "a name on both sides is dated by its newer tip and says which one it uses"
    assert_eq "$(fact 1 fresh tip)$(fact 1 fresh differs)$(fact 1 fresh held)" "origin" "a branch only origin has"
    assert_eq "$(settled 1 branch) $(settled 1 default) $(settled 1 default_tip)" "main main local" \
        "the branch it is on and origin's default are named though both are past the cap"

    switch_request 'checkout=inner\nbranch=b2\n'
    switch_refused "a real branch past the cap" "refused a branch switch: inner does not offer that branch"
    switch_request 'checkout=inner\nbranch=fresh\n'
    dock_session switch settle
    assert_eq "$(nested_branch) $(nested_head)" "fresh $(origin_head fresh)" "the first row can be switched to"
    switch_request 'checkout=inner\nbranch=main\n'
    dock_session switch settle
    assert_eq "$(nested_branch)" "main" "and the default past the cap is the way back"
}

# refused_choice <label> <branch> <reason> — the report gives the reason before
# the window closes, and the supervisor refuses a request that came anyway.
refused_choice() {
    switch_request "checkout=inner\\nbranch=$2\\n"
    switch_refused "$1" "refused to switch inner to $2: $3"
    assert_eq "$(fact 2 "$2" refusal)$(settled 2 blocked)" "$3" "$1: the report says it first"
}

offers_refused() {
    echo "T18: a choice the supervisor would refuse is marked with its reason"
    local held
    dock_fixture offers-refused
    add_nested inner
    git -C "$N" branch other
    git -C "$N" branch held-local
    held="$TMP/offers-refused.held"
    git -C "$N" worktree add -q "$held" held-local
    # Some gits set origin's HEAD on a fetch.
    git -C "$N" config remote.origin.followRemoteHEAD never
    git -C "$N" remote set-head -d origin 2>/dev/null
    dock_session settle
    assert_eq "$(settled 1 default)" "" "without origin's HEAD no default branch is guessed"
    git -C "$N" symbolic-ref refs/remotes/origin/HEAD refs/remotes/origin/gone
    dock_session settle
    assert_eq "$(settled 1 default) $(settled 1 default_refusal)" "gone origin no longer has it" \
        "a default branch that is gone is named with its reason"
    switch_request 'checkout=inner\nbranch=gone\n'
    switch_refused "a default branch that is gone" "refused to switch inner to gone: origin no longer has it"
    git -C "$N" remote set-head origin main

    refused_choice "a held branch origin lacks" held-local "another worktree holds it and origin has no copy"
    echo "new" > "$N/untracked"
    refused_choice "an untracked file" other "the checkout has local changes"
    rm -f "$N/untracked"
    touch "$N/.git/MERGE_HEAD"
    refused_choice "an unfinished merge" other "a merge, rebase or bisect is unfinished in the checkout"
    rm -f "$N/.git/MERGE_HEAD"
    git -C "$N" switch -q --detach
    git -C "$N" commit -q --allow-empty -m "on no branch"
    refused_choice "commits on no branch" other "the checkout has commits that are on no branch"
    git -C "$N" switch -q main

    # A rebase detaches the worktree but still holds the branch.
    advance_nested rebased "rebased at origin"
    git -C "$N" fetch -q origin
    git -C "$N" branch -q --track rebased origin/rebased
    git -C "$held" switch -q rebased
    echo "x" >> "$held/content"
    git -C "$held" commit -qam "to edit"
    GIT_SEQUENCE_EDITOR="sed -i.bak 's/^pick/edit/'" git -C "$held" rebase -q -i HEAD~1 >/dev/null 2>&1
    assert_eq "$(git -C "$held" symbolic-ref --quiet HEAD)" "" "the worktree is in the middle of a rebase"
    switch_request 'checkout=inner\nbranch=rebased\n'
    dock_session switch settle
    assert_eq "$(nested_branch) $(nested_head)" "(detached) $(origin_head rebased)" \
        "a branch a worktree is rebasing is followed from origin"
}

# tree_branch <branch> <path...> — origin's <branch> tracks each path.
tree_branch() {
    local branch="$1" path
    shift
    git -C "$N_WORK" checkout -q -B "$branch" origin/main
    for path in "$@"; do
        mkdir -p "$(dirname "$N_WORK/$path")"
        echo "theirs" > "$N_WORK/$path"
        git -C "$N_WORK" add -f "$path"
    done
    git -C "$N_WORK" commit -qm "$branch"
    git -C "$N_WORK" push -q origin "$branch"
}

offers_ignored() {
    echo "T18: a switch over an ignored file is refused before the window closes"
    local branch path
    dock_fixture offers-ignored
    add_nested inner
    mkdir -p "$N/.git/info" "$N/out/deep" "$N/plain"
    printf '%s\n' 'local.cfg' 'out/' 'notes' >> "$N/.git/info/exclude"
    echo "mine" > "$N/local.cfg"
    echo "mine" > "$N/out/deep/a"
    echo "mine" > "$N/plain/notes"
    tree_branch same-file local.cfg
    tree_branch file-for-dir out
    tree_branch dir-for-file local.cfg/inside
    tree_branch in-dir out/deep/a
    tree_branch below-file out/deep/a/b
    tree_branch over-parent plain
    tree_branch beside out/deep/b out/new/c plain/other
    git -C "$N" fetch -q origin
    for branch in same-file:local.cfg file-for-dir:out dir-for-file:local.cfg/inside \
        in-dir:out/deep/a below-file:out/deep/a/b over-parent:plain; do
        path="${branch#*:}" branch="${branch%%:*}"
        # git agrees, and leaves the checkout as it was.
        ! git -C "$N" switch -q --no-overwrite-ignore --detach "origin/$branch" 2>/dev/null \
            && ok "$branch: git refuses it" || { bad "$branch: git allows it"; git -C "$N" switch -q main; }
        refused_choice "$branch" "$branch" "it would replace the ignored file $path"
    done
    switch_request 'checkout=inner\nbranch=beside\n'
    dock_session switch settle
    assert_eq "$(nested_branch) $(cat "$N/local.cfg" "$N/out/deep/a" "$N/plain/notes" | tr '\n' ' ')" \
        "beside mine mine mine " "files beside the ignored ones are no conflict"
}

run_dock_rows offers_order offers_refused offers_ignored

assert_no_launcher_left

summarize "ir-launcher nested offer tests"
