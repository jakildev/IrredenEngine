#!/usr/bin/env bash
# Tests for what reconcile R12 does when it hands nothing off.
#
#   label lifetime    fleet:checks-red stays while a routed head is red, and
#                     comes off when the head is green or moved
#   not its own       red on master (alert or newest run), never started, a
#                     replaced run, stale runs tier-0 refreshes, the all-checks
#                     aggregate: no transition, no handoff comment
#   stack child       a head based on another PR's branch, or retargeted since
#                     its checks failed, keeps its approval and gets no write
#   not yet           a running check or run and a held claim write nothing
#   inherited         an all-inherited red names its tracker once
#   live confirmation the classifier's live read, and the apply arm's re-read,
#                     each block a write the cache alone would make
#   gates             no fresh master-CI watch, an unreadable answer, or a repo
#                     no master-CI lane watches: nothing is written
#
# Fixtures: lib_checks_red.sh. The handoff itself:
# test_fleet_claim_reconcile_checks_red.sh.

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
source "$(dirname "$0")/lib_pending_review.sh"

echo "=== 1a. the label stays while a routed head is red ==="
arm "fleet:needs-fix,fleet:checks-red" red "$H1"
live "fleet:needs-fix,fleet:checks-red" "$H1" "$RED_BUILD"
seed_routed author "$H1"
assert_quiet "the author's red head"

echo "=== 1b. removal: green, moved ==="
arm "fleet:needs-fix,fleet:checks-red" green "$H1"
live "fleet:needs-fix,fleet:checks-red" "$H1" "$GREEN_BUILD"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE: head 111111111 has no failed check of its own" "a green head is reported for removal"
assert_eq "$(removed)/$(writes)" "1/1" "the label is the one write"
arm "fleet:needs-fix,fleet:checks-red" red "$H2"
live "fleet:needs-fix,fleet:checks-red" "$H2" "$GREEN_SET,linux-build:Engine Tests:COMPLETED:FAILURE:2026-11-10T15:00:00Z"
seed_routed author "$H1"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE: head 222222222 was never handed off" "a new red head is not read as an interrupted handoff"
assert_eq "$(removed)/$(writes)" "1/1" "the label is the one write"

echo "=== 2a. not its own: master fails every suite the head fails ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
printf 'master CI red: engine-tests.yml\n' > "$FLEET_ALERTS_DIR/scout-master-ci-engine-tests.yml"
master_run engine-tests.yml failure "2026-11-10T13:00:00Z"
assert_quiet "red on master with no suite list on either side"
assert_contains "$LAST_OUT" "the suites behind linux-build could not be read" "the pass says why"
failed_suites 701 "test_a.sh@1 test_b.sh@1"
assert_quiet "a suite list on the head alone"
failed_suites "$MASTER_RUN" "test_a.sh@2"
out=$(reconcile)
assert_contains "$out" "$R12_AUTHOR: head 111111111 failed linux-build; not red on master: test_b.sh" "a suite only the head fails is the PR's own"
failed_suites 701 "test_a.sh@1"
assert_quiet "inherited master red"
assert_contains "$LAST_OUT" "red on master too" "the pass says why"
rm -f "$STUB_DATA"/live-5101.*; live "fleet:approved" "$H1" "$RED_BUILD,$RED_PERF"
: > "$CALLS"; out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR: head 111111111 failed perf-gate" "control: a failure master does not share is still routed"
assert_absent "$(comment_body 0)" "linux-build" "control: and the inherited one is not named"

echo "=== 2b. not its own: master's newest run failed before the alert exists ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
master_run engine-tests.yml failure "2026-11-10T13:00:00Z"
failed_suites 701 "test_a.sh@1"; failed_suites "$MASTER_RUN" "test_a.sh@1"
assert_quiet "red on master's newest run"
assert_contains "$LAST_OUT" "red on master" "the pass says why"

echo "=== 2c. not its own: GitHub never started the job ==="
arm "fleet:approved" red "$H1" "The job was not started because your spending limit needs to be increased."
live "fleet:approved" "$H1" "$RED_BUILD"
assert_quiet "a never-started head"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD,$RED_PERF"
echo '["702"]' > "$STUB_DATA/never-started.json"
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR: head 111111111 failed linux-build" "control: a real failure beside a never-started one is routed"
assert_absent "$(comment_body 0)" "perf-gate" "control: and the never-started one is not named"

