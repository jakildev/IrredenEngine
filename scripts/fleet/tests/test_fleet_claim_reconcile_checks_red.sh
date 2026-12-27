#!/usr/bin/env bash
# Tests for reconcile R12's handoff: an approved PR on master whose head has a
# failed check of its own is handed to an owner, once per head.
#
#   first head        one pass swaps fleet:approved for fleet:needs-fix and
#                     posts one comment naming every failed check and its run;
#                     the same head again writes nothing
#   already labeled   an approved head labeled before it was ever routed loses
#                     the label and is routed the same way
#   later head        a second distinct failed head goes to fleet:needs-human
#                     and its comment names both heads' runs; no loop after it
#   interrupted       a failure on either side of the comment/verdict pair
#                     converges to one transition and one comment, and a head
#                     that was never sent back does not count as routed
#   forged            a marker in a comment the fleet did not post changes
#                     nothing
#
# Fixtures: lib_checks_red.sh. When R12 hands nothing off:
# test_fleet_claim_reconcile_checks_red_holds.sh. A base master never graded:
# test_fleet_claim_reconcile_checks_red_ungraded.sh.

set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"
[[ -x "$FLEET_CLAIM" ]] || { echo "SKIP: fleet-claim not found at $FLEET_CLAIM" >&2; exit 3; }

