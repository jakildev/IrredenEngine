#!/usr/bin/env bash
# Tests for ir-launcher's nested checkouts with no usable repository of their
# own: neither a refresh nor a switch may land on the engine checkout instead.
# One function per row, each on its own fixture and lock root.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

# engine_on_topic — the fixture checkout on a branch that is not origin's
# default, behind origin's copy of it, with a second local branch `feature`:
# git let loose in it has both a fast-forward and a switch to make.
engine_on_topic() {
    git -C "$R" branch -q feature
    git -C "$R" switch -q -c topic
    git -C "$R" push -q origin topic
    git -C "$REMOTE_WORK" fetch -q origin
    git -C "$REMOTE_WORK" checkout -q -B topic origin/topic
    echo "topic moved" > "$REMOTE_WORK/topic-file"
    git -C "$REMOTE_WORK" add topic-file
    git -C "$REMOTE_WORK" commit -qm "topic moved"
    git -C "$REMOTE_WORK" push -q origin topic
    git -C "$R" fetch -q origin
}

# engine_untouched <before> <label> — <before> is an earlier snapshot_git_state.
engine_untouched() {
    assert_eq "$(snapshot_git_state)" "$1" "$2: the engine checkout keeps its branch, HEAD, index and files"
}

nested_incomplete() {
    echo "T16: an incomplete nested repository never stands for the engine checkout"
    local before name
    dock_fixture nested-incomplete
    add_nested inner
    engine_on_topic
    mkdir -p "$R/creations/empty/.git"
    git init -q "$R/creations/headless"
    rm -f "$R/creations/headless/.git/HEAD"
    git init -q "$R/creations/elsewhere"
    git -C "$R/creations/elsewhere" config core.worktree "$R"
    git init -q "$R/creations/borrowed"
    echo "$R/.git" > "$R/creations/borrowed/.git/commondir"
    assert_eq "$(git -C "$R/creations/empty" symbolic-ref HEAD)" "refs/heads/topic" \
        "left to itself, git in an empty repository finds the engine checkout"
    before=$(snapshot_git_state)
    dock_session settle
    assert_eq "$RC" "0" "the session ends normally"
    engine_untouched "$before" "a refresh"
    assert_eq "$(grep '^checkout=' "$STUB_FIX/checkouts-settled-1" | tr '\n' ' ')" "checkout=inner " \
        "only the checkout with a repository of its own is listed"
    for name in empty headless elsewhere borrowed; do
        switch_request "checkout=$name\\nbranch=feature\\n"
        dock_session switch settle
        assert_eq "$RC $(launches)" "0 2" "$name: the launcher reopens once"
        engine_untouched "$before" "$name: a switch"
        assert_eq "$(checkout_field "$STUB_FIX/checkouts-settled-2" notice)" \
            "refused a branch switch: the request names no nested checkout" "$name: the next window is told why"
    done
}

# hollow_at <git command> — empties inner's `.git` just before the supervisor
# runs that command in it; restore_inner puts it back.
hollow_at() { echo "$1" > "$STUB_FIX/hollow-at"; }
restore_inner() {
    rm -f "$STUB_FIX/hollow-at"
    [[ -d "$STUB_FIX/inner.git" ]] || { bad "$1: inner's repository was never emptied"; return 0; }
    rm -rf "$N/.git"
    mv "$STUB_FIX/inner.git" "$N/.git"
}

nested_repository_lost() {
    echo "T16: a nested repository lost before git runs in it changes nothing"
    local before inner
    dock_fixture nested-lost
    add_nested inner
    engine_on_topic
    advance_nested topic "nested topic"
    advance_nested feature "nested feature"
    git -C "$N" fetch -q origin
    git -C "$N" switch -q -c topic --track origin/main
    git -C "$N" branch -q feature
    { printf '#!/usr/bin/env bash\nREAL_GIT="%s"\n' "$REAL_GIT"; cat <<'EOS'; } > "$STUB/git"
F="$STUB_FIX"
if [[ -e "$F/hollow-at" && ! -e "$F/inner.git" && " $* " == *" creations/inner "* &&
        " $* " == *" $(cat "$F/hollow-at") "* ]]; then
    mv creations/inner/.git "$F/inner.git"
    mkdir creations/inner/.git
fi
exec "$REAL_GIT" "$@"
EOS
    chmod +x "$STUB/git"
    before=$(snapshot_git_state)
    inner=$(nested_state)

    hollow_at merge
    dock_session settle
    restore_inner "fast-forward"
    assert_eq "$RC" "0" "fast-forward: the session ends normally"
    engine_untouched "$before" "fast-forward"
    assert_eq "$(nested_state)" "$inner" "fast-forward: the nested checkout is byte-identical"
    assert_contains "$(grep ' nested checkout=inner ' "$LAUNCH_LOG" | tail -n 1)" \
        "result=skipped" "fast-forward: the log says it was skipped"

    # On a branch origin lacks, so the refresh makes no change of its own.
    git -C "$N" switch -q -c parked
    inner=$(nested_state)
    hollow_at switch
    switch_request 'checkout=inner\nbranch=feature\n'
    dock_session switch settle
    restore_inner "switch"
    assert_eq "$RC $(launches)" "0 2" "switch: the launcher reopens once"
    engine_untouched "$before" "switch"
    assert_eq "$(nested_state)" "$inner" "switch: the nested checkout is byte-identical"
    assert_contains "$(checkout_field "$STUB_FIX/checkouts-settled-2" notice)" \
        "could not switch inner to feature" "switch: the next window is told it failed"
    rm -f "$STUB/git"
}

run_dock_rows nested_incomplete nested_repository_lost

assert_no_launcher_left

summarize "ir-launcher nested repository tests"
