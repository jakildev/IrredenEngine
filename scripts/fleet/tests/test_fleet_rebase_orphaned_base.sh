#!/usr/bin/env bash
# Positive-fire coverage for tier-0's unlinked merged-parent repair.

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
export EVENT_LOG="$TMPROOT/events.log"
export COMMENT_LOG="$TMPROOT/comments.log"
export PR_BASE_DIR="$TMPROOT/pr-bases"
mkdir -p "$FLEET_STATE_DIR/projections" "$TMPROOT/bin" "$PR_BASE_DIR"
touch "$EVENT_LOG"

export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@test
export GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@test

REMOTE="$TMPROOT/remote.git"
AUTH="$TMPROOT/auth"
git init -q --bare -b master "$REMOTE"
git clone -q "$REMOTE" "$AUTH"
git -C "$AUTH" config commit.gpgsign false
printf 'base\n' > "$AUTH/base.txt"
printf 'common\n' > "$AUTH/conflict.txt"
git -C "$AUTH" add -A
git -C "$AUTH" commit -q -m base
git -C "$AUTH" push -q origin master

git -C "$AUTH" checkout -q -b parent
printf 'parent\n' > "$AUTH/parent.txt"
printf 'parent\n' > "$AUTH/conflict.txt"
git -C "$AUTH" add parent.txt conflict.txt
git -C "$AUTH" commit -q -m parent
FORMER_PARENT_HEAD=$(git -C "$AUTH" rev-parse HEAD)
git -C "$AUTH" push -q origin parent

make_child() {
    local branch="$1" kind="$2"
    git -C "$AUTH" checkout -q -b "$branch" parent
    if [[ "$kind" == conflict ]]; then
        printf 'child\n' > "$AUTH/conflict.txt"
        git -C "$AUTH" add conflict.txt
    else
        # "drift" repeats master's later edit, so the replay drops conflict.txt.
        if [[ "$kind" == drift ]]; then
            printf 'master\n' > "$AUTH/conflict.txt"
            git -C "$AUTH" add conflict.txt
        fi
        printf '%s\n' "$branch" > "$AUTH/$branch.txt"
        git -C "$AUTH" add "$branch.txt"
    fi
    git -C "$AUTH" commit -q -m "$branch"
    git -C "$AUTH" push -q origin "$branch"
}

make_child child-clean clean
make_child child-open clean
make_child child-stack clean
make_child child-both clean
make_child child-conflict conflict
make_child child-offmaster clean
make_child child-unreadable clean
make_child child-dry clean
make_child child-retarget-fail clean
make_child child-retarget-landed clean
make_child child-push-fail clean
make_child child-drift drift

git -C "$AUTH" branch child-empty parent
git -C "$AUTH" push -q origin child-empty

# Forks below the parent, so the only boundary it shares with it is on master.
git -C "$AUTH" checkout -q -b child-noboundary master
printf 'noboundary\n' > "$AUTH/child-noboundary.txt"
git -C "$AUTH" add child-noboundary.txt
git -C "$AUTH" commit -q -m child-noboundary
git -C "$AUTH" push -q origin child-noboundary

git -C "$AUTH" checkout -q master
git -C "$AUTH" checkout -q -B parent master
printf 'parent\n' > "$AUTH/parent.txt"
printf 'parent\n' > "$AUTH/conflict.txt"
git -C "$AUTH" add parent.txt conflict.txt
git -C "$AUTH" commit -q -m parent-rewritten
PARENT_HEAD=$(git -C "$AUTH" rev-parse HEAD)
git -C "$AUTH" push -q --force origin parent
git -C "$AUTH" checkout -q -B child-direct parent
printf 'child-direct\n' > "$AUTH/child-direct.txt"
git -C "$AUTH" add child-direct.txt
git -C "$AUTH" commit -q -m child-direct
git -C "$AUTH" push -q --force origin child-direct
for branch in child-open child-stack child-both; do
    git -C "$AUTH" checkout -q -B "$branch" parent
    printf '%s\n' "$branch" > "$AUTH/$branch.txt"
    git -C "$AUTH" add "$branch.txt"
    git -C "$AUTH" commit -q -m "$branch"
    git -C "$AUTH" push -q --force origin "$branch"