echo "=== 2d. tier-0 owns it: every failed run is stale relative to master ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
master_run engine-tests.yml success "2026-11-10T13:00:00Z"
assert_quiet "a stale red head"
assert_contains "$LAST_OUT" "tier-0 refreshes the branch" "the pass names the owner"
ARM_CHILD=1 arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
master_run engine-tests.yml success "2026-11-10T13:00:00Z"
out=$(reconcile)
assert_contains "$out" "$R12_AUTHOR" "a stale head with an open child is not tier-0's, so it is routed"

echo "=== 2e. not its own: a later run of the workflow replaced it ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
cat > "$STUB_DATA/runs-extra.json" <<'JSON'
[{"id": 790, "created_at": "2026-11-10T11:45:00Z", "path": ".github/workflows/engine-tests.yml",
  "status": "completed", "conclusion": "success"}]
JSON
assert_quiet "a replaced run"

echo "=== 2f. the all-checks aggregate beside an inherited master red ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$GREEN_SET,fleet-tests:Fleet Tests:COMPLETED:FAILURE:$T_FAIL:703,$AGGREGATE_RED"
printf 'master CI red: fleet-tests.yml\n' > "$FLEET_ALERTS_DIR/scout-master-ci-fleet-tests.yml"
master_run fleet-tests.yml failure "2026-11-10T13:00:00Z"
failed_suites 703 "test_a.sh@1"; failed_suites "$MASTER_RUN" "test_a.sh@1"
assert_quiet "a failed all-checks over an inherited red"

echo "=== 2g. a routed head whose failure goes red on master loses the label ==="
arm "fleet:needs-fix,fleet:checks-red" red "$H1"
live "fleet:needs-fix,fleet:checks-red" "$H1" "$RED_BUILD"
seed_routed author "$H1"
printf 'master CI red: engine-tests.yml\n' > "$FLEET_ALERTS_DIR/scout-master-ci-engine-tests.yml"
master_run engine-tests.yml failure "2026-11-10T13:00:00Z"
assert_quiet "a labeled head whose suites cannot be compared"
failed_suites 701 "test_a.sh@1"; failed_suites "$MASTER_RUN" "test_a.sh@1"
out=$(reconcile --apply)
assert_contains "$out" "$R12_REMOVE: head 111111111 has no failed check of its own" "a failure master now shares is reported for removal"
assert_eq "$(removed)/$(writes)" "1/1" "the label is the one write"

echo "=== 2h. a stack child keeps its approval ==="
# A recorded case: an approved child of an open parent. Both workflows are green
# on master, and the failures are in files the child's diff does not touch: its
# parent's branch lacked fixes master already had. R12 cannot see that from the
# checks, only that the base is another PR's branch.
PARENT="claude/5690-detection-index"
CHILD_RED="$GREEN_SET,perf-gate:Perf Gate:COMPLETED:FAILURE:2026-12-19T14:33:30Z:702,fleet-tests:Fleet Tests:COMPLETED:FAILURE:2026-12-19T14:48:09Z:703,gate:Fleet Tests:COMPLETED:FAILURE:2026-12-19T14:48:19Z:703,$AGGREGATE_RED"
ARM_BASE="$PARENT" arm "$ON_MASTER,fleet:checks-red" red "$H1"
LIVE_BASE="$PARENT" live "$ON_MASTER,fleet:checks-red" "$H1" "$CHILD_RED"
assert_quiet "stack child"
assert_contains "$LAST_OUT" "stacked on $PARENT" "the pass names the base it waits on"
assert_eq "$(labels_now)" "fleet:approved fleet:author-codex fleet:authored-on-macos fleet:checks-red" "the approval and every other label stay"
echo "--- stacked between the classifier's read and the write"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
LIVE_BASE="$PARENT" live "fleet:approved" "$H1" "$RED_BUILD"
out=$(reconcile --apply)
assert_contains "$out" "R12 left $SLUG PR#5101 alone" "the apply arm's re-read sees the new base"
assert_eq "$(writes)" 0 "nothing is written to a PR that became a stack child"
echo "--- retargeted to master since the scout's read, the event not listed yet"
ARM_BASE="$PARENT" arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
assert_quiet "a head the scout still saw stacked"
assert_contains "$LAST_OUT" "the live base differs from the cached read" "the pass says why"
echo "--- retargeted to master after its checks failed"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
event base_ref_changed "2026-11-10T12:30:00Z"
assert_quiet "a retargeted head whose checks ran on the old base"
assert_contains "$LAST_OUT" "the base it was retargeted from" "the pass says why"
master_run engine-tests.yml success "2026-11-10T13:00:00Z"
assert_quiet "the same head once master has a newer run"
assert_contains "$LAST_OUT" "tier-0 refreshes the branch" "tier-0 takes it, approval intact"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
event base_ref_changed "2026-11-10T11:00:00Z"
out=$(reconcile)
assert_contains "$out" "$R12_AUTHOR" "control: a failure after the retarget is routed"
reconcile --apply >/dev/null
assert_contains " $(labels_now) " " fleet:checks-red " "the first red head after the retarget is marked"
assert_contains " $(labels_now) " " fleet:needs-fix " "and handed to the author lane"

