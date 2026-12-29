#!/usr/bin/env bash
# Tests for fleet-claim's `reconcile` cross-surface reconciliation pass.
#
# reconcile cross-checks the four claim surfaces — issue/PR labels, open-PR
# state, host-local FS claims, and reservations — and reports (report-only,
# default) or repairs (--apply) drift between them.
#
# These tests stub `gh` so the label/PR surfaces are canned JSON instead of
# live GitHub. The host is pinned to `mac` via FLEET_TEST_HOST so claim-label
# construction is deterministic.
#
# Synthetic drift fixture (engine repo):
#   - FS claim on issue 500 (owner opus-worker-1, created 1h ago, no open PR)
#     → R1 stale host-local claim. Also reserved by opus-worker-1.
#   - FS claim on issue 501 (owner opus-worker-2, created now, no open PR) →
#     fresh, must NOT be reaped.
#   - FS claim on issue 502 (owner opus-worker-3) + reservation opus-worker-9
#     → R3 reservation/claim-owner mismatch (drop the reservation, keep claim).
#   - issue 503 carries design-blocked + design-unblocked → R4a contradiction
#     (design-unblocked applied later → remove the older design-blocked).
#   - issue 504 carries queued + in-progress, no claim/PR → R4b stale in-progress.
#   - a PR (head claude/505-orphan, fleet:wip) with no claim → R2 flag only.
#   - a PR (head claude/507-parked, fleet:wip + fleet:design-blocked) with
#     no claim → R2 must NOT flag: a design-blocked PR is intentionally
#     claim-less (worker released its claim to park it for the architect per
#     the design-escalation protocol), not orphaned drift.
#
# Covers:
#   - report-only mutates nothing and writes a well-formed drift-report.json
#   - --apply clears the stale claim (FS lock + label) and the mismatched
#     reservation, but leaves the fresh claim alone
#   - contradictory design labels collapse to the most-recently-applied
#   - a `mac` reconcile only ever removes fleet:claim-mac-* labels
#   - R17 lifts a merge hold whose condition is met, a reading for its own head
#     only, and leaves or flags the rest
#   - R17 retires the label names of holds that nothing carries, and takes no
#     label off an open pull request or an issue

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"

if [[ ! -x "$FLEET_CLAIM" ]]; then
    echo "test setup: fleet-claim not found at $FLEET_CLAIM" >&2
    exit 1
fi

PASS=0
FAIL=0
TMPROOT=""

cleanup() {
    [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"
}
trap cleanup EXIT

ok()   { PASS=$((PASS + 1)); echo "  ok: $1"; }
bad()  { FAIL=$((FAIL + 1)); echo "  FAIL: $1"; }

assert_dir_present() {
    if [[ -d "$1" ]]; then ok "$2"; else bad "$2 (dir missing: $1)"; fi
}
assert_dir_absent() {
    if [[ ! -d "$1" ]]; then ok "$2"; else bad "$2 (dir still present: $1)"; fi
}
assert_file_present() {
    if [[ -f "$1" ]]; then ok "$2"; else bad "$2 (file missing: $1)"; fi
}
assert_file_absent() {
    if [[ ! -f "$1" ]]; then ok "$2"; else bad "$2 (file still present: $1)"; fi
}
assert_removed_contains() {
    if grep -qF "$1" "$REMOVED_FILE" 2>/dev/null; then ok "$2"; else bad "$2 (not in removed log)"; fi
}
assert_removed_absent() {
    if ! grep -qF "$1" "$REMOVED_FILE" 2>/dev/null; then ok "$2"; else bad "$2 (unexpectedly removed)"; fi
}

TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
export FLEET_CLAIMS_DIR="$TMPROOT/claims"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ORPHANS_DIR="$TMPROOT/orphans"
export FLEET_HEARTBEATS_DIR="$TMPROOT/heartbeats"
export FLEET_TEST_HOST="mac"
export FLEET_CLAIM_STALE_SECS=1800
mkdir -p "$FLEET_CLAIMS_DIR" "$FLEET_RESERVATIONS_DIR" "$FLEET_STATE_DIR" "$FLEET_HEARTBEATS_DIR"

REPORT="$FLEET_STATE_DIR/drift-report.json"
REMOVED_FILE="$TMPROOT/removed.log"
: > "$REMOVED_FILE"
export REMOVED_FILE

# --- canned label/PR surfaces ---------------------------------------------
export ISSUES_JSON="$TMPROOT/issues.json"
export PRS_JSON="$TMPROOT/prs.json"
cat > "$ISSUES_JSON" <<'JSON'
[
  {"number":500,"state":"OPEN","labels":[{"name":"fleet:queued"},{"name":"fleet:claim-mac-opus-worker-1"},{"name":"fleet:in-progress"}]},
  {"number":501,"state":"OPEN","labels":[{"name":"fleet:queued"},{"name":"fleet:claim-mac-opus-worker-2"},{"name":"fleet:in-progress"}]},
  {"number":503,"state":"OPEN","labels":[{"name":"fleet:queued"},{"name":"fleet:design-blocked"},{"name":"fleet:design-unblocked"}]},
  {"number":504,"state":"OPEN","labels":[{"name":"fleet:queued"},{"name":"fleet:in-progress"}]}
]
JSON
cat > "$PRS_JSON" <<'JSON'
[
  {"number":600,"headRefName":"claude/505-orphan","labels":[{"name":"fleet:wip"}],"body":"Work in progress."},
  {"number":601,"headRefName":"claude/topic-506","labels":[{"name":"fleet:wip"}],"body":"Implements the thing.\n\nCloses #506\n"},
  {"number":602,"headRefName":"claude/507-parked","labels":[{"name":"fleet:wip"},{"name":"fleet:design-blocked"}],"body":"Parked for the architect."}
]
JSON

# --- gh stub --------------------------------------------------------------
STUB_DIR="$TMPROOT/bin"
mkdir -p "$STUB_DIR"
cat > "$STUB_DIR/gh" <<'GHSTUB'
#!/usr/bin/env bash
# Stub gh for reconcile tests.
case "$1" in
    issue)
        case "$2" in
            list) cat "$ISSUES_JSON"; exit 0 ;;
            edit)
                shift 2
                issue="$1"; shift
                while [[ $# -gt 0 ]]; do
                    case "$1" in
                        --remove-label) printf '%s\t%s\n' "$issue" "$2" >> "$REMOVED_FILE"; shift 2 ;;
                        *) shift ;;
                    esac
                done
                exit 0
                ;;
            *) exit 0 ;;
        esac
        ;;
    pr)
        case "$2" in
            list) cat "$PRS_JSON"; exit 0 ;;
            *) exit 0 ;;
        esac
        ;;
    api)
        # events endpoint; emulate --jq selecting created_at by label name.
        # design-unblocked applied later than design-blocked. The label rides
        # in $FLEET_LABEL_NAME, not argv: `gh api` has no --arg, so
        # label_added_epoch passes it through the environment.
        if printf '%s ' "$@" | grep -q 'events'; then
            case "${FLEET_LABEL_NAME:-}" in
                *design-unblocked) echo "2026-05-29T02:00:00Z" ;;
                *design-blocked)   echo "2026-05-29T01:00:00Z" ;;
            esac
        fi
        exit 0
        ;;
    repo) exit 1 ;;   # game repo "not reachable" (unused; explicit --repo)
    label) exit 0 ;;
    *) exit 0 ;;
esac
GHSTUB
chmod +x "$STUB_DIR/gh"
export PATH="$STUB_DIR:$PATH"

