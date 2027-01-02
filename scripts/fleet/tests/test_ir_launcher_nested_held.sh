#!/usr/bin/env bash
# Tests for ir-launcher following a branch that another worktree of a nested
# repository holds: the choice, the advances after it, the ways back, and every
# state that must not move the checkout. One function per row, each on its own
# fixture and lock root.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

# hold_topic — a linked worktree at $W on `topic`, one commit ahead of origin's,
# with a staged, an unstaged and an untracked change.
hold_topic() {
    W="$TMP/$(basename "$R").held"
    FOLLOW="$N/.git/irreden-launcher-follow"
    advance_nested topic "topic A"
    git -C "$N" fetch -q origin
    git -C "$N" remote set-head origin main
    git -C "$N" worktree add -q "$W" topic 2>/dev/null
    echo "committed" > "$W/local-only"
    git -C "$W" add local-only
    git -C "$W" commit -qm "local work on topic"
    echo "staged" > "$W/staged"
    git -C "$W" add staged
    echo "edited" >> "$W/content"
    echo "untracked" > "$W/untracked"
}

# held_state — everything of the held worktree that must not move: the index as
# raw bytes, since a write that only refreshes it is a write.
held_state() {
    printf 'head %s\n' "$(cat "$N/.git/worktrees/$(basename "$W")/HEAD")"
    printf 'topic %s\n' "$(git -C "$N" rev-parse refs/heads/topic)"
    cksum < "$N/.git/worktrees/$(basename "$W")/index"
    (cd "$W" && find . -type f -print | LC_ALL=C sort | while IFS= read -r f; do cksum "$f"; done)
}

# settled <n> <key> — a field of the report launch <n> read once it settled.
settled() { checkout_field "$STUB_FIX/checkouts-settled-$1" "$2"; }
# fact <n> <branch> <fact> — what that report says of one option.
fact() {
    awk -v want="option=$2" -v fact="option_$3=" '
        /^option=/ { on = ($0 == want) }
        on && index($0, fact) == 1 { print substr($0, length(fact) + 1) }' "$STUB_FIX/checkouts-settled-$1"
}

follow_topic() {
    switch_request 'checkout=inner\nbranch=topic\n'
    dock_session settleswitch settle
}

held_followed() {
    echo "T17: a branch another worktree holds is followed from origin"
    local held
    dock_fixture held
    add_nested inner
    hold_topic
    held=$(held_state)
    follow_topic
    assert_eq "$RC $(launches)" "0 2" "the switch reopens the launcher once"
    assert_eq "$(nested_branch) $(nested_head)" "(detached) $(origin_head topic)" "the checkout is on origin's commit"
    assert_eq "$(cat "$N/content")$(ls "$N")" "topic Acontent" "with exactly the pushed files"
    assert_eq "$(held_state)" "$held" "the other worktree is byte-identical"
    assert_eq "$(settled 2 notice)" "switched inner to origin's topic: another worktree holds the branch" \
        "the next window is told what it shows"
    assert_eq "$(settled 2 branch) $(settled 2 follows) $(settled 2 state) $(settled 2 revision)" \
        "topic origin current $(origin_head topic)" "the report names the branch and its source"
    assert_eq "$(fact 2 topic held)$(fact 2 topic differs)$(fact 2 topic tip)$(fact 2 topic moved)" "11origin" \
        "the option says a worktree holds it and which tip it uses"

    advance_nested topic "topic B"
    dock_session settle
    assert_eq "$(nested_branch) $(nested_head) $(cat "$N/content")" "(detached) $(origin_head topic) topic B" \
        "a later launch advances with origin"
    assert_eq "$(settled 1 state) $(settled 1 branch)" "advanced topic" "and says so"
    assert_eq "$(held_state)" "$held" "the other worktree is still byte-identical"
    advance_nested topic "topic C"
    dock_session settle
    assert_eq "$(nested_head)" "$(origin_head topic)" "and so does the launch after it"

    advance_nested topic "topic D"
    set_codes 0
    rm -f "$STUB_FIX/uname-darwin"
    held=$(nested_head)
    launch
    assert_eq "$(nested_head) $(checkout_field "$R/build-launcher/checkouts" branch)" "$held topic" \
        "a terminal launch does not move it"
    touch "$STUB_FIX/uname-darwin"

    held=$(held_state)
    switch_request 'checkout=inner\nbranch=main\n'
    dock_session switch settle
    assert_eq "$(nested_branch) $(settled 2 follows)" "main " "the default branch is a switch back"
    [[ ! -e "$FOLLOW" ]] && ok "which ends the following" || bad "the record outlived the switch"
    assert_eq "$(held_state)" "$held" "and leaves the other worktree alone"
}

