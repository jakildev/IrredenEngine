#!/usr/bin/env bash
# Tests for fleet-pr-amend-push.
#
# Part 1 — the worktree-scope assert: the push runs from the cwd repo, so
# a stale amend-ref sentinel in a shared main clone would route it from the
# wrong tree. The wrapper calls fleet-assert-worktree before touching the
# sentinel — refuse from a main clone, proceed from a worktree.
#
# Part 2 — the second-amend path: a successful push MARKS the sentinel
# consumed instead of deleting it, so a follow-up amend in the same detached
# checkout gets a diagnostic naming the real cause (and `--continue`) rather
# than "sentinel missing", whose named remedy (re-run fleet-pr-checkout-detached)
# silently discards the commit just made.
#
# Part 3 — print_rewrite_diagnostics on a head-SHA-only sentinel: every
# non-fast-forward with a checkout-time base prints base..HEAD's stat before push execution and warns for each
# text file whose deletions exceed its insertions. Fast-forward, legacy-
# sentinel, binary and unreadable-base behavior stays explicit.
#
# Part 4 — PR-owned rewrite diagnostics: a sentinel carrying the PR's base ref
# and the old head's merge-base measures each side against its own boundary, so
# a base branch that deleted an unrelated file, or a stacked base that was
# rewritten, stays quiet while genuinely dropped PR content still warns. Moves
# of identical content and binary rows stay quiet; unreadable comparison inputs
# refuse before any push.
#
# Part 5 — a failed push: a transport failure, a push that landed although git
# reported failure, a lost race and a deleted branch are told apart by the head
# at the push destination, without running the pre-push hook a second time.
#
# Hermetic: part 1 `git init`s two sandbox repos (a "main clone" whose toplevel
# lacks the /.claude/worktrees/ segment, and a worktree-shaped one) and drives
# the real wrapper; part 2 adds a local bare repo as `origin` so the FF pushes
# are real git pushes over the filesystem. No network is reached.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_assert.sh"

WRAPPER="$SCRIPT_DIR/fleet-pr-amend-push"
[[ -x "$WRAPPER" ]] || { echo "SKIP: fleet-pr-amend-push not executable at $WRAPPER" >&2; exit 3; }

TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/fleet-amend-scope.XXXXXX")
trap '[[ -n "${TMPROOT:-}" ]] && rm -rf "$TMPROOT"' EXIT

# The wrapper's worktree assert is path-shaped; an inherited assignment from the
# surrounding fleet session would scope it to a real worktree instead.
unset FLEET_ASSIGNED_WORKTREE FLEET_ALLOW_MAIN_CLONE 2>/dev/null || true

MAIN="$TMPROOT/mainclone"
WT="$TMPROOT/eng/.claude/worktrees/worker-3"
mkdir -p "$MAIN" "$WT"
git -C "$MAIN" init -q
git -C "$WT" init -q

# run <cwd> [env-assignments...] → prints "<exit>\n<stderr>"
run_in() {
    local dir="$1"; shift
    ( cd "$dir" && "$@" "$WRAPPER" >/dev/null 2>"$TMPROOT/err"; echo "$?" )
}

echo "main clone: assert refuses before the sentinel is read"
rc=$(run_in "$MAIN")
assert_eq "$rc" "1" "amend-push refuses from a main-clone cwd (exit 1)"
assert_contains "$(cat "$TMPROOT/err")" "NOT a fleet worktree" \
    "refusal names the worktree guard"

echo "worktree: assert passes, falls through to the sentinel-missing check"
rc=$(run_in "$WT")
assert_eq "$rc" "1" "amend-push proceeds past the assert in a worktree (then sentinel-missing)"
assert_contains "$(cat "$TMPROOT/err")" "missing" \
    "got past the assert to the sentinel check (proves the assert allowed it)"

echo "main clone + FLEET_ALLOW_MAIN_CLONE: override lets it reach the sentinel check"
rc=$(run_in "$MAIN" env FLEET_ALLOW_MAIN_CLONE=1)
assert_eq "$rc" "1" "override reaches the sentinel-missing check (not the worktree refusal)"
assert_absent "$(cat "$TMPROOT/err")" "NOT a fleet worktree" \
    "override suppresses the worktree refusal"

echo "usage: an unknown argument is a usage error, --continue is not"
rc=$( cd "$WT" && "$WRAPPER" --bogus >/dev/null 2>"$TMPROOT/err"; echo "$?" )
assert_eq "$rc" "2" "unknown argument exits 2"
assert_contains "$(cat "$TMPROOT/err")" "--continue" \
    "usage error names the accepted flags"
rc=$( cd "$WT" && "$WRAPPER" --continue >/dev/null 2>"$TMPROOT/err"; echo "$?" )
assert_eq "$rc" "1" "--continue with no sentinel is a runtime refusal, not a usage error"
assert_contains "$(cat "$TMPROOT/err")" "nothing to continue" \
    "--continue names its own missing-sentinel case"

# ----------------------------------------------------------------------
# Part 2 — the second amend in one detached checkout.
# ----------------------------------------------------------------------

ORIGIN="$TMPROOT/origin.git"
PR_WT="$TMPROOT/eng2/.claude/worktrees/worker-9"
git init -q --bare "$ORIGIN"
mkdir -p "$(dirname "$PR_WT")"
git clone -q "$ORIGIN" "$PR_WT"
git -C "$PR_WT" config user.email t@t
git -C "$PR_WT" config user.name t

echo base > "$PR_WT/f.txt"
git -C "$PR_WT" add f.txt
git -C "$PR_WT" commit -qm base
git -C "$PR_WT" push -q origin HEAD:refs/heads/feature
git -C "$PR_WT" fetch -q origin feature
git -C "$PR_WT" checkout -q --detach origin/feature

SENTINEL="$PR_WT/.git/fleet-amend-ref"
write_sentinel() { printf '%s\n%s\n' "feature" "$(git -C "$PR_WT" rev-parse HEAD)" > "$SENTINEL"; }
write_sentinel

# amend_push <args...> → prints exit code; stderr in $TMPROOT/err, stdout in $TMPROOT/out
amend_push() {
    ( cd "$PR_WT" && "$WRAPPER" "$@" >"$TMPROOT/out" 2>"$TMPROOT/err"; echo "$?" )
}

