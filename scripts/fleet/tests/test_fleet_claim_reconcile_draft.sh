#!/usr/bin/env bash
# Tests for reconcile R15: a fleet PR that is a GitHub draft without a WIP
# label is owned by no lane (the author is done, the review lane skips
# drafts), so the dry run names it and --apply marks it ready.
#
# Covers:
#   - positive fire: a draft with a review-lane label, and a draft with only
#     author labels (a first hand-off); one `gh pr ready` each, for its own
#     number and repo
#   - no finding: fleet:wip, human:wip, not a draft, an unlabelled draft
#   - a repair that fails every tick files the fleet:state-drift tracker at
#     the tick threshold and not before; one that succeeds files none, even
#     when it first succeeds on the threshold tick
#   - the live draft state decides: an accepted call that changed nothing
#     counts, and one that could not be re-read neither counts nor resets

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
source "$(dirname "$0")/lib_hermetic.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"

if [[ ! -x "$FLEET_CLAIM" ]]; then
    echo "SKIP: fleet-claim not found at $FLEET_CLAIM" >&2
    exit 3
fi

TMPROOT=$(mktemp -d)
cleanup() { [[ -d "${TMPROOT:-}" ]] && rm -rf "$TMPROOT"; return 0; }
trap cleanup EXIT
hermetic_poison_gh_env "$TMPROOT"
export HOME="$TMPROOT/home"
export FLEET_ENGINE_ROOT="$TMPROOT/engine"
export FLEET_CLAIMS_DIR="$TMPROOT/claims"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ORPHANS_DIR="$TMPROOT/orphans"
export FLEET_HEARTBEATS_DIR="$TMPROOT/heartbeats"
export FLEET_AMEND_SNAPSHOTS_DIR="$TMPROOT/amend-snapshots"
export FLEET_TEST_HOST="mac"
export FLEET_RECONCILE_DRIFT_TICKS=3
export GH_STUB_STATE="$TMPROOT/stub-state.json"
export GH_STUB_LOG="$TMPROOT/stub.log"
export GH_STUB_MISSES="$TMPROOT/stub-misses"
REPO=jakildev/IrredenEngine

BIN="$TMPROOT/bin"
mkdir -p "$BIN" "$HOME" "$FLEET_ENGINE_ROOT"
cp "$(dirname "$0")/lib_gh_stub.py" "$BIN/gh"
printf '@python3 "%%~dp0gh" %%*\r\n' > "$BIN/gh.bat"
chmod +x "$BIN/gh"
export PATH="$BIN:$PATH"
: > "$GH_STUB_MISSES"

# reset_arm: seven PRs, each with its own label set and draft flag.
reset_arm() {
    rm -rf "$FLEET_STATE_DIR" "$FLEET_CLAIMS_DIR" "$FLEET_RESERVATIONS_DIR"
    mkdir -p "$FLEET_STATE_DIR" "$FLEET_CLAIMS_DIR" "$FLEET_RESERVATIONS_DIR"
    : > "$GH_STUB_LOG"
    unset GH_STUB_READY GH_STUB_VIEW
    python3 - "$GH_STUB_STATE" "$REPO" <<'PY'
import json, sys
author = ["fleet:author-codex", "fleet:authored-on-macos"]
prs = {
    "901": (True, author + ["fleet:changes-made"]),
    "902": (True, author),
    "903": (True, author + ["fleet:changes-made", "fleet:wip"]),
    "904": (True, author + ["fleet:changes-made", "human:wip"]),
    "905": (False, author + ["fleet:changes-made"]),
    "906": (True, []),
    "907": (True, ["fleet:needs-opus-recheck"]),
}
names = {l for _d, labels in prs.values() for l in labels}
json.dump({
    "repo": sys.argv[2], "issues": {}, "reviews": {},
    "labels": {n: {"description": "", "color": "ededed"} for n in names},
    "pulls": {n: {"title": "t", "body": "", "state": "open", "labels": labels,
                  "created_at": "2026-01-01T00:00:00Z",
                  "updated_at": "2026-01-01T00:00:00Z", "comments": [],
                  "head": "feature-" + n, "sha": n * 13 + "0", "base": "master",
                  "draft": draft, "merged_at": None, "mergeable": True}
              for n, (draft, labels) in prs.items()},
}, open(sys.argv[1], "w"))
PY
}

