#!/usr/bin/env bash
# Tests for fleet-dispatcher's assignment of work to panes:
#   - assignment before launch (T20+): whole --dispatch-role ticks against a
#     stubbed tmux — a launch carries its pre-claimed target, a refused head
#     yields to the next class in the same tick (caught at the claim rather
#     than bounded by a turn count), all-refused stands the lane down, one launch per
#     claimable item, in-flight dedup, every lane kind's claim arm, the
#     reviewer lane's one-pane-per-PR fan-out, and dry-run's claim-free path
#   - repeated refusals of a worker's candidates escalate to one alert, which
#     an idle tick keeps and a granted claim clears
#   - a lane with nothing claimable stands down, unless a reservation waits

set -euo pipefail
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_class_dispatch.sh
source "$(dirname "$0")/lib_class_dispatch.sh"

echo "T20: a launch carries its pre-claimed target; the claim precedes send-keys"
write_slice worker "$TWO_CLASS_SLICE"
out=$(tick worker 1)
case "$out" in
    *"dispatching worker -> %1 [class=opus effort=high target=task:engine:10]"*)
        PASS=$((PASS+1)); echo "  ok: opus elected, task:engine:10 assigned to the first pane" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: no target-bound opus dispatch:"; printf '%s\n' "$out" ;;
