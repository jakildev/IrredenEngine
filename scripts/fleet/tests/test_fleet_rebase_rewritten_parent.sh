#!/usr/bin/env bash
# derive_net_child_patch must exclude only the history a child inherited (commits
# the parent holds patch-equivalent, and the constituents of a squash below it)
# while preserving the child's net tree delta.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
REBASE="$SCRIPT_DIR/fleet-rebase"

TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT

TMPROOT=$(mktemp -d)
export HOME="$TMPROOT"
export FLEET_ENGINE_ROOT="$TMPROOT/src/IrredenEngine"
export FLEET_STATE_DIR="$TMPROOT/.fleet/state"
export FLEET_REBASE_SCRATCH="$TMPROOT/.fleet/rebase-scratch"
export GH_STUB_LOG="$TMPROOT/gh.log"
mkdir -p "$FLEET_STATE_DIR/projections" "$TMPROOT/bin"
touch "$GH_STUB_LOG"

export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@test
export GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@test

REMOTE="$TMPROOT/remote.git"
AUTH="$TMPROOT/auth"
git init -q --bare -b master "$REMOTE"
git clone -q "$REMOTE" "$AUTH"
git -C "$AUTH" config commit.gpgsign false
printf 'base\n' > "$AUTH/base.txt"
seq 1 20 | sed 's/^/line /' > "$AUTH/squashed.txt"
printf 'shared\n' > "$AUTH/shared.txt"
printf 'a\n' > "$AUTH/pair-a.txt"
printf 'b\n' > "$AUTH/pair-b.txt"
printf 'base\n' > "$AUTH/undone.txt"
git -C "$AUTH" add base.txt squashed.txt shared.txt pair-a.txt pair-b.txt undone.txt
git -C "$AUTH" commit -q -m base
git -C "$AUTH" push -q origin master

git -C "$AUTH" checkout -q -b parent
printf 'parent\n' > "$AUTH/parent.txt"
git -C "$AUTH" add parent.txt
git -C "$AUTH" commit -q -m parent
OLD_PARENT=$(git -C "$AUTH" rev-parse HEAD)

make_child() {
    local branch="$1"
    git -C "$AUTH" checkout -q -b "$branch" "$OLD_PARENT"
    printf 'durable\n' > "$AUTH/$branch.txt"
    git -C "$AUTH" add "$branch.txt"
    git -C "$AUTH" commit -q -m "$branch"
}

make_child child-clean
git -C "$AUTH" push -q origin child-clean

git -C "$AUTH" branch child-empty "$OLD_PARENT"
git -C "$AUTH" push -q origin child-empty

make_child child-net
printf 'transient\n' > "$AUTH/transient.txt"
git -C "$AUTH" add transient.txt
git -C "$AUTH" commit -q -m add-transient
git -C "$AUTH" rm -q transient.txt
git -C "$AUTH" commit -q -m revert-transient
git -C "$AUTH" push -q origin child-net

git -C "$AUTH" checkout -q -b child-drift "$OLD_PARENT"
printf 'durable\n' > "$AUTH/child-drift.txt"
printf 'master-side\n' > "$AUTH/drift.txt"
git -C "$AUTH" add child-drift.txt drift.txt
git -C "$AUTH" commit -q -m drift
git -C "$AUTH" push -q origin child-drift

git -C "$AUTH" checkout -q master
printf 'master-side\n' > "$AUTH/drift.txt"
git -C "$AUTH" add drift.txt
git -C "$AUTH" commit -q -m master-advance

git -C "$AUTH" checkout -q -b master-applied
printf 'already applied\n' > "$AUTH/already-applied.txt"
git -C "$AUTH" add already-applied.txt
git -C "$AUTH" commit -q -m already-applied
APPLIED_COMMIT=$(git -C "$AUTH" rev-parse HEAD)
git -C "$AUTH" push -q origin master-applied

git -C "$AUTH" checkout -q master
printf 'master spacer\n' > "$AUTH/master-spacer.txt"
git -C "$AUTH" add master-spacer.txt
git -C "$AUTH" commit -q -m master-spacer
git -C "$AUTH" cherry-pick "$APPLIED_COMMIT" >/dev/null
git -C "$AUTH" push -q origin master

git -C "$AUTH" checkout -q -B parent master
printf 'parent\n' > "$AUTH/parent.txt"
git -C "$AUTH" add parent.txt
git -C "$AUTH" commit -q -m parent-rewritten
git -C "$AUTH" push -q --force origin parent

