#!/usr/bin/env bash
# Tests for fleet-dispatcher's elastic per-role concurrency cap
# (FLEET_CAP_MODE=elastic|strict, default elastic).
#
# Covers, via whole --dispatch-role ticks against a stubbed tmux / pgrep /
# fleet-claim (hermetic — scripts/fleet/CLAUDE.md):
#   - a role at cap launches into a free pane when no other role is pending,
#     and the dispatch line is stamped over-cap=<cap>
#   - one free pane is held back per OTHER pending role with cap headroom
#   - the launch is refused when it would leave such a role without a pane;
#     the trigger is kept
#   - another pending role that is itself at cap reserves nothing
#   - FLEET_CAP_MODE=strict refuses over-cap regardless (env, conf, env>conf)
#   - an invalid FLEET_CAP_MODE falls back to elastic with a warning
#   - the fable cap still holds in elastic mode (cap-blocked fable defers; a
#     non-fable task is served over cap instead)
#   - a lane under cap fills its cap first, then spreads over it next tick
#   - the reservation binds an UNDER-cap lane too, across a sequential
#     multi-role tick (worker at cap, sonnet reviewer cap 4, opus reviewer
#     cap 1): every pending under-cap role still gets a pane
#   - the merger/reviewer lanes are served before the worker lane when one
#     pane is free and both are pending
#   - a hard-capped role (HARD_CAP_ROLES: epic-steward, merger) never borrows
#     over its cap in elastic mode: one steward in flight + idle panes ->
#     zero further steward launches; under cap it still launches
#   - a cap-deferred batch-lane trigger (design-answerer, epic-steward) is
#     decided only from a projection generation strictly later than the first
#     one stamped at or after the completion that freed the cap: older and
#     first-after slices hold it, a later drained one stands it down, a later
#     live one launches; a second completion restarts the wait; a target-bound
#     lane and a release with no recorded completion keep the immediate path;
#     a generation that stops changing escalates once through the gate helper
#     and the recovery clears only that cause
#   - no tick reaches gh (the per-target dispatch cap is off; a gh call is
#     a hermeticity failure, not a live write), except the merger's read of
#     its target before launch

set -euo pipefail
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME FLEET_CAP_MODE

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
export FLEET_LOAD_AVG=0
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"

if [[ ! -x "$DISPATCHER" ]]; then
    echo "SKIP: fleet-dispatcher not found at $DISPATCHER" >&2
    exit 3
fi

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
export FLEET_CONF="$TMPROOT/fleet-up.conf"
export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
export FLEET_SESSION="fleet-test-$$"
mkdir -p "$FLEET_STATE_DIR/projections" "$FLEET_STATE_DIR/dispatch" \
    "$FLEET_STATE_DIR/seen-hashes" \
    "$FLEET_STATE_DIR/triggers" "$FLEET_SESSIONS_DIR" "$FLEET_RESERVATIONS_DIR" \
    "$FLEET_ALERTS_DIR"
: > "$FLEET_CONF"

# Pin the class table so assertions don't depend on host env. cap=1 on both
# lanes under test; fable cap 1 so one in-flight fable iteration saturates it.
export FLEET_MODEL_FABLE='claude-fable-5[1m]'
export FLEET_MODEL_OPUS='claude-opus-4-8[1m]'
export FLEET_MODEL_SONNET='sonnet'
export FLEET_CONCURRENCY_MODEL_FABLE=1
export FLEET_CONCURRENCY_WORKER=1
export FLEET_CONCURRENCY_SONNET_REVIEWER=1
export FLEET_DISPATCH_MIN_GAP_SECONDS=0
export FLEET_DISPATCHER_CLAIM_SETTLE_SECONDS=0
export FLEET_DISPATCHER_BOOT_FANOUT_WINDOW_SECONDS=0
# The same two targets are granted across every case, so the per-target
# dispatch cap would trip mid-suite and park them through gh. The breaker is
# test_dispatcher_class_dispatch.sh's subject (T32-T34), not this suite's.
export FLEET_TARGET_DISPATCH_CAP=0

STUB_BIN="$TMPROOT/bin"; mkdir -p "$STUB_BIN"
export PATH="$STUB_BIN:$PATH"

# fleet-claim grants every lane claim; reservation-role answers from env.
cat > "$STUB_BIN/fleet-claim" <<'EOF'
#!/usr/bin/env bash
if [[ "${1:-}" == "--repo" ]]; then shift 2; fi
case "${1:-}" in
    reservation-role) printf '%s\n' "${STUB_RESERVATION_ROLE:-}" ;;
esac
exit 0
EOF
chmod +x "$STUB_BIN/fleet-claim"
# The merger's live read of its target is answered: open, no labels. Every other
# gh reach is refused and logged: a tick that needs GitHub is a hermeticity bug,
# asserted at the end of the suite.
export GH_LOG="$TMPROOT/gh.log"; : > "$GH_LOG"
cat > "$STUB_BIN/gh" <<'EOF'
#!/usr/bin/env bash
[[ "$*" == "api repos/"*"/comments?per_page=100 --paginate" ]] && { echo '[]'; exit 0; }
if [[ "$*" == "pr view 78 --repo jakildev/IrredenEngine --json state,labels" ]]; then
    echo '{"state":"OPEN","labels":[]}'
    exit 0
fi
printf '%s\n' "$*" >> "$GH_LOG"
exit 1
EOF
chmod +x "$STUB_BIN/gh"

