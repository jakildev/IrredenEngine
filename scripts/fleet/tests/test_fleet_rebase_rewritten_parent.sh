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
for name in undone chance order fixup coincident; do printf 'base\n' > "$AUTH/$name.txt"; done
RETIRED=.fleet/plans/old.md
mkdir -p "$AUTH/.fleet/plans"
printf 'plan\n' > "$AUTH/$RETIRED"
git -C "$AUTH" add .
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
set_file() {
    printf '%s\n' "$2" > "$AUTH/$1.txt"
    git -C "$AUTH" add "$1.txt"
    git -C "$AUTH" commit -q -m "$3"
}
set_undone() { set_file undone "$1" "$2"; }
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
            crlf)       awk '{ printf "%s\r\n", $0 }' "$AUTH/squashed.txt" > "$TMPROOT/crlf"
                        cat "$TMPROOT/crlf" > "$AUTH/squashed.txt"
                        git -C "$AUTH" add squashed.txt
                        git -C "$AUTH" commit -q -m top-changes-line-endings ;;
        esac
        git -C "$AUTH" cherry-pick "old-middle$suffix" >/dev/null
    fi
    edit_shared top-1
    edit_shared top-2
    git -C "$AUTH" push -q origin "$branch"
}
make_top top-clean none
make_top top-orphan none
make_top top-old-git none
make_top top-edit edit
make_top top-revert revert
make_top top-whitespace whitespace
make_top top-pair none -pair
make_top top-pair-restore restore-b -pair
make_top top-undone none -undone
make_top top-undone-matched undo -undone
make_top top-undone-once none -undone-once
make_top top-undone-once-matched undo -undone-once
make_top top-orphan-revert revert
make_top top-driver whitespace
make_top top-default-driver whitespace
make_top top-driver-unused none
make_top top-default-unused none
make_top top-line-endings crlf
git -C "$AUTH" checkout -q -b top-empty old-middle
git -C "$AUTH" push -q origin top-empty

# Each commit below these children's own has the same patch as one on the parent's
# side, and one of them restores the content.
make_restorer() {
    git -C "$AUTH" checkout -q -b "$1" "$OLD_PARENT~1"
    set_file "$2" final "$2-final"
    set_file "$2" base "$2-restored"
    [[ -z "${3:-}" ]] || git -C "$AUTH" cherry-pick "$3" >/dev/null
    edit_shared top-1
    git -C "$AUTH" push -q origin "$1"
}
make_restorer top-chance chance
make_restorer top-chance-middle chance old-middle
make_restorer top-order order

# The parent of this child gets a second commit on the same line after its restack.
git -C "$AUTH" checkout -q -b old-fixup "$OLD_PARENT~1"
set_file fixup first fixup-first
git -C "$AUTH" checkout -q -b top-fixup
edit_shared top-1
git -C "$AUTH" push -q origin top-fixup

# This child's own edit has the same patch as an independent commit its parent
# holds below the middle. The parent then changes the file again.
git -C "$AUTH" checkout -q -b top-coincident "$OLD_PARENT~1"
set_file coincident child top-changes-coincident
git -C "$AUTH" cherry-pick old-middle >/dev/null
edit_shared top-1
git -C "$AUTH" push -q origin top-coincident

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
set_file chance final chance-final
set_file chance base chance-restored
set_file chance squashed squash-chance
printf 'final\n' > "$AUTH/order.txt"
printf 'order\n' > "$AUTH/order-other.txt"
git -C "$AUTH" add order.txt order-other.txt
git -C "$AUTH" commit -q -m order-final-with-another-file
git -C "$AUTH" push -q origin master
git -C "$AUTH" checkout -q -b middle master
git -C "$AUTH" cherry-pick old-middle >/dev/null
git -C "$AUTH" push -q origin middle

# The parent of this stack reverted the squash its middle sits on.
git -C "$AUTH" checkout -q -b middle-reverted middle
git -C "$AUTH" revert --no-edit "$BOTTOM_MERGE" >/dev/null
git -C "$AUTH" push -q origin middle-reverted
make_top top-on-reverted none

# The parent of `top-order` holds the child's two patches in the opposite order.
git -C "$AUTH" checkout -q -b parent-order master
set_file order base parent-restores-order
set_file order final parent-finishes-order
git -C "$AUTH" push -q origin parent-order