# A stack whose two-commit bottom is squash-merged. Every top-* branch keeps the
# bottom's own commits; its optional extra commit sits between them and the
# middle's commit, where a replay from the last matched commit would drop it.
set_line_5() {
    sed "5s/.*/$1/" "$AUTH/squashed.txt" > "$TMPROOT/line5"
    cat "$TMPROOT/line5" > "$AUTH/squashed.txt"
    git -C "$AUTH" add squashed.txt
    git -C "$AUTH" commit -q -m "$2"
}
edit_shared() {
    printf '%s\n' "$1" >> "$AUTH/shared.txt"
    git -C "$AUTH" add shared.txt
    git -C "$AUTH" commit -q -m "$1"
}

git -C "$AUTH" checkout -q -b old-bottom "$OLD_PARENT~1"
set_line_5 "bottom draft" bottom-1
set_line_5 "bottom final" bottom-2
add_middle() {
    git -C "$AUTH" checkout -q -b "$1"
    printf 'middle\n' > "$AUTH/middle.txt"
    git -C "$AUTH" add middle.txt
    git -C "$AUTH" commit -q -m middle
}
add_middle old-middle

# A second bottom changes two files. A child commit that restores one of them
# leaves the net change of `pair-a-alone`, an unrelated commit master also holds.
# Both bottom commits touch both files, so neither matches that commit by itself.
set_pair() {
    printf '%s\n' "$1" > "$AUTH/pair-a.txt"
    printf '%s\n' "$2" > "$AUTH/pair-b.txt"
    git -C "$AUTH" add pair-a.txt pair-b.txt
    git -C "$AUTH" commit -q -m "$3"
}
git -C "$AUTH" checkout -q -b old-pair "$OLD_PARENT~1"
set_pair "a draft" "b draft" pair-1
set_pair "a squashed" "b squashed" pair-2

add_middle old-middle-pair

# Two more bottoms end at the same content, in two commits and in one. Master
# also holds an earlier change to that content and its revert, so a child commit
# that restores the file matches the revert.
set_undone() {
    printf '%s\n' "$1" > "$AUTH/undone.txt"
    git -C "$AUTH" add undone.txt
    git -C "$AUTH" commit -q -m "$2"
}
git -C "$AUTH" checkout -q -b old-undone "$OLD_PARENT~1"
set_undone draft undone-1
set_undone final undone-2
add_middle old-middle-undone
git -C "$AUTH" checkout -q -b old-undone-once "$OLD_PARENT~1"
set_undone final undone-once
add_middle old-middle-undone-once

# A child without an extra commit sits on the old middle. With one, it holds its
# own copy of the middle's commit above the extra.
make_top() {
    local branch="$1" extra="$2" suffix="${3:-}"
    if [[ "$extra" == none ]]; then
        git -C "$AUTH" checkout -q -b "$branch" "old-middle$suffix"
    else
        git -C "$AUTH" checkout -q -b "$branch" "old-middle$suffix~1"
        case "$extra" in
            edit)       edit_shared top-early ;;
            revert)     set_line_5 "line 5" top-restores-line-5 ;;
            whitespace) set_line_5 "bottom  final" top-respaces-line-5 ;;
            restore-b)  set_pair "a squashed" b top-restores-pair-b ;;
            undo)       set_undone base top-restores-undone ;;
        esac
        git -C "$AUTH" cherry-pick "old-middle$suffix" >/dev/null
    fi
    edit_shared top-1
    edit_shared top-2
    git -C "$AUTH" push -q origin "$branch"
}
make_top top-clean none
make_top top-orphan none
make_top top-edit edit
make_top top-revert revert
make_top top-whitespace whitespace
make_top top-pair none -pair
make_top top-pair-restore restore-b -pair
make_top top-undone none -undone
make_top top-undone-matched undo -undone
make_top top-undone-once none -undone-once
make_top top-undone-once-matched undo -undone-once
make_top top-unreadable none
make_top top-orphan-unreadable none
make_top top-two-parents none
make_top top-orphan-revert revert
make_top top-orphan-two-parents none
git -C "$AUTH" checkout -q -b top-empty old-middle
git -C "$AUTH" push -q origin top-empty