done

git -C "$AUTH" checkout -q master
git -C "$AUTH" merge -q --squash parent
git -C "$AUTH" commit -q -m "squash parent"
PARENT_MERGE=$(git -C "$AUTH" rev-parse HEAD)
printf 'master\n' > "$AUTH/conflict.txt"
git -C "$AUTH" add conflict.txt
git -C "$AUTH" commit -q -m "master conflict"
git -C "$AUTH" push -q origin master

git -C "$AUTH" checkout -q -b parent-merge master
printf 'merge parent\n' > "$AUTH/merge-parent.txt"
git -C "$AUTH" add merge-parent.txt
git -C "$AUTH" commit -q -m "merge parent"
MERGE_PARENT_HEAD=$(git -C "$AUTH" rev-parse HEAD)
git -C "$AUTH" push -q origin parent-merge
git -C "$AUTH" checkout -q -b child-merge parent-merge
printf 'child merge\n' > "$AUTH/child-merge.txt"
git -C "$AUTH" add child-merge.txt
git -C "$AUTH" commit -q -m "child merge"
git -C "$AUTH" push -q origin child-merge
git -C "$AUTH" checkout -q master
git -C "$AUTH" merge -q --no-ff parent-merge -m "merge parent branch"
MERGE_PARENT_MERGE=$(git -C "$AUTH" rev-parse HEAD)
git -C "$AUTH" push -q origin master
git clone -q "$REMOTE" "$FLEET_ENGINE_ROOT"
git -C "$FLEET_ENGINE_ROOT" config commit.gpgsign false

