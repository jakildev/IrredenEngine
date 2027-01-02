#!/usr/bin/env bash
# Tests for the branches ir-launcher offers in a nested checkout: their order
# and cap, origin's default branch, the choices it marks as refused, each of
# which the supervisor must then refuse too, and a choice that changed after it
# was offered. One function per row, each on its own fixture and lock root.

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
    # The same with a local branch of that name, which is still a branch of its own.
    git -C "$N" branch gone
    dock_session settle
    assert_eq "$(settled 1 default) $(settled 1 default_refusal)" "gone origin no longer has it" \
        "a default branch only a local copy is left of is refused as the default"
    assert_eq "$(fact 1 gone tip)$(fact 1 gone refusal)" "local" "while the local branch is offered"
    switch_request 'checkout=inner\nbranch=gone\n'
    dock_session switch settle
    assert_eq "$(nested_branch) $(settled 2 notice)" "gone switched inner to gone" "and can be switched to"
    git -C "$N" switch -q main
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
    # The last two differ from an ignored file in one byte.
    tree_branch beside out/deep/b out/new/c plain/other $'out/a\n7b' 'out/a\0377b'
    # Names git prints quoted, inside an ignored directory and matched themselves.
    local newline=$'plain/two\nlines' tab=$'plain/a\ttab'
    # \037 and a digit: read as one octal escape of four digits, it is another byte.
    local control=$'out/a\0377b' control_file=$'plain/c\037d' deep=$'out/new\nline/x%sy'
    printf '%s\n' 'two*' 'a?tab' 'c?d' '*"quoted"' >> "$N/.git/info/exclude"
    for path in 'out/local"config' 'plain/"quoted"' 'out/caf\303\251' "$newline" "$tab" \
        "$control" "$control_file" "$deep"; do
        mkdir -p "$(dirname "$N/$path")"
        echo "mine" > "$N/$path"
    done
    tree_branch quote-in-dir 'out/local"config'
    tree_branch quote-file 'plain/"quoted"'
    tree_branch backslash-in-dir 'out/caf\303\251'
    tree_branch newline-file "$newline"
    tree_branch tab-file "$tab"
    tree_branch control-in-dir "$control"
    tree_branch control-file "$control_file"
    tree_branch format-in-dir "$deep"
    git -C "$N" fetch -q origin
    for branch in same-file:local.cfg file-for-dir:out dir-for-file:local.cfg/inside \
        in-dir:out/deep/a below-file:out/deep/a/b over-parent:plain \
        'quote-in-dir:out/local"config' 'quote-file:plain/"quoted"' 'backslash-in-dir:out/caf\303\251' \
        'newline-file:plain/two?lines' 'tab-file:plain/a?tab' \
        'control-in-dir:out/a?7b' 'control-file:plain/c?d' 'format-in-dir:out/new?line/x%sy'; do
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

# changed_choice <label> <branch> <change...> — the window is open with <branch>
# offered when <change> runs; the request for that branch comes after it. Sets
# BEFORE to the checkout's state in between.
changed_choice() {
    local label="$1" branch="$2"
    shift 2
    rm -f "$STUB_FIX"/launcher-up "$STUB_FIX"/launcher-release "$STUB_FIX"/checkouts-settled-*
    switch_request "checkout=inner\\nbranch=$branch\\n"
    set_codes settleholdswitch settle
    start_supervisor
    wait_for "$STUB_FIX/launcher-up" 300 || bad "$label: the window never settled"
    assert_contains " $(offered 1)" " $branch " "$label: the open window offers the branch"
    assert_eq "$(fact 1 "$branch" refusal)$(settled 1 blocked)" "" "$label: as one that can be chosen"
    "$@"
    BEFORE=$(nested_state)
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 300
    assert_eq "$RC $(launches)" "0 2" "$label: the launcher reopens once"
}
# changed_refused <label> <notice> — nothing moved, and the next window is told why.
changed_refused() {
    assert_eq "$(nested_state)" "$BEFORE" "$1: the checkout is byte-identical"
    assert_eq "$(settled 2 notice)" "$2" "$1: the next window is told why"
}
edit_checkout() { echo "edited while open" >> "$N/content"; }
add_ignored() { echo "mine" > "$N/late.cfg"; }
hold_branch() { git -C "$N" worktree add -q "$TMP/offers-changed.$1" "$1" 2>/dev/null; }
drop_branch() { git -C "$N" branch -q -D "$1"; }

offers_changed() {
    echo "T18: an offer that changed while the window was open is checked again"
    local topic
    dock_fixture offers-changed
    add_nested inner
    mkdir -p "$N/.git/info"
    echo 'late.cfg' >> "$N/.git/info/exclude"
    tree_branch late late.cfg
    advance_nested topic "topic"
    git -C "$N" fetch -q origin
    git -C "$N" branch -q --track topic origin/topic
    git -C "$N" branch local-only
    git -C "$N" branch dropped

    changed_choice "an edit" local-only edit_checkout
    changed_refused "an edit" "refused to switch inner to local-only: the checkout has local changes"
    git -C "$N" checkout -q -- content
    changed_choice "a new ignored file" late add_ignored
    changed_refused "a new ignored file" \
        "refused to switch inner to late: it would replace the ignored file late.cfg"
    assert_eq "$(cat "$N/late.cfg")" "mine" "a new ignored file: it is kept"
    rm -f "$N/late.cfg"
    changed_choice "a deleted branch" dropped drop_branch dropped
    changed_refused "a deleted branch" "refused a branch switch: inner does not offer that branch"
    changed_choice "a worktree takes a branch origin lacks" local-only hold_branch local-only
    changed_refused "a worktree takes a branch origin lacks" \
        "refused to switch inner to local-only: another worktree holds it and origin has no copy"

    topic=$(git -C "$N" rev-parse refs/heads/topic)
    changed_choice "a worktree takes a branch origin has" topic hold_branch topic
    assert_eq "$(nested_branch) $(nested_head) $(settled 2 follows)" "(detached) $(origin_head topic) origin" \
        "a worktree takes a branch origin has: it is followed from origin instead"
    assert_eq "$(git -C "$TMP/offers-changed.topic" symbolic-ref HEAD) $(git -C "$N" rev-parse refs/heads/topic)" \
        "refs/heads/topic $topic" "a worktree takes a branch origin has: the worktree keeps it"
}

run_dock_rows offers_order offers_refused offers_ignored offers_changed

assert_no_launcher_left

summarize "ir-launcher nested offer tests"