git -C "$AUTH" checkout -q -b parent-fixup master
git -C "$AUTH" cherry-pick old-fixup >/dev/null
set_file fixup second fixup-second
git -C "$AUTH" push -q origin parent-fixup

git -C "$AUTH" checkout -q -b parent-coincident master
set_file coincident child parent-changes-coincident
git -C "$AUTH" cherry-pick old-middle >/dev/null
set_file coincident parent parent-changes-coincident-again
git -C "$AUTH" push -q origin parent-coincident

# The parent of the driver children has its own value on the line they changed.
git -C "$AUTH" checkout -q -b middle-line-5 middle
set_line_5 "parent-only value" parent-changes-line-5
git -C "$AUTH" push -q origin middle-line-5

# This middle brings the attribute itself, so only a tree the replay checks out has
# it. The parent and each child change line 15, and the mode change keeps the file in
# the child's file list when the child's text is dropped. The commit on a retired
# path makes tier 0 resolve a conflict before it reaches that change.
set_line_15() {
    sed "15s/.*/$1/" "$AUTH/squashed.txt" > "$TMPROOT/line15"
    cat "$TMPROOT/line15" > "$AUTH/squashed.txt"
    git -C "$AUTH" add squashed.txt
}
make_replayed() {
    git -C "$AUTH" checkout -q -b "$1" old-middle
    if [[ "$2" != none ]]; then
        printf 'edited\n' >> "$AUTH/$RETIRED"
        git -C "$AUTH" add "$RETIRED"
        [[ "$2" != continue ]] || { printf 'x\n' > "$AUTH/beside.txt"; git -C "$AUTH" add beside.txt; }
        [[ "$2" == together ]] || git -C "$AUTH" commit -q -m edits-retired-path
    fi
    set_line_15 "child value"
    git -C "$AUTH" update-index --chmod=+x squashed.txt
    git -C "$AUTH" commit -q -m top-changes-line-15
    git -C "$AUTH" reset -q --hard
    git -C "$AUTH" push -q origin "$1"
}
make_replayed top-replayed none
make_replayed top-replayed-skip skip
make_replayed top-replayed-continue continue
make_replayed top-replayed-orphan none
make_replayed top-resolved together
git -C "$AUTH" checkout -q -b middle-driver middle
git -C "$AUTH" rm -q "$RETIRED"
printf 'squashed.txt merge=keep=parent\n' > "$AUTH/.gitattributes"
git -C "$AUTH" add .gitattributes
set_line_15 "parent value"
git -C "$AUTH" commit -q -m parent-changes-line-15
git -C "$AUTH" push -q origin middle-driver
git -C "$AUTH" checkout -q -b middle-line-15 middle
git -C "$AUTH" rm -q "$RETIRED"
set_line_15 "parent value"
git -C "$AUTH" commit -q -m parent-changes-line-15
git -C "$AUTH" push -q origin middle-line-15
git -C "$AUTH" checkout -q -b middle-union middle
printf 'squashed.txt merge=union\n' > "$AUTH/.gitattributes"
git -C "$AUTH" add .gitattributes
set_line_15 "parent value"
git -C "$AUTH" commit -q -m parent-changes-line-15
git -C "$AUTH" push -q origin middle-union

# The apply backend can strip the trailing space this child adds.
git -C "$AUTH" checkout -q -b top-spaced old-middle
edit_shared "ends in a space "
git -C "$AUTH" push -q origin top-spaced

# The middle's branch once held the commits of `top-revert` below its own, so the
# child's revert was in a head that a force-push took off the parent branch.
git -C "$AUTH" push -q --force origin top-revert~2:middle
git -C "$AUTH" push -q --force origin middle

cat > "$REMOTE/hooks/post-receive" <<'HOOK'
#!/usr/bin/env bash
while read -r _old _new ref; do echo "push $ref" >> "$GH_STUB_LOG"; done
HOOK
chmod +x "$REMOTE/hooks/post-receive"

git clone -q "$REMOTE" "$FLEET_ENGINE_ROOT"
clone_git() { git -C "$FLEET_ENGINE_ROOT" "$@"; }
clone_git config commit.gpgsign false

