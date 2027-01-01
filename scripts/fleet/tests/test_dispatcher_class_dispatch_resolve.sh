#!/usr/bin/env bash
# Tests for fleet-dispatcher's per-task model-class resolution
# (--resolve-class, backed by resolve_worker_class + fleet_task_class.py).
#
# Covers:
#   - fable task resolves to the fable model at effort high (work default)
#   - fable cap reached -> lane serves the next non-fable task (more=1)
#   - only cap-blocked fable work -> defer (keep trigger, no dispatch)
#   - per-task Effort: override threads through to the dispatch
#   - feedback severity routing (nits-only -> sonnet beats queued tasks)
#   - semantic-conflict-only slice -> opus dispatch (step-1c pressure)
#   - empty slice -> lane-default fallthrough (class empty)
#   - non-worker role is a no-op (class empty)
#   - planning pre-claim: plan=1 election, --assign claim walk
#     (grant / held-fallthrough / exit-3 --replan / all-held / game --repo
#     namespacing / dry-run+review-only gating) against a stubbed fleet-claim
#   - FLEET_MODEL_* unset -> standalone alias-default fallback resolves each
#     class to its fleet-common.sh default (fable[1m]/opus[1m]/sonnet)
#   - per-target dispatch cap: a target at the cap is parked and the next one
#     assigned, each grant is counted, and a cap of 0 turns the breaker off
#
# The fable in-flight count comes from dispatch records under
# $FLEET_STATE_DIR/dispatch, same records --count-active reads.

set -euo pipefail
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_class_dispatch.sh
source "$(dirname "$0")/lib_class_dispatch.sh"

# --- T1: fable task -> fable model at the high work default -----------------
echo "T1: fable task resolves to fable model"
write_slice worker '{"tasks_open":[{"issue":"#10","model":"fable","effort":null,"owner":"free","blocked":false}],"feedback_prs":[],"needs_plan":[]}'
assert_eq "$(resolve worker)" \
    "class=fable model=claude-fable-5[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "uncapped fable task dispatches on fable at the high work default"

# --- T2: fable cap reached -> next non-fable task ---------------------------
echo "T2: fable cap diverts to the next class"
write_slice worker '{"tasks_open":[{"issue":"#10","model":"fable","effort":null,"owner":"free","blocked":false},{"issue":"#11","model":"opus","effort":null,"owner":"free","blocked":false}],"feedback_prs":[],"needs_plan":[]}'
printf '{"role":"worker","pane":"%%9","class":"fable","dispatched_at":"x"}\n' \
    > "$FLEET_STATE_DIR/dispatch/pane-9.json"
assert_eq "$(resolve worker)" \
    "class=opus model=claude-opus-4-8[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "capped fable skipped; opus task served; cap-blocked fable does NOT hold the trigger (more=0)"

# --- T3: only capped fable work -> defer -------------------------------------
echo "T3: only cap-blocked fable work defers"
write_slice worker '{"tasks_open":[{"issue":"#10","model":"fable","effort":null,"owner":"free","blocked":false}],"feedback_prs":[],"needs_plan":[]}'
out=$(resolve worker)
assert_eq "$out" "class= model= effort= more=0 defer=1 count= plan=0" \
    "cap-blocked fable-only slice -> defer (no lane-default burn)"
rm -f "$FLEET_STATE_DIR/dispatch/pane-9.json"

# --- T4: per-task effort override --------------------------------------------
echo "T4: Effort: override threads through"
write_slice worker '{"tasks_open":[{"issue":"#10","model":"opus","effort":"medium","owner":"free","blocked":false}],"feedback_prs":[],"needs_plan":[]}'
assert_eq "$(resolve worker)" \
    "class=opus model=claude-opus-4-8[1m] effort=medium more=0 defer=0 count=1 plan=0" \
    "task-level Effort: medium beats the class default"

