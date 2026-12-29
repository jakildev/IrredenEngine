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
#   - assignment before launch (T20+): whole --dispatch-role ticks against a
#     stubbed tmux — a launch carries its pre-claimed target, a refused head
#     yields to the next class in the same tick (caught at the claim rather
#     than bounded by a turn count), all-refused stands the lane down, one launch per
#     claimable item, in-flight dedup, every lane kind's claim arm, the
#     reviewer lane's one-pane-per-PR fan-out, and dry-run's claim-free path
#   - usage-wall resume (T31b/c): the real wrap + stream on a stub claude that
#     dies at the wall re-arm the lane — from the wrap's exit, and from the
#     dispatcher's exit fold when the launching tick's own consume erased that
#     touch — the tick that finds the reserved pane in its cooldown keeps the
#     trigger, the first open tick resumes it
#
# The fable in-flight count comes from dispatch records under
# $FLEET_STATE_DIR/dispatch, same records --count-active reads.

set -euo pipefail
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
export FLEET_LOAD_AVG=0
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"

if [[ ! -x "$DISPATCHER" ]]; then
    echo "test setup: fleet-dispatcher not found at $DISPATCHER" >&2
    exit 1
fi

# PASS/FAIL, ok/bad, assert_eq and `summarize` come from the shared helper:
# its "passed: N  failed: M" line is what fleet-positive-control scores; a
# hand-rolled "PASS: n FAIL: m" tally reads as an aborted run.
# shellcheck source=scripts/fleet/tests/lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"
TMPROOT=""

cleanup() {
    [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"
}
trap cleanup EXIT

TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
mkdir -p "$FLEET_ALERTS_DIR"
export FLEET_CONF="$TMPROOT/fleet-up.conf"
# Sandbox the session sidecars too: T31's reservation-resume path reads
# <sessions>/<pane>.session.json; without this override it reads the LIVE
# ~/.fleet/sessions, mutating production state.
export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
mkdir -p "$FLEET_SESSIONS_DIR"
mkdir -p "$FLEET_STATE_DIR/projections" "$FLEET_STATE_DIR/dispatch"
touch "$FLEET_CONF"

# Pin the class table so assertions don't depend on host env.
export FLEET_MODEL_FABLE='claude-fable-5[1m]'
export FLEET_MODEL_OPUS='claude-opus-4-8[1m]'
export FLEET_MODEL_SONNET='sonnet'
export FLEET_CONCURRENCY_MODEL_FABLE=1

write_slice() {
    # $1 = role, $2 = JSON body
    printf '%s\n' "$2" > "$FLEET_STATE_DIR/projections/$1.json"
}

resolve() {
    "$DISPATCHER" --resolve-class "$1"
}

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

# --- T9+: planning pre-claim ------------------------------------------
# The dispatcher takes the planning-claim label lock itself (under the target
# pane's worktree basename) BEFORE dispatching, and hands the assignment to the
# dispatch. Exercised via the --assign hook, which runs the same
# resolve + assign_for_pane path a live tick does. fleet-claim is stubbed
# (hermetic — scripts/fleet/CLAUDE.md): grant/held/planned sets come from env,
# every invocation is logged for argv assertions.
export FLEET_CLAIM_LOG="$TMPROOT/fleet-claim.log"
# Second log, keyed <sub>\t<FLEET_DISPATCH_ID>: the pre-claim's dispatch
# identity is passed in the ENVIRONMENT, not argv, so the argv log above cannot
# see it. Separate file rather than a richer format in the first — the argv
# assertions are anchored full-line (`^claim 10 pool-1$`).
export FLEET_CLAIM_ENV_LOG="$TMPROOT/fleet-claim-env.log"
STUB_BIN="$TMPROOT/bin"; mkdir -p "$STUB_BIN"
cat > "$STUB_BIN/fleet-claim" <<'EOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$FLEET_CLAIM_LOG"
printf '%s\t%s\n' "$*" "${FLEET_DISPATCH_ID-<unset>}" >> "$FLEET_CLAIM_ENV_LOG"
repo="engine"
if [[ "${1:-}" == "--repo" ]]; then repo="$2"; shift 2; fi
sub="${1:-}"; num="${2:-}"
replan=""
[[ "${4:-}" == "--replan" ]] && replan=1
key="$repo:$num"
if [[ -n "${STUB_CAPTURE_ON_CLAIM:-}" && "$sub" != *-release && "$sub" != release ]]; then
    printf '{"pid":%s}\n' "$$" > "$FLEET_STATE_DIR/perf-capture-active.json"
fi
case "$sub" in
    *-release|release) exit 0 ;;
    reservation-role)
        printf '%s\n' "${STUB_RESERVATION_ROLE:-}"
        exit 0
        ;;
    planning-claim) ;;
    *)
        # Every other lane claim (claim / amending-claim / resolving-claim /
        # review-claim) is granted unless STUB_REFUSE names its key — the
        # assignment tests below drive refusal explicitly, and the fairness
        # ticks (T20+) need every pane's task claim to succeed.
        if [[ " ${STUB_REFUSE:-} " == *" $key "* ]]; then
            count=1
            if [[ -n "${STUB_REFUSE_COUNT_DIR:-}" ]]; then
                mkdir -p "$STUB_REFUSE_COUNT_DIR"
                count_file="$STUB_REFUSE_COUNT_DIR/${repo}-${num}"
                [[ -f "$count_file" ]] && count=$(( $(cat "$count_file") + 1 ))
                printf '%s\n' "$count" > "$count_file"
            fi
            reason="${STUB_REFUSE_REASON:-held by existing claim label}"
            if [[ -n "${STUB_REFUSE_REASON_CHANGED:-}" \
                    && $count -gt ${STUB_REFUSE_REASON_CHANGE_AFTER:-1} ]]; then
                reason="$STUB_REFUSE_REASON_CHANGED"
            fi
            printf '%s\n' "$reason" >&2
            if [[ -n "${STUB_REFUSE_UNTIL_COUNT:-}" && $count -gt $STUB_REFUSE_UNTIL_COUNT ]]; then
                exit 0
            fi
            exit 1
        fi
        exit 0
        ;;