echo "first amend: fast-forwards and marks the sentinel consumed (does not delete it)"
echo "fix one" >> "$PR_WT/f.txt"
git -C "$PR_WT" commit -qam "first fix"
rc=$(amend_push)
assert_eq "$rc" "0" "first amend-push succeeds"
assert_contains "$(cat "$TMPROOT/out")" "fast-forwarded" "first push took the FF path"
assert_absent "$(cat "$TMPROOT/out")" "non-fast-forward comparison" \
    "ordinary fast-forward output has no rewrite diagnostic"
if [[ -f "$SENTINEL" ]]; then ok "sentinel survives the push (marked, not removed)"; else bad "sentinel survives the push (marked, not removed)"; fi
assert_contains "$(sed -n '3p' "$SENTINEL")" "consumed" "line 3 records the consumption"
assert_eq "$(sed -n '1p' "$SENTINEL")" "feature" "line 1 still carries the head ref"

echo "second amend: the diagnostic names the real cause, not a missing setup step"
echo "fix two" >> "$PR_WT/f.txt"
git -C "$PR_WT" commit -qam "second fix"
LOST=$(git -C "$PR_WT" rev-parse HEAD)
rc=$(amend_push)
assert_eq "$rc" "1" "second bare amend-push refuses"
assert_contains "$(cat "$TMPROOT/err")" "already consumed" \
    "refusal names the consumed sentinel"
assert_contains "$(cat "$TMPROOT/err")" "fleet-pr-amend-push --continue" \
    "refusal names the non-destructive recovery"
assert_absent "$(cat "$TMPROOT/err")" "was fleet-pr-checkout-detached run in this worktree" \
    "refusal does NOT steer at the destructive remedy"

echo "--continue: lands the second amend on the fast-forward path"
rc=$(amend_push --continue)
assert_eq "$rc" "0" "--continue succeeds"
assert_eq "$(git -C "$PR_WT" rev-parse origin/feature)" "$LOST" \
    "the commit CI demanded is now the remote tip"
assert_contains "$(sed -n '3p' "$SENTINEL")" "consumed" \
    "--continue re-marks the sentinel (one push per --continue)"
assert_absent "$(cat "$TMPROOT/out")" "non-fast-forward comparison" \
    "--continue output has no rewrite diagnostic"

echo "--continue refuses when HEAD does not descend the remote tip"
git -C "$PR_WT" checkout -q --detach "$(git -C "$PR_WT" rev-parse origin/feature~2)"
echo divergent > "$PR_WT/f.txt"
git -C "$PR_WT" commit -qam "divergent rewrite"
rc=$(amend_push --continue)
assert_eq "$rc" "1" "--continue refuses a non-fast-forward"
assert_contains "$(cat "$TMPROOT/err")" "does not descend" \
    "refusal explains why"
assert_contains "$(cat "$TMPROOT/err")" "git branch" \
    "refusal names the preserve-first remedy"
assert_eq "$(git -C "$PR_WT" rev-parse origin/feature)" "$LOST" \
    "--continue never force-pushed: the remote tip is unchanged"

echo "anti-clobber (#1338/#1340) survives the mark-consumed rewrite"
# Non-FF push, leased against the sentinel's checkout-time base SHA, while
# another agent has moved origin/feature since that checkout: the lease must
# still REFUSE rather than clobber. Only the sentinel's disposal changed here,
# but that disposal sits on the same path.
git -C "$PR_WT" checkout -q --detach origin/feature
CONCURRENT_BASE=$(git -C "$PR_WT" rev-parse HEAD)
write_sentinel                                    # base_sha == the current tip
OTHER="$TMPROOT/other"
git clone -q "$ORIGIN" "$OTHER" 2>/dev/null
git -C "$OTHER" config user.email o@o
git -C "$OTHER" config user.name o
git -C "$OTHER" checkout -q -B feature origin/feature
echo "another agent's commit" >> "$OTHER/f.txt"
git -C "$OTHER" commit -qam "concurrent push"
git -C "$OTHER" push -q origin feature
THEIRS=$(git -C "$OTHER" rev-parse HEAD)
git -C "$PR_WT" commit -q --amend -m "amended, does not descend their push"
rc=$(amend_push)
assert_eq "$rc" "1" "the lease refuses when origin/feature moved since checkout"
assert_contains "$(cat "$TMPROOT/err")" "push REFUSED" "refusal names the moved ref"
assert_contains "$(cat "$TMPROOT/out")" "non-fast-forward comparison $CONCURRENT_BASE..HEAD" \
    "comparison stays anchored to the sentinel base after fetch"
git -C "$PR_WT" fetch -q origin feature
assert_eq "$(git -C "$PR_WT" rev-parse origin/feature)" "$THEIRS" \
    "the other agent's commit was not clobbered"
assert_absent "$(sed -n '3p' "$SENTINEL")" "consumed" \
    "a REFUSED push does not spend the sentinel"

echo "legacy one-line sentinel still routes normally (no migration needed)"
git -C "$PR_WT" fetch -q origin feature
git -C "$PR_WT" checkout -q --detach origin/feature
printf 'feature\n' > "$SENTINEL"
echo "fix three" >> "$PR_WT/f.txt"
git -C "$PR_WT" commit -qam "third fix"
rc=$(amend_push)
assert_eq "$rc" "0" "a two-field-less legacy sentinel is treated as live, not consumed"
assert_absent "$(cat "$TMPROOT/err")" "already consumed" \
    "legacy sentinel is not misread as consumed"

# ----------------------------------------------------------------------
# Part 3 — diagnostics before a history-rewriting push.
# ----------------------------------------------------------------------

DIAG_ORIGIN="$TMPROOT/diag-origin.git"
DIAG_WT="$TMPROOT/eng3/.claude/worktrees/worker-7"
git init -q --bare "$DIAG_ORIGIN"
mkdir -p "$(dirname "$DIAG_WT")"
git clone -q "$DIAG_ORIGIN" "$DIAG_WT"
git -C "$DIAG_WT" config user.email d@d
git -C "$DIAG_WT" config user.name d

