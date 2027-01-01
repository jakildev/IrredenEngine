#!/usr/bin/env bash
# Tests for how fleet-dispatcher judges a review or plan-review candidate by its
# live labels. The real fleet-claim runs over a gh stub that holds them:
#   - a candidate that no longer owes the review is refused, at the dispatch cap
#     too, and the walk goes on to the next one (T25b6)

set -euo pipefail
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_class_dispatch.sh
source "$(dirname "$0")/lib_class_dispatch.sh"
source "$(dirname "$0")/lib_class_dispatch_live_labels.sh"

echo "T25b6: the real claim refuses a stale review candidate and the walk goes on"
for first_pass in sonnet opus; do
    live 81 fleet:needs-fix; live 82 fleet:needs-opus-recheck; live 83 fleet:claim-mac-pool-9
    write_slice sonnet-reviewer '{"candidate_prs":[
      {"number":81,"repo":"engine","labels":[]},{"number":82,"repo":"engine","labels":[]},
      {"number":83,"repo":"engine","labels":["fleet:claim-mac-pool-9"],"headRefOid":"one","baseRefName":"master","review_since":1000}]}'
    out=$(live_tick sonnet-reviewer 3 "$first_pass")
    assert_eq "$(grep -c 'sonnet-reviewer: claim of review:engine:81 .*live verdict label \[fleet:needs-fix\]' <<< "$out")" "1" \
        "$first_pass first pass: one line names the lane and the live verdict"
    assert_eq "$(grep -c 'sonnet-reviewer: claim of review:engine:82 .*live label \[fleet:needs-opus-recheck\]' <<< "$out")" "1" \
        "$first_pass first pass: an escalated PR is refused by lane, not class"
    assert_contains "$out" "target=review:engine:83]" "$first_pass first pass: the next eligible PR launches"
    assert_eq "$(count_dispatches "$out")" "1" "$first_pass first pass: nothing stale launches"
    assert_eq "$(cut -d' ' -f1 "$LIVE_POSTS")" "83" "$first_pass first pass: only the launched PR gains a label"
    assert_eq "$(cat "$TMPROOT/live-claims/_prlabel-reviewing-pool-1" 2>/dev/null)" "jakildev/IrredenEngine#83" \
        "$first_pass first pass: the launched pane owns the claim"
done
live 86 ""
write_slice sonnet-reviewer '{"candidate_prs":[{"number":86,"repo":"engine","labels":[]}]}'
out=$(live_tick sonnet-reviewer 1 sonnet)
assert_contains "$out" "review:engine:86 under pool-1 refused (rc=1): fleet-claim review-claim: refused jakildev/IrredenEngine#86 for pool-1: it still holds the review claim on" \
    "a claim the last session left refuses like any refused claim"
assert_contains "$out" "fleet-claim review-release 83 pool-1" \
    "a claim the last session left: the log names the release command"
assert_eq "$(count_dispatches "$out")" "0" "a claim the last session left: nothing launches"
session_over
live 81 fleet:needs-fix; live 82 fleet:needs-opus-recheck fleet:claim-mac-pool-9; live 84 ""; live 85 fleet:plan-review
write_slice opus-reviewer '{"flagged_prs":[{"number":81,"repo":"engine","labels":[]},{"number":82,"repo":"engine","labels":["fleet:needs-opus-recheck","fleet:claim-mac-pool-9"],"headRefOid":"one","baseRefName":"master","review_since":1000}],
 "plan_review":[{"number":84,"repo":"engine","labels":[]},{"number":85,"repo":"engine","labels":[]}]}'
out=$(live_tick opus-reviewer 1 opus)
assert_eq "$(grep -c 'opus-reviewer: claim of review:engine:81 .*required label \[fleet:needs-opus-recheck\] is not live' <<< "$out")" "1" \
    "recheck lane: one line names the missing escalation"
assert_contains "$out" "target=review:engine:82]" "recheck lane: the owed recheck launches"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
session_over
write_slice opus-reviewer '{"flagged_prs":[],
 "plan_review":[{"number":84,"repo":"engine","labels":[]},{"number":85,"repo":"engine","labels":[]}]}'
out=$(live_tick opus-reviewer 1 opus)
assert_eq "$(grep -c 'opus-reviewer: claim of planreview:engine:84 .*required label \[fleet:plan-review\] is not live' <<< "$out")" "1" \
    "plan review: one line names the missing label"