TMPROOT=""; cleanup(){ [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/checks-red.XXXXXX")
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"

source "$(dirname "$0")/lib_checks_red.sh"

echo "=== 1. first failed head on master: back to the author, naming every failed run ==="
arm "$ON_MASTER" red "$H1"
live "$ON_MASTER" "$H1" "$GREEN_SET,$RED_PERF,fleet-tests:Fleet Tests:COMPLETED:FAILURE:2026-11-10T12:21:00Z:703,$AGGREGATE_RED"
out=$(reconcile)
assert_contains "$out" "$R12_AUTHOR: head 111111111 failed fleet-tests, perf-gate" "report-only names the PR and the failed checks"
assert_eq "$(writes)" 0 "report-only writes nothing"
: > "$CALLS"; out=$(reconcile --apply)
assert_contains "$out" "R12 handed $SLUG PR#5101 to the author lane" "--apply reports the handoff"
assert_eq "$(labels_now)" "fleet:author-codex fleet:authored-on-macos fleet:checks-red fleet:needs-fix" "approved is swapped for needs-fix, checks-red added"
assert_eq "$(edits)" 1 "the verdict moves in one edit"
assert_eq "$(commented)" 1 "one comment is posted"
body=$(comment_body 0)
assert_contains "$body" "\`perf-gate\`: https://x.invalid/actions/runs/702/job/1" "the comment names perf-gate and its run"
assert_contains "$body" "\`fleet-tests\`: https://x.invalid/actions/runs/703/job/1" "the comment names fleet-tests and its run"
assert_absent "$body" "all-checks" "the aggregate status is not named"
assert_eq "$(unmodelled)" "" "no unmodelled gh call"
report=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["summary"])' "$FLEET_STATE_DIR/drift-report.json")
assert_contains "$report" "'R12': 1" "the drift report's summary counts R12"
assert_quiet "the same head again"

echo "=== 2. an approved head labeled before it was ever routed ==="
arm "fleet:approved,fleet:checks-red" red "$H1"
live "fleet:approved,fleet:checks-red" "$H1" "$RED_BUILD"
event labeled "2026-11-10T13:00:00Z"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE: head 111111111 was never handed off" "a label without a ledger entry is removed"
assert_eq "$(removed)/$(writes)" "1/1" "the label is the one write"
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR" "and the next pass routes the head"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-fix" "the verdict moves"
assert_eq "$(commented)" 1 "one comment is posted"

echo "=== 2b. a current red baseline answer is the PR's own failure ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$GREEN_SET,baseline-edits:@status:FAILURE::2026-11-10T12:07:00Z"
baseline_status FAILURE "b:master;l:0;r:$(printf '1%.0s' {1..40});c:$(printf '2%.0s' {1..40})"
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR: head 111111111 failed baseline-edits" "a current red baseline answer routes to the author"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-fix" "the red baseline answer moves the verdict"

echo "=== 3. a later failed head goes to a human, once ==="
arm "fleet:approved,fleet:has-nits" red "$H2"
live "fleet:approved,fleet:has-nits" "$H2" "$GREEN_SET,$RED_PERF"
seed_routed author "$H1"
out=$(reconcile --apply)
assert_contains "$out" "$R12_HUMAN: head 222222222 failed perf-gate" "the second head is a human handoff"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-human" "approved is swapped for needs-human, not needs-fix"
assert_eq "$(edits)" 1 "in one edit"
assert_eq "$(commented)" 1 "one comment is posted"
body=$(comment_body 1)
assert_contains "$body" "\`perf-gate\`: https://x.invalid/actions/runs/702/job/1" "it names this head's run"
assert_contains "$body" "The earlier head \`111111111\` failed:" "it names the earlier head"
assert_contains "$body" "\`linux-build\`: https://x.invalid/actions/runs/701/job/1" "it names the earlier head's run"
assert_contains "$body" "replace \`fleet:needs-human\` with \`fleet:needs-fix\`" "it says how to return the PR to the author"
assert_contains "$body" "remove \`fleet:needs-human\`" "it says how to return the PR to review"
assert_quiet "the parked head, second pass"
assert_quiet "the parked head, third pass"

echo "=== 3b. a routed head approved again while still red is not routed again ==="
arm "fleet:approved,fleet:checks-red" red "$H1"
live "fleet:approved,fleet:checks-red" "$H1" "$RED_BUILD"
seed_routed author "$H1"
assert_quiet "re-approved after the author route"
assert_contains "$LAST_OUT" "already routed once" "the pass says why"

echo "=== 3c. only the fleet's own comments are ledger entries ==="
arm "fleet:approved,fleet:checks-red" red "$H1"
live "fleet:approved,fleet:checks-red" "$H1" "$RED_BUILD"
AUTHOR="fleet-desktop[bot]:jakildev" seed_routed author "$H1"
assert_quiet "an entry another host's App posted"
assert_contains "$LAST_OUT" "already routed once" "the entry counts"
AUTHOR=stranger
arm "fleet:approved,fleet:checks-red" red "$H1"
live "fleet:approved,fleet:checks-red" "$H1" "$RED_BUILD"
seed_routed author "$H1"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE: head 111111111 was never handed off" "a forged entry does not mark a labeled head routed"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
seed_entry author "$H1"
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR" "the head is still routed"
assert_eq "$(edits)/$(commented)" "1/1" "a forged copy of the evidence does not replace the fleet's comment"
assert_eq "$(comment_body 1)" "$(comment_body 0)" "control: the forged copy was exact"
arm "fleet:approved" red "$H2"
live "fleet:approved" "$H2" "$GREEN_SET,$RED_PERF"
seed_routed author "$H1"
out=$(reconcile)
assert_contains "$out" "$R12_AUTHOR: head 222222222" "a forged earlier round does not send the head to a human"
unset AUTHOR

echo "=== 4a. interrupted before the evidence was posted ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
break_gh comment-fails
out=$(reconcile --apply)
assert_contains "$out" "its evidence comment failed" "the failed comment is reported"
assert_eq "$(labels_now)" "fleet:approved" "the verdict does not move without its evidence"
mend_gh comment-fails
: > "$CALLS"; out=$(reconcile --apply)
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-fix" "the next pass moves the verdict"
assert_eq "$(edits)/$(commented)" "1/1" "with one edit and one comment"
assert_quiet "after the retried handoff"

echo "=== 4b. interrupted between the evidence and the verdict ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
break_gh edit-fails
out=$(reconcile --apply)
assert_contains "$out" "R12 could not apply checks-red-needs-fix on $SLUG PR#5101" "the failed transition is reported"
assert_eq "$(labels_now)/$(commented)" "fleet:approved/1" "the evidence is posted and the approval stays"
mend_gh edit-fails
: > "$CALLS"; out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR" "the next pass finishes the handoff"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-fix" "the verdict moves"
assert_eq "$(edits)/$(commented)" "1/0" "with the edit alone, no second comment"
assert_quiet "after the finished handoff"

echo "=== 4c. the human route interrupted between the evidence and the verdict ==="
arm "fleet:approved" red "$H2"
live "fleet:approved" "$H2" "$GREEN_SET,$RED_PERF"
seed_routed author "$H1"
break_gh edit-fails
reconcile --apply >/dev/null
assert_contains "$(comment_body 1)" "The earlier head \`111111111\` failed:" "the evidence names both heads"
mend_gh edit-fails
: > "$CALLS"; out=$(reconcile --apply)
assert_contains "$out" "$R12_HUMAN" "the next pass still goes to a human"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-human" "and parks the PR"
assert_eq "$(edits)/$(commented)" "1/0" "with the edit alone"

echo "=== 4d. the same head goes green before the retry, then a later head fails ==="
for broken in comment-fails edit-fails; do
    arm "fleet:approved" red "$H1"
    live "fleet:approved" "$H1" "$RED_BUILD"
    break_gh "$broken"
    reconcile --apply >/dev/null
    mend_gh "$broken"
    advance green "$H1" "$GREEN_BUILD"
    assert_quiet "$broken: the green head"
    assert_eq "$(labels_now)" "fleet:approved" "$broken: it was never sent back, so it keeps its approval"
    advance red "$H2" "$GREEN_SET,$RED_PERF"
    out=$(reconcile --apply)
    assert_contains "$out" "$R12_AUTHOR: head 222222222 failed perf-gate" "$broken: the later head is the author's first round"
    assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-fix" "$broken: and goes to the author"
    assert_eq "$(commented)" 1 "$broken: one comment for the later head"
done
echo "--- control: the handoff completed before the same head went green"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
reconcile --apply >/dev/null
advance green "$H1" "$GREEN_BUILD"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE" "the green head loses the label"
assert_contains "$(comment_body 0)" "\`linux-build\`" "its ledger entry stays"
set_labels --add-label fleet:approved --remove-label fleet:needs-fix
advance red "$H1" "$RED_BUILD"
assert_quiet "the same head failing again after a new approval"
assert_contains "$LAST_OUT" "already routed once" "the entry outlives the label"
advance red "$H2" "$GREEN_SET,$RED_PERF"
out=$(reconcile --apply)
assert_contains "$out" "$R12_HUMAN: head 222222222 failed perf-gate" "a later failed head goes to a human"
assert_contains "$(comment_body 1)" "The earlier head \`111111111\` failed:" "naming both heads"
assert_eq "$(labels_now)" "fleet:checks-red fleet:needs-human" "and is parked"

echo "=== 4e. a claim taken while the evidence is posted ==="
arm "fleet:approved" red "$H1"
for labels in fleet:approved fleet:approved fleet:approved,fleet:amending-mac-pool-1; do
    live "$labels" "$H1" "$RED_BUILD"
done
out=$(reconcile --apply)
assert_contains "$out" "moved while the evidence was posted" "the second re-read sees the claim"
assert_eq "$(edits)/$(commented)" "0/1" "the verdict does not move under it"
advance red "$H1" "$RED_BUILD"
: > "$CALLS"; reconcile --apply >/dev/null
assert_eq "$(edits)/$(commented)" "1/0" "once the claim is gone the verdict moves, with no second comment"

echo "=== 4f. the failures change before an interrupted handoff is retried ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
break_gh edit-fails
reconcile --apply >/dev/null
mend_gh edit-fails
advance red "$H1" "$GREEN_BUILD,$RED_PERF"
: > "$CALLS"; reconcile --apply >/dev/null
assert_eq "$(edits)/$(commented)" "1/1" "the verdict moves with a new comment"
assert_contains "$(comment_body 1)" "\`perf-gate\`" "which names the failure it was sent back for"
assert_quiet "after it"

echo "=== 4g. GitHub has not listed the label events yet ==="
arm "fleet:approved" red "$H2"
live "fleet:approved" "$H2" "$GREEN_SET,$RED_PERF"
seed_routed author "$H1"
break_gh events-lag
assert_quiet "an event list without the approval"
assert_contains "$LAST_OUT" "is not listed yet" "the pass says why"
mend_gh events-lag
out=$(reconcile --apply)
assert_contains "$out" "$R12_HUMAN" "once they are listed the later head goes to a human"

echo "=== 4h. a cancelled base run makes the replay unread ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
printf '{"701":"test_a.sh@1 test_b.sh@1"}\n' > "$STUB_DATA/suites.json"
printf '%s\n' '{"engine-tests.yml":[
  {"id":9000,"head_sha":"pppppppppppppppppppppppppppppppppppppppp","status":"completed","conclusion":"success","created_at":"2026-11-10T08:00:00Z"},
  {"id":9001,"head_sha":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","status":"completed","conclusion":"cancelled","created_at":"2026-11-10T09:00:00Z"},
  {"id":9002,"head_sha":"cccccccccccccccccccccccccccccccccccccccc","status":"in_progress","conclusion":null,"created_at":"2026-11-10T10:00:00Z"}
]}' > "$STUB_DATA/master-history.json"
seed_routed author "$H2"
assert_quiet "the replay whose base has no graded reading"

summarize "reconcile R12 handoff"