esac
if [[ -n "$replan" ]]; then
    [[ " ${STUB_REPLAN_GRANT:-} " == *" $key "* ]] && exit 0
    exit 2
fi
[[ " ${STUB_GRANT:-} " == *" $key "* ]] && exit 0
[[ " ${STUB_PLANNED:-} " == *" $key "* ]] && exit 3
exit 1
EOF
chmod +x "$STUB_BIN/fleet-claim"
cat > "$STUB_BIN/gh" <<'WAITGH'
#!/usr/bin/env bash
[[ "$*" == "api repos/"*"/comments?per_page=100 --paginate" ]] && { echo '[]'; exit 0; }
exit 99
WAITGH
chmod +x "$STUB_BIN/gh"
export PATH="$STUB_BIN:$PATH"

plan_assign() {
    : > "$FLEET_CLAIM_LOG"; : > "$FLEET_CLAIM_ENV_LOG"
    "$DISPATCHER" --assign worker worker-9
}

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

# --- T20+: assignment before launch — whole dispatch_role ticks ---------------
# The dispatcher binds each launched pane to ONE pre-claimed item
# (assign_for_pane): a pane launches only behind a granted lane claim, two
# panes never share an item, an elected class whose candidates are all refused
# yields to the next class in the SAME tick (caught at the claim instead of
# bounded by a turn count), and a lane with nothing claimable
# consumes its trigger instead of fanning out. These run whole ticks via
# --dispatch-role against a stubbed tmux (five idle pool panes) and the
# fleet-claim stub above, which grants every lane claim unless STUB_REFUSE
# names the key.
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"; mkdir -p "$FLEET_RESERVATIONS_DIR"
export FLEET_DISPATCH_MIN_GAP_SECONDS=0     # no stagger between panes/ticks
export FLEET_DISPATCHER_CLAIM_SETTLE_SECONDS=0
export FLEET_CONCURRENCY_WORKER=5           # > the pane count, so the role cap never gates
export FLEET_SESSION="fleet-test-$$"

# Five idle pool panes, each on its own worktree. pgrep exits 1 so no pane
# reads as running a wrapper. send-keys records what each pane was sent, so
# the target= arg of every launch is assertable.
export SEND_LOG="$TMPROOT/send-keys.log"
cat > "$STUB_BIN/tmux" <<'TMUXEOF'
#!/usr/bin/env bash
sub="$1"; shift
case "$sub" in
    has-session) exit 0 ;;
    list-panes)
        if [[ -n "${STUB_TICK_SLICE_DIR:-}" ]]; then
            count_file="$STUB_TICK_SLICE_DIR/count"
            tick=1
            [[ -f "$count_file" ]] && tick=$(( $(cat "$count_file") + 1 ))
            printf '%s\n' "$tick" > "$count_file"
            cp "$STUB_TICK_SLICE_DIR/tick-$tick.json" \
                "$FLEET_STATE_DIR/projections/sonnet-reviewer.json"
        fi
        for i in 1 2 3 4 5; do printf '%%%s|pool|zsh\n' "$i"; done
        exit 0
        ;;
    display-message)
        pane=""; fmt=""
        while [[ $# -gt 0 ]]; do
            case "$1" in
                -t) pane="$2"; shift 2 ;;
                -p) fmt="$2"; shift 2 ;;
                *)  shift ;;
            esac
        done
        if [[ "$fmt" == *pane_current_path* ]]; then
            echo "/fake/worktrees/pool-${pane#%}"
        elif [[ "$fmt" == *pane_pid* ]]; then
            echo "1"
        fi
        exit 0
        ;;
    send-keys)
        printf '%s\n' "$*" >> "$SEND_LOG"
        # T31c: run the real wrap to completion inside the launching tick's
        # send-keys, the way a pane whose claude dies at the wall in under a
        # tick exits before dispatch_role reaches its trigger consume. The
        # wrap gets the exact argv the dispatcher sent: it authenticates
        # against the pane record, which carries what that argv asserts.
        if [[ -n "${STUB_WALL_WRAP_ON_PANE:-}" && "$*" == *"-t $STUB_WALL_WRAP_ON_PANE "* ]]; then
            for arg in "$@"; do
                [[ "$arg" == *fleet-dispatch-wrap* ]] || continue
                eval "wrap_argv=($arg)"
                ( cd "$STUB_WALL_WT" && PATH="$STUB_WALL_PATH" \
                    "$STUB_WALL_WRAP" "${wrap_argv[@]:1}" \
                    2>>"$STUB_WALL_LOG" >/dev/null ) || true
            done
        fi
        exit 0
        ;;
    *) exit 0 ;;