echo base > "$DIAG_WT/implementation.txt"
git -C "$DIAG_WT" add implementation.txt
git -C "$DIAG_WT" commit -qm "diagnostic root"
DIAG_ROOT=$(git -C "$DIAG_WT" rev-parse HEAD)
DIAG_SENTINEL="$DIAG_WT/.git/fleet-amend-ref"

REAL_GIT=$(command -v git)
GIT_SHIM_DIR="$TMPROOT/git-shim"
mkdir -p "$GIT_SHIM_DIR"
cat > "$GIT_SHIM_DIR/git" <<'SHIM'
#!/usr/bin/env bash
if [[ "${1:-}" == "push" ]]; then
    echo "PUSH_EXECUTION_MARKER"
fi
exec "$REAL_GIT" "$@"
SHIM
chmod +x "$GIT_SHIM_DIR/git"

write_diag_sentinel() {
    printf '%s\n%s\n' "$1" "$2" > "$DIAG_SENTINEL"
}

diag_push() {
    ( cd "$DIAG_WT" && env PATH="$GIT_SHIM_DIR:$PATH" REAL_GIT="$REAL_GIT" \
        "$WRAPPER" >"$TMPROOT/diag-out" 2>&1; echo "$?" )
}

assert_before() {
    local text="$1" first="$2" second="$3" label="$4"
    case "$text" in
        *"$first"*"$second"*) ok "$label" ;;
        *) bad "$label" ;;
    esac
}

echo "non-FF A/B/C rewrite: stat and per-file removals print before push"
git -C "$DIAG_WT" checkout -q -B diag-abc "$DIAG_ROOT"
echo "fix line" >> "$DIAG_WT/implementation.txt"
printf 'regression one\nregression two\n' > "$DIAG_WT/regression.txt"
git -C "$DIAG_WT" add implementation.txt regression.txt
git -C "$DIAG_WT" commit -qm "fix and regression lock"
git -C "$DIAG_WT" push -q origin HEAD:diag-abc
ABC_BASE=$(git -C "$DIAG_WT" rev-parse HEAD)
git -C "$DIAG_WT" checkout -q --detach "$DIAG_ROOT"
printf 'one\ntwo\nthree\nfour\nfive\n' > "$DIAG_WT/notes.txt"
git -C "$DIAG_WT" add notes.txt
git -C "$DIAG_WT" commit -qm "unrelated rewrite"
ABC_HEAD=$(git -C "$DIAG_WT" rev-parse HEAD)
write_diag_sentinel diag-abc "$ABC_BASE"
rc=$(diag_push)
diag_output=$(cat "$TMPROOT/diag-out")
assert_eq "$rc" "0" "A/B/C rewrite push succeeds"
assert_contains "$diag_output" "non-fast-forward comparison $ABC_BASE..HEAD" \
    "rewrite heading names the checkout-time comparison"
assert_contains "$diag_output" "3 files changed, 5 insertions(+), 3 deletions(-)" \
    "rewrite prints the base-to-HEAD diff stat"
assert_contains "$diag_output" "net-removed content in implementation.txt (1 more deleted line than added)" \
    "warning reports the dropped fix line"
assert_contains "$diag_output" "net-removed content in regression.txt (2 more deleted lines than added)" \
    "warning reports the dropped regression lock"
assert_before "$diag_output" "non-fast-forward comparison" "PUSH_EXECUTION_MARKER" \
    "diagnostics are emitted before push execution"
assert_eq "$(git -C "$DIAG_WT" rev-parse origin/diag-abc)" "$ABC_HEAD" \
    "rewrite updates the remote to HEAD"
assert_contains "$(sed -n '3p' "$DIAG_SENTINEL")" "consumed" \
    "successful diagnostic rewrite consumes the sentinel"

echo "same-tree message amend: heading prints, removal warning does not"
git -C "$DIAG_WT" checkout -q -B diag-same "$DIAG_ROOT"
git -C "$DIAG_WT" commit -q --allow-empty -m "original message"
git -C "$DIAG_WT" push -q origin HEAD:diag-same
SAME_BASE=$(git -C "$DIAG_WT" rev-parse HEAD)
git -C "$DIAG_WT" checkout -q --detach "$SAME_BASE"
git -C "$DIAG_WT" commit -q --amend --allow-empty -m "amended message"
write_diag_sentinel diag-same "$SAME_BASE"
rc=$(diag_push)
diag_output=$(cat "$TMPROOT/diag-out")
assert_eq "$rc" "0" "same-tree amend succeeds"
assert_contains "$diag_output" "non-fast-forward comparison $SAME_BASE..HEAD" \
    "same-tree amend still prints its comparison heading"
assert_absent "$diag_output" "net-removed content" \
    "same-tree amend makes no removal claim"

echo "additive and balanced rewrites show stats without removal warnings"
git -C "$DIAG_WT" checkout -q -B diag-add "$DIAG_ROOT"
git -C "$DIAG_WT" commit -q --allow-empty -m "remote message-only tip"
git -C "$DIAG_WT" push -q origin HEAD:diag-add
ADD_BASE=$(git -C "$DIAG_WT" rev-parse HEAD)
git -C "$DIAG_WT" checkout -q --detach "$DIAG_ROOT"
printf 'added one\nadded two\n' > "$DIAG_WT/additive.txt"
git -C "$DIAG_WT" add additive.txt
git -C "$DIAG_WT" commit -qm "additive rewrite"
write_diag_sentinel diag-add "$ADD_BASE"
rc=$(diag_push)
diag_output=$(cat "$TMPROOT/diag-out")
assert_eq "$rc" "0" "additive rewrite succeeds"
assert_contains "$diag_output" "additive.txt" "additive rewrite prints its stat"
assert_absent "$diag_output" "net-removed content" \
    "additive rewrite does not warn"