esac
grep -q '^claim 10 pool-1$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: claim taken under the pane's worktree basename"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: claim argv wrong: $(cat "$FLEET_CLAIM_LOG")"; }
grep -q 'target=task:engine:10' "$SEND_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: the pane command carries target=task:engine:10"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: send-keys lacks the target: $(cat "$SEND_LOG")"; }
grep -q '"target":"task:engine:10"' "$FLEET_STATE_DIR/dispatch/pane-1.json" \
    && { PASS=$((PASS+1)); echo "  ok: dispatch record stamped with the target"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: record lacks target: $(cat "$FLEET_STATE_DIR"/dispatch/*.json)"; }
# Provider attribution: FLEET_RUNTIMES is unset in this harness, so routing
# never runs and the launch defaults to claude — the log line and the record
# both say so, which is what fleet-health's per-runtime tally reads.
case "$out" in
    *"target=task:engine:10] runtime=claude"*)
        PASS=$((PASS+1)); echo "  ok: dispatch line names the runtime" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: dispatch line lacks runtime=:"; printf '%s\n' "$out" ;;
esac
grep -q '"runtime":"claude"' "$FLEET_STATE_DIR/dispatch/pane-1.json" \
    && { PASS=$((PASS+1)); echo "  ok: dispatch record stamped with the runtime"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: record lacks runtime: $(cat "$FLEET_STATE_DIR"/dispatch/*.json)"; }
# fleet-dispatch-wrap authenticates its pre-launch cleanup against the record:
# the agent it names and the argv class it asserts (none on an unrouted launch).
assert_contains "$(<"$FLEET_STATE_DIR/dispatch/pane-1.json")" '"agent":"pool-1"' \
    "target-bound record names the pane's worktree"
assert_absent "$(<"$FLEET_STATE_DIR/dispatch/pane-1.json")" '"launch_class"' \
    "unrouted record asserts no argv class"

echo "T21: a refused head yields to the next class in the SAME tick"
out=$(tick worker 1 STUB_REFUSE='engine:10')
case "$out" in
    *"class=opus has no claimable candidate left (1/1 refused: held by existing claim label); serving next class"*)
        PASS=$((PASS+1)); echo "  ok: re-election logged" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: no re-election line:"; printf '%s\n' "$out" ;;
esac
case "$out" in
    *"dispatching worker -> %1 [class=sonnet effort=high target=task:engine:13]"*)
        PASS=$((PASS+1)); echo "  ok: sonnet served on the first tick, not after a turn count" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: sonnet not dispatched:"; printf '%s\n' "$out" ;;
esac
assert_eq "$(count_dispatches "$out")" "1" "exactly one launch"
grep -q '^claim 10 pool-1$' "$FLEET_CLAIM_LOG" && grep -q '^claim 13 pool-1$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: the refused claim was attempted before the granted one"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: claim sequence wrong: $(cat "$FLEET_CLAIM_LOG")"; }

echo "T22: every candidate refused -> no launch, trigger consumed"
out=$(tick worker 1 STUB_REFUSE='engine:10 engine:13')
assert_eq "$(count_dispatches "$out")" "0" "nothing launched"
case "$out" in
    *"no candidate could be claimed"*"standing down"*)
        PASS=$((PASS+1)); echo "  ok: stand-down logged" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: no stand-down line:"; printf '%s\n' "$out" ;;
esac
[[ ! -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: trigger consumed (no per-tick claim re-walk)"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: trigger left standing"; }

echo "T23: one launch per claimable item — five idle panes, two opus tasks"
write_slice worker '{"tasks_open":[
  {"issue":"#10","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"},
  {"issue":"#11","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'
out=$(tick worker 1)
assert_eq "$(count_dispatches "$out")" "2" "two launches for two items (not five for five panes)"
case "$out" in
    *"target=task:engine:10]"*"target=task:engine:11]"*)
        PASS=$((PASS+1)); echo "  ok: distinct targets" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: targets not distinct:"; printf '%s\n' "$out" ;;
esac

echo "T24: an in-flight target is never handed to a second pane"
write_slice worker '{"tasks_open":[
  {"issue":"#10","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
printf '{"role":"worker","pane":"%%9","class":"opus","dispatched_at":"x","dispatched_epoch":1,"claim_marker":1,"target":"task:engine:10"}\n' \
    > "$FLEET_STATE_DIR/dispatch/pane-9.json"
: > "$FLEET_CLAIM_LOG"; : > "$FLEET_CLAIM_ENV_LOG"; : > "$FLEET_STATE_DIR/triggers/worker"
out=$("$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
assert_eq "$(count_dispatches "$out")" "0" "the only item is in flight -> nothing launched"
[[ ! -s "$FLEET_CLAIM_LOG" ]] \
    && { PASS=$((PASS+1)); echo "  ok: no claim attempted on an in-flight item"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: claim attempted: $(cat "$FLEET_CLAIM_LOG")"; }
rm -f "$FLEET_STATE_DIR/dispatch/pane-9.json"

echo "T25: every lane kind claims through its own fleet-claim arm (--assign)"
write_slice worker '{"tasks_open":[{"issue":"#7","model":"opus","owner":"free","blocked":false,"repo":"game"}],"feedback_prs":[],"needs_plan":[]}'
assert_eq "$(assign worker)" "target=task:game:7" "game task -> task:game:7"
grep -q -- '^--repo game claim 7 pool-3$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: game claim namespaced with --repo game"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: game claim argv: $(cat "$FLEET_CLAIM_LOG")"; }
write_slice worker '{"tasks_open":[{"issue":"#344","model":"sonnet","owner":"free","blocked":true,"repo":"engine","stackable_blocker_pr":{"number":397,"headRefName":"claude/324-x"}}],"feedback_prs":[],"needs_plan":[]}'
assert_eq "$(assign worker)" "target=stack:engine:344:397" "stackable blocked task -> stack target with its base PR"
grep -q -- '^claim 344 pool-3 --stackable-on 397$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: stack claim passes --stackable-on <base>"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: stack claim argv: $(cat "$FLEET_CLAIM_LOG")"; }
write_slice worker '{"tasks_open":[],"feedback_prs":[{"number":50,"repo":"engine","labels":["fleet:approved","fleet:has-nits"]}],"needs_plan":[]}'
assert_eq "$(assign worker)" "target=feedback:engine:50" "feedback PR -> feedback target"
grep -q '^amending-claim 50 pool-3$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: feedback claims via amending-claim"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: feedback claim argv: $(cat "$FLEET_CLAIM_LOG")"; }
# The pre-claim runs BEFORE fleet-dispatch-wrap mints the iteration's real
# FLEET_DISPATCH_ID, and fleet-claim stamps whatever it sees into the PR's
# ownership record. Unset would write an EMPTY id — the value that routes the
# claim onto the pane-heartbeat fallback the dispatch-keyed rule replaced, in
# exactly the window where that pane is idle and its heartbeat stale. So the
# sentinel must be on the environment of this call specifically.
grep -q $'^amending-claim 50 pool-3\tpreclaim$' "$FLEET_CLAIM_ENV_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: feedback pre-claim carries the pre-claim dispatch sentinel"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: feedback pre-claim dispatch id: $(cat "$FLEET_CLAIM_ENV_LOG")"; }
write_slice worker '{"tasks_open":[],"feedback_prs":[],"needs_plan":[],"semantic_conflict_prs":[{"number":2417,"repo":"engine","labels":["fleet:semantic-conflict"]}]}'
assert_eq "$(assign worker)" "target=conflict:engine:2417" "conflicted PR -> conflict target"
grep -q '^resolving-claim 2417 pool-3$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: conflict claims via resolving-claim"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: conflict claim argv: $(cat "$FLEET_CLAIM_LOG")"; }
write_slice worker '{"tasks_open":[],"feedback_prs":[],"needs_plan":[{"number":99,"repo":"engine","labels":[]}]}'
assert_eq "$(STUB_GRANT='engine:99' assign worker)" "target=plan:engine:99" "needs-plan issue -> plan target (the #2197 lane)"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":3074,"repo":"engine","labels":[]},{"number":12,"repo":"game","labels":[]}]}'
assert_eq "$(assign sonnet-reviewer)" "target=review:engine:3074" "sonnet-reviewer -> review target"
grep -q '^review-claim 3074 pool-3$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: reviewer claims via review-claim"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: review claim argv: $(cat "$FLEET_CLAIM_LOG")"; }
assert_eq "$(STUB_REFUSE='engine:3074' assign sonnet-reviewer)" "target=review:game:12" \
    "held PR -> the next candidate, namespaced"
write_slice opus-reviewer '{"flagged_prs":[],"plan_review":[{"number":605,"repo":"engine","labels":[]}]}'
assert_eq "$(assign opus-reviewer)" "target=planreview:engine:605" "opus-reviewer plan-review issue -> planreview target"
grep -q '^review-claim 605 pool-3$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: plan review claims the issue via review-claim"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: planreview claim argv: $(cat "$FLEET_CLAIM_LOG")"; }
assert_eq "$(assign merger)" "target=" "merger with no trigger target does not launch"

echo "T25b: a reviewer lane fans out one pane per candidate and goes quiet on an empty slice"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":3074,"repo":"engine","labels":[]},{"number":3080,"repo":"engine","labels":[]}]}'
out=$(tick sonnet-reviewer 1)
assert_eq "$(count_dispatches "$out")" "2" "two candidate PRs -> two launches (five panes idle)"
case "$out" in
    *"[target=review:engine:3074]"*"[target=review:engine:3080]"*)
        PASS=$((PASS+1)); echo "  ok: each launch carries its own PR" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: review targets:"; printf '%s\n' "$out" ;;
esac
write_slice sonnet-reviewer '{"candidate_prs":[]}'
out=$(tick sonnet-reviewer 1)
assert_eq "$(count_dispatches "$out")" "0" "empty candidate list -> no launch (the 96-no-op night)"
[[ ! -f "$FLEET_STATE_DIR/triggers/sonnet-reviewer" ]] \
    && { PASS=$((PASS+1)); echo "  ok: trigger consumed"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: trigger left standing"; }

echo "T25b2: a refusal memo is pruned after its target leaves one pick walk"
SEQUENCE_DIR="$TMPROOT/reviewer-slice-sequence"
mkdir -p "$SEQUENCE_DIR"
cat > "$SEQUENCE_DIR/tick-1.json" <<'EOF'
{"candidate_prs":[{"number":41,"repo":"engine"},{"number":42,"repo":"engine"},{"number":43,"repo":"engine"}]}
EOF
cp "$SEQUENCE_DIR/tick-1.json" "$SEQUENCE_DIR/tick-2.json"
cat > "$SEQUENCE_DIR/tick-3.json" <<'EOF'
{"candidate_prs":[{"number":42,"repo":"engine"},{"number":43,"repo":"engine"}]}
EOF
cp "$SEQUENCE_DIR/tick-3.json" "$SEQUENCE_DIR/tick-4.json"
cat > "$SEQUENCE_DIR/tick-5.json" <<'EOF'
{"candidate_prs":[{"number":41,"repo":"engine"},{"number":42,"repo":"engine"},{"number":43,"repo":"engine"}]}
EOF
cp "$SEQUENCE_DIR/tick-5.json" "$SEQUENCE_DIR/tick-6.json"
out=$(tick sonnet-reviewer 3 \
    STUB_TICK_SLICE_DIR="$SEQUENCE_DIR" \
    STUB_REFUSE='engine:41 engine:42 engine:43' \
    FLEET_DISPATCHER_CLAIM_ATTEMPTS_PER_TICK=1)
assert_eq "$(grep -c '^review-claim 41 ' "$FLEET_CLAIM_LOG")" "2" \
    "target absent for one walk is attempted again inside the TTL"
assert_eq "$(grep -c '^review-claim 42 ' "$FLEET_CLAIM_LOG")" "1" \
    "target continuously listed retains its refusal memo"

echo "T25b3: refusal diagnostics dedupe a stable reason and log a changed reason"
rm -rf "$TMPROOT/refusal-counts"
write_slice sonnet-reviewer '{"candidate_prs":[
  {"number":60,"repo":"engine"},{"number":60,"repo":"engine"},{"number":60,"repo":"engine"}]}'
out=$(tick sonnet-reviewer 1 \
    STUB_REFUSE='engine:60' \
    STUB_REFUSE_COUNT_DIR="$TMPROOT/refusal-counts" \
    STUB_REFUSE_REASON='held by fleet:reviewing-mac-pool-1' \
    STUB_REFUSE_REASON_CHANGED='held by fleet:reviewing-linux-pool-2' \
    STUB_REFUSE_REASON_CHANGE_AFTER=1 \
    FLEET_DISPATCHER_CLAIM_REFUSE_TTL=0)
assert_eq "$(printf '%s\n' "$out" | grep -c 'claim of review:engine:60')" "2" \
    "one diagnostic per distinct target and reason"
assert_contains "$out" "fleet:reviewing-mac-pool-1" "first refusal reason logged"
assert_contains "$out" "fleet:reviewing-linux-pool-2" "changed refusal reason logged"

echo "T25b4: one reviewer lane's refusal does not suppress the other"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":77,"repo":"engine"}]}'
write_slice opus-reviewer '{"flagged_prs":[{"number":77,"repo":"engine"}],"plan_review":[]}'
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
: > "$FLEET_CLAIM_LOG"; : > "$FLEET_CLAIM_ENV_LOG"; : > "$SEND_LOG"
: > "$FLEET_STATE_DIR/triggers/sonnet-reviewer"
: > "$FLEET_STATE_DIR/triggers/opus-reviewer"
out=$(STUB_REFUSE='engine:77' FLEET_DISPATCHER_CLAIM_ATTEMPTS_PER_TICK=1 \
    "$DISPATCHER" --dispatch-tick 1 2>&1 >/dev/null)
assert_eq "$(grep -c '^review-claim 77 ' "$FLEET_CLAIM_LOG")" "2" \
    "sonnet and opus walks each attempt the shared target"

echo "T25b5: worker refusal walks report, escalate, survive idle ticks, and clear on grant"
STALE_REASON=$'clone stale\nroot behind\nrun fleet-up\n   git -C /tmp/x merge --ff-only origin/master   (or rerun fleet-up)'
write_slice worker '{"tasks_open":[
  {"issue":"#10","model":"opus","owner":"free","blocked":false,"repo":"engine"},
  {"issue":"#11","model":"opus","owner":"free","blocked":false,"repo":"engine"},
  {"issue":"#12","model":"sonnet","owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'
out=$(tick worker 1 STUB_REFUSE='engine:10 engine:11 engine:12' STUB_REFUSE_REASON="$STALE_REASON")
assert_contains "$out" "class=opus has no claimable candidate left (2/2 refused: git -C /tmp/x merge --ff-only origin/master (or rerun fleet-up)); serving next class" \
    "worker election line names the dominant normalized refusal"
assert_contains "$out" "no candidate could be claimed (class=sonnet) (3/3 refused:" \
    "worker terminal line carries the refusal summary"

rm -f "$FLEET_ALERTS_DIR/dispatch-gate-worker"
out=$(tick worker 3 STUB_REFUSE='engine:10 engine:11 engine:12' STUB_REFUSE_REASON="$STALE_REASON" \
    FLEET_DISPATCHER_TEST_REARM=1)
if [[ -f "$FLEET_ALERTS_DIR/dispatch-gate-worker" ]]; then
    assert_contains "$(<"$FLEET_ALERTS_DIR/dispatch-gate-worker")" \
        "reason=claim-refused: git -C /tmp/x merge --ff-only origin/master (or rerun fleet-up) count=3" \
        "default-TTL memo skips still escalate the repeated refusal"
else
    bad "default-TTL memo skips still escalate the repeated refusal"
    printf '%s\n' "$out"
fi

rm -rf "$TMPROOT/refusal-counts" "$FLEET_ALERTS_DIR/dispatch-gate-worker"
out=$(tick worker 4 STUB_REFUSE='engine:10 engine:11 engine:12' STUB_REFUSE_REASON="$STALE_REASON" \
    STUB_REFUSE_COUNT_DIR="$TMPROOT/refusal-counts" STUB_REFUSE_UNTIL_COUNT=3 \
    FLEET_DISPATCHER_CLAIM_REFUSE_TTL=0 FLEET_DISPATCHER_TEST_REARM=1)
[[ ! -f "$FLEET_ALERTS_DIR/dispatch-gate-worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: first granted walk clears the refusal alert"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: refusal alert survived a granted walk"; }

rm -f "$FLEET_ALERTS_DIR/dispatch-gate-worker"
out=$(tick worker 4 STUB_REFUSE='engine:10 engine:11 engine:12' STUB_REFUSE_REASON="$STALE_REASON" \
    FLEET_DISPATCHER_CLAIM_REFUSE_TTL=0 FLEET_DISPATCHER_TEST_REARM=1 \
    FLEET_DISPATCHER_TEST_NO_REARM_TICK=3)
if [[ -f "$FLEET_ALERTS_DIR/dispatch-gate-worker" ]]; then
    assert_contains "$(<"$FLEET_ALERTS_DIR/dispatch-gate-worker")" "count=3" \
        "a no-walk tick leaves the refusal streak intact"
else
    bad "a no-walk tick leaves the refusal streak intact"
    printf '%s\n' "$out"
fi

write_slice worker '{"tasks_open":[
  {"issue":"#10","model":"opus","owner":"free","blocked":false,"repo":"engine"},
  {"issue":"#11","model":"opus","owner":"free","blocked":false,"repo":"engine"},
  {"issue":"#12","model":"opus","owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'
rm -f "$FLEET_ALERTS_DIR/dispatch-gate-worker"
out=$(tick worker 3 STUB_REFUSE='engine:10 engine:11 engine:12' STUB_REFUSE_REASON="$STALE_REASON" \
    FLEET_DISPATCHER_CLAIM_ATTEMPTS_PER_TICK=1 FLEET_DISPATCHER_TEST_REARM=1)
assert_contains "$(<"$FLEET_ALERTS_DIR/dispatch-gate-worker")" \
    "reason=claim-refused: git -C /tmp/x merge --ff-only origin/master (or rerun fleet-up) count=3" \
    "budget and exhausted paths share one refusal streak"

echo "T25c: dry-run launches the standby path without a claim or a target"
write_slice worker "$TWO_CLASS_SLICE"
printf 'dry-run\n' > "$FLEET_STATE_DIR/dispatch-mode"
out=$(tick worker 1)
rm -f "$FLEET_STATE_DIR/dispatch-mode"
[[ ! -s "$FLEET_CLAIM_LOG" ]] \
    && { PASS=$((PASS+1)); echo "  ok: no claim in dry-run"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: dry-run claimed: $(cat "$FLEET_CLAIM_LOG")"; }
if grep -q 'target=' "$SEND_LOG"; then
    FAIL=$((FAIL+1)); echo "  FAIL: dry-run launch carries a target: $(cat "$SEND_LOG")"
else
    PASS=$((PASS+1)); echo "  ok: dry-run launch carries no target"
fi
assert_absent "$(<"$FLEET_STATE_DIR/dispatch/pane-1.json")" '"target"' \
    "targetless record carries no target"
assert_contains "$(<"$FLEET_STATE_DIR/dispatch/pane-1.json")" '"agent":"pool-1"' \
    "targetless record still names the pane's worktree"

echo "T26: --dispatch-role argument validation"
"$DISPATCHER" --dispatch-role >/dev/null 2>&1 \
    && { FAIL=$((FAIL+1)); echo "  FAIL: missing role exited zero"; } \
    || { PASS=$((PASS+1)); echo "  ok: missing role exits non-zero"; }
"$DISPATCHER" --dispatch-role worker 0 >/dev/null 2>&1 \
    && { FAIL=$((FAIL+1)); echo "  FAIL: count=0 exited zero"; } \
    || { PASS=$((PASS+1)); echo "  ok: non-positive count exits non-zero"; }

# --- T29+: idle-fallthrough gate --------------------------------------------
# A worker slice that EXISTS but routes '' (here: the only task is owned by
# another worker) must stand the lane down instead of fanning the lane
# default out to every idle pane — unless a reservation is waiting (T31), or
# the slice file is missing entirely (T30, the scout-not-up shape).

echo "T29: existing slice, nothing claimable, no reservation -> stand down"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
: > "$FLEET_STATE_DIR/triggers/worker"
write_slice worker "$OWNED_SLICE"
out=$("$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker"*) FAIL=$((FAIL+1)); echo "  FAIL: idle lane still dispatched: $out" ;;
    *) PASS=$((PASS+1)); echo "  ok: no dispatch on an unclaimable slice" ;;
esac
case "$out" in
    *"standing down"*) PASS=$((PASS+1)); echo "  ok: stand-down logged" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: stand-down log line missing: $out" ;;
esac
[[ ! -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: trigger consumed (scout re-arms on new work)"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: trigger left standing"; }

echo "T30: missing slice waits for an assignment"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json "$FLEET_STATE_DIR/projections/worker.json"
: > "$FLEET_STATE_DIR/triggers/worker"
out=$("$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker"*) FAIL=$((FAIL+1)); echo "  FAIL: launched without assignment data" ;;
    *) PASS=$((PASS+1)); echo "  ok: waits for assignment data" ;;
esac

echo "T31: a standing worker reservation keeps the '' dispatch (resume path)"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
: > "$FLEET_STATE_DIR/triggers/worker"
write_slice worker "$OWNED_SLICE"
mkdir -p "$FLEET_RESERVATIONS_DIR"
printf '{"task":"#10","role":"worker"}\n' > "$FLEET_RESERVATIONS_DIR/pool-2.json"
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker"*) PASS=$((PASS+1)); echo "  ok: reservation resume still dispatches through the gate" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: reservation resume was gated off: $out" ;;
esac
rm -f "$FLEET_RESERVATIONS_DIR/pool-2.json"

summarize "fleet-dispatcher class-dispatch tests"