git -C "$AUTH" checkout -q master
git -C "$AUTH" merge -q --squash old-bottom >/dev/null
git -C "$AUTH" commit -q -m squash-bottom
BOTTOM_MERGE=$(git -C "$AUTH" rev-parse HEAD)
set_pair "a squashed" b pair-a-alone
set_pair a b pair-a-alone-reverted
git -C "$AUTH" merge -q --squash old-pair >/dev/null
git -C "$AUTH" commit -q -m squash-pair
set_undone final undone-early
set_undone base undone-early-reverted
git -C "$AUTH" merge -q --squash old-undone >/dev/null
git -C "$AUTH" commit -q -m squash-undone
git -C "$AUTH" push -q origin master
git -C "$AUTH" checkout -q -b middle master
git -C "$AUTH" cherry-pick old-middle >/dev/null
git -C "$AUTH" push -q origin middle

# The parent of this stack reverted the squash its middle sits on.
git -C "$AUTH" checkout -q -b middle-reverted middle
git -C "$AUTH" revert --no-edit "$BOTTOM_MERGE" >/dev/null
git -C "$AUTH" push -q origin middle-reverted
make_top top-on-reverted none

# GitHub records the head each force-push replaced and keeps it fetchable by SHA.
# One recorded middle head has a commit that no child or branch holds, and one is
# no longer stored.
git -C "$AUTH" checkout -q -b old-middle-amended old-middle
edit_shared middle-later
git -C "$AUTH" push -q origin old-middle-amended
git -C "$AUTH" push -q origin --delete old-middle-amended
export FORMER_HEADS_DIR="$TMPROOT/former-heads"
mkdir -p "$FORMER_HEADS_DIR"
former_heads() {
    local branch="$1"
    shift
    git -C "$AUTH" rev-parse "$@" > "$FORMER_HEADS_DIR/$branch"
}
former_heads parent "$OLD_PARENT"
former_heads middle old-middle-amended old-middle-pair old-middle-undone old-middle-undone-once
printf '%040d\n' 7 >> "$FORMER_HEADS_DIR/middle"
former_heads middle-reverted old-middle-amended

cat > "$REMOTE/hooks/post-receive" <<'HOOK'
#!/usr/bin/env bash
while read -r _old _new ref; do echo "push $ref" >> "$GH_STUB_LOG"; done
HOOK
chmod +x "$REMOTE/hooks/post-receive"

git clone -q "$REMOTE" "$FLEET_ENGINE_ROOT"
git -C "$FLEET_ENGINE_ROOT" config commit.gpgsign false

cat > "$TMPROOT/bin/gh" <<'GHSTUB'
#!/usr/bin/env bash
echo "$*" >> "$GH_STUB_LOG"
# The branch's pull requests: the parent (90), one of a fork (70) and, when
# SECOND_STATE is set, another of this repository (80).
if [[ "$1 $2" == "pr list" ]]; then
    jq -nc --arg branch "$PARENT_BRANCH" --arg head "${PARENT_HEAD:-}" \
        --arg merge "${PARENT_MERGE:-}" --arg second "${SECOND_STATE:-}" '
        def pull($number; $state; $fork): {number: $number, state: $state,
            headRefName: $branch, headRefOid: $head, isCrossRepository: $fork,
            mergeCommit: (if $merge == "" then null else {oid: $merge} end)};
        [pull(70; "OPEN"; true),
         (select($second != "") | pull(80; $second; false)),
         pull(90; if $merge == "" then "OPEN" else "MERGED" end; false)]'
elif [[ "$1 $2" == "api graphql" ]]; then
    [[ -z "${HEADS_UNREADABLE:-}" ]] || exit 1
    number=""
    for arg in "$@"; do
        [[ "$arg" != number=* ]] || number=${arg#number=}
    done
    case "$number" in
        90) heads=$(cat "$FORMER_HEADS_DIR/$PARENT_BRANCH") ;;
        70|80) heads="${OTHER_HEAD:-}" ;;
        *) exit 1 ;;
    esac
    jq -nc --arg heads "$heads" '
        {data: {repository: {pullRequest: {timelineItems: {nodes:
            ([$heads | split("\n")[] | select(. != "") | {beforeCommit: {oid: .}}]
                + [{beforeCommit: null}])}}}}}'
elif [[ "$1" == api ]]; then
    printf '[[]]\n'
elif [[ "$1 $2" == "pr view" ]]; then
    if [[ "$*" == *"state,baseRefName,labels"* ]]; then
        printf 'OPEN\t%s\tfleet:approved\n' "$PARENT_BRANCH"
    else
        printf '%s\n' "$PARENT_BRANCH"
    fi