# Three pool panes on their own worktrees. BUSY_PANES (space-separated ids,
# e.g. "%2 %3") report `claude` in the foreground; the rest sit at an idle
# shell. pgrep exits 1 so no idle pane reads as running a wrapper.
# BUSY_PANES_FILE, when it exists, overrides BUSY_PANES so a tick hook can
# free a pane between the ticks of one dispatcher process.
export BUSY_PANES=""
# Pool size the tmux stub reports. Three panes is enough for the
# single-role cases; the sequential multi-role case (T12) widens it.
export POOL_PANES=3
export SEND_LOG="$TMPROOT/send-keys.log"
cat > "$STUB_BIN/tmux" <<'TMUXEOF'
#!/usr/bin/env bash
sub="$1"; shift
case "$sub" in
    has-session) exit 0 ;;
    list-panes)
        busy="${BUSY_PANES:-}"
        [[ -n "${BUSY_PANES_FILE:-}" && -f "$BUSY_PANES_FILE" ]] && busy=$(<"$BUSY_PANES_FILE")
        for (( i = 1; i <= ${POOL_PANES:-3}; i++ )); do
            cmd=zsh
            [[ " $busy " == *" %$i "* ]] && cmd=claude
            printf '%%%s|pool|%s\n' "$i" "$cmd"
        done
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
            if [[ "$pane" == "%3" && -n "${DROP_DISPATCH_ON_SECOND_PANE3_LOOKUP:-}" ]]; then
                count=0
                [[ -f "$PANE3_LOOKUP_COUNT" ]] && count=$(<"$PANE3_LOOKUP_COUNT")
                count=$((count + 1))
                printf '%s\n' "$count" > "$PANE3_LOOKUP_COUNT"
                if (( count == 2 )); then
                    rm -f "$FLEET_STATE_DIR/dispatch/pane-3.json"
                fi
            fi
        elif [[ "$fmt" == *pane_pid* ]]; then
            echo "1"
        fi
        exit 0
        ;;
    send-keys) printf '%s\n' "$*" >> "$SEND_LOG"; exit 0 ;;
    *) exit 0 ;;
esac
TMUXEOF
chmod +x "$STUB_BIN/tmux"
cat > "$STUB_BIN/pgrep" <<'PGREPEOF'
#!/usr/bin/env bash
exit 1
PGREPEOF
chmod +x "$STUB_BIN/pgrep"

write_slice() { printf '%s\n' "$2" > "$FLEET_STATE_DIR/projections/$1.json"; }

# An in-flight <role> iteration of <class> on pane %<n> (worktree pool-<n>).
inflight() { # $1 = role, $2 = class, $3 = target, $4 = pane number
    printf '{"role":"%s","pane":"%%%s","class":"%s","dispatched_at":"x","dispatched_epoch":1,"claim_marker":1,"target":"%s"}\n' \
        "$1" "$4" "$2" "$3" > "$FLEET_STATE_DIR/dispatch/pane-$4.json"
}