# The clone has local branches at the tip of every child and one commit below it,
# notes on both commits, and settings that make a rebase move or copy them. They
# stay on for the whole suite, so every restack in it is held to LOCAL_REFS.
while IFS= read -r branch; do
    for below in 0 1; do
        clone_git branch --no-track "local/$branch-$below" "origin/$branch~$below"
        clone_git notes add -f -m note "origin/$branch~$below" 2>/dev/null
    done
done < <(clone_git for-each-ref --format='%(refname:lstrip=3)' \
    'refs/remotes/origin/child-*' 'refs/remotes/origin/top-*')
clone_git config rebase.updateRefs true
clone_git config notes.rewriteRef 'refs/notes/*'
local_refs() { clone_git for-each-ref --format='%(refname) %(objectname)' refs/heads refs/notes refs/stash; }
LOCAL_REFS=$(local_refs)
changed_local_refs() { comm -3 <(printf '%s\n' "$LOCAL_REFS") <(local_refs) | awk '{ print $1 }' | sort -u; }

cat > "$TMPROOT/bin/gh" <<'GHSTUB'
#!/usr/bin/env bash
echo "$*" >> "$GH_STUB_LOG"
if [[ "$1 $2" == "pr list" ]]; then
    jq -nc --arg branch "$PARENT_BRANCH" --arg head "${PARENT_HEAD:-}" \
        --arg merge "${PARENT_MERGE:-}" '
        [{number: 90, state: (if $merge == "" then "OPEN" else "MERGED" end),
          headRefName: $branch, headRefOid: $head,
          mergeCommit: (if $merge == "" then null else {oid: $merge} end)}]'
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
T6=$("$REBASE" --auto --dry-run 2>&1 || true)
assert_contains "$T6" "clean rebase onto origin/middle (dry-run; not pushed)" "a dry run replays the child"
assert_eq "$(changed_local_refs)" "" "the dry run leaves local branches and notes alone"
T6=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T6" "rebased onto origin/middle and pushed" "child above a squash is pushed"
assert_contains "$T6" "engine#706: leaving out 2 commit(s) the parent holds only as content" \
    "the squash constituents it leaves out are reported"
assert_eq "$(changed_local_refs)" "" "so does the restack"
after=$(remote_sha top-clean)
assert_eq "$(git -C "$AUTH" log --reverse --format=%s origin/middle.."$after")" $'top-1\ntop-2' \
    "only the child's commits are replayed"
assert_eq "$(git -C "$AUTH" merge-base origin/middle "$after")" "$(remote_sha middle)" \
    "the replayed head sits on the rewritten middle"
assert_eq "$(git -C "$AUTH" diff origin/middle "$after")" "$TOP_DIFF" \
    "the child's diff against the middle is unchanged"

echo "T7: a child change below a matched commit is refused, never dropped"
number=720
for row in "top-edit middle" "top-revert middle" "top-whitespace middle" \
        "top-pair-restore middle" "top-undone-matched middle" \
        "top-undone-once-matched middle" "top-on-reverted middle-reverted" \
        "top-chance middle" "top-chance-middle middle" "top-order parent-order" \
        "top-coincident parent-coincident"; do
    read -r branch parent <<< "$row"
    slice_for "$number" "$branch" "$parent"
    before=$(remote_sha "$branch")
    out=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
    assert_contains "$out" "cannot prove that a restack keeps every child change" "$branch is refused"
    assert_eq "$(remote_sha "$branch")" "$before" "$branch is not pushed"
    number=$((number + 1))
done

for branch in top-pair top-undone top-undone-once; do
    slice_for "$number" "$branch" middle
    out=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
    assert_contains "$out" "rebased onto origin/middle and pushed" \
        "$branch, the same stack without the child's revert, is pushed"
    number=$((number + 1))
done

echo "T7b: a parent that changed the inherited lines again is a conflict for the merger"
slice_for 715 top-fixup parent-fixup CONFLICTING
before=$(remote_sha top-fixup)
T7B=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T7B" "cannot prove that a restack keeps every child change" "the child is refused"
assert_eq "$(remote_sha top-fixup)" "$before" "the child is not pushed"
assert_eq "$(cat "$FLEET_STATE_DIR/triggers/merger")" "merge:engine:715" \
    "the child is handed to the merger lane"
rc=0
git -C "$AUTH" merge-tree --write-tree origin/parent-fixup origin/top-fixup >/dev/null 2>&1 || rc=$?
assert_eq "$rc" 1 "the child conflicts with its parent, so the merger accepts it"

