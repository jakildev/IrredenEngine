#!/usr/bin/env bash
# Test the fleet-queue-ingest retract pass.
#
# The three planning queue-blocks are enforced only at ingest STAMP time:
# nothing retracts an already-stamped fleet:queued when a gate lands
# afterwards. A gate arriving after queuing holds fleet-queue-ingest but NOT
# worker pickup — the issue stays in the scout's pickable set and
# `fleet-claim claim` can grant it. Ingest strips fleet:queued from every
# retract candidate, and NEVER touches the gate label itself: the
# human/reviewer owns that, and clearing it re-queues the issue through the
# normal add path.
#
# Two gates, not three: human:review-plan is retired and inert
# (test_fleet_queue_ingest_review_plan_inert.sh pins that).
#
# Both arms below are load-bearing and neither is reachable from tasks.open:
#   - fleet:plan-review — fetch_task_queue `continue`s on it BEFORE building a
#     task row, so a tasks.open-derived candidate would never see it.
#   - a CLAIMED issue (fleet:claim-*) — routes to tasks.in_progress, and a gate
#     can land on a claimed issue exactly this way.
#
# HOME is redirected to a temp sandbox; gh is stubbed to canned surfaces and
# every `gh issue edit` / `gh issue comment` is logged for assertions.

set -euo pipefail

source "$(dirname "$0")/lib_assert.sh"

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
INGEST="$SCRIPT_DIR/fleet-queue-ingest"
if [[ ! -x "$INGEST" ]]; then
    echo "SKIP: fleet-queue-ingest not found at $INGEST" >&2
    exit 3
fi

TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT

TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
export HOME="$TMPROOT/home"
mkdir -p "$HOME/.fleet/state/projections" "$HOME/.fleet/logs"

PROJ="$HOME/.fleet/state/projections/queue-manager-ingest.json"
# retract_issues:
#   issue 780 queued + fleet:needs-plan                → retract
#   issue 781 queued + fleet:plan-review               → retract  (constraint-1 arm)
#   issue 782 queued + fleet:plan-review + a claim     → retract, claim untouched
#                                                   (constraint-2 arm)
#   issue 783 gate already cleared live                → skip, no edit
#   issue 784 fleet:queued already gone live           → skip, no edit
# pending_issues:
#   issue 785 approved, planned, gate-free             → regression arm: still queued
cat > "$PROJ" <<'JSON'
{"pending_issues":[
  {"number":785,"repo":"engine"}
],"unblock_issues":[],"retract_issues":[
  {"number":780,"repo":"engine"},
  {"number":781,"repo":"engine"},
  {"number":782,"repo":"engine"},
  {"number":783,"repo":"engine"},
  {"number":784,"repo":"engine"}
]}
JSON

STUB_DIR="$TMPROOT/bin"; mkdir -p "$STUB_DIR"
export EDIT_LOG="$TMPROOT/edit.log"; : > "$EDIT_LOG"
export COMMENT_LOG="$TMPROOT/comment.log"; : > "$COMMENT_LOG"
cat > "$STUB_DIR/gh" <<'GHSTUB'
#!/usr/bin/env python3
import os, sys
args = sys.argv[1:]
if args[:2] == ["issue", "view"]:
    n = args[2] if len(args) > 2 else ""
    bodies = {
        "780": '{"title":"fleet: gate landed after queuing","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"human:approved"},{"name":"fleet:queued"},{"name":"fleet:opus"},{"name":"fleet:needs-plan"}],"comments":[]}',
        "781": '{"title":"fleet: plan bounced after queuing","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"human:approved"},{"name":"fleet:queued"},{"name":"fleet:opus"},{"name":"fleet:plan-review"}],"comments":[{"authorAssociation":"OWNER","body":"## Plan\\n\\nstep one"}]}',
        "782": '{"title":"fleet: gate landed on a claimed issue","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"human:approved"},{"name":"fleet:queued"},{"name":"fleet:opus"},{"name":"fleet:plan-review"},{"name":"fleet:claim-mac-pool-3"}],"comments":[{"authorAssociation":"OWNER","body":"## Plan\\n\\nstep one"}]}',
        "783": '{"title":"fleet: reviewer cleared the gate first","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"human:approved"},{"name":"fleet:queued"},{"name":"fleet:opus"}],"comments":[{"authorAssociation":"OWNER","body":"## Plan\\n\\nstep one"}]}',
        "784": '{"title":"fleet: another host retracted first","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"human:approved"},{"name":"fleet:plan-review"}],"comments":[{"authorAssociation":"OWNER","body":"## Plan\\n\\nstep one"}]}',
        "785": '{"title":"fleet: ordinary approved task","body":"**Model:** opus\\n**Blocked by:** (none)","labels":[{"name":"human:approved"}],"comments":[{"authorAssociation":"OWNER","body":"## Plan\\n\\nstep one"}]}',
    }
    print(bodies.get(n, '{"title":"","body":"","labels":[],"comments":[]}'))