echo "=== 3. not yet: nothing is written while the head cannot be judged ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD,fleet-tests:Fleet Tests:IN_PROGRESS::"
assert_quiet "a failed check beside a running one"
assert_contains "$LAST_OUT" "still running" "the pass says what it waits for"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
master_run engine-tests.yml success "2026-11-10T13:00:00Z"
echo '[{"id": 791, "created_at": "2026-11-10T11:30:00Z", "path": ".github/workflows/fleet-tests.yml", "status": "in_progress", "conclusion": null}]' > "$STUB_DATA/runs-extra.json"
assert_quiet "a stale failure beside a run still in flight"
assert_contains "$LAST_OUT" "still in flight" "the pass says what it waits for"
arm "fleet:approved,fleet:amending-mac-pool-1" red "$H1"
live "fleet:approved,fleet:amending-mac-pool-1" "$H1" "$RED_BUILD"
assert_quiet "a held claim"
assert_contains "$LAST_OUT" "a claim label is held" "the pass says what it waits for"

echo "=== 3b. held baseline answers neither route nor hide another own failure ==="
arm "fleet:approved,human:baseline-raise" red "$H1"
live "fleet:approved,human:baseline-raise" "$H1" "$GREEN_SET,baseline-edits:@status:FAILURE::2026-11-10T12:07:00Z"
baseline_status FAILURE "b:master;l:0;r:$(printf '1%.0s' {1..40});c:$(printf '2%.0s' {1..40})"
assert_quiet "a labelled PR whose baseline answer predates the label"
arm "fleet:approved,human:baseline-raise" red "$H1"
live "fleet:approved,human:baseline-raise" "$H1" "$RED_PERF,baseline-edits:@status:FAILURE::2026-11-10T12:07:00Z"
baseline_status FAILURE "b:master;l:0;r:$(printf '1%.0s' {1..40});c:$(printf '2%.0s' {1..40})"
out=$(reconcile)
assert_contains "$out" "$R12_AUTHOR: head 111111111 failed perf-gate" "another own failure still routes beside a held baseline answer"
assert_absent "$out" "failed baseline-edits" "the held baseline answer is omitted from route evidence"