# stays <label> <reason> — a session leaves the detached checkout where it is.
stays() {
    local before held
    before=$(nested_state) held=$(held_state)
    dock_session settle
    assert_eq "$(nested_state)" "$before" "$1: the checkout is byte-identical"
    assert_eq "$(held_state)" "$held" "$1: so is the other worktree"
    assert_eq "$(settled 1 state) $(settled 1 reason)" "$2" "$1: the window is told why"
}

held_not_moved() {
    echo "T17: nothing but a verified descendant moves a followed checkout"
    local good row at url logs
    dock_fixture held-faults
    add_nested inner
    hold_topic
    follow_topic
    good=$(cat "$FOLLOW") at=$(nested_head)
    advance_nested topic "topic B"
    # Origin's `other` is ahead of the followed commit too, so a record that
    # names it would move the checkout if it counted.
    git -C "$N_WORK" push -q origin topic:refs/heads/other

    url=$(git -C "$N" remote get-url origin)
    git -C "$N" remote set-url origin "$TMP/missing"
    stays "offline" "skipped fetch failed; continuing offline"
    git -C "$N" remote set-url origin "$url"

    echo "edited" >> "$N/content"
    stays "local changes" "skipped checkout has local changes"
    git -C "$N" checkout -q -- content

    git -C "$N" fetch -q origin
    git -C "$N" config remote.origin.fetch '+refs/heads/main:refs/remotes/origin/main'
    stays "a fetch that leaves the branch out" "skipped the fetch did not include the branch"
    git -C "$N" config remote.origin.fetch '+refs/heads/*:refs/remotes/origin/*'

    touch "$N/.git/BISECT_LOG"
    stays "an unfinished bisect" "skipped a merge, rebase or bisect is unfinished"
    rm -f "$N/.git/BISECT_LOG"

    # Each of these records is refused, and a refused record is dropped. A case is
    # one line, so the good record goes in with its newlines spelled out.
    local label text
    row=$(printf '%s\n' "$good" | awk '{ printf "%s\\n", $0 }')
    while IFS='|' read -r label text; do
        printf '%b' "$text" > "$FOLLOW"
        stays "$label" "skipped checkout is not on a branch"
        [[ ! -e "$FOLLOW" ]] && ok "$label: the record is dropped" || bad "$label: the record is still there"
    done <<CASES
an empty record|
a record cut short|branch=topic\n
another commit|${row/$at/$(origin_head main)}
another branch in a longer record|branch=main\n$row
another branch for the same move|${row/branch=topic/branch=other}
an option for a branch|${row/topic/--orphan}
a previous-branch expression|${row/topic/@{-1\}}
a trailing line|$row\n
CASES
    printf '%s\n' "$good" > "$STUB_FIX/record"
    ln -s "$STUB_FIX/record" "$FOLLOW"
    stays "a symlink for a record" "skipped checkout is not on a branch"

    # Without the reflog, or its newest entry, nothing shows how HEAD got here.
    logs=$(cat "$N/.git/logs/HEAD")
    for label in "a missing reflog" "an empty reflog" "a reflog without the move"; do
        case "$label" in
            *missing*) rm -f "$N/.git/logs/HEAD" ;;
            *empty*) : > "$N/.git/logs/HEAD" ;;
            *) printf '%s\n' "$logs" | sed '$d' > "$N/.git/logs/HEAD" ;;
        esac
        printf '%s\n' "$good" > "$FOLLOW"
        stays "$label" "skipped checkout is not on a branch"
    done
    printf '%s\n' "$logs" > "$N/.git/logs/HEAD"

    printf '%s\n' "$good" > "$FOLLOW"
    dock_session settle
    assert_eq "$(nested_head)" "$(origin_head topic)" "the record as written still advances the checkout"

    at=$(nested_head)
    advance_nested topic "topic C"
    git -C "$N" switch -q main
    git -C "$N" switch -q --detach "$at"
    stays "a manual move away and back" "skipped checkout is not on a branch"

    # The same with the clock stopped: git writes the launcher's move and the
    # manual one as equal reflog entries.
    git -C "$N" switch -q main
    export GIT_COMMITTER_DATE="2030-01-01T00:00:00Z"
    follow_topic
    at=$(nested_head)
    assert_eq "$(settled 2 follows) $at" "origin $(origin_head topic)" "a stopped clock: the branch is followed"
    git -C "$N" switch -q main
    git -C "$N" switch -q --detach "$at"
    assert_eq "$(git -C "$N" reflog show --date=unix --format='%H %gd %gs' HEAD | grep -cxF \
        "$(git -C "$N" reflog show -1 --date=unix --format='%H %gd %gs' HEAD)")" "2" \
        "a stopped clock: both moves read the same"
    unset GIT_COMMITTER_DATE
    advance_nested topic "topic D"
    stays "a manual move in the same second" "skipped checkout is not on a branch"

    # Chosen again at the same commit, it follows from the entry that is there.
    git --git-dir="$N_REMOTE" update-ref refs/heads/topic "$at"
    follow_topic
    git --git-dir="$N_REMOTE" update-ref refs/heads/topic "$(git -C "$N_WORK" rev-parse topic)"
    dock_session settle
    assert_eq "$(nested_head)" "$(origin_head topic)" "a stopped clock: choosing it again still advances"

    follow_topic
    git -C "$N_WORK" checkout -q -B topic origin/main
    echo "rewritten" > "$N_WORK/content"
    git -C "$N_WORK" commit -qam "rewritten"
    git -C "$N_WORK" push -q -f origin topic
    stays "a rewritten branch" "skipped local and remote history are not fast-forward compatible"
    assert_eq "$(fact 1 topic moved)" "1" "a rewritten branch: it can be chosen again"
    follow_topic
    assert_eq "$(nested_head) $(cat "$N/content")" "$(origin_head topic) rewritten" "which takes the new history"
    switch_request 'checkout=inner\nbranch=topic\n'
    switch_refused "the followed branch again" "inner is already on topic"

    git --git-dir="$N_REMOTE" update-ref -d refs/heads/topic
    stays "a branch deleted at origin" "skipped branch is not on origin"
    assert_eq "$(fact 1 topic refusal)" "another worktree holds it and origin has no copy" \
        "a branch deleted at origin: it is offered with the reason it cannot be chosen"
}