# --- T5: feedback severity routing -------------------------------------------
echo "T5: nits-only feedback routes sonnet ahead of queued tasks"
write_slice worker '{"tasks_open":[{"issue":"#10","model":"opus","effort":null,"owner":"free","blocked":false}],"feedback_prs":[{"number":50,"labels":["fleet:approved","fleet:has-nits"]}],"needs_plan":[]}'
assert_eq "$(resolve worker)" \
    "class=sonnet model=sonnet effort=high more=1 defer=0 count=1 plan=0" \
    "has-nits feedback dispatches sonnet; opus task keeps the trigger"

# --- T6: empty slice -> lane default fallthrough ------------------------------
echo "T6: empty slice falls through to lane default"
write_slice worker '{"tasks_open":[],"feedback_prs":[],"needs_plan":[]}'
assert_eq "$(resolve worker)" "class= model= effort= more=0 defer=0 count= plan=0" \
    "empty slice -> lane-default dispatch (reservation-resume path)"

# --- T7: non-worker role is a no-op ------------------------------------------
echo "T7: non-worker roles skip class resolution"
assert_eq "$(resolve merger)" "class= model= effort= more=0 defer=0 count= plan=0" \
    "merger has no lane class; resolution is a no-op"

# --- T8: cross-class exclude threads through resolve_worker_class -------------
# The dispatcher's cross-class fan-out re-resolves excluding a cap-covered class.
echo "T8: --resolve-class <role> <exclude> serves the next class"
write_slice worker '{"tasks_open":[{"issue":"#10","model":"opus","effort":null,"owner":"free","blocked":false},{"issue":"#11","model":"sonnet","effort":null,"owner":"free","blocked":false}],"feedback_prs":[],"needs_plan":[]}'
assert_eq "$("$DISPATCHER" --resolve-class worker)" \
    "class=opus model=claude-opus-4-8[1m] effort=high more=1 defer=0 count=1 plan=0" \
    "no exclude -> opus elected, sonnet is 'more'"
assert_eq "$("$DISPATCHER" --resolve-class worker opus)" \
    "class=sonnet model=sonnet effort=high more=0 defer=0 count=1 plan=0" \
    "exclude opus -> sonnet served (the cross-class fan-out)"
assert_eq "$("$DISPATCHER" --resolve-class worker opus,sonnet)" \
    "class= model= effort= more=0 defer=1 count= plan=0" \
    "exclude both claimable classes -> defer (not lane-default)"

echo "T9: needs-plan slice resolves plan=1 on the elected class"
write_slice worker '{"tasks_open":[],"feedback_prs":[],"needs_plan":[{"number":99,"repo":"engine","labels":[]},{"number":120,"repo":"engine","labels":[]},{"number":7,"repo":"game","labels":[]}]}'
assert_eq "$(resolve worker)" \
    "class=opus model=claude-opus-4-8[1m] effort=xhigh more=0 defer=0 count=1 plan=1" \
    "untagged needs-plan elects opus with plan=1"

write_slice worker '{"tasks_open":[],"feedback_prs":[],"needs_plan":[{"number":99,"repo":"engine","labels":["fleet:fable"]}]}'
assert_eq "$(resolve worker)" \
    "class=fable model=claude-fable-5[1m] effort=xhigh more=0 defer=0 count=1 plan=1" \
    "fleet:fable needs-plan elects fable with plan=1"

write_slice worker '{"tasks_open":[],"feedback_prs":[],"needs_plan":[{"number":99,"repo":"engine","labels":[],"model":"fable"}]}'
assert_eq "$(resolve worker)" \
    "class=fable model=claude-fable-5[1m] effort=xhigh more=0 defer=0 count=1 plan=1" \
    "unlabelled needs-plan declaring Model: fable elects fable with plan=1"

# Restore the three-issue untagged slice T10/T11 walk for their claim candidates.
write_slice worker '{"tasks_open":[],"feedback_prs":[],"needs_plan":[{"number":99,"repo":"engine","labels":[]},{"number":120,"repo":"engine","labels":[]},{"number":7,"repo":"game","labels":[]}]}'