# --- build the synthetic drift fixture ------------------------------------
NOW=$(date +%s)
mk_claim() {
    local slug="$1" owner="$2" created="$3"
    mkdir -p "$FLEET_CLAIMS_DIR/$slug"
    echo "$owner"   > "$FLEET_CLAIMS_DIR/$slug/owner"
    echo "$slug"    > "$FLEET_CLAIMS_DIR/$slug/title"
    echo "$created" > "$FLEET_CLAIMS_DIR/$slug/created"
}
mk_claim 500 opus-worker-1 $((NOW - 3600))   # stale → R1
mk_claim 501 opus-worker-2 "$NOW"            # fresh → survives
mk_claim 502 opus-worker-3 "$NOW"            # fresh, but reservation mismatches
mk_claim 506 opus-worker-4 $((NOW - 3600))   # stale age, BUT its PR closes it via body
mk_claim 508 opus-worker-5 $((NOW - 3600))   # stale age, BUT its owner is live-dispatched on it
mk_claim 509 opus-worker-6 $((NOW - 3600))   # stale age; a live dispatch exists but by ANOTHER agent

# A dispatch record is the dispatcher's own "this pane is on this item now"
# (written before launch, consumed at exit). Claim 508's owner is mid-task
# and has not opened its PR yet; age alone would read that as a wedged claim
# and release it, re-queuing the issue under a working pane.
mkdir -p "$FLEET_STATE_DIR/dispatch"
cat > "$FLEET_STATE_DIR/dispatch/pane-9.json" <<'JSON'
{"role":"worker","pane":"%9","class":"opus","dispatched_at":"2026-09-14T21:57:05Z","dispatched_epoch":1789423025,"wrapper_pid":1,"claim_marker":1,"runtime":"codex","target":"task:engine:508","agent":"opus-worker-5"}
JSON
# The keep is for the claim's own pane only: the dispatcher claims under the
# target pane's basename before launch, so a dispatch by a different agent is
# not this claim's work and the claim ages out as usual.
cat > "$FLEET_STATE_DIR/dispatch/pane-10.json" <<'JSON'
{"role":"worker","pane":"%10","class":"opus","dispatched_at":"2026-09-14T21:57:05Z","dispatched_epoch":1789423025,"wrapper_pid":1,"claim_marker":1,"runtime":"codex","target":"task:engine:509","agent":"opus-worker-7"}
JSON

# Reservations: opus-worker-1 → issue 500 (consistent, dropped by R1 release),
#               opus-worker-9 → issue 502 (owner mismatch vs claim → R3 drop)
"$FLEET_CLAIM" reserve 500 opus-worker-1 >/dev/null
"$FLEET_CLAIM" reserve 502 opus-worker-9 >/dev/null

echo "=== Phase 1: report-only (must mutate nothing) ==="
REPORT_OUT=$("$FLEET_CLAIM" reconcile --repo jakildev/IrredenEngine 2>&1)
echo "$REPORT_OUT" | sed 's/^/    /'

# Nothing mutated.
assert_dir_present "$FLEET_CLAIMS_DIR/500" "report-only keeps stale FS claim #500"
assert_dir_present "$FLEET_CLAIMS_DIR/501" "report-only keeps fresh FS claim #501"
assert_dir_present "$FLEET_CLAIMS_DIR/502" "report-only keeps FS claim #502"
assert_dir_present "$FLEET_CLAIMS_DIR/506" "report-only keeps FS claim #506 (PR closes it via body)"
assert_dir_present "$FLEET_CLAIMS_DIR/508" "report-only keeps FS claim #508 (live dispatch)"
assert_file_present "$FLEET_RESERVATIONS_DIR/opus-worker-1.json" "report-only keeps reservation opus-worker-1"
assert_file_present "$FLEET_RESERVATIONS_DIR/opus-worker-9.json" "report-only keeps reservation opus-worker-9"
if [[ ! -s "$REMOVED_FILE" ]]; then ok "report-only issued no gh remove-label"; else bad "report-only mutated labels: $(cat "$REMOVED_FILE")"; fi
assert_file_present "$REPORT" "report-only wrote drift-report.json"

# Report is well-formed and classifies the expected rules.
python3 - "$REPORT" <<'PY' && ok "drift-report.json well-formed + expected rules" || bad "drift-report.json malformed or missing rules"
import sys, json
r = json.load(open(sys.argv[1]))
assert r["apply"] is False, "apply should be false in report-only"
assert r["host"] == "mac"
rules = {f["rule"] for f in r["findings"]}
for want in ("R1", "R3", "R4a", "R4b", "R2"):
    assert want in rules, f"missing rule {want}: {rules}"
# Fresh claim on issue 501 must NOT be an R1 finding.
r1_targets = {f["target"] for f in r["findings"] if f["rule"] == "R1"}
assert 500 in r1_targets, "R1 should flag #500"
assert 501 not in r1_targets, "R1 must NOT flag fresh #501"
# Issue 506 is stale-aged but its PR closes it via a Closes-body ref (non-
# standard branch claude/topic-506) — robust PR match must suppress R1.
assert 506 not in r1_targets, "R1 must NOT flag #506 (PR closes it via body)"
# Claim 508 is stale-aged with no PR, but its owner is live-dispatched on it: R1
# reports it flag-only (no apply action), names the dispatch, and marks it
# escalate=False so the drift-escalation counter never accrues it.
r1_508 = [f for f in r["findings"] if f["rule"] == "R1" and f["target"] == 508]
assert r1_508 and all(f["apply"] is None for f in r1_508), "R1 #508 must be flag-only"
assert all(f.get("escalate") is False for f in r1_508), "R1 #508 must not escalate"
assert "task:engine:508" in r1_508[0]["gated_by"], r1_508[0]["gated_by"]
assert "opus-worker-5" in r1_508[0]["gated_by"], r1_508[0]["gated_by"]
# Claim 509's live dispatch belongs to another agent: an ordinary R1 release.
r1_509 = [f for f in r["findings"] if f["rule"] == "R1" and f["target"] == 509]
assert r1_509 and r1_509[0]["apply"] and r1_509[0]["apply"]["type"] == "stale_claim", \
    "R1 #509 must release (dispatch agent != claim owner)"
# Every other flag-only finding still accrues (the marker is opt-in).
assert all(f.get("escalate", True) is not False for f in r["findings"] if f["rule"] != "R1"), \
    "only the R1 keep carries escalate=False"
# Flag-only R2 carries no apply action.
r2 = [f for f in r["findings"] if f["rule"] == "R2"]
assert all(f["apply"] is None for f in r2), "R2 must be flag-only"
# R2 flags the genuinely-orphaned WIP PR (issue 600) ...
r2_targets = {f["target"] for f in r2}
assert 600 in r2_targets, "R2 should flag orphaned WIP PR #600"
# ... but NOT the design-blocked PR (issue 602): it is intentionally claim-less
# (parked for the architect), so flagging it as orphaned drift would be a
# false positive.
assert 602 not in r2_targets, "R2 must NOT flag design-blocked PR #602 (#1381)"
PY

echo "=== Phase 2: --apply (gated host-local repairs) ==="
APPLY_OUT=$("$FLEET_CLAIM" reconcile --apply --repo jakildev/IrredenEngine 2>&1)
echo "$APPLY_OUT" | sed 's/^/    /'

# R1: stale claim released (FS lock gone + its reservation dropped).
assert_dir_absent  "$FLEET_CLAIMS_DIR/500" "--apply released stale FS claim #500"
assert_file_absent "$FLEET_RESERVATIONS_DIR/opus-worker-1.json" "--apply dropped #500 reservation"
assert_removed_contains $'500\tfleet:claim-mac-opus-worker-1' "--apply removed #500 host claim label"
assert_removed_contains $'500\tfleet:in-progress' "--apply removed #500 fleet:in-progress"