echo "T7c: no merge driver decides what a restack keeps"
# The name with a `=` is one that `git -c` cannot set.
for driver in keep-parent keep=parent; do
    git config --file "$FLEET_ENGINE_ROOT/.git/config" "merge.$driver.driver" true
done
attributes="$FLEET_ENGINE_ROOT/.git/info/attributes"
mkdir -p "${attributes%/*}"
refused_unpushed() {
    local number="$1" branch="$2" parent="$3" reason="$4" before out
    slice_for "$number" "$branch" "$parent"
    before=$(remote_sha "$branch")
    out=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
    assert_contains "$out" "$reason" "$branch on $parent is refused"
    assert_eq "$(remote_sha "$branch")" "$before" "$branch is not pushed onto $parent"
}
unproven="cannot prove that a restack keeps every child change"
echo 'squashed.txt merge=keep-parent' > "$attributes"
refused_unpushed 716 top-driver middle-line-5 "$unproven"
echo 'shared.txt merge=keep-parent' > "$attributes"
slice_for 740 top-driver-unused middle
out=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$out" "rebased onto origin/middle and pushed" \
    "a driver on a file only the child changed does not stop the restack"
git -C "$FLEET_ENGINE_ROOT" config merge.renormalize true
echo '*.txt text eol=lf' > "$attributes"
refused_unpushed 747 top-line-endings middle-line-15 "$unproven"
git -C "$FLEET_ENGINE_ROOT" config --unset merge.renormalize
rm -f "$attributes"
git -C "$FLEET_ENGINE_ROOT" config merge.default keep-parent
refused_unpushed 717 top-default-driver middle-line-5 "$unproven"
slice_for 748 top-default-unused middle-line-15
out=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$out" "rebased onto origin/middle-line-15 and pushed" \
    "a default driver does not stop a restack that git's own merge handles"
git -C "$FLEET_ENGINE_ROOT" config --unset merge.default
refused_unpushed 741 top-replayed middle-driver "rebase onto origin/middle-driver conflicts"
refused_unpushed 742 top-replayed-skip middle-driver "rebase onto origin/middle-driver conflicts"
refused_unpushed 743 top-replayed-continue middle-driver "rebase onto origin/middle-driver conflicts"
refused_unpushed 744 top-replayed middle-union "rebase onto origin/middle-union conflicts"

git -C "$FLEET_ENGINE_ROOT" config rebase.backend apply
git -C "$FLEET_ENGINE_ROOT" config apply.whitespace fix
slice_for 745 top-spaced middle
"$REBASE" --auto --rearm-trigger >/dev/null 2>&1 || true
after=$(remote_sha top-spaced)
assert_eq "$(git -C "$AUTH" merge-base origin/middle "$after")" "$(remote_sha middle)" \
    "a host that rebases with the apply backend restacks the child"
assert_eq "$(git -C "$AUTH" diff origin/middle "$after")" \
    "$(git -C "$AUTH" diff old-middle top-spaced)" "and the child's whitespace is unchanged"
git -C "$FLEET_ENGINE_ROOT" config --unset rebase.backend
git -C "$FLEET_ENGINE_ROOT" config --unset apply.whitespace

echo "T7d: git 2.38, which has no merge-tree --merge-base, can restack"
mkdir -p "$TMPROOT/old-git"
cat > "$TMPROOT/old-git/git" <<GITSHIM
#!/usr/bin/env bash
if [[ " \$* " == *" merge-tree "* && ( "\$*" == *--merge-base* || -n "\${NO_MERGE_TREE:-}" ) ]]; then
    echo "error: unknown option" >&2
    exit 129