cat > "$REMOTE/hooks/post-receive" <<'HOOK'
#!/usr/bin/env bash
while read -r _old new ref; do
    branch=${ref#refs/heads/}
    echo push >> "$EVENT_LOG"
    base=$(cat "$PR_BASE_DIR/$branch")
    if git merge-tree --write-tree "refs/heads/$base" "$new" >/dev/null 2>&1; then
        echo "runs:$new" >> "$EVENT_LOG"
    else
        echo "no-runs:$new" >> "$EVENT_LOG"
    fi
done
HOOK
chmod +x "$REMOTE/hooks/post-receive"

cat > "$REMOTE/hooks/pre-receive" <<'HOOK'
#!/usr/bin/env bash
while read -r _old _new ref; do
    if [[ "${MODE:-}" == push-fail && "$ref" == refs/heads/child-push-fail ]]; then
        echo push-refused >> "$EVENT_LOG"
        exit 1
    fi
done
HOOK
chmod +x "$REMOTE/hooks/pre-receive"

export PARENT_HEAD PARENT_MERGE FORMER_PARENT_HEAD
cat > "$TMPROOT/bin/gh" <<'GHSTUB'
#!/usr/bin/env python3
import json
import os
import sys

args = sys.argv[1:]
mode = os.environ.get("MODE", "orphan")
log = os.environ["EVENT_LOG"]

if args[:2] == ["pr", "list"]:
    merged = {
        "number": 90, "state": "MERGED",
        "headRefName": os.environ.get("PARENT_BRANCH", "parent"),
        "headRefOid": os.environ["PARENT_HEAD"],
        "mergeCommit": {"oid": os.environ["PARENT_MERGE"]},
    }
    rows = [merged]
    if mode in {"open", "both"}:
        rows.append(dict(merged, number=91, state="OPEN", mergeCommit=None))
    if mode == "offmaster":
        rows[0]["mergeCommit"] = {"oid": os.environ["OFF_MASTER_SHA"]}
    print(json.dumps(rows))
    raise SystemExit(0)

if args[:2] == ["api", "graphql"]:
    print(json.dumps({"data": {"repository": {"pullRequests": {"nodes": [{
        "isCrossRepository": False,
        "timelineItems": {"nodes": [
            {"beforeCommit": {"oid": os.environ["FORMER_PARENT_HEAD"]}}]},
    }]}}}}))
    raise SystemExit(0)

if args[:1] == ["api"]:
    if "--slurp" in args and ("--jq" in args or "--template" in args):
        print("the --slurp option is not supported with --jq or --template", file=sys.stderr)
        raise SystemExit(1)
    if mode == "unreadable":
        raise SystemExit(1)
    child = int(os.environ["CHILD_PR"])
    stacks = [{"open": True, "pull_requests": [{"number": child}]}] \
        if mode == "stack" else []
    print(json.dumps([stacks]))
    raise SystemExit(0)

if args[:2] == ["pr", "view"]:
    fields = args[args.index("--json") + 1]
    if fields == "state,baseRefName,labels":
        print(f"OPEN\t{os.environ.get('PARENT_BRANCH', 'parent')}\tfleet:approved")
    elif fields == "baseRefName":
        live_base = os.environ.get("LIVE_BASE")
        if live_base is None:
            with open(os.path.join(os.environ["PR_BASE_DIR"], os.environ["CHILD_HEAD"]),
                      encoding="utf-8") as handle:
                live_base = handle.read().strip()
        if live_base == "unreadable":
            raise SystemExit(1)
        print(live_base)
    else:
        raise SystemExit(99)
    raise SystemExit(0)

if args[:2] == ["pr", "edit"]:
    if "--base" in args:
        with open(log, "a", encoding="utf-8") as handle:
            handle.write("retarget\n")
        if mode == "retarget-fail":
            if os.environ.get("LIVE_BASE") == "master":
                with open(os.path.join(os.environ["PR_BASE_DIR"], os.environ["CHILD_HEAD"]),
                          "w", encoding="utf-8") as handle:
                    handle.write("master\n")
            raise SystemExit(1)
        with open(os.path.join(os.environ["PR_BASE_DIR"], os.environ["CHILD_HEAD"]),
                  "w", encoding="utf-8") as handle:
            handle.write(args[args.index("--base") + 1] + "\n")
    elif "--add-label" in args or "--remove-label" in args:
        with open(log, "a", encoding="utf-8") as handle:
            handle.write("label\n")
    raise SystemExit(0)

if args[:2] == ["pr", "comment"]:
    with open(log, "a", encoding="utf-8") as handle:
        handle.write("comment\n")
    with open(os.environ["COMMENT_LOG"], "a", encoding="utf-8") as handle:
        handle.write(args[args.index("--body") + 1] + "\n")
    raise SystemExit(0)

raise SystemExit(99)
GHSTUB
chmod +x "$TMPROOT/bin/gh"
export PATH="$TMPROOT/bin:$PATH"

slice_for() {
    local number="$1" head="$2" base="${3:-parent}"
    export CHILD_PR="$number" CHILD_HEAD="$head"
    printf '%s\n' "$base" > "$PR_BASE_DIR/$head"
    printf '{"prs":[{"repo":"engine","number":%s,"headRefName":"%s","baseRefName":"%s","mergeable":"MERGEABLE","labels":["fleet:approved"]}]}\n' \
        "$number" "$head" "$base" > "$FLEET_STATE_DIR/projections/merger.json"
    : > "$EVENT_LOG"
    : > "$COMMENT_LOG"
    rm -f "$FLEET_STATE_DIR/triggers/merger"
}

remote_sha() { git -C "$AUTH" fetch -q origin && git -C "$AUTH" rev-parse "origin/$1"; }

echo "T1: orphan clean repair retargets before push and starts runs"
export MODE=orphan
slice_for 101 child-clean
PATCH_BEFORE=$(git -C "$AUTH" diff parent..child-clean \
    | git patch-id --stable | awk '{print $1}')
T1=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T1" "repaired orphaned base" "clean orphan repaired"
assert_eq "$(sed -n '1p' "$EVENT_LOG")" retarget "retarget is the first remote mutation"
assert_eq "$(sed -n '2p' "$EVENT_LOG")" push "push follows the retarget"
assert_contains "$(cat "$EVENT_LOG")" "runs:$(remote_sha child-clean)" \
    "push starts workflows against master"
assert_absent "$(cat "$EVENT_LOG")" "no-runs:" \
    "replayed head is never pushed against the conflicting old base"
assert_eq "$(git -C "$AUTH" diff --name-only origin/master "$(remote_sha child-clean)")" \
    "child-clean.txt" "repaired head contains only the child change"
PATCH_AFTER=$(git -C "$AUTH" diff origin/master.."$(remote_sha child-clean)" \
    | git patch-id --stable | awk '{print $1}')
assert_eq "$PATCH_AFTER" "$PATCH_BEFORE" "repair preserves the child's patch"
assert_eq "$(cat "$PR_BASE_DIR/child-clean")" master "repaired child targets master"
assert_eq "$(remote_sha parent)" "$PARENT_HEAD" "parent branch remains at the merged head"

echo "T1b: a repaired child still listed on the parent branch is left alone"
export LIVE_BASE=master
slice_for 101 child-clean
T1B=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T1B" "live base is already master" "live master base suppresses the park"
assert_eq "$(cat "$EVENT_LOG")" "" "repaired child gets no label edit, comment, or push"
unset LIVE_BASE

echo "T2: open parent is not reported"
export MODE=open
slice_for 102 child-open
T2=$("$REBASE" --auto 2>&1)
assert_absent "$T2" "orphaned merged base" "open parent suppresses orphan repair"
assert_eq "$(cat "$EVENT_LOG")" "" "open parent causes no remote mutation"

echo "T3: open stack membership is not reported"
export MODE=stack
slice_for 103 child-stack
T3=$("$REBASE" --auto 2>&1)
assert_absent "$T3" "orphaned merged base" "stack membership suppresses orphan repair"
assert_eq "$(cat "$EVENT_LOG")" "" "stacked child causes no remote mutation"

echo "T4: merged plus open parent prefers the open parent"
export MODE=both
slice_for 104 child-both
T4=$("$REBASE" --auto 2>&1)
assert_absent "$T4" "orphaned merged base" "open parent wins"

echo "T5: child conflict parks without push or LLM target"
export MODE=orphan
slice_for 105 child-conflict
T5=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T5" "parked for human repair" "conflicting child parked"
assert_eq "$(cat "$EVENT_LOG")" $'label\ncomment' "park emits one label and one comment"
if [[ -e "$FLEET_STATE_DIR/triggers/merger" ]]; then bad "park emits no merge target"; else ok "park emits no merge target"; fi

echo "T6: parent merge not on master parks"
export MODE=offmaster OFF_MASTER_SHA="$(remote_sha child-offmaster)"
slice_for 106 child-offmaster
T6=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T6" "parked for human repair" "off-master parent parked"
assert_absent "$(cat "$EVENT_LOG")" push "off-master parent does not push"

echo "T7: unreadable stacks defer without mutation or label"
export MODE=unreadable
slice_for 107 child-unreadable
T7=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T7" "orphan classification unreadable" "unreadable stacks defer"
assert_eq "$(cat "$EVENT_LOG")" "" "unreadable stacks do not mutate"
assert_contains "$T7" "unknown_skipped=1" "unreadable stacks count as unknown"

echo "T8: dry-run mutates nothing"
export MODE=orphan
slice_for 108 child-dry
before=$(remote_sha child-dry)
T8=$("$REBASE" --auto --dry-run 2>&1)
assert_contains "$T8" "would rebase, retarget to master, then push" "dry-run reports repair"
assert_eq "$(remote_sha child-dry)" "$before" "dry-run leaves remote head unchanged"
assert_eq "$(cat "$EVENT_LOG")" "" "dry-run emits no remote mutation"

echo "T9: retarget failure parks before the replayed head is pushed"
export MODE=retarget-fail
slice_for 109 child-retarget-fail
T9=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T9" "parked for human repair" "retarget failure parks"
assert_eq "$(cat "$EVENT_LOG")" $'retarget\nlabel\ncomment' \
    "retarget failure records no push before the park"
if [[ -e "$FLEET_STATE_DIR/triggers/merger" ]]; then bad "retarget failure emits no merge target"; else ok "retarget failure emits no merge target"; fi

echo "T10: a retarget that reports failure but landed is not parked"
export MODE=retarget-fail LIVE_BASE=master
slice_for 110 child-retarget-landed
T10=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T10" "live base is already master" "landed retarget suppresses the park"
assert_contains "$(cat "$EVENT_LOG")" $'retarget\npush\nruns:' \
    "landed retarget continues to the workflow-starting push"
unset LIVE_BASE

echo "T11: a child with no boundary off master parks"
export MODE=orphan
slice_for 111 child-noboundary
T11=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T11" "parked for human repair" "no-boundary child parked"
assert_contains "$(cat "$COMMENT_LOG")" "no safe boundary off master" "no-boundary park reason"
assert_eq "$(cat "$EVENT_LOG")" $'label\ncomment' "no-boundary park does not push"

echo "T12: changed-file drift during replay parks"
slice_for 112 child-drift
T12=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$(cat "$COMMENT_LOG")" "changed-file set drifted" "drift park reason"
assert_eq "$(cat "$EVENT_LOG")" $'label\ncomment' "drift park does not push"

echo "T13: an unreadable or moved live base defers the park"
for live in unreadable other; do
    export LIVE_BASE="$live"
    slice_for 111 child-noboundary
    T13=$("$REBASE" --auto --rearm-trigger 2>&1)
    assert_eq "$(cat "$EVENT_LOG")" "" "$live live base causes no remote mutation"
    assert_contains "$T13" "unknown_skipped=1" "$live live base counts as deferred"
done
unset LIVE_BASE

echo "T14: push refusal after retarget parks the master-based old head"
export MODE=push-fail
slice_for 114 child-push-fail
before=$(remote_sha child-push-fail)
T14=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T14" "parked for human repair" "post-retarget push refusal parks"
assert_eq "$(cat "$EVENT_LOG")" $'retarget\npush-refused\nlabel\ncomment' \
    "push refusal records the retarget and park"
assert_eq "$(remote_sha child-push-fail)" "$before" \
    "push refusal leaves the remote head unchanged"
assert_eq "$(cat "$PR_BASE_DIR/child-push-fail")" master \
    "push refusal leaves the PR targeting master"
assert_contains "$(cat "$COMMENT_LOG")" "targets master" \
    "push-refusal comment names the mixed base/head state"

echo "T15: a child on the recorded parent head repairs normally"
export MODE=orphan
slice_for 115 child-direct
T15=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T15" "repaired orphaned base" "direct-parent child repaired"
assert_eq "$(git -C "$AUTH" diff --name-only origin/master "$(remote_sha child-direct)")" \
    "child-direct.txt" "direct-parent repair preserves only the child patch"

echo "T16: an empty rewritten-parent child parks without a replay recipe"
slice_for 116 child-empty
T16=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T16" "parked for human repair" "empty orphan parked"
assert_contains "$(cat "$COMMENT_LOG")" "every child commit is already present" \
    "empty orphan gets the accurate reason"
assert_absent "$(cat "$COMMENT_LOG")" "git rebase --onto" \
    "empty orphan does not prescribe an empty replay"
assert_eq "$(cat "$EVENT_LOG")" $'label\ncomment' "empty orphan does not push"

echo "T17: a child on a parent merged with a merge commit repairs normally"
export PARENT_HEAD="$MERGE_PARENT_HEAD" PARENT_MERGE="$MERGE_PARENT_MERGE"
export PARENT_BRANCH=parent-merge
slice_for 117 child-merge parent-merge
T17=$("$REBASE" --auto --rearm-trigger 2>&1)
assert_contains "$T17" "repaired orphaned base" "merge-parent child repaired"
assert_eq "$(git -C "$AUTH" diff --name-only origin/master "$(remote_sha child-merge)")" \
    "child-merge.txt" "merge-parent repair preserves only the child patch"

summarize