git -C "$DIAG_WT" checkout -q -B diag-balanced "$DIAG_ROOT"
printf 'remote\n' > "$DIAG_WT/implementation.txt"
git -C "$DIAG_WT" commit -qam "remote replacement"
git -C "$DIAG_WT" push -q origin HEAD:diag-balanced
BALANCED_BASE=$(git -C "$DIAG_WT" rev-parse HEAD)
git -C "$DIAG_WT" checkout -q --detach "$DIAG_ROOT"
printf 'local\n' > "$DIAG_WT/implementation.txt"
git -C "$DIAG_WT" commit -qam "local replacement"
write_diag_sentinel diag-balanced "$BALANCED_BASE"
rc=$(diag_push)
diag_output=$(cat "$TMPROOT/diag-out")
assert_eq "$rc" "0" "balanced rewrite succeeds"
assert_contains "$diag_output" "1 insertion(+), 1 deletion(-)" \
    "balanced rewrite prints its stat"
assert_absent "$diag_output" "net-removed content" \
    "balanced rewrite does not warn"

echo "pure dropped commit: path spaces are preserved in the warning"
git -C "$DIAG_WT" checkout -q -B diag-drop "$DIAG_ROOT"
printf 'first\nsecond\n' > "$DIAG_WT/regression test.txt"
git -C "$DIAG_WT" add "regression test.txt"
git -C "$DIAG_WT" commit -qm "test-only commit"
git -C "$DIAG_WT" push -q origin HEAD:diag-drop
DROP_BASE=$(git -C "$DIAG_WT" rev-parse HEAD)
git -C "$DIAG_WT" checkout -q --detach "$DIAG_ROOT"
git -C "$DIAG_WT" commit -q --allow-empty -m "drop test commit"
write_diag_sentinel diag-drop "$DROP_BASE"
rc=$(diag_push)
diag_output=$(cat "$TMPROOT/diag-out")
assert_eq "$rc" "0" "pure dropped-commit rewrite succeeds"
assert_contains "$diag_output" "net-removed content in regression test.txt (2 more deleted lines than added)" \
    "warning preserves a path containing spaces"

echo "binary rewrite: stat stays visible and binary counts do not warn"
git -C "$DIAG_WT" checkout -q -B diag-binary "$DIAG_ROOT"
printf '\000remote\001' > "$DIAG_WT/blob.bin"
git -C "$DIAG_WT" add blob.bin
git -C "$DIAG_WT" commit -qm "remote binary"
git -C "$DIAG_WT" push -q origin HEAD:diag-binary
BINARY_BASE=$(git -C "$DIAG_WT" rev-parse HEAD)
git -C "$DIAG_WT" checkout -q --detach "$DIAG_ROOT"
printf '\000local\002' > "$DIAG_WT/blob.bin"
git -C "$DIAG_WT" add blob.bin
git -C "$DIAG_WT" commit -qm "local binary"
write_diag_sentinel diag-binary "$BINARY_BASE"
rc=$(diag_push)
diag_output=$(cat "$TMPROOT/diag-out")
assert_eq "$rc" "0" "binary rewrite succeeds"
assert_contains "$diag_output" "blob.bin" "binary rewrite remains visible in the stat"
assert_absent "$diag_output" "net-removed content" \
    "uncountable binary numstat row does not warn"

echo "legacy and invalid bases preserve fail-safe behavior"
git -C "$DIAG_WT" checkout -q -B diag-legacy "$DIAG_ROOT"
git -C "$DIAG_WT" commit -q --allow-empty -m "legacy remote"
git -C "$DIAG_WT" push -q origin HEAD:diag-legacy
git -C "$DIAG_WT" checkout -q --detach "$DIAG_ROOT"
git -C "$DIAG_WT" commit -q --allow-empty -m "legacy rewrite"
printf 'diag-legacy\n' > "$DIAG_SENTINEL"
rc=$(diag_push)
diag_output=$(cat "$TMPROOT/diag-out")
assert_eq "$rc" "0" "legacy non-FF push retains its existing behavior"
assert_contains "$diag_output" "sentinel has no base SHA" \
    "legacy non-FF push retains the bare-lease warning"
assert_absent "$diag_output" "non-fast-forward comparison" \
    "legacy non-FF push does not invent a comparison base"

git -C "$DIAG_WT" checkout -q -B diag-invalid "$DIAG_ROOT"
git -C "$DIAG_WT" commit -q --allow-empty -m "invalid-base remote"
git -C "$DIAG_WT" push -q origin HEAD:diag-invalid
INVALID_REMOTE=$(git -C "$DIAG_WT" rev-parse HEAD)
git -C "$DIAG_WT" checkout -q --detach "$DIAG_ROOT"
git -C "$DIAG_WT" commit -q --allow-empty -m "invalid-base rewrite"
write_diag_sentinel diag-invalid 0000000000000000000000000000000000000000
rc=$(diag_push)
diag_output=$(cat "$TMPROOT/diag-out")
assert_eq "$rc" "1" "unreadable comparison base refuses the push"
assert_contains "$diag_output" "could not read rewrite comparison" \
    "invalid-base refusal names the comparison failure"
assert_before "$diag_output" "non-fast-forward comparison" "nothing was pushed" \
    "invalid-base diagnostic fails before any push"
assert_absent "$diag_output" "PUSH_EXECUTION_MARKER" \
    "invalid-base path never invokes git push"
assert_eq "$(git -C "$DIAG_WT" rev-parse origin/diag-invalid)" "$INVALID_REMOTE" \
    "invalid-base refusal leaves the remote unchanged"
assert_absent "$(sed -n '3p' "$DIAG_SENTINEL")" "consumed" \
    "invalid-base refusal leaves the sentinel unconsumed"

# ----------------------------------------------------------------------
# Part 4 — PR-owned diagnostics against each side's own merge-base.
# ----------------------------------------------------------------------

PO_ORIGIN="$TMPROOT/po-origin.git"
PO_WT="$TMPROOT/eng4/.claude/worktrees/worker-8"
PO_SENTINEL="$PO_WT/.git/fleet-amend-ref"
git init -q --bare "$PO_ORIGIN"
mkdir -p "$(dirname "$PO_WT")"
git clone -q "$PO_ORIGIN" "$PO_WT" 2>/dev/null
git -C "$PO_WT" config user.email p@p
git -C "$PO_WT" config user.name p
git -C "$PO_WT" config rebase.autoSquash false
echo root > "$PO_WT/root.txt"
git -C "$PO_WT" add root.txt
git -C "$PO_WT" commit -qm "root"
git -C "$PO_WT" push -q origin HEAD:refs/heads/master

