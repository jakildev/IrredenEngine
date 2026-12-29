#!/usr/bin/env bash
# Tests for how fleet-dispatcher judges a review or plan-review candidate by its
# live labels. The real fleet-claim runs over a gh stub that holds them:
#   - a candidate that no longer owes the review is refused, at the dispatch cap
#     too, and the walk goes on to the next one (T25b6)
#   - labels that clear a decline wait are judged again before the launch (T25b7)
#   - a claim that changed hands by then launches nothing (T25b8)

set -euo pipefail
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_class_dispatch.sh
source "$(dirname "$0")/lib_class_dispatch.sh"

echo "T25b6: the real claim refuses a stale review candidate and the walk goes on"
# The real fleet-claim over a gh stub holding each target's live labels, one per
# line, in $LIVE_LABELS/<N>. $LIVE_WAITS/<N> is its comment thread, and
# $LIVE_LABELS/<N>.wait the labels that replace the live ones as the decline-wait
# check reads them.
REAL_CLAIM_BIN="$TMPROOT/real-claim-bin"; mkdir -p "$REAL_CLAIM_BIN"
export LIVE_LABELS="$TMPROOT/live-labels"; mkdir -p "$LIVE_LABELS"
export LIVE_POSTS="$TMPROOT/live-posts"
export LIVE_WAITS="$TMPROOT/live-waits"; mkdir -p "$LIVE_WAITS"
ln -s "$SCRIPT_DIR/fleet-claim" "$REAL_CLAIM_BIN/fleet-claim"
cat > "$REAL_CLAIM_BIN/gh" <<'EOF'
#!/usr/bin/env bash
shopt -s extglob
emit() { awk 'BEGIN { printf "[" } { printf "%s{\"name\":\"%s\"}", (NR > 1 ? "," : ""), $0 } END { printf "]" }' "$LIVE_LABELS/$1"; }
case "${1:-} ${2:-}" in
    "issue view"|"pr view") printf '{"state":"OPEN","body":"","labels":%s}\n' "$(emit "$3")" ;;
    "issue edit")
        [[ "$6" == --remove-label ]] || exit 0
        kept=$(grep -vxF -- "$7" "$LIVE_LABELS/$3" || true)
        printf '%s' "${kept:+$kept$'\n'}" > "$LIVE_LABELS/$3" ;;
    "api repos/"*"/comments?per_page=100")
        n="${2#*/issues/}"; cat "$LIVE_WAITS/${n%%/*}" 2>/dev/null || echo '[]' ;;
    "api repos/"*"/actions/runs/9") echo '{"status":"in_progress"}' ;;
    "api repos/"*/pulls/+([0-9])|"api repos/"*/issues/+([0-9]))
        n="${2##*/}"; [[ ! -f "$LIVE_LABELS/$n.wait" ]] || mv "$LIVE_LABELS/$n.wait" "$LIVE_LABELS/$n"
        printf '{"state":"open","labels":%s}\n' "$(emit "$n")" ;;
    "api repos/"*)
        n="${2#*/issues/}"; n="${n%%/*}"; posted=""
        for arg in "$@"; do [[ "$arg" == "labels[]="* ]] && posted="${arg#labels\[\]=}"; done
        if [[ -n "$posted" ]]; then
            printf '%s\n' "$posted" >> "$LIVE_LABELS/$n"
            printf '%s %s\n' "$n" "$posted" >> "$LIVE_POSTS"
            emit "$n"
        else
            printf '[%s]\n' "$(emit "$n")"
        fi ;;
esac
EOF
chmod +x "$REAL_CLAIM_BIN/gh"
live() {  # $1 = target, $2... = its labels; one empty string = none
    local target="$1"; shift
    printf '%s' "${1:+$(printf '%s\n' "$@")$'\n'}" > "$LIVE_LABELS/$target"
}
live_tick() {  # $1 = role, $2 = ticks, $3 = first-pass review class
    : > "$LIVE_POSTS"
    tick "$1" "$2" PATH="$REAL_CLAIM_BIN:$PATH" FLEET_CLAIMS_DIR="$TMPROOT/live-claims" \
        FLEET_TEST_HOST=mac FLEET_CLAIM_NO_SLEEP=1 FLEET_RUNTIMES=claude \
        FLEET_REVIEW_FIRST_PASS_CLASS="$3"
}
# Stands for the pane's last review session releasing its claim. A claim left
# unreleased refuses the pane's next review claim.
session_over() { rm -f "$TMPROOT/live-claims/_prlabel-reviewing-pool-1"; }
for first_pass in sonnet opus; do
    live 81 fleet:needs-fix; live 82 fleet:needs-opus-recheck; live 83 ""
    write_slice sonnet-reviewer '{"candidate_prs":[
      {"number":81,"repo":"engine","labels":[]},{"number":82,"repo":"engine","labels":[]},
      {"number":83,"repo":"engine","labels":[]}]}'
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
live 81 fleet:needs-fix; live 82 fleet:needs-opus-recheck; live 84 ""; live 85 fleet:plan-review
write_slice opus-reviewer '{"flagged_prs":[{"number":81,"repo":"engine","labels":[]},{"number":82,"repo":"engine","labels":[]}],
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

echo "T25b7: the labels that clear a decline wait are judged before the launch"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":86,"repo":"engine","labels":[]}]}'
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

summarize "fleet-dispatcher live-label tests"