elif [[ "$1 $2" == "pr edit" || "$1 $2" == "pr comment" ]]; then
    :
else
    exit 1
fi
GHSTUB
chmod +x "$TMPROOT/bin/gh"
export PATH="$TMPROOT/bin:$PATH"

slice_for() {
    local number="$1" head="$2" base="${3:-parent}" mergeable="${4:-MERGEABLE}"
    export PARENT_BRANCH="$base"
    printf '{"prs":[{"repo":"engine","number":%s,"headRefName":"%s","baseRefName":"%s","mergeable":"%s","labels":["fleet:approved"]}]}\n' \
        "$number" "$head" "$base" "$mergeable" > "$FLEET_STATE_DIR/projections/merger.json"
    rm -f "$FLEET_STATE_DIR/triggers/merger"
    : > "$GH_STUB_LOG"
}

TOP_DIFF=$(git -C "$AUTH" diff old-middle top-clean)
remote_sha() { git -C "$AUTH" fetch -q origin && git -C "$AUTH" rev-parse "origin/$1"; }

echo "T1: rewritten parent prefix is excluded from the child file set"
slice_for 701 child-clean
T1=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T1" "rebased onto origin/parent and pushed" "rewritten-parent child pushed"
assert_absent "$T1" "changed-file set drifted" "parent files do not create false drift"
assert_eq "$(git -C "$AUTH" diff --name-only origin/parent "$(remote_sha child-clean)")" \
    "child-clean.txt" "rebased head contains only the child patch"

echo "T2: add-then-revert paths stay absent from the net file set"
slice_for 702 child-net
T2=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T2" "rebased onto origin/parent and pushed" "net-semantics child pushed"
assert_eq "$(git -C "$AUTH" diff --name-only origin/parent "$(remote_sha child-net)")" \
    "child-net.txt" "transient path is absent while the durable path remains"

echo "T3: a genuine net file-set change remains fail-closed"
slice_for 703 child-drift
before=$(remote_sha child-drift)
T3=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T3" "changed-file set drifted across rebase" "genuine drift is refused"
assert_eq "$(remote_sha child-drift)" "$before" "drifting child is not pushed"
assert_eq "$(cat "$FLEET_STATE_DIR/triggers/merger")" "merge:engine:703" \
    "drifting child is handed to the merger lane"

echo "T4: an empty stacked child follows the human path"
slice_for 704 child-empty
T4=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T4" "every child commit is already present; nothing left to push" \
    "empty child gets the accurate close-or-rescope reason"
if [[ -e "$FLEET_STATE_DIR/triggers/merger" ]]; then
    bad "empty child emits no merge target"
else
    ok "empty child emits no merge target"
fi

echo "T5: a master-target PR already applied upstream keeps the LLM path"
slice_for 705 master-applied master CONFLICTING
T5=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T5" "changed-file set drifted across rebase" \
    "master-target behavior remains unchanged"
assert_eq "$(cat "$FLEET_STATE_DIR/triggers/merger")" "merge:engine:705" \
    "master-target empty replay is handed to the merger lane"

echo "T6: a child above a squash-merged ancestor keeps only its own commits"
slice_for 706 top-clean middle
T6=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T6" "rebased onto origin/middle and pushed" "child above a squash is pushed"
after=$(remote_sha top-clean)
assert_eq "$(git -C "$AUTH" log --reverse --format=%s origin/middle.."$after")" $'top-1\ntop-2' \
    "only the child's commits are replayed"
assert_eq "$(git -C "$AUTH" merge-base origin/middle "$after")" "$(remote_sha middle)" \
    "the replayed head sits on the rewritten middle"
assert_eq "$(git -C "$AUTH" diff origin/middle "$after")" "$TOP_DIFF" \
    "the child's diff against the middle is unchanged"

echo "T7: a child change below a matched commit is refused, never dropped"
number=720
for branch in top-edit top-revert top-whitespace top-pair-restore top-undone-matched \
        top-undone-once-matched top-on-reverted; do
    parent=middle
    [[ "$branch" != top-on-reverted ]] || parent=middle-reverted
    slice_for "$number" "$branch" "$parent"
    before=$(remote_sha "$branch")
    # Two other pull requests used the branch name and held the child's head: one
    # of a fork, one closed here. Neither is the parent, so neither is proof.
    out=$(SECOND_STATE=CLOSED OTHER_HEAD="$before" "$REBASE" --auto --rearm-trigger 2>&1 || true)
    assert_contains "$out" "cannot prove which commits came from the parent" "$branch is refused"
    assert_eq "$(remote_sha "$branch")" "$before" "$branch is not pushed"
    number=$((number + 1))