echo "T10: assignment granted on the first candidate, claimed under the agent"
assert_eq "$(STUB_GRANT='engine:99' plan_assign)" "target=plan:engine:99" \
    "first candidate claim granted -> assigned"
grep -q '^planning-claim 99 worker-9$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: claim ran under the pane worktree basename"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: claim argv wrong: $(cat "$FLEET_CLAIM_LOG")"; }

echo "T11: held candidate falls through to the next line (lost race != burned dispatch)"
assert_eq "$(STUB_GRANT='engine:120' plan_assign)" "target=plan:engine:120" \
    "engine:99 held elsewhere (exit 1) -> engine:120 assigned"

echo "T12: exit-3 + live needs-plan retries with --replan and assigns"
assert_eq "$(STUB_PLANNED='engine:99' STUB_REPLAN_GRANT='engine:99' plan_assign)" "target=plan:engine:99" \
    "stale-slice/plan-review re-plan state -> assigned via --replan"
grep -q '^planning-claim 99 worker-9 --replan$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: --replan retry issued"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no --replan retry: $(cat "$FLEET_CLAIM_LOG")"; }

echo "T13: exit-3 then replan exit-2 (genuinely done) -> next line"
assert_eq "$(STUB_PLANNED='engine:99' STUB_GRANT='engine:120' plan_assign)" "target=plan:engine:120" \
    "already-planned candidate skipped; next line assigned"

echo "T14: all candidates held/planned -> no assignment"
assert_eq "$(plan_assign)" "target=" \
    "every claim refused -> target= (the lane stands down)"

echo "T15: game-repo candidate claims with --repo game before the subcommand"
assert_eq "$(STUB_GRANT='game:7' plan_assign)" "target=plan:game:7" \
    "engine lines held -> game line assigned"
grep -q -- '^--repo game planning-claim 7 worker-9$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: game claim namespaced with --repo game"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: game claim argv wrong: $(cat "$FLEET_CLAIM_LOG")"; }

echo "T16: dry-run / review-only never pre-claim"
printf 'dry-run\n' > "$FLEET_STATE_DIR/dispatch-mode"
assert_eq "$(STUB_GRANT='engine:99' plan_assign)" "target=" \
    "dry-run mode -> no assignment"
[[ ! -s "$FLEET_CLAIM_LOG" ]] \
    && { PASS=$((PASS+1)); echo "  ok: no fleet-claim call in dry-run"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: dry-run still called fleet-claim: $(cat "$FLEET_CLAIM_LOG")"; }
printf 'review-only\n' > "$FLEET_STATE_DIR/dispatch-mode"
assert_eq "$(STUB_GRANT='engine:99' plan_assign)" "target=" \
    "review-only mode -> no assignment"
rm -f "$FLEET_STATE_DIR/dispatch-mode"

echo "T17: a target-carrying dispatch command appends the 7th target= arg"
# build_dispatch_command is exercised via --print-dispatch-command for the
# 6-arg (no assignment) shape; the 7-arg shape is asserted through the log of
# a live-shaped assignment (T20) + the wrap-side export test
# (test_dispatch_wrap_session.sh). Here: no assignment -> 6 args, no target=.
out=$("$DISPATCHER" --print-dispatch-command worker pane-3)
case "$out" in
    *" target="*) FAIL=$((FAIL+1)); echo "  FAIL: unassigned dispatch carries target=: $out" ;;
    *) PASS=$((PASS+1)); echo "  ok: unassigned dispatch has no target= arg" ;;
esac

