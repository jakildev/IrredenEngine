#!/usr/bin/env bash

set -euo pipefail
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_class_dispatch.sh
source "$(dirname "$0")/lib_class_dispatch.sh"
source "$(dirname "$0")/lib_class_dispatch_live_labels.sh"

echo "T25b7: the labels that clear a decline wait are judged before the launch"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":86,"repo":"engine","labels":[],"headRefOid":"one","baseRefName":"master","review_since":1000}]}'
write_slice opus-reviewer '{"flagged_prs":[],"plan_review":[{"number":87,"repo":"engine","labels":[]}]}'
waited() {  # $1 = lane, $2 = kind, $3 = number, $4 = the target's one label, $5... = its labels from the wait check on
    local lane="$1" kind="$2" label="$4"; num="$3"; shift 4
    rm -rf "$FLEET_STATE_DIR/target-dispatch-counts" "$FLEET_STATE_DIR/dispatch"/*.json
    session_over
    live "$num" "$label"; live "$num.wait" "$@"
    jq -cn --arg date "$(date -u +%FT%TZ)" --arg lane "$lane" --arg label "$label" --arg line "$kind:engine:$num" \
        '[{id:1,user:{login:"jakildev"},created_at:$date,body:"declined: \($lane)/opus @mac-pool-2 [wait-run 9] hold\nfleet-wait \([$line,[$label | select(. != "")]] | tojson)"}]' \
        > "$LIVE_WAITS/$num"
    out=$(live_tick "$lane" 1 opus)
    charge=$(cat "$FLEET_STATE_DIR/target-dispatch-counts/$kind-engine-$num" 2>/dev/null || echo 0)
}
refused_after_wait() {  # $1 = reason
    assert_eq "$(grep ' claim of ' <<< "$out" | grep -cF "$1")" "1" "$1: named once"
    assert_eq "$(count_dispatches "$out")$charge" "00" "$1: no launch and no charge"
    assert_absent "$(cat "$LIVE_LABELS/$num")" "$OWN_CLAIM" "$1: the provisional claim is released"
    [[ ! -e "$TMPROOT/live-claims/_prlabel-reviewing-pool-1" ]] \
        && ok "$1: the local claim marker is cleared" || bad "$1: the local claim marker is cleared"
}
OWN_CLAIM=fleet:reviewing-mac-pool-1 OTHER_CLAIM=fleet:reviewing-linux-pool-8
waited sonnet-reviewer review 86 "" "$OWN_CLAIM"
assert_eq "$(count_dispatches "$out")$charge" "00" "review: unchanged labels leave the wait standing"
waited sonnet-reviewer review 86 "" fleet:needs-fix "$OWN_CLAIM"
refused_after_wait "live verdict label [fleet:needs-fix] and no re-review label"
waited sonnet-reviewer review 86 "" fleet:changes-made "$OWN_CLAIM" fleet:amending-linux-pool-8
refused_after_wait "live label [fleet:amending-linux-pool-8] bars review"
waited sonnet-reviewer review 86 "" fleet:changes-made "$OWN_CLAIM"
assert_eq "$(count_dispatches "$out")$charge" "11" "review: a change that still owes the review launches once"
waited opus-reviewer planreview 87 fleet:plan-review fleet:plan-review "$OWN_CLAIM"
assert_eq "$(count_dispatches "$out")$charge" "00" "plan review: unchanged labels leave the wait standing"
waited opus-reviewer planreview 87 fleet:plan-review fleet:queued "$OWN_CLAIM"
refused_after_wait "required label [fleet:plan-review] is not live"
waited opus-reviewer planreview 87 fleet:plan-review fleet:plan-review fleet:opus "$OWN_CLAIM"
assert_eq "$(count_dispatches "$out")$charge" "11" "plan review: a change that still owes the review launches once"

echo "T25b8: a claim that changed hands by the wait check launches nothing"
for owed in "sonnet-reviewer review 86 fleet:changes-made" "opus-reviewer planreview 87 fleet:plan-review"; do
    read -r lane kind num label <<< "$owed"
    was=""; [[ "$kind" == review ]] || was="$label"
    waited "$lane" "$kind" "$num" "$was" "$label" fleet:opus "$OTHER_CLAIM"
    refused_after_wait "own claim [$OWN_CLAIM] is no longer live; live claim [$OTHER_CLAIM] holds the target"
    assert_contains "$(cat "$LIVE_LABELS/$num")" "$OTHER_CLAIM" "$kind: the new holder keeps its claim"
    waited "$lane" "$kind" "$num" "$was" "$label" fleet:opus
    refused_after_wait "own claim [$OWN_CLAIM] is no longer live"
    waited "$lane" "$kind" "$num" "$was" "$label" fleet:opus "$OWN_CLAIM" "$OTHER_CLAIM"
    assert_eq "$(count_dispatches "$out")$charge" "11" "$kind: a late claimant beside the confirmed one does not stop the launch"
done
rm -rf "$LIVE_WAITS" "$LIVE_LABELS"/8[67]* "$FLEET_STATE_DIR/target-dispatch-counts" "$FLEET_STATE_DIR/dispatch"/*.json

summarize "fleet-dispatcher decline-wait tests"