assert_contains "$out" "target=planreview:engine:85]" "plan review: the live plan launches"
assert_eq "$(count_dispatches "$out")" "1" "plan review: nothing stale launches"
mkdir -p "$FLEET_STATE_DIR/target-dispatch-counts"
at_cap() { printf 9 > "$FLEET_STATE_DIR/target-dispatch-counts/$1"; }
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
at_cap planreview-engine-84; at_cap planreview-engine-85; live 85 fleet:plan-review
session_over
out=$(live_tick opus-reviewer 1 opus)
assert_contains "$out" "planreview:engine:84 under pool-1 refused (rc=4): required label [fleet:plan-review] is not live" \
    "plan review at the cap: the stale one is refused on its live labels"
assert_eq "$(cat "$LIVE_POSTS")" "85 fleet:needs-human" "plan review at the cap: only the live one is parked"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
at_cap review-engine-81; at_cap review-engine-83; live 81 fleet:needs-fix; live 83 ""
session_over
write_slice sonnet-reviewer '{"candidate_prs":[
  {"number":81,"repo":"engine","labels":[]},{"number":83,"repo":"engine","labels":[]}]}'
out=$(live_tick sonnet-reviewer 1 sonnet)
assert_contains "$out" "review:engine:81 under pool-1 refused (rc=4): live verdict label [fleet:needs-fix]" \
    "review at the cap: the stale one is refused on its live labels"
assert_eq "$(cat "$LIVE_POSTS")" "83 fleet:needs-human" "review at the cap: only the owed one is parked"
assert_eq "$(count_dispatches "$out")" "0" "review at the cap: nothing launches"
for holder in fleet:reviewing-linux-pool-8 fleet:reviewing-mac-pool-1 fleet:resolving-linux-pool-8 fleet:claim-linux-pool-8; do
    rm -f "$FLEET_STATE_DIR/dispatch"/*.json
    at_cap review-engine-83; live 83 fleet:changes-made "$holder"
    write_slice sonnet-reviewer '{"candidate_prs":[{"number":83,"repo":"engine","labels":[]}]}'
    out=$(live_tick sonnet-reviewer 1 sonnet)
    assert_contains "$out" "review:engine:83 under pool-1 refused (rc=6): live claim [$holder] holds the target" \
        "review at the cap: $holder is named"
    assert_eq "$(cat "$LIVE_POSTS")" "" "review at the cap: a PR held by $holder is not parked"
done
for holder in fleet:reviewing-linux-pool-8 fleet:planning-linux-pool-8 fleet:stewarding-linux-pool-8; do
    rm -f "$FLEET_STATE_DIR/dispatch"/*.json
    at_cap planreview-engine-85; live 85 fleet:plan-review "$holder"
    write_slice opus-reviewer '{"flagged_prs":[],"plan_review":[{"number":85,"repo":"engine","labels":[]}]}'
    out=$(live_tick opus-reviewer 1 opus)
    assert_contains "$out" "planreview:engine:85 under pool-1 refused (rc=6): live claim [$holder]" \
        "plan review at the cap: $holder is named"
    assert_eq "$(cat "$LIVE_POSTS")" "" "plan review at the cap: a plan held by $holder is not parked"
done
rm -rf "$FLEET_STATE_DIR/target-dispatch-counts" "$FLEET_STATE_DIR/dispatch"/*.json
live 81 fleet:needs-fix "old human:re-review context"; live 84 "old fleet:plan-review context"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":81,"repo":"engine","labels":[]}]}'
out=$(live_tick sonnet-reviewer 1 sonnet)
assert_contains "$out" "live verdict label [fleet:needs-fix]" "a re-review name inside another label is no re-review"
assert_eq "$(cat "$LIVE_POSTS")" "" "a re-review name inside another label: no label is written"
write_slice opus-reviewer '{"flagged_prs":[],"plan_review":[{"number":84,"repo":"engine","labels":[]}]}'
out=$(live_tick opus-reviewer 1 opus)
assert_contains "$out" "required label [fleet:plan-review] is not live" "the plan-review name inside another label is not that label"
assert_eq "$(cat "$LIVE_POSTS")" "" "the plan-review name inside another label: no label is written"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json

summarize "fleet-dispatcher live-label tests"