po() { git -C "$PO_WT" "$@"; }

# master_commit <file> <content> | master_delete <file>: advance origin/master.
master_commit() {
    po fetch -q origin
    po checkout -q -B po-master origin/master
    printf '%s\n' "$2" > "$PO_WT/$1"
    po add "$1"
    po commit -qm "master adds $1"
    po push -q origin po-master:master
}
master_delete() {
    po fetch -q origin
    po checkout -q -B po-master origin/master
    po rm -q "$1"
    po commit -qm "master deletes $1"
    po push -q origin po-master:master
    po fetch -q origin
}

# Sentinel shapes: enhanced = head, tip, blank consumption line, base ref,
# old merge-base; headsha = the two-line shape that predates the base fields.
write_po_sentinel() {
    if [[ "$1" == "enhanced" ]]; then
        printf '%s\n%s\n\n%s\n%s\n' "$2" "$3" "$4" "$5" > "$PO_SENTINEL"
    else
        printf '%s\n%s\n' "$2" "$3" > "$PO_SENTINEL"
    fi
}

po_push() {
    ( cd "$PO_WT" && env PATH="$GIT_SHIM_DIR:$PATH" REAL_GIT="$REAL_GIT" \
        "$WRAPPER" >"$TMPROOT/po-out" 2>&1; echo "$?" )
}

# scenario_moved_base <tag> <enhanced|headsha>: PR adds one file; master then
# deletes an unrelated file; the PR is rebased onto it and pushed.
scenario_moved_base() {
    local tag="$1" mode="$2" old_mb old_tip
    master_commit "unrelated-$tag.txt" "unrelated"
    old_mb=$(po rev-parse origin/master)
    po checkout -q -B po-feature "$old_mb"
    printf 'l1\nl2\nl3\n' > "$PO_WT/feature-$tag.txt"
    po add "feature-$tag.txt"
    po commit -qm "feature $tag"
    po push -q origin "HEAD:refs/heads/moved-$tag"
    old_tip=$(po rev-parse HEAD)
    master_delete "unrelated-$tag.txt"
    po checkout -q --detach "$old_tip"
    po rebase -q origin/master >/dev/null 2>&1
    write_po_sentinel "$mode" "moved-$tag" "$old_tip" master "$old_mb"
    PO_OLD_TIP="$old_tip"
    PO_OLD_MB="$old_mb"
    PO_RC=$(po_push)
    PO_OUT=$(cat "$TMPROOT/po-out")
}

echo "moved base: an unrelated base-branch deletion is not attributed to the amend"
scenario_moved_base enh enhanced
assert_eq "$PO_RC" "0" "rebase onto a moved base pushes"
assert_contains "$PO_OUT" "non-fast-forward comparison $PO_OLD_MB..$PO_OLD_TIP -> $(po merge-base HEAD origin/master)..HEAD (PR-owned content)" \
    "heading names both sides' merge-base ranges"
assert_contains "$PO_OUT" "feature-enh.txt" "PR-owned stat is printed"
assert_absent "$PO_OUT" "net-removed content" \
    "the base branch's deletion produces no removal warning"
assert_before "$PO_OUT" "non-fast-forward comparison" "PUSH_EXECUTION_MARKER" \
    "diagnostics are emitted before push execution"
assert_eq "$(sed -n '3p' "$PO_SENTINEL" | cut -c1-8)" "consumed" "success consumes the sentinel on line 3"
assert_eq "$(sed -n '4p' "$PO_SENTINEL")" "master" "consumed sentinel keeps the base ref"
assert_eq "$(sed -n '5p' "$PO_SENTINEL")" "$PO_OLD_MB" "consumed sentinel keeps the old merge-base"

echo "moved base control: the head-SHA-only sentinel does warn, so the fixture is live"
scenario_moved_base ctl headsha
assert_eq "$PO_RC" "0" "control rebase pushes"
assert_contains "$PO_OUT" "net-removed content in unrelated-ctl.txt (1 more deleted line than added)" \
    "head-SHA comparison blames the amend for the base's deletion"

# scenario_stacked_rewrite <tag> <enhanced|headsha>: child PR stacked on a parent
# branch that is force-pushed with less content, then rebased onto the new parent.
scenario_stacked_rewrite() {
    local tag="$1" mode="$2" parent_tip child_tip
    master_commit "stack-$tag.txt" "stack"
    po checkout -q -B po-parent origin/master
    printf 'p1\np2\np3\np4\n' > "$PO_WT/parent-$tag.txt"
    po add "parent-$tag.txt"
    po commit -qm "parent $tag"
    po push -q origin "HEAD:refs/heads/parent-$tag"
    parent_tip=$(po rev-parse HEAD)
    printf 'c1\nc2\n' > "$PO_WT/child-$tag.txt"
    po add "child-$tag.txt"
    po commit -qm "child $tag"
    po push -q origin "HEAD:refs/heads/child-$tag"
    child_tip=$(po rev-parse HEAD)
    po checkout -q -B po-parent origin/master
    printf 'p1\n' > "$PO_WT/parent-$tag.txt"
    po add "parent-$tag.txt"
    po commit -qm "parent $tag rewritten"
    po push -q -f origin "HEAD:refs/heads/parent-$tag"
    po fetch -q origin
    po checkout -q --detach "$child_tip"
    po rebase -q --onto "origin/parent-$tag" "$parent_tip" HEAD >/dev/null 2>&1
    write_po_sentinel "$mode" "child-$tag" "$child_tip" "parent-$tag" "$parent_tip"
    PO_RC=$(po_push)
    PO_OUT=$(cat "$TMPROOT/po-out")
}

echo "rewritten stacked base: parent-only removals stay quiet"
scenario_stacked_rewrite enh enhanced
assert_eq "$PO_RC" "0" "child rebased onto a rewritten parent pushes"
assert_contains "$PO_OUT" "child-enh.txt" "child's own content is in the stat"
assert_absent "$PO_OUT" "net-removed content" \
    "the parent's rewrite is not attributed to the child"