# Fresh state for a case: no triggers, no conf, and only an in-flight worker
# on %3 — which is what holds the cap=1 worker lane AT its cap.
reset() {
    rm -f "$FLEET_STATE_DIR/dispatch"/*.json "$FLEET_STATE_DIR/triggers"/* \
        "$FLEET_STATE_DIR/projections"/*.json "$FLEET_STATE_DIR/seen-hashes"/* \
        "$FLEET_RESERVATIONS_DIR"/*.json
    : > "$FLEET_CONF"
    POOL_PANES=3
    inflight worker opus task:engine:10 3
}

# <n> consecutive worker ticks from a fresh trigger; prints the dispatcher
# log (stderr) for assertion.
tick() { # $1 = tick count, rest = env assignments
    local n="$1"; shift
    : > "$SEND_LOG"
    : > "$FLEET_STATE_DIR/triggers/worker"
    env "$@" "$DISPATCHER" --dispatch-role worker "$n" 2>&1 >/dev/null
}
# One tick of <role>, with the triggers already on disk (the caller sets
# them). Separate processes stand in for the live tick's sequential walk of
# DISPATCHED_ROLES: every cross-role signal the admission rule reads — the
# dispatch records each launch writes, the trigger files — is on disk in
# FLEET_STATE_DIR, so the second role sees exactly what it would in-process.
tick_role() { # $1 = role, rest = env assignments
    local role="$1"; shift
    env "$@" "$DISPATCHER" --dispatch-role "$role" 1 2>&1 >/dev/null
}
count_dispatches() { printf '%s\n' "$1" | grep -c 'dispatching '; }
trigger_kept() { [[ -f "$FLEET_STATE_DIR/triggers/worker" ]]; }

ONE_TASK='{"tasks_open":[
  {"issue":"#11","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'
TWO_TASKS='{"tasks_open":[
  {"issue":"#11","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"},
  {"issue":"#12","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'
OVER_CAP_LINE='dispatching worker -> %1 [class=opus effort=high target=task:engine:11 over-cap=1] runtime=claude'

echo "T1: at cap, free panes, nothing else pending -> over-cap launch"
reset
write_slice worker "$ONE_TASK"
out=$(tick 1 BUSY_PANES='%3')
assert_eq "$(count_dispatches "$out")" "1" "one launch past the cap"
assert_contains "$out" "$OVER_CAP_LINE" "dispatch line stamped over-cap=<cap> inside the bracket"
assert_absent "$out" "at concurrency cap" "no cap deferral logged"
grep -q 'target=task:engine:11' "$SEND_LOG" \
    && ok "the pane command carries the assigned target" \
    || bad "send-keys lacks the target: $(cat "$SEND_LOG")"

echo "T2: one free pane is held back per other pending under-cap role"
reset
write_slice worker "$TWO_TASKS"
: > "$FLEET_STATE_DIR/triggers/sonnet-reviewer"
out=$(tick 1 BUSY_PANES='%3')
assert_eq "$(count_dispatches "$out")" "1" "two free panes, one reserved for the reviewer -> one launch"
assert_contains "$out" "over-cap=1" "the launch that did happen is over cap"
trigger_kept && ok "worker trigger kept for the pane the reviewer leaves" \
    || bad "worker trigger consumed"

echo "T3: refused when the only free pane is reserved for a pending under-cap role"
reset
write_slice worker "$ONE_TASK"
: > "$FLEET_STATE_DIR/triggers/sonnet-reviewer"
out=$(tick 1 BUSY_PANES='%2 %3')
assert_eq "$(count_dispatches "$out")" "0" "no launch"
assert_contains "$out" \
    "worker at concurrency cap (1 >= 1); 1 free pane(s) reserved for other pending roles; deferring trigger" \
    "deferral names the reservation"
trigger_kept && ok "trigger kept for the next tick" || bad "trigger consumed"

echo "T4: a pending role that is itself at cap reserves nothing"
reset
write_slice worker "$ONE_TASK"
: > "$FLEET_STATE_DIR/triggers/sonnet-reviewer"
inflight sonnet-reviewer sonnet review:engine:3103 2
out=$(tick 1 BUSY_PANES='%2 %3')
assert_eq "$(count_dispatches "$out")" "1" "reviewer at its own cap -> worker takes the free pane"
assert_contains "$out" "$OVER_CAP_LINE" "over-cap launch into the one free pane"

echo "T5: FLEET_CAP_MODE=strict (env) refuses over-cap regardless"
reset
write_slice worker "$ONE_TASK"
out=$(tick 1 BUSY_PANES='%3' FLEET_CAP_MODE=strict)
assert_eq "$(count_dispatches "$out")" "0" "no launch under strict"
assert_contains "$out" "worker at concurrency cap (1 >= 1); deferring trigger" "ceiling deferral logged"
assert_absent "$out" "reserved for other pending roles" "strict never reasons about reservations"
trigger_kept && ok "trigger kept" || bad "trigger consumed"

echo "T6: FLEET_CAP_MODE=strict from the conf file"
reset
write_slice worker "$ONE_TASK"
printf 'FLEET_CAP_MODE=strict\n' > "$FLEET_CONF"
assert_eq "$("$DISPATCHER" --print-cap-mode)" "strict" "conf sets the mode"
out=$(tick 1 BUSY_PANES='%3')
assert_eq "$(count_dispatches "$out")" "0" "conf strict refuses the over-cap launch"

echo "T7: env FLEET_CAP_MODE beats the conf"
assert_eq "$(FLEET_CAP_MODE=elastic "$DISPATCHER" --print-cap-mode)" "elastic" "env wins over conf"
out=$(tick 1 BUSY_PANES='%3' FLEET_CAP_MODE=elastic)
assert_eq "$(count_dispatches "$out")" "1" "env elastic launches over the conf's strict"

echo "T8: default and invalid values"
reset
assert_eq "$("$DISPATCHER" --print-cap-mode)" "elastic" "unset -> elastic"
assert_eq "$(FLEET_CAP_MODE=bogus "$DISPATCHER" --print-cap-mode 2>/dev/null)" "elastic" \
    "invalid value falls back to elastic"
# `|| true`: a pre-fix dispatcher rejects the arm with a non-zero exit, and the
# positive control needs the suite to reach summarize on that ref too.
warn=$(FLEET_CAP_MODE=bogus "$DISPATCHER" --print-cap-mode 2>&1 >/dev/null) || true
assert_contains "$warn" "FLEET_CAP_MODE=bogus is not elastic|strict; falling back to elastic" \
    "invalid value is warned once at startup"

echo "T9: the fable cap still holds in elastic mode"
reset
inflight worker fable task:engine:10 3
write_slice worker '{"tasks_open":[
  {"issue":"#11","model":"fable","effort":null,"owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'
out=$(tick 1 BUSY_PANES='%3')
assert_eq "$(count_dispatches "$out")" "0" "cap-blocked fable is not launched over the role cap"
assert_contains "$out" "no claimable work (cap-blocked fable" "the fable defer is what stops it"
trigger_kept && ok "trigger kept for when the fable slot frees" || bad "trigger consumed"

echo "T10: over-cap launch serves the non-fable task while fable is capped"
reset
inflight worker fable task:engine:10 3
write_slice worker '{"tasks_open":[
  {"issue":"#11","model":"fable","effort":null,"owner":"free","blocked":false,"repo":"engine"},
  {"issue":"#12","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'
out=$(tick 1 BUSY_PANES='%3')
assert_eq "$(count_dispatches "$out")" "1" "one launch"
assert_contains "$out" "[class=opus effort=high target=task:engine:12 over-cap=1]" "opus served over cap"
assert_absent "$out" "class=fable" "fable never launched past its own cap"

echo "T11: under cap the lane fills its cap first, then spreads over it next tick"
reset
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
write_slice worker "$TWO_TASKS"
out=$(tick 2)
assert_eq "$(count_dispatches "$out")" "2" "two ticks, two launches (cap 1, three free panes)"
first=$(printf '%s\n' "$out" | grep 'dispatching ' | head -n 1) || true
second=$(printf '%s\n' "$out" | grep 'dispatching ' | tail -n 1) || true
assert_contains "$first" "dispatching worker -> %1 [class=opus effort=high target=task:engine:11] runtime=claude" \
    "first tick fills the cap slot with no over-cap stamp"
assert_contains "$second" "dispatching worker -> %2 [class=opus effort=high target=task:engine:12 over-cap=1] runtime=claude" \
    "second tick launches the next task over cap"

echo "T12: sequential multi-role tick — every pending under-cap role keeps a pane"
# The reservation is only worth what the NEXT role in the tick honours. Four
# panes: %4 holds the in-flight worker (cap 1, so that lane is at cap), %1-%3
# free. Worker, sonnet-reviewer (cap 4) and opus-reviewer (cap 1) all have a
# standing trigger, and the dispatcher walks them in that DISPATCHED_ROLES
# order. Each lane is given more claimable work than the panes it may take,
# so what bounds a launch count here is the admission rule, not the slice.
reset
POOL_PANES=4
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
inflight worker opus task:engine:10 4
write_slice worker "$TWO_TASKS"
write_slice sonnet-reviewer '{"candidate_prs":[
  {"number":3001,"repo":"engine","labels":[]},
  {"number":3002,"repo":"engine","labels":[]}]}'
write_slice opus-reviewer '{"flagged_prs":[
  {"number":3003,"repo":"engine","labels":[]}],"plan_review":[]}'
: > "$FLEET_STATE_DIR/triggers/worker"
: > "$FLEET_STATE_DIR/triggers/sonnet-reviewer"
: > "$FLEET_STATE_DIR/triggers/opus-reviewer"

out=$(tick_role worker BUSY_PANES='%4' POOL_PANES=4)
assert_eq "$(count_dispatches "$out")" "1" \
    "worker at cap takes one of three free panes (two reserved for the reviewers)"
assert_contains "$out" "over-cap=1" "the worker launch is over cap"

out=$(tick_role sonnet-reviewer BUSY_PANES='%4' POOL_PANES=4 FLEET_CONCURRENCY_SONNET_REVIEWER=4)
assert_eq "$(count_dispatches "$out")" "1" \
    "under-cap sonnet reviewer (cap 4, 2 free panes, 2 PRs) still leaves the opus reviewer a pane"
assert_absent "$out" "over-cap=" "an under-cap launch is not stamped over-cap"

out=$(tick_role opus-reviewer BUSY_PANES='%4' POOL_PANES=4)
assert_eq "$(count_dispatches "$out")" "1" \
    "the opus reviewer gets the pane the reservation held for it"

echo "T13: the under-cap clamp never falls below one pane"
# Two under-cap roles, one free pane, each reserving for the other: whoever
# the tick reaches first must still launch. Without the entitlement floor
# both defer and the pane sits idle forever.
reset
POOL_PANES=4
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
inflight worker opus task:engine:10 2
inflight worker opus task:engine:13 3
write_slice sonnet-reviewer '{"candidate_prs":[
  {"number":3001,"repo":"engine","labels":[]},
  {"number":3002,"repo":"engine","labels":[]}]}'
write_slice opus-reviewer '{"flagged_prs":[
  {"number":3003,"repo":"engine","labels":[]}],"plan_review":[]}'
: > "$FLEET_STATE_DIR/triggers/sonnet-reviewer"
: > "$FLEET_STATE_DIR/triggers/opus-reviewer"
out=$(tick_role sonnet-reviewer BUSY_PANES='%2 %3 %4' POOL_PANES=4 FLEET_CONCURRENCY_SONNET_REVIEWER=4)
assert_eq "$(count_dispatches "$out")" "1" \
    "one free pane, one other pending under-cap role -> the first role still launches"

echo "T14: the cross-role service order — one free pane, reviewer and worker both pending"
# Both lanes are under cap and both have a standing trigger; one pane is free.
# Whoever the tick reaches first takes it (T13), so the order of
# DISPATCHED_ROLES is what decides between a review and new work.
t14_setup() {
    reset
    POOL_PANES=4
    rm -f "$FLEET_STATE_DIR/dispatch"/*.json
    inflight worker opus task:engine:10 4
    write_slice worker "$ONE_TASK"
    write_slice sonnet-reviewer '{"candidate_prs":[
      {"number":3001,"repo":"engine","labels":[]}]}'
    : > "$FLEET_STATE_DIR/triggers/worker"
    : > "$FLEET_STATE_DIR/triggers/sonnet-reviewer"
}
T14_ENV=(BUSY_PANES='%2 %3 %4' POOL_PANES=4 FLEET_CONCURRENCY_WORKER=4 FLEET_CONCURRENCY_SONNET_REVIEWER=2)

# (a) walked worker-first by hand: the worker takes the pane, the reviewer
# finds none.
t14_setup
out_w=$(tick_role worker "${T14_ENV[@]}")
out_r=$(tick_role sonnet-reviewer "${T14_ENV[@]}")
assert_contains "$out_w" "dispatching worker -> %1" \
    "walked worker-first, the worker takes the only free pane"
assert_eq "$(count_dispatches "$out_r")" "0" \
    "walked worker-first, the reviewer is left without a pane"

# (b) the real tick walks DISPATCHED_ROLES: the reviewer takes the pane and
# the worker trigger waits for the next one.
t14_setup
out=$(env "${T14_ENV[@]}" "$DISPATCHER" --dispatch-tick 1 2>&1 >/dev/null)
assert_eq "$(count_dispatches "$out")" "1" \
    "the tick launches exactly one lane into the one free pane"
assert_contains "$out" "dispatching sonnet-reviewer -> %1" \
    "the shipped order hands the pane to the reviewer"
assert_absent "$out" "dispatching worker" \
    "the worker lane does not launch this tick"
trigger_kept && ok "the worker trigger is kept for the next tick" \
    || bad "the worker trigger was consumed without a launch"

echo "T15: a hard-capped role never borrows over its cap in elastic mode"
# The epic steward takes one steward-claim per umbrella for its whole
# iteration; a second steward launched over the cap finds every umbrella
# held and exits with nothing done. Same shape as T1 (at cap, free panes,
# nothing else pending), which launches the worker over its cap — the
# steward must defer instead, in the default (elastic) mode.
reset
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
inflight epic-steward opus "" 3
: > "$FLEET_STATE_DIR/triggers/epic-steward"
out=$(tick_role epic-steward BUSY_PANES='%3' FLEET_EPIC_STEWARD=1)
assert_eq "$(count_dispatches "$out")" "0" \
    "one steward running, two idle pool panes, elastic mode -> no second steward"
assert_contains "$out" \
    "epic-steward at concurrency cap (1 >= 1); hard-capped role, 2 free pane(s) not borrowed; deferring trigger" \
    "the deferral names the hard cap"
[[ -f "$FLEET_STATE_DIR/triggers/epic-steward" ]] \
    && ok "steward trigger kept for when the iteration ends" \
    || bad "steward trigger consumed"
# Strict mode holds the same line (both modes are a ceiling for this role).
out=$(tick_role epic-steward BUSY_PANES='%3' FLEET_EPIC_STEWARD=1 FLEET_CAP_MODE=strict)
assert_eq "$(count_dispatches "$out")" "0" "strict mode: still no second steward"
# The other fan-out lanes keep borrowing: the same tick shape with the
# worker at cap still launches over cap (the T1 contract is unchanged).
write_slice worker "$ONE_TASK"
inflight worker opus task:engine:10 2
out=$(tick 1 BUSY_PANES='%2 %3')
assert_eq "$(count_dispatches "$out")" "1" "the worker lane still borrows over its cap"
# Under cap the steward launches into an idle pane as before — the ceiling
# is the cap, not a stand-down.
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
: > "$FLEET_STATE_DIR/triggers/epic-steward"
out=$(tick_role epic-steward BUSY_PANES='' FLEET_EPIC_STEWARD=1)
assert_eq "$(count_dispatches "$out")" "1" "no steward in flight -> one steward launch"
assert_absent "$out" "over-cap=" "an under-cap steward launch is not stamped over-cap"

echo "T16: the merger is hard-capped too — a target line waits for the in-flight iteration"
# The merger is target-bound (one `merge:` line per launch); an over-cap
# second merger would race the first over the same PR set. Elastic mode
# with two idle panes: the second line is held, not launched.
reset
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
inflight merger "" merge:engine:77 3
write_slice merger '{"prs":[],"merger_candidates":[
  {"number":77,"repo":"engine","labels":["fleet:approved"],"signal":"needs-resolve"},
  {"number":78,"repo":"engine","labels":["fleet:approved"],"signal":"needs-resolve"}]}'
printf 'merge:engine:78\n' > "$FLEET_STATE_DIR/triggers/merger"
out=$(tick_role merger BUSY_PANES='%3')
assert_eq "$(count_dispatches "$out")" "0" "one merger in flight, idle panes, elastic -> no second merger"
assert_contains "$out" "merger at concurrency cap (1 >= 1); hard-capped role" "the merger deferral names the hard cap"
assert_eq "$(cat "$FLEET_STATE_DIR/triggers/merger" 2>/dev/null)" "merge:engine:78" "the held line is untouched"
# The line is routable: once the iteration ends the next tick launches it.
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
out=$(tick_role merger BUSY_PANES='')
assert_contains "$out" "dispatching merger -> %1 [target=merge:engine:78]" \
    "the held line launches once the cap frees (the hold was the cap, not an unroutable line)"

echo "T17: role_projection_was_suppressed consumes a deferred empty projection"
reset
inflight epic-steward opus "" 3
: > "$FLEET_STATE_DIR/triggers/epic-steward"
printf '%s\n' '4f53cda18c2baa0c' > "$FLEET_STATE_DIR/seen-hashes/epic-steward"
printf '%s\n' '4f53cda18c2baa0c' \
    > "$FLEET_STATE_DIR/seen-hashes/epic-steward.empty-suppressed"
export PANE3_LOOKUP_COUNT="$TMPROOT/pane3-lookups"
rm -f "$PANE3_LOOKUP_COUNT"
out=$(env BUSY_PANES='%3' FLEET_EPIC_STEWARD=1 \
    DROP_DISPATCH_ON_SECOND_PANE3_LOOKUP=1 \
    "$DISPATCHER" --dispatch-role epic-steward 2 2>&1 >/dev/null)
assert_eq "$(count_dispatches "$out")" "0" \
    "the deferred trigger does not launch after its projection drains"
assert_contains "$out" "epic-steward at concurrency cap" \
    "the first tick defers at the cap"
assert_contains "$out" "epic-steward: cap freed after the projection drained; standing down" \
    "the second tick consumes the stale trigger"
[[ ! -f "$FLEET_STATE_DIR/triggers/epic-steward" ]] \
    && ok "the stale steward trigger is removed" \
    || bad "the stale steward trigger remains"

echo "T18: a cap-deferred live projection still dispatches"
reset
inflight epic-steward opus "" 3
: > "$FLEET_STATE_DIR/triggers/epic-steward"
printf '%s\n' 'live-projection' > "$FLEET_STATE_DIR/seen-hashes/epic-steward"
printf '%s\n' 'empty-projection' \
    > "$FLEET_STATE_DIR/seen-hashes/epic-steward.empty-suppressed"
rm -f "$PANE3_LOOKUP_COUNT"
out=$(env BUSY_PANES='%3' FLEET_EPIC_STEWARD=1 \
    DROP_DISPATCH_ON_SECOND_PANE3_LOOKUP=1 \
    "$DISPATCHER" --dispatch-role epic-steward 2 2>&1 >/dev/null)
assert_eq "$(count_dispatches "$out")" "1" \
    "a changed projection launches once the cap frees"

# --- Cap-release freshness -----------------------------------------------
# One dispatcher process runs a whole sequence, because the completion
# boundary and the candidate generation live in its memory. Before each tick
# the hook (FLEET_DISPATCHER_TEST_TICK_HOOK) records what the previous tick
# left on disk, then applies that tick's row of the case table — clock, busy
# panes, slice; the dispatcher then runs its completion pass and the tick.
CR_NOW_FILE="$TMPROOT/cr-now"
CR_BUSY_FILE="$TMPROOT/cr-busy"
CR_OBSERVE="$TMPROOT/cr-observe.log"
CR_CASE="$TMPROOT/cr-case.sh"
CR_HOOK="$TMPROOT/cr-hook.sh"
T0=1893456000   # 2030-01-01T00:00:00Z — the completion in every sequence
cat > "$CR_HOOK" <<'HOOKEOF'
#!/usr/bin/env bash
set -euo pipefail
at() { printf '%s\n' "$1" > "$CR_NOW_FILE"; }
busy() { printf '%s\n' "$*" > "$CR_BUSY_FILE"; }
# slice <generated epoch|missing|malformed> <live|drained>: a live slice still
# lists a trigger and its seen hash differs from the empty-suppressed marker.
slice() {
    local file="${FLEET_STATE_DIR:?}/projections/$CR_ROLE.json" stamp
    local seen="${FLEET_STATE_DIR:?}/seen-hashes/$CR_ROLE"
    case "$1" in
        missing) rm -f "$file" ;;
        malformed) printf '{"generated_at":"not-a-time","triggers":[]}\n' > "$file" ;;
        *)
            stamp=$(python3 -c 'import sys, time; print(time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(int(sys.argv[1]))))' "$1")
            if [[ "$2" == live ]]; then
                printf '{"generated_at":"%s","triggers":[{"kind":"design","number":9001}]}\n' "$stamp" > "$file"
                printf 'live-%s\n' "$1" > "$seen"
            else
                printf '{"generated_at":"%s","triggers":[]}\n' "$stamp" > "$file"
                printf 'empty-projection\n' > "$seen"
            fi
            ;;
    esac
}
# The record a pane-less dispatch leaves: cleanup drops it with no completion.
paneless() {
    printf '{"role":"%s","class":"fable","dispatched_epoch":1}\n' "$CR_ROLE" \
        > "${FLEET_STATE_DIR:?}/dispatch/pane-$1.json"
}
observe() {
    local records
    records=$(find "${FLEET_STATE_DIR:?}/dispatch" -name '*.json' | wc -l | tr -d ' ')
    printf 'before-tick%s trigger=%s alert=%s records=%s\n' "$1" \
        "$([[ -f "$FLEET_STATE_DIR/triggers/$CR_ROLE" ]] && echo yes || echo no)" \
        "$([[ -f "$FLEET_ALERTS_DIR/dispatch-gate-$CR_ROLE" ]] && echo yes || echo no)" \
        "$records" >> "$CR_OBSERVE"
}
observe "$1"
source "$CR_CASE"
HOOKEOF
chmod +x "$CR_HOOK"

# cr_setup <role> <in-flight pane>...: the role at its cap with its trigger
# standing; the case table writes the slice and the seen hash.
cr_setup() {
    local role="$1" pane; shift
    reset
    rm -f "${FLEET_STATE_DIR:?}/dispatch"/*.json "${FLEET_ALERTS_DIR:?}"/* \
        "$CR_NOW_FILE" "$CR_BUSY_FILE"
    : > "$CR_OBSERVE"
    for pane in "$@"; do inflight "$role" fable "" "$pane"; done
    : > "$FLEET_STATE_DIR/triggers/$role"
    printf 'empty-projection\n' > "$FLEET_STATE_DIR/seen-hashes/$role.empty-suppressed"
}
# cr_run <role> <ticks> [env...] — the case table is already in $CR_CASE.
cr_run() {
    local role="$1" n="$2"; shift 2
    env CR_ROLE="$role" CR_CASE="$CR_CASE" CR_NOW_FILE="$CR_NOW_FILE" \
        CR_BUSY_FILE="$CR_BUSY_FILE" CR_OBSERVE="$CR_OBSERVE" \
        BUSY_PANES_FILE="$CR_BUSY_FILE" FLEET_DISPATCHER_NOW_FILE="$CR_NOW_FILE" \
        FLEET_DISPATCHER_TEST_TICK_HOOK="$CR_HOOK" \
        FLEET_DESIGN_ANSWERER=1 FLEET_EPIC_STEWARD=1 "$@" \
        "$DISPATCHER" --dispatch-role "$role" "$n" 2>&1 >/dev/null
}
observed() { grep -F "before-tick$1 " "$CR_OBSERVE" || true; }
HOLD_LINE="cap freed; holding the trigger for a projection generation fetched after the completion"
FROZEN_LINE="has not changed for"
STANDDOWN_LINE="cap freed after the projection drained; standing down"

# The standard sequence: deferred at the cap; the pane returns at T0 with an
# older live slice on disk (200s old — past the merger watchdog's 120s); then
# the first generation stamped after T0, still live because its fetch may
# predate the answer; then a later generation, drained or live per $1.
cr_hold_rows() {
    cat > "$CR_CASE" <<EOF
case "\$1" in
    1) at $((T0 - 50)); busy %3; slice $((T0 - 200)) live ;;
    2) at $T0; busy ;;
    3) at $((T0 + 30)); slice $((T0 + 20)) live ;;
    4) at $((T0 + 200)); slice $((T0 + 190)) $1 ;;
esac
EOF
}

echo "T19: design-answerer — stale and first-after slices hold; a later drained one stands down"
cr_setup design-answerer 3
cr_hold_rows drained
out=$(cr_run design-answerer 4)
assert_eq "$(count_dispatches "$out")" "0" \
    "no launch across the whole release (stale, first-after, later drained)"
assert_contains "$out" "design-answerer at concurrency cap (1 >= 1)" "tick 1 defers at the cap"
assert_contains "$out" "dispatch for design-answerer on %3 completed" "tick 2 records the completion"
assert_eq "$(printf '%s\n' "$out" | grep -cF "$HOLD_LINE")" "1" \
    "the hold is logged once, not once per held tick"
assert_contains "$(observed 3)" "trigger=yes" "a slice older than the completion holds the trigger"
assert_contains "$(observed 4)" "trigger=yes" \
    "the first slice stamped after the completion holds too, though it still lists a trigger"
assert_contains "$out" "design-answerer: $STANDDOWN_LINE" "a later drained generation stands down"
[[ ! -f "$FLEET_STATE_DIR/triggers/design-answerer" ]] \
    && ok "the drained trigger is removed" || bad "the drained trigger remains"
assert_absent "$out" "$FROZEN_LINE" "an advancing generation never reaches the gate helper"
[[ ! -f "$FLEET_ALERTS_DIR/dispatch-gate-design-answerer" ]] \
    && ok "an ordinary hold writes no standing alert" \
    || bad "an ordinary hold wrote $(cat "$FLEET_ALERTS_DIR/dispatch-gate-design-answerer")"

echo "T20: design-answerer — a later generation that is still live launches once"
cr_setup design-answerer 3
cr_hold_rows live
out=$(cr_run design-answerer 4)
assert_contains "$(observed 4)" "trigger=yes alert=no records=0" \
    "nothing launched before the later generation"
assert_eq "$(count_dispatches "$out")" "1" "the later live generation launches exactly once"
assert_contains "$out" "dispatching design-answerer -> %" "the launch is the design answerer"
assert_absent "$out" "$STANDDOWN_LINE" "a live projection is not stood down"

echo "T21: epic-steward takes the same batch-lane hold and release"
cr_setup epic-steward 3
cr_hold_rows live
out=$(cr_run epic-steward 4)
assert_contains "$(observed 4)" "trigger=yes alert=no records=0" \
    "the first slice after the completion holds the steward trigger"
assert_contains "$out" "epic-steward: $HOLD_LINE" "the steward hold goes through the shared branch"
assert_eq "$(count_dispatches "$out")" "1" "the later live generation launches the steward once"

echo "T22: a target-bound lane keeps the immediate stand-down"
# Strict mode, so the reviewer defers at its cap instead of borrowing a pane.
cr_setup opus-reviewer 3
cat > "$CR_CASE" <<EOF
case "\$1" in
    1) at $((T0 - 50)); busy %3; slice $((T0 - 200)) drained ;;
    2) at $T0; busy ;;
esac
EOF
out=$(cr_run opus-reviewer 2 FLEET_CAP_MODE=strict)
assert_contains "$out" "opus-reviewer at concurrency cap (1 >= 1); deferring trigger" "tick 1 defers at the cap"
assert_contains "$out" "dispatch for opus-reviewer on %3 completed" "the completion is observed"
assert_contains "$out" "opus-reviewer: $STANDDOWN_LINE" \
    "opus-reviewer stands down on the tick its cap frees, slice age notwithstanding"
assert_absent "$out" "$HOLD_LINE" "a target-bound lane never enters the freshness hold"

echo "T23: a release with no recorded completion keeps the immediate path"
cr_setup design-answerer 3
cat > "$CR_CASE" <<EOF
case "\$1" in
    1) at $((T0 - 50)); busy %3; slice $((T0 - 200)) drained ;;
    2) at $T0; paneless 3 ;;
esac
EOF
out=$(cr_run design-answerer 2)
assert_absent "$out" "dispatch for design-answerer on" "the pane-less record leaves with no completion"
assert_contains "$out" "design-answerer: $STANDDOWN_LINE" \
    "with no completion to order against, the drained trigger stands down at once"
assert_absent "$out" "$HOLD_LINE" "no completion, no hold"

echo "T24: a second completion restarts the wait"
# Cap 2, both slots running. %2 returns at T0 and the slice at T0+20 becomes
# the candidate; %3 returns at T0+100, so T0+120 — later than that candidate
# but only the first generation after the new completion — must hold too.
cr_setup design-answerer 2 3
cat > "$CR_CASE" <<EOF
case "\$1" in
    1) at $((T0 - 50)); busy %2 %3; slice $((T0 - 200)) live ;;
    2) at $T0; busy %3 ;;
    3) at $((T0 + 30)); slice $((T0 + 20)) live ;;
    4) at $((T0 + 100)); busy ;;
    5) at $((T0 + 150)); slice $((T0 + 120)) live ;;
    6) at $((T0 + 320)); slice $((T0 + 300)) live ;;
esac
EOF
out=$(cr_run design-answerer 6 FLEET_CONCURRENCY_DESIGN_ANSWERER=2)
assert_contains "$(observed 5)" "trigger=yes alert=no records=0" "both slots have completed by tick 5"
assert_contains "$(observed 6)" "trigger=yes alert=no records=0" \
    "a generation qualified only against the first completion does not release"
assert_eq "$(count_dispatches "$out")" "2" \
    "the generation after the second completion's candidate releases both free slots"

echo "T25: a generation that stops changing escalates once, and recovery clears it"
cr_setup design-answerer 3
cat > "$CR_CASE" <<EOF
case "\$1" in
    1) at $((T0 - 50)); busy %3; slice $((T0 - 200)) live ;;
    2) at $T0; busy ;;
    3) at $((T0 + 170)) ;;
    4) at $((T0 + 340)) ;;
    5) at $((T0 + 510)) ;;
    6) at $((T0 + 601)) ;;
    7) at $((T0 + 611)) ;;
    8) at $((T0 + 621)) ;;
    9) at $((T0 + 700)); slice $((T0 + 690)) live ;;
    10) at $((T0 + 870)); slice $((T0 + 860)) drained ;;
esac
EOF
out=$(cr_run design-answerer 10)
assert_contains "$(observed 6)" "trigger=yes alert=no" \
    "under 600s without a new generation is still an ordinary wait"
assert_eq "$(printf '%s\n' "$out" | grep -cF "$FROZEN_LINE")" "1" \
    "the frozen generation is logged once across three frozen ticks"
assert_contains "$out" "design-answerer: cap freed but its projection generation has not changed for 601s" \
    "the escalation names the frozen interval"
assert_contains "$(observed 8)" "alert=no" "two frozen ticks are under the helper's threshold"
assert_contains "$(observed 9)" "trigger=yes alert=yes" "the third frozen tick writes the standing alert"
assert_contains "$(observed 10)" "trigger=yes alert=no" "a new generation clears the freshness cause"
assert_contains "$out" "design-answerer: $STANDDOWN_LINE" "the next generation then decides the trigger"
assert_eq "$(count_dispatches "$out")" "0" "no launch while frozen, none on a drained release"

echo "T26: missing, malformed and candidate-only slices keep the trigger"
cr_setup design-answerer 3
cat > "$CR_CASE" <<EOF
case "\$1" in
    1) at $((T0 - 50)); busy %3; slice missing ;;
    2) at $T0; busy ;;
    3) at $((T0 + 300)); slice malformed ;;
    4) at $((T0 + 601)) ;;
    5) at $((T0 + 700)); slice $((T0 + 690)) live ;;
    6) at $((T0 + 1301)) ;;
    7) at $((T0 + 1311)) ;;
esac
EOF
out=$(cr_run design-answerer 7)
assert_eq "$(count_dispatches "$out")" "0" "no slice the dispatcher can order ever launches"
[[ -f "$FLEET_STATE_DIR/triggers/design-answerer" ]] \
    && ok "the trigger survives missing, malformed and candidate-only slices" \
    || bad "the trigger was consumed without a current slice"
assert_eq "$(printf '%s\n' "$out" | grep -cF "$FROZEN_LINE")" "2" \
    "one escalation for the unreadable slice, one for the candidate that never advanced"

echo "T27: the release clears only its own gate cause"
cr_setup design-answerer 3
cr_hold_rows drained
printf 'dispatch gate block: role=design-answerer reason=codex-cooldown count=3\n' \
    > "$FLEET_ALERTS_DIR/dispatch-gate-design-answerer"
out=$(cr_run design-answerer 4 FLEET_DISPATCHER_TEST_GATE_REASON=codex-cooldown)
assert_contains "$out" "design-answerer: $STANDDOWN_LINE" "the release still decides the trigger"
assert_contains "$(cat "$FLEET_ALERTS_DIR/dispatch-gate-design-answerer" 2>/dev/null)" \
    "reason=codex-cooldown" "an unrelated standing cause survives the release"

echo "T28: no tick reached gh"
assert_eq "$(wc -l < "$GH_LOG" | tr -d ' ')" "0" \
    "the suite never called gh beyond the merger's target read (every other reach is logged)"

summarize "fleet-dispatcher elastic cap tests"