elif args[:2] == ["issue", "edit"]:
    with open(os.environ["EDIT_LOG"], "a") as f:
        f.write(" ".join(args) + "\n")
elif args[:2] == ["issue", "comment"]:
    with open(os.environ["COMMENT_LOG"], "a") as f:
        f.write(" ".join(args) + "\n")
elif args[:2] == ["pr", "list"]:
    print("[]")
elif args[:1] == ["api"]:
    sys.stderr.write("gh: Not Found (HTTP 404)\n")
    sys.exit(1)
sys.exit(0)
GHSTUB
chmod +x "$STUB_DIR/gh"
# Native-Windows twin: fleet-queue-ingest invokes `gh` from PYTHON
# (subprocess), which cannot exec an extensionless shebang script on
# native-Windows python3 (mingw64) — see scripts/fleet/CLAUDE.md's
# native-Windows PATHEXT rule. Inert on POSIX hosts.
cat > "$STUB_DIR/gh.bat" <<'BATEOF'
@echo off
python3 "%~dp0gh" %*
BATEOF
export PATH="$STUB_DIR:$PATH"

echo "=== run fleet-queue-ingest over a projection carrying retract candidates ==="
INGEST_LOG="$TMPROOT/ingest.log"
bash "$INGEST" > "$INGEST_LOG" 2>&1 || true

edits_for()    { grep -E "(^| )edit $1( |$)" "$EDIT_LOG" | tr '\n' '|'; }
comments_for() { grep -E "(^| )comment $1( |$)" "$COMMENT_LOG" | tr '\n' '|'; }

assert_contains "$(edits_for 780)" "--remove-label fleet:queued" \
    "#780 (needs-plan landed after queuing) had fleet:queued retracted"
assert_absent "$(edits_for 780)" "fleet:needs-plan" \
    "#780 gate label untouched — only the human/reviewer clears it"
assert_contains "$(comments_for 780)" "fleet:needs-plan" \
    "#780 got an explanatory comment naming the gate"

assert_contains "$(edits_for 781)" "--remove-label fleet:queued" \
    "#781 (plan-review, dropped by fetch_task_queue before a task row exists) retracted"
assert_absent "$(edits_for 781)" "fleet:plan-review" \
    "#781 gate label untouched"

assert_contains "$(edits_for 782)" "--remove-label fleet:queued" \
    "#782 (gate landed under a live claim — the #2734 shape) retracted"
assert_absent "$(edits_for 782)" "fleet:claim-mac-pool-3" \
    "#782 claim label untouched — retract disturbs neither claim nor release"
assert_absent "$(edits_for 782)" "fleet:plan-review" \
    "#782 gate label untouched"

assert_absent "$(edits_for 783)" "fleet:queued" \
    "#783 not retracted: the gate was cleared live, so the issue is correctly queued"

assert_absent "$(edits_for 784)" "fleet:queued" \
    "#784 not retracted twice: fleet:queued was already gone"

assert_contains "$(edits_for 785)" "--add-label fleet:queued" \
    "#785 (gate-free, planned) still gets stamped fleet:queued"
assert_absent "$(edits_for 785)" "--remove-label fleet:queued" \
    "#785 never retracted"

assert_contains "$(cat "$INGEST_LOG")" "retracted 3 queued-behind-a-gate" \
    "run summary counts the three retracts"
assert_contains "$(cat "$INGEST_LOG")" "(2 already reconciled)" \
    "run summary counts the two live-recheck skips"

summarize "fleet-queue-ingest planning-gate retract"