echo "rewritten stacked base control: head-SHA-only comparison warns"
scenario_stacked_rewrite ctl headsha
assert_eq "$PO_RC" "0" "control child pushes"
assert_contains "$PO_OUT" "net-removed content in parent-ctl.txt (3 more deleted lines than added)" \
    "head-SHA comparison blames the child for the parent's rewrite"

# amend_own_content <tag> <mutator>: PR adds files, then the amended head is built
# by <mutator> (run in the worktree on a detached old tip) and pushed with an
# enhanced sentinel against master.
amend_own_content() {
    local tag="$1" mutate="$2" old_mb old_tip
    master_commit "anchor-$tag.txt" "anchor"
    old_mb=$(po rev-parse origin/master)
    po checkout -q -B po-feature "$old_mb"
    printf 'owned one\nowned two\n' > "$PO_WT/owned-$tag.txt"
    printf '\000one\001' > "$PO_WT/blob-$tag.bin"
    po add .
    po commit -qm "owned $tag"
    po push -q origin "HEAD:refs/heads/own-$tag"
    old_tip=$(po rev-parse HEAD)
    po checkout -q --detach "$old_mb"
    "$mutate" "$tag"
    write_po_sentinel enhanced "own-$tag" "$old_tip" master "$old_mb"
    PO_RC=$(po_push)
    PO_OUT=$(cat "$TMPROOT/po-out")
}
drop_owned_file() {
    printf '\000two\002' > "$PO_WT/blob-$1.bin"
    po add .
    po commit -qm "drops the owned file"
}
rename_owned_file() {
    printf 'owned one\nowned two\n' > "$PO_WT/renamed-$1.txt"
    printf '\000one\001' > "$PO_WT/blob-$1.bin"
    po add .
    po commit -qm "moves the owned file"
}

echo "dropped PR-owned content still warns; a changed binary does not"
amend_own_content drop drop_owned_file
assert_eq "$PO_RC" "0" "dropping owned content pushes"
assert_contains "$PO_OUT" "net-removed content in owned-drop.txt (2 more deleted lines than added)" \
    "the dropped PR-owned file is reported"
assert_absent "$PO_OUT" "blob-drop.bin (" "the uncountable binary row does not warn"

echo "a pure move of PR-owned content does not warn"
amend_own_content move rename_owned_file
assert_eq "$PO_RC" "0" "moving owned content pushes"
assert_contains "$PO_OUT" "renamed-move.txt" "the new path is in the stat"
assert_absent "$PO_OUT" "net-removed content" \
    "identical content under a new path is not a removal"

echo "unreadable enhanced comparison inputs refuse before any push"
master_commit "anchor-bad.txt" "anchor"
po checkout -q -B po-feature origin/master
echo bad > "$PO_WT/bad.txt"
po add bad.txt
po commit -qm "bad base remote"
po push -q origin HEAD:refs/heads/bad-merge-base
BAD_REMOTE=$(po rev-parse HEAD)
po checkout -q --detach "$(po rev-parse origin/master)"
po commit -q --allow-empty -m "bad base rewrite"
write_po_sentinel enhanced bad-merge-base "$BAD_REMOTE" master 0000000000000000000000000000000000000000
rc=$(po_push)
out=$(cat "$TMPROOT/po-out")
assert_eq "$rc" "1" "an unreadable old merge-base refuses"
assert_contains "$out" "could not measure PR-owned rewrite removals" "refusal names the failed measurement"
assert_absent "$out" "PUSH_EXECUTION_MARKER" "the refusal never invokes git push"
assert_eq "$(po rev-parse origin/bad-merge-base)" "$BAD_REMOTE" "the remote is unchanged"
assert_absent "$(sed -n '3p' "$PO_SENTINEL")" "consumed" "the sentinel stays unconsumed"

write_po_sentinel enhanced bad-merge-base "$BAD_REMOTE" no-such-base "$(po rev-parse origin/master)"
rc=$(po_push)
out=$(cat "$TMPROOT/po-out")
assert_eq "$rc" "1" "an unfetchable base ref refuses"
assert_contains "$out" "could not refresh base ref no-such-base" "refusal names the base ref"
assert_absent "$out" "PUSH_EXECUTION_MARKER" "the refusal never invokes git push"
assert_absent "$(sed -n '3p' "$PO_SENTINEL")" "consumed" "the sentinel stays unconsumed"

# ----------------------------------------------------------------------
# Part 5 — a failed push is explained from the remote head, not assumed.
# ----------------------------------------------------------------------

FAIL_ORIGIN="$TMPROOT/fail-origin.git"
FAIL_WT="$TMPROOT/eng5/.claude/worktrees/worker-6"
FAIL_OTHER="$TMPROOT/fail-other"
FAIL_SENTINEL="$FAIL_WT/.git/fleet-amend-ref"
git init -q --bare "$FAIL_ORIGIN"
mkdir -p "$(dirname "$FAIL_WT")"
git clone -q "$FAIL_ORIGIN" "$FAIL_WT" 2>/dev/null
git -C "$FAIL_WT" config user.email f@f
git -C "$FAIL_WT" config user.name f
echo root > "$FAIL_WT/f.txt"
git -C "$FAIL_WT" add f.txt
git -C "$FAIL_WT" commit -qm "failed-push root"
FAIL_ROOT=$(git -C "$FAIL_WT" rev-parse HEAD)

# A push shim: BEFORE_PUSH moves the remote ahead of the real push; AFTER_PUSH
# reports failure for a push that reached the remote. The wrapper's dry runs pass
# through untouched.
FAIL_SHIM_DIR="$TMPROOT/fail-shim"
mkdir -p "$FAIL_SHIM_DIR"
cat > "$FAIL_SHIM_DIR/git" <<'SHIM'
#!/usr/bin/env bash
if [[ "${1:-}" == "push" && "${2:-}" != "--dry-run" ]]; then
    [[ -z "${BEFORE_PUSH:-}" ]] || bash -c "$BEFORE_PUSH" >/dev/null 2>&1
    if [[ -n "${AFTER_PUSH:-}" ]]; then
        "$REAL_GIT" "$@"
        exit 1
    fi
fi
exec "$REAL_GIT" "$@"
SHIM
chmod +x "$FAIL_SHIM_DIR/git"