# Fresh claim survives; issue 506 survives because its PR closes it via body.
assert_dir_present "$FLEET_CLAIMS_DIR/501" "--apply keeps fresh FS claim #501"
assert_dir_present "$FLEET_CLAIMS_DIR/506" "--apply keeps FS claim #506 (PR closes it via body)"
assert_dir_present "$FLEET_CLAIMS_DIR/508" "--apply keeps FS claim #508 (owner live-dispatched on it)"
assert_removed_absent $'508\tfleet:claim-mac-opus-worker-5' "--apply left #508's claim label alone"
assert_dir_absent  "$FLEET_CLAIMS_DIR/509" "--apply released FS claim #509 (live dispatch is another agent's)"

# R3: mismatched reservation dropped, claim kept.
assert_dir_present  "$FLEET_CLAIMS_DIR/502" "--apply keeps claim #502 (authoritative)"
assert_file_absent  "$FLEET_RESERVATIONS_DIR/opus-worker-9.json" "--apply dropped mismatched reservation opus-worker-9"

# R4a: older design-blocked removed, design-unblocked kept.
assert_removed_contains $'503\tfleet:design-blocked' "--apply removed older design-blocked on #503"
assert_removed_absent  $'503\tfleet:design-unblocked' "--apply kept newer design-unblocked on #503"

# R4b: stale in-progress removed.
assert_removed_contains $'504\tfleet:in-progress' "--apply removed stale fleet:in-progress on #504"

# A mac reconcile must only ever touch fleet:claim-mac-* labels.
if ! grep -q 'fleet:claim-linux' "$REMOVED_FILE" 2>/dev/null; then ok "mac reconcile removed no fleet:claim-linux-* labels"; else bad "mac reconcile touched a linux claim label"; fi

# Report reflects apply mode.
python3 - "$REPORT" <<'PY' && ok "apply drift-report.json marks fixes applied" || bad "apply drift-report.json wrong"
import sys, json
r = json.load(open(sys.argv[1]))
assert r["apply"] is True
applied = [f for f in r["findings"] if f.get("apply")]
assert applied and all(f["applied"] is True for f in applied), "fix findings should be applied=true"
PY

echo "=== Phase 3: past the drift-escalation threshold, the kept claim never accrues ==="
# The scout runs `reconcile --apply` every tick; a flag-only finding that
# survives FLEET_RECONCILE_DRIFT_TICKS (default 3) ticks files the deduped
# fleet:state-drift tracker. A task legitimately running past the claim TTL
# before its PR opens must not become "persistent drift" on the third tick.
"$FLEET_CLAIM" reconcile --apply --repo jakildev/IrredenEngine >/dev/null 2>&1
"$FLEET_CLAIM" reconcile --apply --repo jakildev/IrredenEngine >/dev/null 2>&1
assert_dir_present "$FLEET_CLAIMS_DIR/508" "three --apply ticks keep FS claim #508"
python3 - "$FLEET_STATE_DIR/drift-persistence.json" <<'PY' && ok "escalation counter skips the kept claim, still accrues real drift" || bad "escalation counter wrong"
import sys, json
state = json.load(open(sys.argv[1]))
assert not [k for k in state if k.endswith(":508")], "R1 #508 must never accrue: %s" % list(state)
r2 = state.get("R2:jakildev/IrredenEngine:pr:600")
assert r2 and r2["count"] >= 3, "the flag-only R2 finding must still accrue across ticks: %s" % r2
PY

echo "=== Phase 4: a detached-HEAD pane with a fresh heartbeat keeps its claim ==="
# opus-worker-8 resumed its reserved task 520 under a new dispatch (D2 vs the
# claim's D1) and is doing evidence work on a detached HEAD with no PR open
# yet. No live dispatch record names the item. The heartbeat, tied to the
# claim by the reservation, is what keeps it; the HEAD is no input at all.
# Issue 521 is the control: identical but for a heartbeat past the TTL.
WT="$TMPROOT/worktrees/opus-worker-8"
git init -q "$WT"
git -C "$WT" -c user.email=t@t -c user.name=t commit -q --allow-empty -m base
git -C "$WT" checkout -q --detach
if [[ "$(git -C "$WT" rev-parse --abbrev-ref HEAD)" == HEAD ]]; then ok "fixture pane is on a detached HEAD"; else bad "fixture pane is not detached"; fi
mkdir -p "$FLEET_STATE_DIR/dispatch-current"
for spec in "520 opus-worker-8 60" "521 opus-worker-10 9000"; do
    read -r _n _owner _beat_age <<< "$spec"
    mk_claim "$_n" "$_owner" $((NOW - 3600))
    echo D1 > "$FLEET_CLAIMS_DIR/$_n/dispatch_id"
    echo D2 > "$FLEET_STATE_DIR/dispatch-current/$_owner"
    "$FLEET_CLAIM" reserve "$_n" "$_owner" >/dev/null
    touch "$FLEET_HEARTBEATS_DIR/$_owner"
    python3 -c 'import os, sys; t = int(sys.argv[2]); os.utime(sys.argv[1], (t, t))' \
        "$FLEET_HEARTBEATS_DIR/$_owner" "$((NOW - _beat_age))"
done
"$FLEET_CLAIM" reconcile --repo jakildev/IrredenEngine >/dev/null 2>&1
python3 - "$REPORT" <<'PY' && ok "R1 keeps the live detached pane flag-only and releases the stale control" || bad "R1 detached-pane findings wrong"
import sys, json
r = json.load(open(sys.argv[1]))
r1 = {f["target"]: f for f in r["findings"] if f["rule"] == "R1"}
keep = r1.get(520)
assert keep and keep["apply"] is None, "R1 #520 must be flag-only: %s" % keep
assert keep.get("escalate") is False, keep
assert "heartbeat" in keep["gated_by"] and "opus-worker-8" in keep["gated_by"], keep["gated_by"]
ctl = r1.get(521)
assert ctl and ctl["apply"] and ctl["apply"]["type"] == "stale_claim", \
    "control #521 (stale heartbeat) must carry the R1 stale_claim apply: %s" % ctl
PY
"$FLEET_CLAIM" reconcile --apply --repo jakildev/IrredenEngine >/dev/null 2>&1
assert_dir_present "$FLEET_CLAIMS_DIR/520" "--apply keeps the detached pane's live claim #520"
assert_dir_absent  "$FLEET_CLAIMS_DIR/521" "--apply releases control #521 (stale heartbeat)"