esac
TMUXEOF
chmod +x "$STUB_BIN/tmux"
cat > "$STUB_BIN/pgrep" <<'PGREPEOF'
#!/usr/bin/env bash
exit 1
PGREPEOF
chmod +x "$STUB_BIN/pgrep"

TWO_CLASS_SLICE='{"tasks_open":[
  {"issue":"#10","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"},
  {"issue":"#13","model":"sonnet","effort":null,"owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'

# Run <count> consecutive <role> ticks from a clean dispatch dir + fresh
# trigger, and print the dispatcher log (stderr) for assertion.
tick() { # $1 = role, $2 = tick count, rest = env assignments
    local role="$1" n="$2"; shift 2
    rm -f "$FLEET_STATE_DIR/dispatch"/*.json
    : > "$FLEET_CLAIM_LOG"; : > "$FLEET_CLAIM_ENV_LOG"; : > "$SEND_LOG"
    mkdir -p "$FLEET_STATE_DIR/triggers"
    : > "$FLEET_STATE_DIR/triggers/$role"
    env "$@" "$DISPATCHER" --dispatch-role "$role" "$n" 2>&1 >/dev/null
}
count_dispatches() { printf '%s\n' "$1" | grep -c 'dispatching '; }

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
assign() { : > "$FLEET_CLAIM_LOG"; : > "$FLEET_CLAIM_ENV_LOG"; "$DISPATCHER" --assign "$1" pool-3; }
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
OWNED_SLICE='{"tasks_open":[{"issue":"#10","model":"opus","effort":null,"owner":"pool-9","blocked":false}],"feedback_prs":[],"needs_plan":[]}'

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

# --- T31b: a usage-wall death mid-task resumes once the gate reopens ---------
# End to end, starting with NO trigger: the dispatcher consumed it at launch.
# The real fleet-dispatch-wrap runs from pool-2's worktree with a stub claude
# that dies at the wall the way the CLI does (a `rejected` rate_limit_event on
# stdout, exit 1), piped through the real fleet-claude-stream; the reservation
# is the kept mid-task claim. The wrap's exit must leave the edge the resume
# needs, the dispatcher must not consume it while pool-2 sits in its cooldown
# and nothing else is claimable, and the first tick after the cooldown must
# launch pool-2 — reserved panes go first — without any scout re-arm.
make_registered_wrap_fixture() {
    local wt="$1"
    mkdir -p "$wt"
    git -C "$wt" init -q
    git -C "$wt" config user.email test@example.invalid
    git -C "$wt" config user.name Test
    printf 'seed\n' > "$wt/seed"
    git -C "$wt" add seed
    git -C "$wt" commit -qm seed
}

echo "T31b: wall death mid-task -> trigger re-armed, held through the cooldown, pool-2 resumed"
WRAP="$SCRIPT_DIR/fleet-dispatch-wrap"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json "$FLEET_STATE_DIR/triggers/worker" \
    "$FLEET_STATE_DIR/rate-limit"/* "$FLEET_STATE_DIR/usage"/*.json
write_slice worker "$OWNED_SLICE"
printf '{"task":"#10","role":"worker"}\n' > "$FLEET_RESERVATIONS_DIR/pool-2.json"
# Control: with no trigger the lane does not fire at all.
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker"*) FAIL=$((FAIL+1)); echo "  FAIL: control: dispatched with no trigger: $out" ;;
    *) PASS=$((PASS+1)); echo "  ok: control: no trigger, no dispatch" ;;
esac
cat > "$STUB_BIN/claude" <<'EOF'
#!/usr/bin/env bash
printf '{"type":"rate_limit_event","rate_limit_info":{"status":"rejected","resetsAt":%s,"rateLimitType":"seven_day"}}\n' "$STUB_RESETS_AT"
printf '{"type":"result","subtype":"success","is_error":true,"api_error_status":429,"result":"You'"'"'ve hit your weekly limit"}\n'
exit 1
EOF
chmod +x "$STUB_BIN/claude"
WT2="$TMPROOT/pool-2"; make_registered_wrap_fixture "$WT2"
( cd "$WT2" && STUB_RESETS_AT=$(( $(date +%s) + 3600 )) PATH="$STUB_BIN:$SCRIPT_DIR:$PATH" \
    "$WRAP" pane-2 sonnet high worker "" live 2>"$TMPROOT/wrap-stderr.log" >/dev/null ) || true
grep -q "usage limit on worker (pane-2, rc=1)" "$TMPROOT/wrap-stderr.log" \
    && { PASS=$((PASS+1)); echo "  ok: the wrap classified the exit as the wall"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: wall not classified: $(cat "$TMPROOT/wrap-stderr.log")"; }
[[ -f "$FLEET_STATE_DIR/rate-limit/pane-2.ts" ]] \
    && { PASS=$((PASS+1)); echo "  ok: pane-2 cooldown marker written"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no pane-2 cooldown marker"; }
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the wall exit re-armed the worker trigger"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no worker trigger after the wall exit"; }
assert_eq "$("$DISPATCHER" --gate-status claude | cut -d' ' -f1)" "closed:seven_day" \
    "the real stream latched the rejection (gate closed)"
# Gate closed + pane cooling down: one tick must neither launch nor consume.
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker"*) FAIL=$((FAIL+1)); echo "  FAIL: launched into the cooldown: $out" ;;
    *) PASS=$((PASS+1)); echo "  ok: nothing launched while pool-2 cools down" ;;
esac
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: trigger kept through the cooldown tick"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: trigger consumed while the reserved pane was held: $out"; }
case "$out" in
    *"reserved pane is held"*) PASS=$((PASS+1)); echo "  ok: the hold is logged" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: hold log line missing: $out" ;;
esac
# The window resets and the cooldown elapses: the next tick resumes pool-2.
rm -f "$FLEET_STATE_DIR/rate-limit/pane-2.ts" "$FLEET_STATE_DIR/usage"/*.json
: > "$SEND_LOG"
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker -> %2"*) PASS=$((PASS+1)); echo "  ok: pool-2 resumed on the first open tick" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: pool-2 not dispatched after the gate opened: $out" ;;
esac
grep -q -- "-t %2 " "$SEND_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: the launch went to pool-2's pane"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no send-keys to %2: $(cat "$SEND_LOG")"; }
rm -f "$FLEET_RESERVATIONS_DIR/pool-2.json" "$FLEET_STATE_DIR/dispatch"/*.json \
    "$FLEET_STATE_DIR/triggers/worker" "$STUB_BIN/claude"

# --- T31c: the launching tick itself erases the wrap's re-arm ----------------
# T31b started the wrap by hand after the dispatch tick had returned. Live, a
# wall death answers within the tick: the tmux stub now runs the real wrap to
# completion inside dispatch_role's send-keys, so the wrap's trigger touch
# lands before that call's own trigger consume and is erased by it. The
# dispatcher's exit fold (cleanup_stale_dispatches, the tick top) is the
# producer that necessarily runs after the launching call returned: it must
# classify the wall from the cooldown marker and re-arm the lane, the
# cooldown tick must hold the trigger, and the first open tick resumes pool-2.
echo "T31c: wall death inside the launching tick -> exit fold re-arms, cooldown holds, pool-2 resumed"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json "$FLEET_STATE_DIR/rate-limit"/* \
    "$FLEET_STATE_DIR/usage"/*.json
write_slice worker "$OWNED_SLICE"
printf '{"task":"#10","role":"worker"}\n' > "$FLEET_RESERVATIONS_DIR/pool-2.json"
cat > "$STUB_BIN/claude" <<'EOF'
#!/usr/bin/env bash
printf '{"type":"rate_limit_event","rate_limit_info":{"status":"rejected","resetsAt":%s,"rateLimitType":"seven_day"}}\n' "$STUB_RESETS_AT"
printf '{"type":"result","subtype":"success","is_error":true,"api_error_status":429,"result":"You'"'"'ve hit your weekly limit"}\n'
exit 1
EOF
chmod +x "$STUB_BIN/claude"
export STUB_WALL_WRAP="$WRAP" STUB_WALL_WT="$WT2" STUB_WALL_PATH="$STUB_BIN:$SCRIPT_DIR:$PATH" \
    STUB_WALL_LOG="$TMPROOT/wrap-stderr-31c.log"
: > "$STUB_WALL_LOG"
: > "$FLEET_STATE_DIR/triggers/worker"
: > "$SEND_LOG"
out=$(STUB_RESERVATION_ROLE=worker STUB_WALL_WRAP_ON_PANE='%2' \
    STUB_RESETS_AT=$(( $(date +%s) + 3600 )) \
    "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker -> %2"*) PASS=$((PASS+1)); echo "  ok: the reserved pane launched" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: pool-2 not dispatched: $out" ;;
esac
grep -q "usage limit on worker (pane-2, rc=1)" "$STUB_WALL_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: the wrap died at the wall inside send-keys"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: wall not classified inside send-keys: $(cat "$STUB_WALL_LOG")"; }
[[ -f "$FLEET_STATE_DIR/rate-limit/pane-2.ts" ]] \
    && { PASS=$((PASS+1)); echo "  ok: pane-2 cooldown marker written"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no pane-2 cooldown marker"; }
# Precondition, not the contract: the launching tick's consume erased the
# wrap's touch, so what follows is exercised on a lane with no edge left.
[[ ! -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the launching tick consumed the wrap's re-arm (the race is live)"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: trigger survived the launching tick; the exit-fold re-arm is untested here: $out"; }
[[ -f "$FLEET_STATE_DIR/dispatch/pane-2.json" ]] \
    && { PASS=$((PASS+1)); echo "  ok: pane-2's dispatch record awaits the exit fold"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no pane-2 dispatch record"; }
# The exit fold: the pane is back at a shell, the marker postdates the launch.
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --complete-dispatches 2>&1 >/dev/null)
case "$out" in
    *"on %2 completed"*"verdict=quota"*) PASS=$((PASS+1)); echo "  ok: the exit fold classified the wall" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: no quota verdict for pane %2: $out" ;;
esac
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the exit fold re-armed the worker trigger"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no worker trigger after the quota exit fold: $out"; }
[[ -f "$FLEET_RESERVATIONS_DIR/pool-2.json" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the mid-task reservation is kept"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: reservation dropped by the exit fold"; }
# Gate closed + pane cooling down: the tick must neither launch nor consume.
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker"*) FAIL=$((FAIL+1)); echo "  FAIL: launched into the cooldown: $out" ;;
    *) PASS=$((PASS+1)); echo "  ok: nothing launched while pool-2 cools down" ;;
esac
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: trigger kept through the cooldown tick"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: trigger consumed while the reserved pane was held: $out"; }
# The window resets and the cooldown elapses: the next tick resumes pool-2.
rm -f "$FLEET_STATE_DIR/rate-limit/pane-2.ts" "$FLEET_STATE_DIR/usage"/*.json
: > "$SEND_LOG"
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker -> %2"*) PASS=$((PASS+1)); echo "  ok: pool-2 resumed on the first open tick" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: pool-2 not dispatched after the gate opened: $out" ;;
esac
unset STUB_WALL_WRAP STUB_WALL_WT STUB_WALL_PATH STUB_WALL_LOG
rm -f "$FLEET_RESERVATIONS_DIR/pool-2.json" "$FLEET_STATE_DIR/dispatch"/*.json \
    "$FLEET_STATE_DIR/triggers/worker" "$STUB_BIN/claude" "$FLEET_STATE_DIR/rate-limit"/*

# --- T31d: a result-only wall must close the gate before the re-armed lane fires
# The stub claude prints the wall's result text and exits 1 with NO rejected
# rate_limit_event. The exit still classifies as the wall, and on an idle
# pre-claim the exit fold releases the claim and re-arms the role — so the
# stream's result-text fallback must have latched a gate record, or the next
# tick hands the same item to a free pane and launches it into the same wall.
# Routing is on (FLEET_RUNTIMES=claude) because the per-assignment Claude gate
# check is what stops the launch; the engine root is sandboxed so the idle
# verdict reads no live worktree.
echo "T31d: wall result text with no rate_limit_event -> gate closed, released claim not re-launched"
export FLEET_RUNTIMES=claude
rm -f "$FLEET_STATE_DIR/dispatch"/*.json "$FLEET_STATE_DIR/rate-limit"/* \
    "$FLEET_STATE_DIR/usage"/*.json
write_slice worker '{"tasks_open":[{"issue":"#13","model":"sonnet","effort":null,"owner":"free","blocked":false,"repo":"engine"}],"feedback_prs":[],"needs_plan":[]}'
cat > "$STUB_BIN/claude" <<'EOF'
#!/usr/bin/env bash
printf '{"type":"result","subtype":"success","is_error":true,"api_error_status":429,"result":"You'"'"'ve hit your limit · resets 4:40pm"}\n'
exit 1
EOF
chmod +x "$STUB_BIN/claude"
WT1="$TMPROOT/pool-1"; make_registered_wrap_fixture "$WT1"
export STUB_WALL_WRAP="$WRAP" STUB_WALL_WT="$WT1" STUB_WALL_PATH="$STUB_BIN:$SCRIPT_DIR:$PATH" \
    STUB_WALL_LOG="$TMPROOT/wrap-stderr-31d.log"
: > "$STUB_WALL_LOG"
: > "$FLEET_STATE_DIR/triggers/worker"
: > "$SEND_LOG"; : > "$FLEET_CLAIM_LOG"
out=$(STUB_WALL_WRAP_ON_PANE='%1' FLEET_ENGINE_ROOT="$TMPROOT/no-engine" \
    "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker -> %1 [class=sonnet effort=high target=task:engine:13]"*)
        PASS=$((PASS+1)); echo "  ok: the task launched on pool-1 with the gate open" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: no target-bound launch: $out" ;;
esac
grep -q "usage limit on worker (pane-1, rc=1)" "$STUB_WALL_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: the wrap classified the result-only exit as the wall"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: wall not classified: $(cat "$STUB_WALL_LOG")"; }
# Precondition: no rejected event reached the stream, so the event-path
# record is absent and only the fallback can hold the gate.
[[ ! -f "$FLEET_STATE_DIR/usage/five_hour.rejected.json" && -f "$FLEET_STATE_DIR/usage/wall.rejected.json" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the stream latched the fallback record from the result text alone"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: usage dir: $(ls "$FLEET_STATE_DIR/usage" 2>/dev/null)"; }
assert_eq "$("$DISPATCHER" --gate-status claude | cut -d' ' -f1,2)" "closed:five_hour rejected" \
    "the claude gate is closed on the fallback"
# The exit fold: idle pre-claim -> claim released, role re-armed.
: > "$FLEET_CLAIM_LOG"
out=$(FLEET_ENGINE_ROOT="$TMPROOT/no-engine" "$DISPATCHER" --complete-dispatches 2>&1 >/dev/null)
case "$out" in
    *"task:engine:13: usage limit hit by pool-1 before any work — claim released"*)
        PASS=$((PASS+1)); echo "  ok: the exit fold released the idle claim" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: idle quota fold missing: $out" ;;
esac
grep -q '^release 13$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: task 13 released for another pane"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no release in the claim log: $(cat "$FLEET_CLAIM_LOG")"; }
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the exit fold re-armed the worker trigger"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no worker trigger after the quota exit fold: $out"; }
# The re-armed tick: pool-1 cools down, four panes are free and the item is
# claimable again — the closed gate must stop the launch and keep the trigger.
: > "$SEND_LOG"; : > "$FLEET_CLAIM_LOG"
out=$(FLEET_ENGINE_ROOT="$TMPROOT/no-engine" "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker"*) FAIL=$((FAIL+1)); echo "  FAIL: a free pane launched into the wall: $out" ;;
    *) PASS=$((PASS+1)); echo "  ok: no free pane launched while the fallback holds the gate" ;;
esac
[[ ! -s "$SEND_LOG" ]] \
    && { PASS=$((PASS+1)); echo "  ok: nothing sent to any pane"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: send-keys fired: $(cat "$SEND_LOG")"; }
grep -q '^claim 13 ' "$FLEET_CLAIM_LOG" \
    && { FAIL=$((FAIL+1)); echo "  FAIL: task 13 re-claimed behind the closed gate: $(cat "$FLEET_CLAIM_LOG")"; } \
    || { PASS=$((PASS+1)); echo "  ok: the item was not re-claimed"; }
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: trigger kept behind the closed gate"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: trigger consumed while the gate was closed: $out"; }
# The fallback ages out (observed_at cutoff) and the cooldown elapses: the
# item is dispatched again.
rm -f "$FLEET_STATE_DIR/rate-limit/pane-1.ts" "$FLEET_STATE_DIR/usage"/*.json
: > "$SEND_LOG"
out=$(FLEET_ENGINE_ROOT="$TMPROOT/no-engine" "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker -> %1 [class=sonnet effort=high target=task:engine:13]"*)
        PASS=$((PASS+1)); echo "  ok: the item re-launched on the first open tick" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: not re-dispatched after the fallback expired: $out" ;;
esac
unset FLEET_RUNTIMES STUB_WALL_WRAP STUB_WALL_WT STUB_WALL_PATH STUB_WALL_LOG
rm -f "$FLEET_STATE_DIR/dispatch"/*.json "$FLEET_STATE_DIR/triggers/worker" \
    "$STUB_BIN/claude" "$FLEET_STATE_DIR/rate-limit"/* "$FLEET_STATE_DIR/usage"/*.json

# --- T32+: per-target dispatch cap (the planning circuit breaker, generalized)
# gh is stubbed so park_target's label add + comment are observable.
export GH_LOG="$TMPROOT/gh.log"
cat > "$STUB_BIN/gh" <<'GHEOF'
#!/usr/bin/env bash
[[ "$*" == "api repos/"*"/comments?per_page=100 --paginate" ]] && { echo '[]'; exit 0; }
printf '%s\n' "$*" >> "$GH_LOG"
exit 0
GHEOF
chmod +x "$STUB_BIN/gh"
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


echo "T36: a Codex pin launches only after claim, with its actual model"
cat > "$STUB_BIN/codex" <<'EOF'
#!/usr/bin/env bash
echo "test stub must never launch a model" >&2
exit 99
EOF
chmod +x "$STUB_BIN/codex"
export FLEET_RUNTIMES=claude,codex
write_slice worker '{"tasks_open":[{"issue":"#910","model":"fable","owner":"free","blocked":false,"labels":["fleet:runtime-codex"]}]}'
out=$(tick worker 1)
assert_contains "$(cat "$SEND_LOG")" "gpt-6.3-astra xhigh worker" "Astra receives design-class work"
assert_contains "$(cat "$SEND_LOG")" "target=task:engine:910 codex fable" "target, provider and class reach wrapper"
assert_contains "$(<"$FLEET_STATE_DIR/dispatch/pane-1.json")" '"launch_class":"fable"' \
    "record stamps the class the wrapper's argv asserts"
assert_contains "$(cat "$FLEET_CLAIM_LOG")" "claim 910" "concrete job claimed first"

echo "T36b: launch-boundary retest uses the routed Claude model"
RETEST_NOW=2000000000
mkdir -p "$FLEET_STATE_DIR/usage"
printf '{"rateLimitType":"seven_day_opus","utilization":1,"resetsAt":%s,"observed_at":%s,"status":"rejected"}\n' \
    "$((RETEST_NOW + 86400))" "$((RETEST_NOW - 21601))" \
    > "$FLEET_STATE_DIR/usage/seven_day_opus.rejected.json"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":3074,"repo":"engine","labels":["fleet:author-codex"],"review_class":"opus"}]}'
out=$(tick sonnet-reviewer 1 FLEET_USAGE_NOW="$RETEST_NOW")
assert_contains "$(cat "$SEND_LOG")" 'claude-opus-4-8\[1m\]' \
    "review class routing selects the Opus model"
assert_contains "$out" "stamp=opus class=opus target=review:engine:3074" \
    "review dispatch names the stamp it read and the class it runs"
assert_contains "$(<"$FLEET_STATE_DIR/dispatch/pane-1.json")" \
    '"usage_retest_record":"seven_day_opus.rejected.json"' \
    "the launch-boundary gate acquires the routed model's retest"
rm -f "$FLEET_STATE_DIR/usage/seven_day_opus.rejected.json"
rm -rf "$FLEET_STATE_DIR/usage/.retest"

echo "T36b.1: empty fleet-up overrides preserve the alias model for routing"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":3074,"repo":"engine","labels":["fleet:author-codex"],"review_class":"opus"}]}'
out=$(tick sonnet-reviewer 1 FLEET_ENV_OVERRIDES=)
assert_contains "$(cat "$SEND_LOG")" 'opus\[1m\]' \
    "empty fleet-up overrides route reviews with the Opus alias"
assert_contains "$out" "stamp=opus class=opus target=review:engine:3074" \
    "empty fleet-up overrides still dispatch the stamped review"

echo "T36c: account retest on a Claude-only host claims only the launched target"
unset FLEET_RUNTIMES
printf '{"rateLimitType":"seven_day","utilization":1,"resetsAt":%s,"observed_at":%s,"status":"rejected"}\n' \
    "$((RETEST_NOW + 86400))" "$((RETEST_NOW - 21601))" \
    > "$FLEET_STATE_DIR/usage/seven_day.rejected.json"
GITHUB_NOW=$(date +%s)
for pool in core graphql; do
    printf '{"identity":"user","rateLimitType":"github_%s","utilization":0.1,"observed_at":%s,"resetsAt":%s}\n' \
        "$pool" "$GITHUB_NOW" "$((GITHUB_NOW + 3600))" \
        > "$FLEET_STATE_DIR/usage/github-user-$pool.json"
done
write_slice worker '{"tasks_open":[
  {"issue":"#10","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"},
  {"issue":"#11","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
: > "$FLEET_CLAIM_LOG"; : > "$FLEET_CLAIM_ENV_LOG"; : > "$SEND_LOG"
: > "$FLEET_STATE_DIR/triggers/worker"
out=$(FLEET_USAGE_NOW="$RETEST_NOW" FLEET_DISPATCHER_TEST_USAGE_GATE_OPEN=1 \
    "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
assert_eq "$(grep -c '^claim ' "$FLEET_CLAIM_LOG")" "1" \
    "account retest takes one target claim"
assert_eq "$(count_dispatches "$out")" "1" \
    "account retest launches exactly one pane"
assert_contains "$(<"$FLEET_STATE_DIR/dispatch/pane-1.json")" \
    '"usage_retest_record":"seven_day.rejected.json"' \
    "the launched pane owns the account retest lease"
rm -f "$FLEET_STATE_DIR/usage/seven_day.rejected.json"
rm -f "$FLEET_STATE_DIR/usage/github-user-core.json" \
    "$FLEET_STATE_DIR/usage/github-user-graphql.json"
rm -rf "$FLEET_STATE_DIR/usage/.retest"
export FLEET_RUNTIMES=claude,codex
write_slice worker '{"tasks_open":[{"issue":"#910","model":"fable","owner":"free","blocked":false,"labels":["fleet:runtime-codex"]}]}'

echo "T37: Codex cooldown preserves the trigger without taking a claim"
mkdir -p "$FLEET_STATE_DIR/runtime-cooldown"
printf '{"until":9999999999}' > "$FLEET_STATE_DIR/runtime-cooldown/codex.json"
out=$(tick worker 1)
[[ ! -s "$SEND_LOG" && ! -s "$FLEET_CLAIM_LOG" && -f "$FLEET_STATE_DIR/triggers/worker" ]]     && ok "unavailable provider neither claims nor consumes the edge"     || bad "cooldown lost the trigger or claimed work"

echo "T37b: a quota-blocked class yields to available work on the other provider"
write_slice worker '{"tasks_open":[{"issue":"#910","model":"fable","owner":"free","blocked":false,"labels":["fleet:runtime-codex"]},{"issue":"#911","model":"sonnet","owner":"free","blocked":false,"labels":["fleet:runtime-claude"]}]}'
out=$(tick worker 1)
assert_contains "$(cat "$SEND_LOG")" "target=task:engine:911 claude sonnet" "Codex quota does not starve Claude work"
write_slice worker '{"tasks_open":[{"issue":"#910","model":"fable","owner":"free","blocked":false,"labels":["fleet:runtime-codex"]}]}'
rm -f "$FLEET_STATE_DIR/runtime-cooldown/codex.json"

echo "T38: Claude-only mixed-fleet host honors a Codex pin"
export FLEET_RUNTIMES=claude
out=$(tick worker 1)
[[ ! -s "$SEND_LOG" && ! -s "$FLEET_CLAIM_LOG" ]]     && ok "pin is not silently replaced by Claude" || bad "pin bypassed"
unset FLEET_RUNTIMES

echo "T39: a closed Claude gate moves an unfixed Claude-hashed target to Codex"
# task:engine:5858 and review:engine:5860 hash to Claude; the open-gate
# control below proves it. The account window is fresh (no retest), and the
# GitHub pools are healthy, so only the Claude gate is closed.
export FLEET_RUNTIMES=claude,codex
GATE_NOW=$(date +%s)
mkdir -p "$FLEET_STATE_DIR/usage"
printf '{"rateLimitType":"seven_day","utilization":1,"resetsAt":%s,"observed_at":%s,"status":"rejected"}\n' \
    "$((GATE_NOW + 3 * 86400))" "$GATE_NOW" > "$FLEET_STATE_DIR/usage/seven_day.rejected.json"
for pool in core graphql; do
    printf '{"identity":"user","rateLimitType":"github_%s","utilization":0.1,"observed_at":%s,"resetsAt":%s}\n' \
        "$pool" "$GATE_NOW" "$((GATE_NOW + 3600))" \
        > "$FLEET_STATE_DIR/usage/github-user-$pool.json"
done
CLAUDE_HASHED_TASK='{"tasks_open":[{"issue":"#5858","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"}],"feedback_prs":[],"needs_plan":[]}'
write_slice worker "$CLAUDE_HASHED_TASK"
out=$(tick worker 1 FLEET_DISPATCHER_TEST_USAGE_GATE_OPEN=1)
assert_contains "$out" "target=task:engine:5858] runtime=codex" \
    "the Claude-hashed task launches on Codex while the Claude gate is closed"
assert_contains "$(cat "$FLEET_CLAIM_LOG")" "claim 5858 pool-1" "the task is claimed before launch"
assert_contains "$(cat "$SEND_LOG")" "target=task:engine:5858 codex opus" \
    "target, provider and class reach the wrapper"
assert_absent "$out" "claude-quota-closed" "the fall-over is not recorded as a quota wait"

echo "T39b: a fleet:runtime-claude pin still waits at the closed gate"
write_slice worker '{"tasks_open":[{"issue":"#5858","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine","labels":["fleet:runtime-claude"]}],"feedback_prs":[],"needs_plan":[]}'
out=$(tick worker 1 FLEET_DISPATCHER_TEST_USAGE_GATE_OPEN=1)
assert_eq "$(count_dispatches "$out")" "0" "the pinned task does not launch"
[[ ! -s "$SEND_LOG" && ! -s "$FLEET_CLAIM_LOG" ]] \
    && ok "the pinned task is neither claimed nor sent" || bad "the pin was claimed or sent"
assert_contains "$out" "claude-quota-closed" "the pinned wait is recorded as a quota wait"

echo "T39c: a non-worker lane falls over too"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":5860,"repo":"engine","labels":[]}]}'
out=$(tick sonnet-reviewer 1 FLEET_DISPATCHER_TEST_USAGE_GATE_OPEN=1)
assert_contains "$out" "target=review:engine:5860] runtime=codex" \
    "an unstamped review hashed to Claude launches on Codex"

echo "T39d: with the gate open the same task routes to Claude again"
rm -f "$FLEET_STATE_DIR/usage/seven_day.rejected.json"
write_slice worker "$CLAUDE_HASHED_TASK"
out=$(tick worker 1 FLEET_DISPATCHER_TEST_USAGE_GATE_OPEN=1)
assert_contains "$out" "target=task:engine:5858] runtime=claude" \
    "the open gate restores the hashed provider"
rm -f "$FLEET_STATE_DIR/usage/github-user-core.json" \
    "$FLEET_STATE_DIR/usage/github-user-graphql.json"
unset FLEET_RUNTIMES

echo "T40: capture admission preserves the trigger and releases a raced pre-claim"
write_slice worker '{"tasks_open":[{"issue":"#920","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"}],"feedback_prs":[],"needs_plan":[]}'
rm -f "$FLEET_STATE_DIR/perf-capture-active.json"
: > "$FLEET_CLAIM_LOG"; : > "$SEND_LOG"; : > "$FLEET_STATE_DIR/triggers/worker"
out=$(STUB_CAPTURE_ON_CLAIM=1 tick worker 1)
assert_contains "$(cat "$FLEET_CLAIM_LOG")" "claim 920 pool-1" \
    "the forced interleaving lets assignment win before capture publication"
assert_contains "$(cat "$FLEET_CLAIM_LOG")" "release 920" \
    "the capture recheck releases the assignment it cannot launch"
[[ ! -s "$SEND_LOG" && -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && ok "capture winner sends no model and keeps the trigger" \
    || bad "capture winner consumed the trigger or launched a model"
rm -f "$FLEET_STATE_DIR/perf-capture-active.json"

echo "T40b: a published capture gate prevents assignment"
: > "$FLEET_CLAIM_LOG"; : > "$SEND_LOG"; : > "$FLEET_STATE_DIR/triggers/worker"
printf '{"pid":%s}\n' "$$" > "$FLEET_STATE_DIR/perf-capture-active.json"
out=$(tick worker 1)
[[ ! -s "$FLEET_CLAIM_LOG" && ! -s "$SEND_LOG" && -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && ok "capture gate blocks before claim and preserves the edge" \
    || bad "published capture gate claimed, launched, or consumed the edge"
rm -f "$FLEET_STATE_DIR/perf-capture-active.json"

echo "T40c: a capture lock race preserves a pinned resume"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
: > "$FLEET_CLAIM_LOG"; : > "$SEND_LOG"; : > "$FLEET_STATE_DIR/triggers/worker"
write_slice worker "$OWNED_SLICE"
printf '{"task":"#10","role":"worker"}\n' > "$FLEET_RESERVATIONS_DIR/pool-2.json"
ADMISSION_LOCK="$FLEET_STATE_DIR/dispatch-admission.lock.d"
bash -c 'source "$1"; fleet_pid_lock_acquire "$2" "$3"' \
    capture-lock "$SCRIPT_DIR/fleet-common.sh" "$ADMISSION_LOCK" "$$"
ADMISSION_TOKEN=$(cat "$ADMISSION_LOCK/token")
out=$(STUB_RESERVATION_ROLE=worker tick worker 1)
[[ -f "$FLEET_RESERVATIONS_DIR/pool-2.json" && ! -s "$SEND_LOG" ]] \
    && ok "capture lock contention keeps the pinned session and sends no model" \
    || bad "capture lock contention abandoned the pin or launched a model"
assert_absent "$(cat "$FLEET_CLAIM_LOG")" "abandon" \
    "a transient capture race does not abandon pinned work"
bash -c 'source "$1"; fleet_pid_lock_release "$2" "$3"' \
    capture-unlock "$SCRIPT_DIR/fleet-common.sh" "$ADMISSION_LOCK" "$ADMISSION_TOKEN"
rm -f "$FLEET_RESERVATIONS_DIR/pool-2.json"

summarize "fleet-dispatcher class-dispatch tests"