fi
exec "$(command -v git)" "\$@"
GITSHIM
chmod +x "$TMPROOT/old-git/git"
slice_for 718 top-old-git middle
before=$(remote_sha top-old-git)
out=$(NO_MERGE_TREE=1 PATH="$TMPROOT/old-git:$PATH" "$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$out" "the content check could not run (git version" "a git without the check is named"
assert_eq "$(remote_sha top-old-git)" "$before" "nothing is pushed without the check"
slice_for 718 top-old-git middle
out=$(PATH="$TMPROOT/old-git:$PATH" "$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$out" "rebased onto origin/middle and pushed" "the child is pushed"

echo "T7e: a resolution git saved earlier does not settle a conflict"
clone_git config rerere.enabled true
clone_git config rerere.autoupdate true
clone_git fetch -q origin
clone_git checkout -q --detach origin/top-resolved
clone_git rebase --onto origin/middle-line-15 origin/top-resolved~1 >/dev/null 2>&1 || true
clone_git checkout --ours squashed.txt 2>/dev/null
clone_git add squashed.txt
clone_git rm -q "$RETIRED" >/dev/null 2>&1
clone_git rerere
clone_git rebase --abort
clone_git rebase --onto origin/middle-line-15 origin/top-resolved~1 >/dev/null 2>&1 || true
assert_eq "$(clone_git diff --name-only --diff-filter=U)" "$RETIRED" \
    "git stages the saved resolution, so only the retired path looks unresolved"
clone_git rebase --abort
clone_git checkout -q master
refused_unpushed 749 top-resolved middle-line-15 "rebase onto origin/middle-line-15 conflicts"
clone_git config --unset rerere.enabled
clone_git config --unset rerere.autoupdate

echo "T7f: an edit left in the scratch worktree does not reach the shared stash"
clone_git config rebase.autoStash true
scratch="$FLEET_REBASE_SCRATCH/engine"
git -C "$scratch" checkout -q --detach "$(remote_sha top-clean)"
sed '15s/.*/left behind/' "$AUTH/squashed.txt" > "$TMPROOT/left"
cat "$TMPROOT/left" > "$scratch/squashed.txt"
slice_for 750 top-clean middle-line-15
"$REBASE" --auto --dry-run >/dev/null 2>&1 || true
assert_eq "$(clone_git stash list)" "" "the stash is empty"
git -C "$scratch" reset -q --hard
clone_git config --unset rebase.autoStash

echo "T8: a child holding only inherited commits above a squash is empty"
slice_for 710 top-empty middle
T8=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T8" "every child commit is already present; nothing left to push" \
    "inherited-only child gets the close-or-rescope reason"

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
T9=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T9" "repaired orphaned base from merged PR #90" "orphan above a squash is repaired"
assert_eq "$(grep -E '^(pr edit|push)' "$GH_STUB_LOG")" \
    $'pr edit 711 --repo jakildev/IrredenEngine --base master\npush refs/heads/top-orphan' \
    "retarget to master precedes the push"
after=$(remote_sha top-orphan)
assert_eq "$(git -C "$AUTH" log --reverse --format=%s origin/master.."$after")" $'top-1\ntop-2' \
    "only the orphan's commits are replayed"
assert_eq "$(git -C "$AUTH" diff origin/master "$after")" "$TOP_DIFF" \
    "the orphan's diff against master is its own"

echo "T10: an orphan with a change of its own below a matched commit is parked"
slice_for 719 top-orphan-revert middle
before=$(remote_sha top-orphan-revert)
T10=$("$REBASE" --auto --rearm-trigger 2>&1 || true)
assert_contains "$T10" "parked for human repair" "the orphan is parked"
assert_contains "$(cat "$GH_STUB_LOG")" "has no safe child boundary" "the orphan is told why"
assert_eq "$(remote_sha top-orphan-revert)" "$before" "the orphan is not pushed"

echo "T11: an orphan replayed onto a master that names a driver is parked"
PARENT_HEAD=$(remote_sha middle-driver)
git -C "$AUTH" checkout -q master
git -C "$AUTH" merge -q --squash middle-driver >/dev/null
git -C "$AUTH" commit -q -m squash-middle-driver
PARENT_MERGE=$(git -C "$AUTH" rev-parse HEAD)
git -C "$AUTH" push -q origin master
slice_for 746 top-replayed-orphan middle-driver
before=$(remote_sha top-replayed-orphan)
"$REBASE" --auto --rearm-trigger >/dev/null 2>&1 || true
assert_contains "$(cat "$GH_STUB_LOG")" "the child conflicts while replaying onto master" \
    "the orphan is told why"
assert_eq "$(remote_sha top-replayed-orphan)" "$before" "the orphan is not pushed"

echo "T12: no run in this suite changed a local ref of the shared clone"
assert_eq "$(changed_local_refs)" "" "local branches, notes and stashes are as they were"

summarize