echo "=== Phase 5: R11 flags a task whose same-repo Blocked-by ref 404s ==="
# The scout records `blocked_by_unresolvable` on a task whose ref the repo
# answers with a 404; R11 reports it, flag-only, from state.json. A snapshot
# past ~10 minutes is skipped (its field may already be fixed), and a task
# without the field draws nothing.
write_state() {
    python3 - "$FLEET_STATE_DIR/state.json" "$1" <<'PY'
import json, sys, datetime
age = int(sys.argv[2])
gen = datetime.datetime.now(datetime.timezone.utc) - datetime.timedelta(seconds=age)
json.dump({"generated_at": gen.strftime("%Y-%m-%dT%H:%M:%SZ"), "repos": {
    "engine": {"tasks": {"open": [
        {"id": "#621", "issue": "#621", "blocked_by": "#4753",
         "blocked_by_unresolvable": "#4753"},
        {"id": "#622", "issue": "#622", "blocked_by": "#4754"}],
        "in_progress": [
        {"id": "#623", "issue": "#623", "blocked_by": "#4755, #4756",
         "blocked_by_unresolvable": "#4755"}]}},
    "game": {"tasks": {"open": [
        {"id": "#9621", "issue": "#9621", "blocked_by_unresolvable": "#1"}],
        "in_progress": []}}}}, open(sys.argv[1], "w"))
PY
}
write_state 30
"$FLEET_CLAIM" reconcile --repo jakildev/IrredenEngine >/dev/null 2>&1
python3 - "$REPORT" <<'PY' && ok "R11 flags the open and in-progress 404 tasks, names the ref, skips the plain task and the unselected repo" || bad "R11 findings wrong"
import sys, json
r11 = {f["target"]: f for f in json.load(open(sys.argv[1]))["findings"] if f["rule"] == "R11"}
assert set(r11) == {621, 623}, sorted(r11)
f = r11[621]
assert f["repo"] == "jakildev/IrredenEngine" and f["target_kind"] == "issue", f
assert "#4753" in f["action"] and "#4753" in f["gated_by"], f
assert f["apply"] is None and f["escalate"] is True, f
assert "#4755" in r11[623]["action"], r11[623]
PY
write_state 3600
"$FLEET_CLAIM" reconcile --repo jakildev/IrredenEngine >/dev/null 2>&1
python3 - "$REPORT" <<'PY' && ok "R11 skips a state.json snapshot older than 10 minutes" || bad "R11 read a stale snapshot"
import sys, json
assert not [f for f in json.load(open(sys.argv[1]))["findings"] if f["rule"] == "R11"]
PY
rm -f "$FLEET_STATE_DIR/state.json"
"$FLEET_CLAIM" reconcile --repo jakildev/IrredenEngine >/dev/null 2>&1
python3 - "$REPORT" <<'PY' && ok "R11 is silent when state.json is absent" || bad "R11 fired without state.json"
import sys, json
assert not [f for f in json.load(open(sys.argv[1]))["findings"] if f["rule"] == "R11"]
PY

echo "=== Phase 6: R17 lifts a merge hold whose condition is met, and nothing else ==="
# One PR per case, over a stateful gh (lib_merge_hold_gh.py) that logs every
# mutation. Items 720-725 are what the holds wait for.
HOLD_DIR="$TMPROOT/merge-hold"
mkdir -p "$HOLD_DIR/bin"
cat > "$HOLD_DIR/bin/gh" <<'GHSTUB'
#!/usr/bin/env python3
import os, runpy, sys
args = sys.argv[1:]
if args[1:2] == ["list"]:
    print(open(os.environ["PRS_JSON"]).read() if args[0] == "pr" else "[]")
elif args[:1] == ["api"] or args[:2] == ["pr", "comment"]:
    runpy.run_path(os.environ["HOLD_GH"], run_name="__main__")
GHSTUB
chmod +x "$HOLD_DIR/bin/gh"
printf '@echo off\npython3 "%%~dp0gh" %%*\n' > "$HOLD_DIR/bin/gh.bat"
TESTS_DIR=$(cd "$(dirname "$0")" && pwd)
export HOLD_GH="$TESTS_DIR/lib_merge_hold_gh.py"
export HOLD_GH_STATE="$HOLD_DIR/hold-state.json" HOLD_GH_LOG="$HOLD_DIR/hold-gh.log"

# hold_fixture: write the state and the PR list. The records are written out
# here, as a comment on GitHub holds them.
hold_fixture() {
    : > "$HOLD_GH_LOG"
    python3 - "$TESTS_DIR" "$PRS_JSON" <<'PY'
import json, sys
sys.path.insert(0, sys.argv[1])
import lib_merge_hold_gh as gh
R, LABEL, HEAD = "jakildev/IrredenEngine", "fleet:merge-hold", "a" * 40
state = gh.new_state(**{
    f"{R}#720": gh.item(),                                              # open PR
    f"{R}#721": gh.item(state="closed", merged_at=gh.STAMP),            # merged PR
    f"{R}#722": gh.item(state="closed"),                                # closed unmerged
    f"{R}#723": gh.item(pull=False),                                    # open issue
    f"{R}#724": gh.item(pull=False, state="closed"),                    # closed issue
    f"{R}#725": gh.item(pull=False, state="closed", moved="o/other"),   # transferred
    "o/other#721": gh.item(),
    "o/other#726": gh.item(state="closed", merged_at=gh.STAMP)})
state["fail"] = ["issues/727"]

def pr(number, record=None, login=gh.FLEET, bind=0):
    key = f"{R}#{number}"
    state["items"][key] = gh.item(labels=["fleet:approved"], head=HEAD)
    label = LABEL
    if record:
        record = {"v": 1, "reason": "it goes second", **record}
        found = gh.comment(state, key, "<!-- fleet-merge-hold %s -->\nheld" % json.dumps(record),
                           login)
        label = f"{LABEL}-{found + bind}"
    gh.label_on(state, key, label)
    return key, label

def waits(kind, number, repo=R):
    return {"kind": kind, "repo": repo, "number": number}

pr(700, waits("merge", 720))                       # waits
pr(701, waits("merge", 721))                       # met
pr(702, waits("merge", 722))                       # can never merge
pr(703, waits("merge", 724))                       # wrong type
pr(704, waits("close", 723))                       # waits
pr(705, waits("close", 724))                       # met
pr(706, waits("close", 721))                       # wrong type
pr(707, waits("merge", 726, "o/other"))            # met, in another repository
pr(708, waits("merge", 721, "o/other"))            # open there, merged here
pr(709, waits("close", 725))                       # transferred: unreadable
pr(710, waits("merge", 727))                       # unreadable
pr(711, {"kind": "owner", "what": "a label"})      # the owner's
key, _ = pr(736, {"kind": "owner", "what": "apply human:baseline-raise"})  # the owner's label is on
gh.label_on(state, key, "human:baseline-raise")
pr(737, {"kind": "owner", "what": "apply human:baseline-raise"})  # the owner's label is not on
pr(712)                                            # bare
pr(713, waits("merge", 721), login="stranger")     # an outside account's record
pr(714, waits("merge", 721), bind=-1)              # a number that is no record
for number, head, login in ((715, HEAD, gh.FLEET), (716, "b" * 40, gh.FLEET),
                            (717, HEAD, "stranger")):
    key, label = pr(number, {"kind": "reading", "what": "a frame time"})
    evidence = gh.comment(state, key, "Frame time: 4 ms.")
    receipt = {"v": 1, "hold": int(label.rsplit("-", 1)[1]), "head": head, "evidence": evidence}
    gh.comment(state, key, "<!-- fleet-merge-hold-reading %s -->" % json.dumps(receipt), login)
gh.put_back(state, *pr(718, waits("merge", 721)))  # met, taken off and put back
key, label = pr(719, waits("close", 723))          # two holds, one of them met
second = gh.comment(state, key, "<!-- fleet-merge-hold %s -->" % json.dumps(
    {"v": 1, "reason": "both", **waits("merge", 721)}))
gh.label_on(state, key, f"{LABEL}-{second}")
gh.put_back(state, *pr(730, waits("close", 723)))  # waits, taken off and put back
gh.put_back(state, *pr(731, {"kind": "owner", "what": "a label"}))
key, label = pr(732, {"kind": "reading", "what": "a frame time"})  # released, label put back
evidence = gh.comment(state, key, "Frame time: 4 ms.")
gh.comment(state, key, "<!-- fleet-merge-hold-reading %s -->" % json.dumps(
    {"v": 1, "hold": int(label.rsplit("-", 1)[1]), "head": HEAD, "evidence": evidence}))
gh.label_off(state, key, label)
gh.label_on(state, key, f"{label}.{HEAD[:12]}")
for number, field, value in ((733, "v", True), (734, "v", 1.0), (735, "number", 721.0)):
    pr(number, {**waits("merge", 721), field: value})  # met, but its record is not one
gh.save(state)
json.dump([{"number": int(k.split("#")[1]), "headRefName": "topic", "body": "", "title": "t",
            "labels": [{"name": n} for n in v["labels"]]}
           for k, v in state["items"].items() if v["labels"]], open(sys.argv[2], "w"))
PY
}
hold_reconcile() {
    PATH="$HOLD_DIR/bin:$PATH" "$FLEET_CLAIM" reconcile "$@" --repo jakildev/IrredenEngine 2>&1
}
# r17: "<PR>:lift|flag" per R17 finding, in order.
r17() {
    python3 - "$REPORT" <<'PY' | tr -d '\r'
import json, sys
found = [f for f in json.load(open(sys.argv[1]))["findings"] if f["rule"] == "R17"]
names = {"lift_merge_hold": "lift", None: "flag"}
print(" ".join("%s:%s" % (f["target"], names[(f["apply"] or {}).get("type")])
               for f in sorted(found, key=lambda f: f["target"])))
PY
}
# hold_writes: every mutation in order.
hold_writes() {
    sed -n 's/^WRITE //p' "$HOLD_GH_LOG" | tr '\n' ' '
}
assert_same() {
    if [[ "$1" == "$2" ]]; then ok "$3"; else bad "$3 (got: $1; want: $2)"; fi
}
want_first="701:lift 702:flag 703:flag 705:lift 706:flag 707:lift 712:flag 713:flag 714:flag 715:lift 718:lift 719:lift 733:flag 734:flag 735:flag 736:lift"
comment_call() { printf 'pr comment %s --repo jakildev/IrredenEngine --body-file - ' "$1"; }
# hold_label <PR> <n>: the n-th record of a fixture PR, as its label.
hold_label() {
    python3 - "$1" "$2" <<'PY' | tr -d '\r'
import json, os, sys
rows = json.load(open(os.environ["HOLD_GH_STATE"]))["items"][
    "jakildev/IrredenEngine#" + sys.argv[1]]["comments"]
found = [r["id"] for r in rows if r["body"].startswith("<!-- fleet-merge-hold {")]
print("fleet%%3Amerge-hold-%d" % found[int(sys.argv[2]) - 1])
PY
}
lift_calls() {
    printf 'api -X DELETE repos/jakildev/IrredenEngine/issues/%s/labels/%s ' \
        "$1" "$(hold_label "$1" "${2:-1}")"
    comment_call "$1"
}
# bind_call <PR>: the label that lets only the head of the PR's reading merge.
bind_call() {
    printf 'api -X POST repos/jakildev/IrredenEngine/issues/%s/labels -f labels[]=%s.%s ' \
        "$1" "$(hold_label "$1" 1 | sed 's/%3A/:/')" aaaaaaaaaaaa
}