# --- T18: semantic-conflict-only slice dispatches opus -----------------------
# The starvation shape end-to-end: no feedback, no claimable tasks, no
# needs-plan — just a conflicted PR the scout surfaced. The lane must elect
# opus (role-worker step 1c is opus+-only), not defer and not fall through to
# the lane default (a sonnet iteration skips step 1c by design).
echo "T18: semantic-conflict-only slice dispatches opus (step-1c pressure)"
write_slice worker '{"tasks_open":[],"feedback_prs":[],"needs_plan":[],"semantic_conflict_prs":[{"number":2417,"repo":"engine","labels":["fleet:semantic-conflict"]}]}'
assert_eq "$(resolve worker)" \
    "class=opus model=claude-opus-4-8[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "conflicted PR alone elects opus with count=1"

# --- T19: FLEET_MODEL_* unset -> fleet-common.sh alias-default fallback -------
# T1-T18 pin FLEET_MODEL_FABLE/OPUS/SONNET, so the
# ${FLEET_MODEL_*:-...} arms in fleet-dispatcher's standalone model resolution
# always short-circuit and the alias-default fallback never runs. Unset the
# whole table — plus the pre-class legacy OPUS_MODEL/SONNET_MODEL fallthroughs —
# so each class resolves THROUGH the fallback to the fleet-common.sh alias
# default (FLEET_FABLE_CANDIDATES_DEFAULT[0] / FLEET_{OPUS,SONNET}_CLASS_DEFAULT).
# solo-architect's MODEL= line uses the byte-identical fable expansion;
# test_solo_architect_model.sh covers that consumer end-to-end.
echo "T19: FLEET_MODEL_* unset resolves to fleet-common.sh alias defaults"
resolve_unpinned() { # $1 = task model class
    write_slice worker "{\"tasks_open\":[{\"issue\":\"#10\",\"model\":\"$1\",\"effort\":null,\"owner\":\"free\",\"blocked\":false}],\"feedback_prs\":[],\"needs_plan\":[]}"
    env -u FLEET_MODEL_FABLE -u FLEET_MODEL_OPUS -u FLEET_MODEL_SONNET \
        -u OPUS_MODEL -u SONNET_MODEL "$DISPATCHER" --resolve-class worker
}
assert_eq "$(resolve_unpinned fable)" \
    "class=fable model=fable[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "unpinned fable resolves to FLEET_FABLE_CANDIDATES_DEFAULT[0]=fable[1m]"
assert_eq "$(resolve_unpinned opus)" \
    "class=opus model=opus[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "unpinned opus resolves to FLEET_OPUS_CLASS_DEFAULT=opus[1m]"
assert_eq "$(resolve_unpinned sonnet)" \
    "class=sonnet model=sonnet effort=high more=0 defer=0 count=1 plan=0" \
    "unpinned sonnet resolves to FLEET_SONNET_CLASS_DEFAULT=sonnet"

# --- T32+: per-target dispatch cap (the planning circuit breaker, generalized)
# gh is stubbed so park_target's label add + comment are observable.
stub_gh
COUNTS_DIR="$FLEET_STATE_DIR/target-dispatch-counts"
write_slice worker '{"tasks_open":[],"feedback_prs":[],"needs_plan":[{"number":99,"repo":"engine","labels":[]},{"number":120,"repo":"engine","labels":[]}]}'

echo "T32: candidate at the cap is parked and the next line assigned"
rm -rf "$COUNTS_DIR"; mkdir -p "$COUNTS_DIR"; : > "$GH_LOG"
printf '2' > "$COUNTS_DIR/plan-engine-99"
assert_eq "$(FLEET_TARGET_DISPATCH_CAP=2 STUB_GRANT='engine:120' plan_assign)" "target=plan:engine:120" \
    "plan:engine:99 at cap -> parked, engine:120 assigned"
# Park semantics: ADD fleet:needs-human only — fleet:needs-plan stays
# on (re-entry = the human removing the park label).
grep -q 'api repos/jakildev/IrredenEngine/issues/99/labels --method POST -f labels\[\]=fleet:needs-human' "$GH_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: parked by adding fleet:needs-human"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: park label add missing: $(cat "$GH_LOG")"; }
grep -q 'needs-plan' "$GH_LOG" \
    && { FAIL=$((FAIL+1)); echo "  FAIL: park touched fleet:needs-plan (must stay per #3034): $(cat "$GH_LOG")"; } \
    || { PASS=$((PASS+1)); echo "  ok: fleet:needs-plan kept (the #3034 contract)"; }