echo "=== 4. an unapproved PR whose failures are all inherited names the tracker once ==="
arm "" red "$H1"
live "" "$H1" "$RED_BUILD"
master_alert engine-tests.yml
master_run engine-tests.yml failure "2026-11-10T13:00:00Z"
assert_quiet "an unapproved head whose suites cannot be compared"
failed_suites 701 "test_a.sh@1"; failed_suites "$MASTER_RUN" "test_a.sh@2 test_c.sh@1"
out=$(reconcile --apply)
assert_contains "$out" "report inherited failure: every failed suite is red on master too; tracker #900" "the inherited report names its tracker"
assert_contains "$out" "R12 reported inherited master failure on $SLUG PR#5101" "the apply arm posts the report"
assert_eq "$(commented)/$(edits)" "1/0" "one inherited report is posted and no label moves"
body=$(comment_body 0)
assert_contains "$body" "tracked by #900" "the comment names the tracking issue"
assert_contains "$body" "Also red on master: \`test_a.sh@1\`" "it lists the suite master fails too"
assert_contains "$body" "Red only on this head: none" "and that no other suite failed"
assert_contains "$body" "head=$H1 issues=900 suites=" "the comment carries the head-and-tracker dedup marker"
assert_quiet "the same head and tracker set"
python3 - "$STUB_DATA/comments.json" <<'PY' || bad "fixture: no inherited report to forge"
import json, sys
data = json.load(open(sys.argv[1]))
data["5101"][0]["user"]["login"] = "stranger"
json.dump(data, open(sys.argv[1], "w"))
PY
: > "$CALLS"; reconcile --apply >/dev/null
assert_eq "$(commented)/$(edits)" "1/0" "a forged report does not replace the fleet's"
arm "" red "$H1"
live "" "$H1" "$RED_BUILD,$RED_PERF"
master_alert engine-tests.yml
master_run engine-tests.yml failure "2026-11-10T13:00:00Z"
failed_suites 701 "test_a.sh@1"; failed_suites "$MASTER_RUN" "test_a.sh@1"
assert_quiet "an unapproved own failure beside an inherited one"

echo "=== 5. live confirmation ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$GREEN_BUILD"
assert_quiet "a live green under a cached red"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H2" "$RED_BUILD"
assert_quiet "a live head that differs from the cache"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
live "fleet:approved" "$H1" "$GREEN_BUILD"
out=$(reconcile --apply)
assert_contains "$out" "$R12_AUTHOR" "the classifier's live read finds the failure"
assert_contains "$out" "R12 left $SLUG PR#5101 alone" "the apply arm's re-read sees the head go green"
assert_eq "$(writes)" 0 "nothing is written when the re-read disagrees"
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
live "fleet:approved,fleet:amending-mac-pool-1" "$H1" "$RED_BUILD"
out=$(reconcile --apply)
assert_contains "$out" "R12 left $SLUG PR#5101 alone" "a claim taken between the reads blocks the write"
assert_eq "$(writes)" 0 "nothing is written under the new claim"

echo "=== 6. an unreadable answer writes nothing ==="
for broken in comments-unreadable api-fails; do
    arm "fleet:approved" red "$H1"
    live "fleet:approved" "$H1" "$RED_BUILD"
    : > "$STUB_DATA/$broken"
    assert_quiet "$broken"
    assert_contains "$LAST_OUT" "could not be read" "$broken: the pass says why"
done

echo "=== 7. a host with no fresh master-CI watch reports and writes nothing ==="
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
rm -f "$FLEET_STATE_DIR/seen-hashes/master-ci.last-run"
assert_quiet "no marker"
echo $(( $(date +%s) - 3 * 900 - 60 )) > "$FLEET_STATE_DIR/seen-hashes/master-ci.last-run"
assert_quiet "a stale marker"

echo "=== 8. a repo whose master no master-CI lane watches is skipped ==="
GAME_SLUG="jakildev/irreden"
ARM_REPO_KEY=game arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
RECONCILE_SLUG="$GAME_SLUG" assert_quiet "an approved red game PR"
assert_eq "$(grep -c '^pr view 5101' "$CALLS" || true)" 0 "and it costs no live read"
ARM_REPO_KEY=game arm "fleet:approved,fleet:checks-red" green "$H1"
live "fleet:approved,fleet:checks-red" "$H1" "$GREEN_SET"
RECONCILE_SLUG="$GAME_SLUG" assert_quiet "a labeled game PR"

echo "=== 9. an unpublished review the snapshot predates ==="
pending_review() { pending_review_json "$1" > "$STUB_DATA/reviews.json"; }
arm "fleet:approved" red "$H1"
live "fleet:approved" "$H1" "$RED_BUILD"
pending_review "$H1"
reconcile --apply >/dev/null
assert_eq "$(edits)" "0" "the verdict is not moved"
break_gh reviews-fail; reconcile --apply >/dev/null
assert_eq "$(edits)" "0" "nor when the reviews cannot be read"
mend_gh reviews-fail
pending_review "$H2"; reconcile --apply >/dev/null
assert_eq "$(edits)" "1" "control: an older head's journal does not hold it"

summarize "reconcile R12 holds"