hold_fixture
HOLD_OUT=$(hold_reconcile)
assert_same "$(r17)" "$want_first" "R17 report: met holds to lift, the owner's label among them, dead or unexplained ones flagged, waiting ones silent"
assert_same "$(hold_writes)" "" "R17 report-only writes nothing"
for n in 709 710; do
    if grep -q "R17 left the merge hold on jakildev/IrredenEngine PR#$n" <<<"$HOLD_OUT"; then
        ok "R17 says why it could not read PR $n's condition"
    else
        bad "R17 says why it could not read PR $n's condition"
    fi
done

hold_reconcile --apply >/dev/null
assert_same "$(hold_writes)" "$(lift_calls 701; lift_calls 705; lift_calls 707; lift_calls 736; bind_call 715; lift_calls 715; lift_calls 718; lift_calls 719 2)" \
    "R17 --apply lifts exactly the met holds, of two on one PR only the met one, a reading for its head, and an owner step once the owner's label is on"

# The six are released, and a dependency that merges or closes later is met on
# the next pass. The PR list is read again from the changed labels.
python3 - "$PRS_JSON" <<'PY'
import json, os, sys
path = os.environ["HOLD_GH_STATE"]
state = json.load(open(path))
R = "jakildev/IrredenEngine"
state["items"][R + "#720"].update(state="closed", merged_at="2026-10-21T10:00:00Z")
state["items"][R + "#723"]["state"] = "closed"
json.dump(state, open(path, "w"))
rows = json.load(open(sys.argv[1]))
for row in rows:
    row["labels"] = [{"name": n} for n in
                     state["items"]["%s#%s" % (R, row["number"])]["labels"]]
json.dump(rows, open(sys.argv[1], "w"))
PY
: > "$HOLD_GH_LOG"
hold_reconcile --apply >/dev/null
assert_same "$(hold_writes)" "$(lift_calls 700; lift_calls 704; lift_calls 719; lift_calls 730)" \
    "R17 lifts a hold on the pass after its pull request merges or its issue closes"
: > "$HOLD_GH_LOG"
hold_reconcile --apply >/dev/null
assert_same "$(hold_writes)" "" "a repeat R17 pass over released holds writes nothing"
# The PR whose reading was read gets a new head, with no reading of its own.
python3 - <<'PY'
import json, os
path = os.environ["HOLD_GH_STATE"]
state = json.load(open(path))
state["items"]["jakildev/IrredenEngine#715"]["head"] = "b" * 40
json.dump(state, open(path, "w"))
PY
hold_reconcile --apply >/dev/null
assert_same "$(hold_writes)" "" "R17 leaves a released reading's hold on the next head until that head is read"
python3 - "$FLEET_STATE_DIR/drift-persistence.json" <<'PY' && ok "a hold nothing can lift accrues to the drift tracker; a waiting one does not" || bad "R17 drift accrual wrong"
import json, sys
keys = {int(k.rsplit(":", 1)[1]) for k in json.load(open(sys.argv[1])) if k.startswith("R17:")}
assert {702, 703, 706, 712, 713, 714, 733, 734, 735} <= keys, keys
assert not keys & {708, 709, 710, 711, 716, 717, 718, 730, 731, 732, 736, 737}, keys
PY

# A hold that is off by the time of the write, with another in its place.
hold_fixture
python3 - <<'PY'
import json, os
path = os.environ["HOLD_GH_STATE"]
json.dump({"apply": {"type": "lift_merge_hold", "repo": "jakildev/IrredenEngine", "pr": 701,
                     "label": "fleet:merge-hold-1"}}, open(path + ".finding", "w"))
PY
LIFT_OUT=$(PATH="$HOLD_DIR/bin:$PATH" python3 "$SCRIPT_DIR/fleet_merge_hold.py" apply < "$HOLD_GH_STATE.finding" 2>&1) || true
if grep -q "does not carry fleet:merge-hold-1 any more" <<<"$LIFT_OUT"; then ok "R17 leaves a hold its finding does not name"; else bad "R17 leaves a hold its finding does not name ($LIFT_OUT)"; fi
assert_same "$(hold_writes)" "" "a finding for an earlier hold writes nothing"

echo "=== Phase 7: R17 retires the names of holds that nothing carries ==="
# Deleting a name takes it off every item, so each case also asks the lane's own
# predicate whether an approved open pull request is still held.
unset FLEET_DISPATCH_ID
export HOLD_GH="$TESTS_DIR/lib_merge_hold_catalog_gh.py" FLEET_MERGE_HOLD_NOW
echo "[]" > "$PRS_JSON"
: > "$HOLD_GH_LOG"
rm -f "$FLEET_STATE_DIR/merge-hold-names.json"
python3 - "$TESTS_DIR" <<'PY'
import sys
sys.path.insert(0, sys.argv[1])
import lib_merge_hold_catalog_gh as catalog
import lib_merge_hold_gh as gh
R, HOLD = "jakildev/IrredenEngine", "fleet:merge-hold"
bound = f"{HOLD}-11.{'a' * 12}"
state = gh.new_state(**{
    f"{R}#801": gh.item(state="closed", merged_at=gh.STAMP, labels=["fleet:approved", bound]),
    f"{R}#802": gh.item(state="closed", labels=["topic", f"{HOLD}-12", f"{HOLD}-14"]),
    f"{R}#803": gh.item(labels=["fleet:approved", f"{HOLD}-14"])})