grep -q 'api repos/jakildev/IrredenEngine/issues/99/comments -f body=Dispatch circuit breaker: 2 dispatches of `plan:engine:99`' "$GH_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: park comment posted, naming the target and count"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: park comment missing: $(cat "$GH_LOG")"; }
[[ ! -f "$COUNTS_DIR/plan-engine-99" ]] \
    && { PASS=$((PASS+1)); echo "  ok: parked target's counter cleared"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: counter left after park"; }

echo "T33: a granted assignment increments the per-target counter"
rm -rf "$COUNTS_DIR"; : > "$GH_LOG"
assert_eq "$(STUB_GRANT='engine:99' plan_assign)" "target=plan:engine:99" "assignment granted"
assert_eq "$(cat "$COUNTS_DIR/plan-engine-99" 2>/dev/null)" "1" "counter recorded one dispatch"
assert_eq "$(STUB_GRANT='engine:99' plan_assign)" "target=plan:engine:99" "second assignment granted"
assert_eq "$(cat "$COUNTS_DIR/plan-engine-99" 2>/dev/null)" "2" "counter incremented"
[[ ! -s "$GH_LOG" ]] \
    && { PASS=$((PASS+1)); echo "  ok: no gh call below the cap"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: gh called below the cap: $(cat "$GH_LOG")"; }

echo "T34: FLEET_TARGET_DISPATCH_CAP=0 disables the breaker"
rm -rf "$COUNTS_DIR"; mkdir -p "$COUNTS_DIR"; : > "$GH_LOG"
printf '99' > "$COUNTS_DIR/plan-engine-99"
assert_eq "$(FLEET_TARGET_DISPATCH_CAP=0 STUB_GRANT='engine:99' plan_assign)" "target=plan:engine:99" \
    "cap=0 -> assignment proceeds regardless of count"
[[ ! -s "$GH_LOG" ]] \
    && { PASS=$((PASS+1)); echo "  ok: cap=0 never parks"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: cap=0 still called gh: $(cat "$GH_LOG")"; }

echo "T35: a task target is capped the same way — parked on its issue, the next task assigned"
rm -rf "$COUNTS_DIR"; mkdir -p "$COUNTS_DIR"; : > "$GH_LOG"
write_slice worker '{"tasks_open":[{"issue":"#7","model":"opus","owner":"free","blocked":false,"repo":"game"},{"issue":"#8","model":"opus","owner":"free","blocked":false,"repo":"game"}],"feedback_prs":[],"needs_plan":[]}'
printf '3' > "$COUNTS_DIR/task-game-7"
assert_eq "$(FLEET_TARGET_DISPATCH_CAP=3 assign worker)" "target=task:game:8" \
    "task:game:7 at cap -> parked, task:game:8 assigned"
grep -q 'api repos/jakildev/irreden/issues/7/labels --method POST -f labels\[\]=fleet:needs-human' "$GH_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: task parked on its own repo's issue"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: task park label add missing: $(cat "$GH_LOG")"; }
grep -q -- '--repo game claim 7 pool-3' "$FLEET_CLAIM_LOG" \
    && { FAIL=$((FAIL+1)); echo "  FAIL: capped task was still claimed: $(cat "$FLEET_CLAIM_LOG")"; } \
    || { PASS=$((PASS+1)); echo "  ok: capped task never reaches fleet-claim"; }
assert_eq "$(cat "$COUNTS_DIR/task-game-8" 2>/dev/null)" "1" "the assigned task's counter started"
rm -rf "$COUNTS_DIR"

summarize "fleet-dispatcher class-resolution tests"