# fail_setup <branch> <ff|rewrite>: push <branch>, then commit on top of it or
# replace its tip, with a sentinel taken at the pushed tip.
fail_setup() {
    local branch="$1" shape="$2"
    git -C "$FAIL_WT" checkout -q --detach "$FAIL_ROOT"
    git -C "$FAIL_WT" commit -q --allow-empty -m "$branch remote tip"
    git -C "$FAIL_WT" push -q origin "HEAD:refs/heads/$branch"
    FAIL_TIP=$(git -C "$FAIL_WT" rev-parse HEAD)
    printf '%s\n%s\n' "$branch" "$FAIL_TIP" > "$FAIL_SENTINEL"
    if [[ "$shape" == ff ]]; then
        git -C "$FAIL_WT" commit -q --allow-empty -m "$branch follow-up"
    else
        git -C "$FAIL_WT" commit -q --amend --allow-empty -m "$branch rewrite"
    fi
    FAIL_HEAD=$(git -C "$FAIL_WT" rev-parse HEAD)
}

# fail_push [env-assignments...] -- [wrapper args...]
fail_push() {
    local -a assignments=()
    while [[ $# -gt 0 && "$1" != "--" ]]; do assignments+=("$1"); shift; done
    shift
    ( cd "$FAIL_WT" && env PATH="$FAIL_SHIM_DIR:$PATH" REAL_GIT="$REAL_GIT" \
        ${assignments[@]+"${assignments[@]}"} "$WRAPPER" "$@" >"$TMPROOT/fail-out" 2>&1; echo "$?" )
}

remote_head() { git -C "$FAIL_ORIGIN" rev-parse "refs/heads/$1"; }

assert_transport_report() {  # $1 = case, $2 = exit code, $3 = branch
    local out
    out=$(cat "$TMPROOT/fail-out")
    assert_eq "$2" "1" "$1: exits 1"
    assert_contains "$out" "commit is still local" "$1: says the commit is still local"
    assert_absent "$out" "another agent pushed" "$1: blames no other agent"
    assert_absent "$out" "remote rejected" "$1: claims no remote rejection"
    assert_eq "$(remote_head "$3")" "$FAIL_TIP" "$1: the remote is unchanged"
    assert_absent "$(sed -n '3p' "$FAIL_SENTINEL")" "consumed" "$1: the sentinel stays unspent"
    assert_eq "$(git -C "$FAIL_WT" rev-parse HEAD)" "$FAIL_HEAD" "$1: HEAD still holds the commit"
}

for shape in ff rewrite continue; do
    echo "unreachable push URL ($shape): a transport failure is reported as one"
    args=()
    if [[ "$shape" == continue ]]; then
        fail_setup "down-$shape" ff
        args=(--continue)
    else
        fail_setup "down-$shape" "$shape"
    fi
    git -C "$FAIL_WT" config remote.origin.pushurl "$TMPROOT/no-such-remote.git"
    rc=$(fail_push -- ${args[@]+"${args[@]}"})
    git -C "$FAIL_WT" config --unset remote.origin.pushurl
    assert_transport_report "$shape push to an unreachable URL" "$rc" "down-$shape"
    rc=$(fail_push -- ${args[@]+"${args[@]}"})
    assert_eq "$rc" "0" "$shape: the same command succeeds once the remote is back"
    assert_eq "$(remote_head "down-$shape")" "$FAIL_HEAD" "$shape: and lands the commit"
done

echo "remote unreadable for the fetch and the push alike"
fail_setup dark rewrite
git -C "$FAIL_WT" config remote.origin.url "$TMPROOT/no-such-remote.git"
rc=$(fail_push --)
git -C "$FAIL_WT" config remote.origin.url "$FAIL_ORIGIN"
assert_transport_report "unreadable remote" "$rc" dark

for shape in ff rewrite; do
    echo "push lands but reports failure ($shape)"
    fail_setup "landed-$shape" "$shape"
    rc=$(fail_push AFTER_PUSH=1 --)
    assert_eq "$rc" "0" "$shape: a landed push is a success"
    assert_contains "$(cat "$TMPROOT/fail-out")" "the push landed" "$shape: says it landed despite the failure"
    assert_contains "$(sed -n '3p' "$FAIL_SENTINEL")" "consumed" "$shape: the sentinel is spent"
    assert_eq "$(remote_head "landed-$shape")" "$FAIL_HEAD" "$shape: the remote holds HEAD"
done

# hook_once <refuse-first|allow-first>: a pre-push hook that logs every call and
# refuses each one after the first, and the first too under refuse-first.
FAIL_HOOKS="$TMPROOT/fail-hooks"
mkdir -p "$FAIL_HOOKS"
hook_once() {
    rm -f "$FAIL_HOOKS/calls"
    cat > "$FAIL_HOOKS/pre-push" <<HOOK
#!/usr/bin/env bash
echo call >> "$FAIL_HOOKS/calls"
[[ "$1" == allow-first && \$(grep -c call "$FAIL_HOOKS/calls") -eq 1 ]]
HOOK
    chmod +x "$FAIL_HOOKS/pre-push"
    git -C "$FAIL_WT" config core.hooksPath "$FAIL_HOOKS"
}
unhook() { git -C "$FAIL_WT" config --unset core.hooksPath; }
hook_calls() { grep -c call "$FAIL_HOOKS/calls"; }

for shape in ff rewrite continue; do
    echo "push lands but reports failure, and the pre-push hook allows one call ($shape)"
    args=()
    commit_shape="$shape"
    if [[ "$shape" == continue ]]; then
        args=(--continue)
        commit_shape=ff
    fi
    fail_setup "hooked-$shape" "$commit_shape"
    hook_once allow-first
    rc=$(fail_push AFTER_PUSH=1 -- ${args[@]+"${args[@]}"})
    unhook
    assert_eq "$rc" "0" "$shape: a landed push is a success whatever the hook says next"
    assert_contains "$(sed -n '3p' "$FAIL_SENTINEL")" "consumed" "$shape: the sentinel is spent"
    assert_eq "$(remote_head "hooked-$shape")" "$FAIL_HEAD" "$shape: the remote holds HEAD"
    assert_eq "$(hook_calls)" "1" "$shape: only the real push ran the hook"

    echo "the pre-push hook refuses the push itself ($shape)"
    fail_setup "refused-$shape" "$commit_shape"
    hook_once refuse-first
    rc=$(fail_push -- ${args[@]+"${args[@]}"})
    unhook
    assert_transport_report "$shape push refused by its hook" "$rc" "refused-$shape"
    assert_eq "$(hook_calls)" "1" "$shape: the refusal is not asked again"
done

echo "the fetch URL is at HEAD but the push URL is not: nothing landed"
fail_setup split ff
git -C "$FAIL_WT" push -q origin "HEAD:refs/heads/split"
FAIL_TIP="$FAIL_HEAD"
git -C "$FAIL_WT" config remote.origin.pushurl "$TMPROOT/no-such-remote.git"
rc=$(fail_push --)
assert_transport_report "split URLs, push side unreachable" "$rc" split
echo "one of two push URLs is unreachable: the push is not complete"
git -C "$FAIL_WT" config --add remote.origin.pushurl "$FAIL_ORIGIN"
rc=$(fail_push --)
git -C "$FAIL_WT" config --unset-all remote.origin.pushurl
assert_transport_report "two push URLs, one unreachable" "$rc" split
echo "a push that landed at a push URL of its own"
FAIL_MIRROR="$TMPROOT/fail-mirror.git"
git clone -q --bare "$FAIL_ORIGIN" "$FAIL_MIRROR"
fail_setup landed-split ff
git -C "$FAIL_WT" push -q "$FAIL_MIRROR" "$FAIL_TIP:refs/heads/landed-split"
git -C "$FAIL_WT" config remote.origin.pushurl "$FAIL_MIRROR"
rc=$(fail_push AFTER_PUSH=1 --)
git -C "$FAIL_WT" config --unset remote.origin.pushurl
assert_eq "$rc" "0" "a push seen at the push URL is a success"
assert_eq "$(git -C "$FAIL_MIRROR" rev-parse refs/heads/landed-split)" "$FAIL_HEAD" "the push URL holds HEAD"
assert_eq "$(remote_head landed-split)" "$FAIL_TIP" "control: the fetch URL does not"

echo "a push URL that a read would rewrite again is judged where the push goes"
# rewrite_urls <push-side>: send pushes there, and have a read of that URL
# answered by the fetch side.
rewrite_urls() {
    git -C "$FAIL_WT" config "url.$1.pushInsteadOf" "$FAIL_ORIGIN"
    git -C "$FAIL_WT" config "url.$FAIL_ORIGIN.insteadOf" "$1"
}
unrewrite_urls() {
    git -C "$FAIL_WT" config --unset "url.$1.pushInsteadOf"
    git -C "$FAIL_WT" config --unset "url.$FAIL_ORIGIN.insteadOf"
}
fail_setup rewritten ff
git -C "$FAIL_WT" push -q origin "HEAD:refs/heads/rewritten"
FAIL_TIP="$FAIL_HEAD"
rewrite_urls "$TMPROOT/no-such-remote.git"
assert_contains "$(git -C "$FAIL_WT" ls-remote "$TMPROOT/no-such-remote.git" refs/heads/rewritten)" "$FAIL_HEAD" \
    "control: a read of the missing push URL is answered by the fetch side"
rc=$(fail_push --)
unrewrite_urls "$TMPROOT/no-such-remote.git"
assert_transport_report "rewritten URL, push side unreachable" "$rc" rewritten
fail_setup landed-rewritten ff
git -C "$FAIL_WT" push -q "$FAIL_MIRROR" "$FAIL_TIP:refs/heads/landed-rewritten"
rewrite_urls "$FAIL_MIRROR"
rc=$(fail_push AFTER_PUSH=1 --)
unrewrite_urls "$FAIL_MIRROR"
assert_eq "$rc" "0" "a push that landed at the rewritten push URL is a success"
assert_eq "$(git -C "$FAIL_MIRROR" rev-parse refs/heads/landed-rewritten)" "$FAIL_HEAD" "the rewritten push URL holds HEAD"
assert_eq "$(remote_head landed-rewritten)" "$FAIL_TIP" "control: the fetch side does not"

for shape in ff rewrite; do
    echo "the branch was deleted on the remote ($shape)"
    fail_setup "deleted-$shape" "$shape"
    rc=$(fail_push "BEFORE_PUSH=git -C '$FAIL_ORIGIN' update-ref -d refs/heads/deleted-$shape" --)
    assert_eq "$rc" "1" "$shape: a deleted branch exits 1"
    out=$(cat "$TMPROOT/fail-out")
    assert_contains "$out" "does not exist on the remote" "$shape: the branch is reported as gone"
    assert_contains "$out" "git branch amend-wip-" "$shape: the report keeps the commit on a branch"
    assert_absent "$out" "another agent pushed" "$shape: a deleted branch blames no other agent"
    assert_absent "$(sed -n '3p' "$FAIL_SENTINEL")" "consumed" "$shape: the sentinel stays unspent"
done

echo "another agent pushes between the fetch and a fast-forward push"
fail_setup raced ff
git clone -q "$FAIL_ORIGIN" "$FAIL_OTHER" 2>/dev/null
hook_once allow-first
rc=$(fail_push "BEFORE_PUSH=git -C '$FAIL_OTHER' checkout -q --detach origin/raced && git -C '$FAIL_OTHER' -c user.name=o -c user.email=o@o commit -q --allow-empty -m theirs && git -C '$FAIL_OTHER' push -q origin HEAD:raced" --)
unhook
assert_eq "$rc" "1" "a lost fast-forward race exits 1"
assert_contains "$(cat "$TMPROOT/fail-out")" "another agent pushed" "a moved branch is reported as moved"
assert_eq "$(hook_calls)" "1" "a lost race runs the hook once"
assert_eq "$(remote_head raced)" "$(git -C "$FAIL_OTHER" rev-parse HEAD)" "their commit survives"
assert_absent "$(sed -n '3p' "$FAIL_SENTINEL")" "consumed" "the sentinel stays unspent"

summarize "fleet-pr-amend-push tests"