run_reconcile() { "$FLEET_CLAIM" reconcile "$@" --repo "$REPO" > "$TMPROOT/out" 2>&1; }
r15_targets() {
    python3 -c 'import json,sys; print(" ".join(str(t) for t in sorted(
f["target"] for f in json.load(open(sys.argv[1]))["findings"] if f["rule"] == "R15")))' \
        "$FLEET_STATE_DIR/drift-report.json" | tr -d '\r'
}
drafts() { jq -r '[.pulls | to_entries[] | select(.value.draft) | .key] | sort | join(" ")' "$GH_STUB_STATE" | tr -d '\r'; }
ready_calls() { grep '^pr ready ' "$GH_STUB_LOG" | sort || true; }
r15_counts() {
    jq -r '[to_entries[] | select(.value.rule == "R15") | "\(.value.target)=\(.value.count)"] | sort | join(" ")' \
        "$FLEET_STATE_DIR/drift-persistence.json" | tr -d '\r'
}
trackers() { jq -r '[.issues[] | select(.state == "open" and (.labels | index("fleet:state-drift")))] | length' "$GH_STUB_STATE" | tr -d '\r'; }

echo "== dry run names each ownerless draft and writes nothing =="
reset_arm
run_reconcile
assert_eq "$(r15_targets)" "901 902 907" \
    "R15 names the review-lane, author-only and opus-recheck drafts, and no control"
assert_contains "$(cat "$TMPROOT/out")" "pr#901: draft without fleet:wip" "the dry run prints the PR"
assert_eq "$(ready_calls)" "" "the dry run makes no pr ready call"
assert_eq "$(drafts)" "901 902 903 904 906 907" "the dry run changes no draft"

echo "== --apply marks each one ready once =="
run_reconcile --apply
assert_eq "$(ready_calls)" "pr ready 901 --repo $REPO
pr ready 902 --repo $REPO
pr ready 907 --repo $REPO" "one pr ready call per finding, for its own number and repo"
assert_eq "$(drafts)" "903 904 906" "the WIP and unlabelled drafts are left alone"
assert_contains "$(cat "$TMPROOT/out")" "R15 marked $REPO PR#901 ready" "the repair is reported"
for _tick in 2 3 4; do run_reconcile --apply; done
assert_eq "$(r15_targets)" "" "a repaired PR is not found again"
assert_eq "$(ready_calls | wc -l | tr -d ' ')" "3" "later ticks make no further pr ready call"
assert_eq "$(trackers)" "0" "a repair that succeeds files no tracker"

echo "== a repair that keeps failing is reported at the threshold =="
reset_arm
export GH_STUB_READY=fail
run_reconcile --apply
assert_contains "$(cat "$TMPROOT/out")" "R15 could not mark $REPO PR#901 ready" "the failure is reported"
assert_eq "$(trackers)" "0" "tick 1 files no tracker"
run_reconcile --apply
assert_eq "$(trackers)" "0" "tick 2 files no tracker"
run_reconcile --apply
assert_eq "$(trackers)" "1" "tick 3 files the tracker"
assert_contains "$(jq -r '.issues[].body' "$GH_STUB_STATE")" "| R15 | $REPO | pr #901 | 3 |" \
    "the tracker names the rule and the PR"
unset GH_STUB_READY
run_reconcile --apply
assert_eq "$(drafts)" "903 904 906" "the repair takes once GitHub accepts it"
assert_eq "$(trackers)" "0" "a confirmed repair closes the tracker on its own tick"

echo "== a repair that first succeeds on the threshold tick files nothing =="
reset_arm
export GH_STUB_READY=fail
run_reconcile --apply
run_reconcile --apply
assert_eq "$(r15_counts)" "901=2 902=2 907=2" "two failed ticks are counted"
unset GH_STUB_READY
run_reconcile --apply
assert_eq "$(drafts)" "903 904 906" "the threshold tick repairs every draft"
assert_eq "$(r15_counts)" "" "a confirmed repair clears its count"
assert_eq "$(trackers)" "0" "the threshold tick files no tracker"

echo "== an accepted call that changes nothing is a failed repair =="
reset_arm
export GH_STUB_READY=drop
run_reconcile --apply
assert_contains "$(cat "$TMPROOT/out")" "PR#901 ready (retries next tick): gh reported success but it is still a draft" \
    "the unchanged draft is reported"
assert_absent "$(cat "$TMPROOT/out")" "R15 marked" "no repair is claimed"
run_reconcile --apply
run_reconcile --apply
assert_eq "$(trackers)" "1" "it files the tracker at the threshold"

echo "== a repair nobody could re-read leaves the count alone =="
reset_arm
export GH_STUB_READY=fail
run_reconcile --apply
run_reconcile --apply
export GH_STUB_READY=drop GH_STUB_VIEW=fail
run_reconcile --apply
assert_contains "$(cat "$TMPROOT/out")" "R15 could not re-read $REPO PR#901" "the failed read is reported"
assert_eq "$(r15_counts)" "901=2 902=2 907=2" "the count neither grows nor resets"
assert_eq "$(trackers)" "0" "an unread repair files no tracker"
unset GH_STUB_VIEW
run_reconcile --apply
assert_eq "$(trackers)" "1" "the next confirmed failure reaches the threshold"
unset GH_STUB_READY

assert_eq "$(cat "$GH_STUB_MISSES")" "" "stub modeled every call"
summarize "fleet-claim reconcile R15"