done

for branch in top-pair top-undone top-undone-once; do
    slice_for "$number" "$branch" middle
    out=$(SECOND_STATE=CLOSED "$REBASE" --auto --rearm-trigger 2>&1 || true)
    assert_contains "$out" "rebased onto origin/middle and pushed" \
        "$branch, the same stack without the child's revert, is pushed"
    number=$((number + 1))
done

echo "T7b: two open pull requests on the parent branch prove nothing"
slice_for 715 top-two-parents middle
before=$(remote_sha top-two-parents)
T7B=$(SECOND_STATE=OPEN "$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T7B" "cannot prove which commits came from the parent" "an ambiguous parent is refused"
assert_eq "$(remote_sha top-two-parents)" "$before" "the child of an ambiguous parent is not pushed"

echo "T8: a child holding only inherited commits above a squash is empty"
slice_for 710 top-empty middle
T8=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T8" "every child commit is already present; nothing left to push" \
    "inherited-only child gets the close-or-rescope reason"

echo "T8b: an unreadable head history defers, without a merger target"
slice_for 713 top-unreadable middle
before=$(remote_sha top-unreadable)
T8B=$(HEADS_UNREADABLE=1 "$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T8B" "could not read the parent pull request's former heads; deferring" \
    "an unreadable record is deferred"
assert_eq "$(remote_sha top-unreadable)" "$before" "the deferred child is not pushed"

echo "T9: the orphan repair handles the same history once the middle merges"
PARENT_HEAD=$(remote_sha middle)
git -C "$AUTH" checkout -q master
git -C "$AUTH" merge -q --squash middle >/dev/null
git -C "$AUTH" commit -q -m squash-middle
PARENT_MERGE=$(git -C "$AUTH" rev-parse HEAD)
printf 'after the merge\n' > "$AUTH/later.txt"
git -C "$AUTH" add later.txt
git -C "$AUTH" commit -q -m later
git -C "$AUTH" push -q origin master
export PARENT_HEAD PARENT_MERGE
slice_for 711 top-orphan middle
T9=$(SECOND_STATE=CLOSED "$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T9" "repaired orphaned base from merged PR #90" "orphan above a squash is repaired"
assert_eq "$(grep -E '^(pr edit|push)' "$GH_STUB_LOG")" \
    $'pr edit 711 --repo jakildev/IrredenEngine --base master\npush refs/heads/top-orphan' \
    "retarget to master precedes the push"
after=$(remote_sha top-orphan)
assert_eq "$(git -C "$AUTH" log --reverse --format=%s origin/master.."$after")" $'top-1\ntop-2' \
    "only the orphan's commits are replayed"
assert_eq "$(git -C "$AUTH" diff origin/master "$after")" "$TOP_DIFF" \
    "the orphan's diff against master is its own"

echo "T10: an orphan whose parent's head history is unreadable is deferred, not parked"
slice_for 714 top-orphan-unreadable middle
before=$(remote_sha top-orphan-unreadable)
T10=$(HEADS_UNREADABLE=1 "$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T10" "orphan repair could not read the parent pull request's former heads" "the orphan is deferred"
assert_eq "$(grep -cE '^(pr edit|pr comment|push)' "$GH_STUB_LOG" || true)" 0 \
    "the deferred orphan is not labelled, retargeted or pushed"

echo "T11: an orphan is parked unless its one merged parent held the matched commit"
for row in "716 top-orphan-revert CLOSED" "717 top-orphan-two-parents MERGED"; do
    read -r number branch second <<< "$row"
    slice_for "$number" "$branch" middle
    before=$(remote_sha "$branch")
    out=$(SECOND_STATE="$second" OTHER_HEAD="$before" "$REBASE" --auto --rearm-trigger 2>&1 || true)
    assert_contains "$out" "parked for human repair" "$branch is parked"
    assert_contains "$(cat "$GH_STUB_LOG")" "has no safe child boundary" "$branch is told why"
    assert_eq "$(remote_sha "$branch")" "$before" "$branch is not pushed"
done

summarize