for name in ("topic", HOLD, f"{HOLD}-mine", f"{HOLD}-15.abc", f"{HOLD}-13"):
    catalog.add(state, name)                # -13: a released hold's name
state["empty_reads"] = [12]                 # -14 at the pass that archives
gh.save(state)
PY
assert_contains_once() {
    if [[ "$1" == *"$2"* && "${1#*"$2"}" != *"$2"* ]]; then ok "$3"; else bad "$3 (got: $1)"; fi
}
# names <now> [--apply]: one pass at that time.
names() {
    FLEET_MERGE_HOLD_NOW="$1"; shift
    hold_reconcile "$@"
}
# hold_names: the hold names left in the label list, then each item's.
hold_names() {
    python3 - <<'PY' | tr -d '\r'
import json, os
state = json.load(open(os.environ["HOLD_GH_STATE"]))
short = lambda names: ",".join(sorted(n.removeprefix("fleet:merge-hold") or "bare" for n in names
                                      if n.startswith("fleet:merge-hold"))) or "none"
print(short(state["catalog"]), *(short(row["labels"]) for row in state["items"].values()))
PY
}
NAMES_OUT=$(names 1000)
assert_same "$(hold_writes)" "" "R17 report-only writes nothing to the label list"
assert_file_absent "$FLEET_STATE_DIR/merge-hold-names.json" "R17 report-only keeps no evidence"
if grep -q "R17 would archive fleet:merge-hold-13" <<<"$NAMES_OUT"; then
    ok "R17 report-only names the label it would archive"
else
    bad "R17 report-only names the label it would archive ($NAMES_OUT)"
fi
FLEET_DISPATCH_ID=pane names 1000 --apply >/dev/null
assert_same "$(hold_writes)" "" "R17 retires nothing from a dispatched session"
names 1000 --apply >/dev/null
assert_same "$(hold_names)" "-11.aaaaaaaaaaaa,-12,-13,-14,-15.abc,-mine,bare none none -14" \
    "R17 takes the holds off merged and closed pull requests, and off no open one"
names 1010 --apply >/dev/null
assert_contains_once "$(hold_writes)" "labels/fleet%3Amerge-hold-14 -F archived=true" \
    "one empty answer over an open pull request archives its name"
names 1020 --apply >/dev/null
assert_same "$(hold_writes | grep -c "archived=false")" "0" \
    "R17 leaves that archive standing on the next pass"
names 1309 --apply >/dev/null
if grep -q "WRITE api graphql" "$HOLD_GH_LOG"; then
    bad "R17 deletes no name before its two readings"
else
    ok "R17 deletes no name before its two readings"
fi
names 1500 --apply >/dev/null
assert_same "$(hold_names)" "-14,-15.abc,-mine,bare none none -14" \
    "R17 deletes the plain, the head-bound and the orphaned name, and no other"
: > "$HOLD_GH_LOG"
names 1900 --apply >/dev/null
names 2300 --apply >/dev/null
assert_same "$(hold_writes)" "" "R17 writes nothing more once the unused names are gone"