held_unrecorded() {
    echo "T17: a follow that cannot be recorded moves nothing later"
    local held
    dock_fixture held-unrecorded
    add_nested inner
    hold_topic
    held=$(held_state)
    mkdir "$FOLLOW"
    follow_topic
    assert_eq "$(nested_branch) $(nested_head)" "(detached) $(origin_head topic)" "the checkout is on origin's commit"
    assert_eq "$(settled 2 notice)" \
        "put inner on origin's topic, but it will not follow it: the move could not be recorded" \
        "the next window says it will not follow"
    assert_eq "$(held_state)" "$held" "the other worktree is byte-identical"
    advance_nested topic "topic B"
    stays "no record" "skipped checkout is not on a branch"

    # Choosing it again at the same commit moves nothing, which git does not log.
    rm -rf "$FOLLOW"
    git --git-dir="$N_REMOTE" update-ref refs/heads/topic "$(nested_head)"
    follow_topic
    assert_eq "$(settled 2 follows) $(settled 2 branch)" "origin topic" "choosing it again at the same commit follows it"
    advance_nested topic "topic C"
    dock_session settle
    assert_eq "$(nested_head)" "$(origin_head topic)" "and a later launch advances it"
}

held_without_reflog() {
    echo "T17: a repository that keeps no reflog is not followed"
    local at
    dock_fixture held-no-reflog
    add_nested inner
    hold_topic
    git -C "$N" config core.logAllRefUpdates false
    rm -rf "$N/.git/logs"
    follow_topic
    at=$(nested_head)
    assert_eq "$(nested_branch) $at" "(detached) $(origin_head topic)" "the checkout is on origin's commit"
    assert_eq "$(settled 2 notice)" \
        "put inner on origin's topic, but it will not follow it: the move could not be recorded" \
        "the next window says it will not follow"
    git -C "$N" switch -q main
    git -C "$N" switch -q --detach "$at"
    advance_nested topic "topic B"
    stays "a manual move back" "skipped checkout is not on a branch"
}

run_dock_rows held_followed held_not_moved held_unrecorded held_without_reflog

assert_no_launcher_left

summarize "ir-launcher held branch tests"
