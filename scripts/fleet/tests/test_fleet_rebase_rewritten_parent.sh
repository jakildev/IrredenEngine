#!/usr/bin/env bash
# derive_net_child_patch must exclude only a patch-equivalent inherited prefix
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
git -C "$AUTH" add base.txt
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

git clone -q "$REMOTE" "$FLEET_ENGINE_ROOT"
git -C "$FLEET_ENGINE_ROOT" config commit.gpgsign false

cat > "$TMPROOT/bin/gh" <<'GHSTUB'
#!/usr/bin/env bash
echo "$*" >> "$GH_STUB_LOG"
if [[ "$1 $2" == "pr list" ]]; then
    printf '[{"number":90,"state":"OPEN","headRefName":"parent","headRefOid":"","mergeCommit":null}]\n'
elif [[ "$1" == api ]]; then
    printf '[[]]\n'
elif [[ "$1 $2" == "pr view" ]]; then
    printf 'OPEN\tparent\tfleet:approved\n'
else
    exit 1
fi
GHSTUB
chmod +x "$TMPROOT/bin/gh"
export PATH="$TMPROOT/bin:$PATH"

slice_for() {
    local number="$1" head="$2" base="${3:-parent}" mergeable="${4:-MERGEABLE}"
    printf '{"prs":[{"repo":"engine","number":%s,"headRefName":"%s","baseRefName":"%s","mergeable":"%s","labels":["fleet:approved"]}]}\n' \
        "$number" "$head" "$base" "$mergeable" > "$FLEET_STATE_DIR/projections/merger.json"
    rm -f "$FLEET_STATE_DIR/triggers/merger"
    : > "$GH_STUB_LOG"
}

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

summarize