# The races and the damaged reads, each over one small state in one process.
CASES_OUT=$(python3 - "$TESTS_DIR" "$SCRIPT_DIR" "$HOLD_DIR" <<'PY' | tr -d '\r'
import json, os, sys
from pathlib import Path
from unittest import mock
sys.path[:0] = sys.argv[1:3]
import fleet_github
import fleet_merge_class
import fleet_merge_hold
import lib_merge_hold_catalog_gh as catalog
import lib_merge_hold_gh as gh
try:
    import fleet_merge_hold_retire as subject
except ImportError:
    subject = None
R, NAME = "jakildev/IrredenEngine", "fleet:merge-hold-101"
OPEN, CLOSED, ISSUE = f"{R}#1", f"{R}#2", f"{R}#3"
EVIDENCE = Path(sys.argv[3], "names.json")
CASES = []

def case(text):
    def keep(run):
        CASES.append((text, run))
    return keep

def start(empty_reads=(), carried=(), **more):
    """An open approved pull request, a closed one and an issue; NAME is in the
    label list and on those `carried` names."""
    EVIDENCE.unlink(missing_ok=True)
    state = gh.new_state(**{OPEN: gh.item(labels=["fleet:approved"]),
                            CLOSED: gh.item(state="closed"),
                            ISSUE: gh.item(pull=False, state="closed")})
    state.update(empty_reads=list(empty_reads), **more)
    catalog.add(state, NAME)
    for key in carried:
        gh.label_on(state, key, NAME)
    gh.save(state)
    Path(os.environ["HOLD_GH_LOG"]).write_text("")

def change(edit):
    state = gh.load()
    edit(state)
    gh.save(state)

def put_on(state, key=OPEN):
    gh.label_on(state, key, NAME)

def one_pass(now, before=None, path=EVIDENCE):
    """One pass. `before(argv)` runs ahead of each call and may change the state."""
    def run(args, *rest, **kwargs):
        if before:
            before(list(args))
        return catalog.run(args, *rest, **kwargs)
    with mock.patch.object(fleet_github, "run", run):
        return list(subject.retire(R, path, now if callable(now) else lambda: now, True))

def passes(*times, **kwargs):
    return [line for now in times for line in one_pass(now, **kwargs)]

def ahead(edit, *words):
    """A `before` that makes `edit` once, right ahead of the call with `words`."""
    left = [edit]
    def before(argv):
        if left and all(word in argv for word in words):
            change(left.pop())
    return before

def left(name=NAME):
    return name in gh.load()["catalog"]

def archived():
    return bool(gh.load()["catalog"][NAME]["archived_at"])

def held():
    """The lane's answer for the open pull request, from its labels."""
    reason = fleet_merge_class.label_block_reason(gh.load()["items"][OPEN]["labels"])
    return reason == f"blocked by label {NAME}"

def unarchives():
    return [call for call in gh.writes() if "archived=false" in call]

def deletes():
    return [call for call in gh.writes() if "deleteLabel" in call]

ALL = (0, 10, 400, 410, 800, 810, 1200)

@case("a name nothing carries is archived, read twice five minutes apart, then deleted")
def _():
    start()
    passes(0, 10, 309)
    assert archived() and not deletes()
    passes(310)
    assert not left() and len(deletes()) == 1

def slow(start, seconds, *words):
    """A clock at `start`, and a `before` that moves it on by `seconds` at each call
    with `words` in it: how long GitHub takes over that call."""
    at = [start]
    def before(argv):
        if all(word in " ".join(argv) for word in words):
            at[0] += seconds
    return lambda: at[0], before

for text, words in (("issue list", ("state=all",)), ("discussion list", ("discussions(",))):
    @case(f"a first reading with a slow {text} counts from its end")
    def _(words=words):
        start()
        one_pass(0)
        one_pass(*slow(10, 290, *words))          # ends at 300
        passes(310, 599)
        assert left() and not deletes()
        one_pass(600)
        assert not left()

@case("a slow second reading counts from its start")
def _():
    start()
    passes(0, 10)
    one_pass(*slow(300, 100, "state=all"))        # ends at 400
    assert left() and not deletes()
    one_pass(401)
    assert not left()

@case("a name read late in a slow pass counts from its own reading")
def _():
    start()
    change(lambda state: catalog.add(state, "fleet:merge-hold-100"))   # read before NAME
    one_pass(0)
    one_pass(*slow(10, 150, "state=all"))         # -100 ends at 160, NAME at 310
    one_pass(470)
    assert left() and not left("fleet:merge-hold-100")
    one_pass(610)
    assert not left()

@case("a discussion keeps the name, before the archive and after it")
def _():
    start(discussions={"4": ["topic", NAME]})
    passes(*ALL)
    assert left() and not gh.writes()
    start()
    one_pass(0)
    change(lambda state: state.update(discussions={"4": [NAME]}))
    passes(10, 400, 800, 1200)
    assert gh.load()["discussions"]["4"] == [NAME] and not unarchives() and not deletes()

@case("a discussion that gets the name between the readings keeps it")
def _():
    start()
    passes(0, 10)
    change(lambda state: state.update(discussions={"4": [NAME]}))
    passes(400, 800, 1200)
    assert gh.load()["discussions"]["4"] == [NAME] and not unarchives() and not deletes()

@case("a discussion on a later page keeps the name, and pages without it do not")
def _():
    pages = {str(n): [] for n in range(1000, 1200)}
    start(discussions={**pages, "4": [NAME]})
    passes(*ALL)
    assert left() and not gh.writes()
    start(discussions={**pages, "4": ["topic"]})
    passes(0, 10, 310)
    assert not left()

@case("discussions that cannot be read archive nothing and start the readings again")
def _():
    start(fail=["discussions("])
    lines = passes(*ALL)
    assert left() and not gh.writes() and "HTTP 502" in lines[0]
    start()
    passes(0, 10)
    change(lambda state: state.update(fail=["discussions("]))
    one_pass(20)
    change(lambda state: state.update(fail=[]))
    passes(400, 699)
    assert left() and not deletes()
    one_pass(700)
    assert not left()

@case("a list of discussions that is damaged or cut short is no empty reading")
def _():
    import subprocess
    row = {"number": 4, "labels": {"totalCount": 1, "nodes": []}}
    page = lambda nodes, more=False, cursor=None: json.dumps({"data": {"repository": {
        "discussions": {"pageInfo": {"hasNextPage": more, "endCursor": cursor},
                        "nodes": nodes}}}})
    for body in ("<html>", "null", "[]", '{"data": {"repository": null}}', page(None),
                 page([None]), page([row]), page([], None), page([], True), page([], True, "x")):
        start()
        passes(0, 10)
        def run(args, *rest, **kwargs):
            if any("discussions(" in word for word in args):
                return subprocess.CompletedProcess(args, 0, body, "")
            return catalog.run(args, *rest, **kwargs)
        with mock.patch.object(fleet_github, "run", run):
            list(subject.retire(R, EVIDENCE, lambda: 400, True))
        assert not deletes(), body
        one_pass(500)
        assert left(), body

for number in (1, 2, 3):
    @case(f"one empty answer over a held pull request, at reading {number}, deletes nothing")
    def _(number=number):
        # Reading 1 comes before the archive, 2 and 3 after it. For those two the
        # label goes on right after the archive, as one put on just before it shows.
        start([number], carried=[OPEN] if number == 1 else [])
        for turn, now in enumerate(range(0, 2400, 400), 1):
            if turn == 2 and number > 1:
                change(put_on)
            one_pass(now)
            assert left() and (held() or number > 1 and turn == 1)
        assert not deletes() and not unarchives()

@case("a label put on right before the archive stays on and holds, archived")
def _():
    start()
    one_pass(0, ahead(put_on, "archived=true"))
    assert archived() and held()
    lines = passes(10, 400, 800)
    assert held() and archived() and len(gh.writes()) == 1
    assert "still on #1, where it counts as before" in lines[0]

@case("an archived name is refused to a new pull request, and set says so")
def _():
    start()
    one_pass(0)
    with mock.patch.object(fleet_github, "run", catalog.run):
        try:
            fleet_merge_hold._add_label(R, 1, NAME)
        except fleet_merge_hold.Refused as exc:
            assert "HTTP 422" in str(exc)
        else:
            raise AssertionError("the archived label went on")
    assert not held()

@case("an open pull request keeps a name that a closed one loses")
def _():
    start(carried=[OPEN, CLOSED])
    passes(*ALL)
    assert held() and gh.load()["items"][CLOSED]["labels"] == [] and not deletes()

@case("an issue keeps the name, closed or not")
def _():
    start(carried=[ISSUE])
    passes(*ALL)
    assert left() and not gh.writes()
    assert "pulls/3" not in Path(os.environ["HOLD_GH_LOG"]).read_text()

@case("a pull request opened again before the removal keeps its label")
def _():
    start(carried=[CLOSED])
    one_pass(0, ahead(lambda state: state["items"][CLOSED].update(state="open"),
                      f"repos/{R}/pulls/2"))
    assert gh.load()["items"][CLOSED]["labels"] == [NAME] and not gh.writes()

@case("a closed pull request that cannot be read keeps its label")
def _():
    start(carried=[CLOSED])
    change(lambda state: state.update(fail=["pulls/2"]))
    passes(*ALL)
    assert gh.load()["items"][CLOSED]["labels"] == [NAME] and not gh.writes()

@case("a closed pull request that cannot be read does not keep the next one waiting")
def _():
    start(carried=[CLOSED])
    change(lambda state: state["items"].update({f"{R}#5": gh.item(state="closed", labels=[NAME])}))
    change(lambda state: state.update(fail=["pulls/2"]))
    lines = one_pass(0)
    assert gh.load()["items"][CLOSED]["labels"] == [NAME] and "HTTP 502" in lines[0]
    assert gh.load()["items"][f"{R}#5"]["labels"] == []

@case("a carrier and a name on a later page are found")
def _():
    start()
    def fill(state):
        first = {f"{R}#{n}": gh.item(pull=False, labels=[NAME]) for n in range(1000, 1100)}
        state["items"] = {**first, **state["items"]}
        put_on(state, CLOSED)
        old = state["catalog"].pop(NAME)
        for n in range(100):
            catalog.add(state, f"topic {n}")
        state["catalog"][NAME] = old
    change(fill)
    one_pass(0)
    assert gh.load()["items"][CLOSED]["labels"] == []

for text, fragment in (("the second page of the label list", "labels?per_page=100&page=2"),
                       ("the label list", f"{R}/labels?"), ("the list of carriers", "state=all")):
    @case(f"a failed read of {text} between the readings starts them again")
    def _(fragment=fragment):
        start()
        def fill(state):
            for n in range(100):
                catalog.add(state, f"topic {n}")
        change(fill)
        passes(0, 10)
        change(lambda state: state.update(fail=[fragment]))
        one_pass(20)
        change(lambda state: state.update(fail=[]))
        passes(400, 699)
        assert left() and not deletes()
        one_pass(700)
        assert not left()

for text, body in (("no list", '{"message": "x"}'), ("null", "null"), ("not JSON", "<html>")):
    @case(f"a list of carriers that comes back as {text} is no empty reading")
    def _(body=body):
        import subprocess
        start()
        passes(0, 10)
        def run(args, *rest, **kwargs):
            if any("state=all" in word for word in args):
                return subprocess.CompletedProcess(args, 0, body, "")
            return catalog.run(args, *rest, **kwargs)
        with mock.patch.object(fleet_github, "run", run):
            list(subject.retire(R, EVIDENCE, lambda: 400, True))
        assert not deletes()
        one_pass(500)
        assert left()

@case("a label made again under the same name survives")
def _():
    start()
    passes(0, 10)
    def again(state):
        catalog.delete(state, state["catalog"][NAME]["node_id"])
        catalog.add(state, NAME, "2026-10-20T11:00:00Z")
        put_on(state)
    one_pass(400, ahead(again, f"repos/{R}/labels/fleet%3Amerge-hold-101"))
    assert held() and not deletes()
    start()
    passes(0, 10)
    one_pass(400, ahead(again, f"query={catalog.DELETE}"))   # deletes the old id, which is gone
    assert held() and left()

@case("a name unarchived right before the last read of it is not deleted")
def _():
    start()
    passes(0, 10)
    def free(state):
        state["catalog"][NAME]["archived_at"] = None
        put_on(state)
    one_pass(400, ahead(free, f"repos/{R}/labels/fleet%3Amerge-hold-101"))
    assert held() and not deletes()

@case("a name that was unarchived and archived again starts its readings again")
def _():
    start()
    passes(0, 10)
    change(lambda state: state["catalog"][NAME].update(archived_at="2026-10-20T12:00:00Z"))
    one_pass(400)
    assert left() and not deletes()

@case("a name another host archived gets two readings here")
def _():
    start()
    change(lambda state: state["catalog"][NAME].update(archived_at="2026-10-20T09:00:00Z"))
    passes(0, 200)
    assert left()
    one_pass(300)
    assert not left() and len(gh.writes()) == 1
    start(carried=[OPEN])
    change(lambda state: state["catalog"][NAME].update(archived_at="2026-10-20T09:00:00Z"))
    lines = passes(0, 400, 800)
    assert held() and archived() and not gh.writes()
    assert "is archived and still on #1" in lines[0]

@case("a carrier seen between the readings starts them again")
def _():
    start()
    change(lambda state: state["catalog"][NAME].update(archived_at="2026-10-20T09:00:00Z"))
    one_pass(0)
    change(put_on)
    one_pass(100)
    change(lambda state: gh.label_off(state, OPEN, NAME))
    passes(400, 699)
    assert left()
    one_pass(700)
    assert not left()

@case("a second pass on one host at the same time does nothing")
def _():
    start(carried=[CLOSED])
    with mock.patch.object(fleet_github, "run", catalog.run), subject._only_one(EVIDENCE) as one:
        assert one and subject.main([R, "--evidence", str(EVIDENCE), "--apply"]) == 0
        assert not gh.writes()
    with mock.patch.object(fleet_github, "run", catalog.run):
        subject.main([R, "--evidence", str(EVIDENCE), "--apply"])
    assert len(gh.writes()) == 1

@case("two hosts on one name delete it once, and the other counts it as done")
def _():
    start()
    other = Path(str(EVIDENCE) + ".other")
    other.unlink(missing_ok=True)
    passes(0, 10)
    passes(20, path=other)
    def first(argv):
        if f"query={catalog.DELETE}" in argv and not deletes():
            change(lambda state: catalog.delete(state, state["catalog"][NAME]["node_id"]))
    lines = one_pass(400, first, path=other)
    assert not left() and "already gone" in lines[0]
    assert passes(410) == [] and json.loads(EVIDENCE.read_text()) == {R: {}}

@case("a host that saw a carrier frees no name another host is about to delete")
def _():
    import subprocess
    start()
    other = Path(str(EVIDENCE) + ".other")
    other.unlink(missing_ok=True)
    one_pass(0, ahead(lambda state: put_on(state, ISSUE), "archived=true"))
    change(lambda state: state.update(empty_reads=[state["carrier_reads"] + 1]))
    one_pass(10, path=other)                      # the one false empty answer
    # This host reads the carrier and is held up before it acts on it.
    seen = catalog.run(["api", f"repos/{R}/issues?labels={NAME}&state=all&per_page=100&page=1"])
    assert json.loads(seen.stdout)[0]["number"] == 3
    change(lambda state: gh.label_off(state, ISSUE, NAME))
    refusals = []
    def resume(args, *rest, **kwargs):
        if any("state=all" in word for word in args):
            return subprocess.CompletedProcess(args, 0, seen.stdout, "")
        return catalog.run(args, *rest, **kwargs)
    def between(argv):
        """After the other host's last read, right ahead of its delete."""
        if f"query={catalog.DELETE}" not in argv:
            return
        with mock.patch.object(fleet_github, "run", resume):
            list(subject.retire(R, EVIDENCE, lambda: 410, True))
            try:
                fleet_merge_hold._add_label(R, 1, NAME)
            except fleet_merge_hold.Refused as exc:
                refusals.append(str(exc))
    one_pass(400, between, path=other)
    assert len(deletes()) == 1
    assert held() or refusals and "HTTP 422" in refusals[0], "the open pull request lost its hold"

@case("a refused delete leaves the name, reads it again, and tries nothing else")
def _():
    start()
    passes(0, 10)
    change(lambda state: state.update(fail=["deleteLabel"]))
    lines = passes(400, 410, 500)
    assert left() and len(deletes()) == 1 and "HTTP 502" in lines[0]
    assert all("PATCH" in call or "deleteLabel" in call for call in gh.writes())
    change(lambda state: state.update(fail=[]))
    one_pass(710)
    assert not left()

@case("a GitHub that does not archive is asked once, and nothing is deleted")
def _():
    start(never_archives=True)
    lines = passes(*ALL)
    assert left() and len(gh.writes()) == 1 and "did not archive" in lines[0]

@case("damaged evidence is no evidence")
def _():
    for value in ("", "[]", "NaN", "row", True, "1", float("nan"), float("-inf")):
        start()
        passes(0, 10)
        saved = json.loads(EVIDENCE.read_text())
        if value in ("", "[]", "NaN"):
            EVIDENCE.write_text(value)
        elif value == "row":
            EVIDENCE.write_text(json.dumps({R: {NAME: 1}}))
        else:
            saved[R][NAME]["empty_at"] = value
            EVIDENCE.write_text(json.dumps(saved))
        one_pass(400)
        assert left() and not deletes(), value

@case("a clock that went back starts the readings again")
def _():
    start()
    passes(0, 1000, 500, 799)
    assert left()
    one_pass(800)
    assert not left()

@case("more names than one pass reads all get their turn")
def _():
    start()
    def fill(state):
        for n in range(200, 225):
            catalog.add(state, f"fleet:merge-hold-{n}")
            gh.label_on(state, ISSUE, f"fleet:merge-hold-{n}")
    change(fill)
    passes(*range(0, 4000, 400))
    assert not left() and max(sum("state=all" in line for line in part.splitlines())
                              for part in [Path(os.environ["HOLD_GH_LOG"]).read_text()]) == 100

@case("these checks see a name that is deleted while a pull request carries it")
def _():
    start(carried=[OPEN])
    assert held()
    change(lambda state: catalog.delete(state, state["catalog"][NAME]["node_id"]))
    assert not held() and not left()

for text, run in CASES:
    try:
        assert subject, "there is no fleet_merge_hold_retire.py"
        run()
    except Exception as exc:
        print(f"  FAIL: {text} ({type(exc).__name__}: {exc})".replace("\n", " "))
    else:
        print(f"  ok: {text}")
PY
)
echo "$CASES_OUT"
PASS=$((PASS + $(grep -c '^  ok: ' <<<"$CASES_OUT" || true)))
FAIL=$((FAIL + $(grep -c '^  FAIL: ' <<<"$CASES_OUT" || true)))
if grep -q "these checks see" <<<"$CASES_OUT"; then ok "every retirement case ran"; else bad "every retirement case ran"; fi

echo
echo "================================"
echo "  PASS: $PASS    FAIL: $FAIL"
echo "================================"
[[ "$FAIL" -eq 0 ]]
