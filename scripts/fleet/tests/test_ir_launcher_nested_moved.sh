#!/usr/bin/env bash
# Tests for ir-launcher refreshing a nested checkout that someone moves by hand
# in the middle of the refresh: at the fetch, and after each of the two checks
# behind it. The move goes through a git on PATH that runs it first.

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

moved_by_hand() {
    echo "T17: a move by hand while the launcher refreshes ends the following"
    local at tip label act when want
    dock_fixture moved
    add_nested inner
    W="$TMP/$(basename "$R").linked"
    advance_nested topic "topic A"
    at=$(origin_head topic)
    git -C "$N" fetch -q origin
    git -C "$N" worktree add -q "$W" topic 2>/dev/null
    advance_nested topic "topic B"
    tip=$(origin_head topic)
    git_acts

    # The branch, the followed commit and the local branch are all at $at, so only
    # HEAD's own state tells the move. At `switch` the last check has passed: HEAD
    # then goes to origin's commit, and still no branch is written.
    while IFS='|' read -r when want label act; do
        git -C "$N" switch -q main
        git -C "$W" switch -q topic
        git --git-dir="$N_REMOTE" update-ref refs/heads/topic "$at"
        follow_topic
        assert_eq "$(settled 2 follows) $(nested_head)" "origin $at" "$label: it starts as a follow"
        git --git-dir="$N_REMOTE" update-ref refs/heads/topic "$tip"
        printf '#!/usr/bin/env bash\nset -e\ngit() { "$REAL" "$@"; }\nREAL="$1" N="$2" W="%s"\n%s\n' \
            "$W" "$act" > "$STUB_FIX/act"
        chmod +x "$STUB_FIX/act"
        echo "$when" > "$STUB_FIX/act-at"
        dock_session settle
        [[ ! -e "$STUB_FIX/act-at" ]] && ok "$label: the move was made" || bad "$label: no move was made"
        rm -f "$STUB_FIX/act-at"
        assert_eq "$(git -C "$N" rev-parse refs/heads/topic)" "$at" "$label: the local branch stays"
        assert_eq "$(nested_branch) $(nested_head)" "${want%%;*}" "$label: the checkout is where it should be"
        assert_eq "$(settled 1 state) $(settled 1 reason)" "${want#*;}" "$label: the window is told"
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
    printf '#!/usr/bin/env bash\n"$1" -C "$2" switch -q -c mine\n' > "$STUB_FIX/act"
    echo merge-base > "$STUB_FIX/act-at"
    dock_session settle
    assert_eq "$(nested_branch) $(nested_head) $(git -C "$N" rev-parse main)" "mine $at $at" \
        "a new branch, after the first check: neither branch moves"
    assert_eq "$(settled 1 state) $(settled 1 reason)" "skipped checkout changed during fetch" \
        "a new branch, after the first check: the window is told why"
    rm -f "$STUB/git"
}

run_dock_rows moved_by_hand

assert_no_launcher_left

summarize "ir-launcher moved checkout tests"
