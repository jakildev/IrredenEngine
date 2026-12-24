#!/usr/bin/env bash
# Hermetic coverage for the dispatcher's host-wide Claude authentication fault.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$SCRIPT_DIR/tests/lib_assert.sh"
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"
[[ -x "$DISPATCHER" ]] || { echo "SKIP: missing $DISPATCHER" >&2; exit 3; }

TMPROOT=$(mktemp -d)
trap 'rm -rf "$TMPROOT"' EXIT
export HOME="$TMPROOT/home"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
export FLEET_CONF=/dev/null
export FLEET_DISPATCHER_TEST_AUTH=1
export FLEET_CLAUDE_AUTH_RETRY_SECS=300
export FLEET_DISPATCHER_NOW_FILE="$TMPROOT/now"
mkdir -p "$HOME" "$FLEET_STATE_DIR/dispatch" "$FLEET_STATE_DIR/rate-limit" \
    "$FLEET_STATE_DIR/target-dispatch-counts" "$FLEET_STATE_DIR/triggers" \
    "$FLEET_STATE_DIR/projections" "$FLEET_ALERTS_DIR" "$FLEET_SESSIONS_DIR"

mkdir -p "$TMPROOT/bin"
CLAIM_LOG="$TMPROOT/claim.log"
GH_LOG="$TMPROOT/gh.log"
export CLAIM_LOG GH_LOG
printf '%s\n' '#!/usr/bin/env bash' 'printf "%s\n" "$*" >> "$CLAIM_LOG"' 'exit 0' > "$TMPROOT/bin/fleet-claim"
printf '%s\n' '#!/usr/bin/env bash' 'printf "%s\n" "$*" >> "$GH_LOG"' 'exit 0' > "$TMPROOT/bin/gh"
chmod +x "$TMPROOT/bin/fleet-claim" "$TMPROOT/bin/gh"
export PATH="$TMPROOT/bin:$PATH"

MARKER="$FLEET_STATE_DIR/claude-auth-fault"
RETEST="$FLEET_STATE_DIR/claude-auth-retest"
ALERT="$FLEET_ALERTS_DIR/claude-auth-fault"

echo "T1: the retry window holds every Claude launch and keeps its trigger"
printf '1000\n' > "$MARKER"
printf '1100\n' > "$FLEET_DISPATCHER_NOW_FILE"
touch "$FLEET_STATE_DIR/triggers/worker"
out=$("$DISPATCHER" --auth-gate-acquire pane-1 2>&1 || true)
assert_contains "$out" "held" "a launch inside the retry window is held"
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] && ok "pending trigger kept" || bad "pending trigger consumed"
printf 'live\n' > "$FLEET_STATE_DIR/dispatch-mode"
printf '%s\n' '{"tasks_open":[{"issue":"#6238","repo":"engine","number":6238,"model":"opus","owner":"free","blocked":false}],"feedback_prs":[],"semantic_conflict_prs":[],"needs_plan":[]}' \
    > "$FLEET_STATE_DIR/projections/worker.json"
assigned=$("$DISPATCHER" --assign worker pool-1 2>/dev/null)
assert_eq "$assigned" "target=" "production assignment seam takes no target while auth is closed"
[[ ! -e "$CLAIM_LOG" ]] && ok "closed auth route takes no claim" || bad "closed auth route called fleet-claim"
[[ -f "$ALERT" ]] && ok "one standing alert created" || bad "standing alert missing"
assert_contains "$(cat "$ALERT")" "claude auth login" "alert names the recovery command"
assert_eq "$(find "$FLEET_ALERTS_DIR" -type f | wc -l | tr -d ' ')" "1" "exactly one alert file exists"

echo "T2: after the window exactly one canary is admitted"
printf '1300\n' > "$FLEET_DISPATCHER_NOW_FILE"
first_canary=$("$DISPATCHER" --auth-gate-acquire pane-1 2>&1 || true)
assert_eq "$first_canary" "admitted" "first canary admitted"
out=$("$DISPATCHER" --auth-gate-acquire pane-2 2>&1 || true)
assert_contains "$out" "held" "second concurrent launch held"
assert_eq "$(sed -n '1p' "$RETEST")" "pane-1" "canary ownership recorded"

echo "T3: a canary without the latch clears marker and alert"
printf '{"role":"worker","pane":"%%1","class":"opus","runtime":"claude","target":"","agent":"pool-1","dispatched_epoch":1300,"claim_marker":0}\n' \
    > "$FLEET_STATE_DIR/dispatch/canary.json"
"$DISPATCHER" --complete-dispatches >/dev/null 2>&1 || true
[[ ! -e "$MARKER" && ! -e "$RETEST" && ! -e "$ALERT" ]] \
    && ok "healthy canary clears all fault state" || bad "healthy canary left fault state"

echo "T3b: a refused canary launch does not report authentication recovery"
printf '1400\n' > "$MARKER"
printf '1700\n' > "$FLEET_DISPATCHER_NOW_FILE"
"$DISPATCHER" --auth-gate-acquire pane-1 >/dev/null 2>&1 || true
mkdir -p "$FLEET_STATE_DIR/launch-gate"
printf 'refused 4242 1701 preflight\n' > "$FLEET_STATE_DIR/launch-gate/pool-1"
printf '{"role":"worker","pane":"%%1","class":"opus","runtime":"claude","target":"","agent":"pool-1","dispatched_epoch":1700,"wrapper_pid":4242,"claim_marker":0}\n' \
    > "$FLEET_STATE_DIR/dispatch/refused-canary.json"
"$DISPATCHER" --complete-dispatches >/dev/null 2>&1 || true
[[ -f "$MARKER" && -f "$RETEST" && -f "$ALERT" ]] \
    && ok "refusal keeps the authentication fault and canary slot" \
    || bad "refusal falsely cleared authentication state"
"$DISPATCHER" --auth-canary-finish pane-1 yes >/dev/null 2>&1 || true

echo "T4: an auth-latched canary refresh keeps the host fault"
printf '2000\n' > "$MARKER"
printf '2300\n' > "$FLEET_DISPATCHER_NOW_FILE"
"$DISPATCHER" --auth-gate-acquire pane-1 >/dev/null 2>&1 || true
"$DISPATCHER" --auth-canary-finish pane-1 yes >/dev/null 2>&1 || true
[[ -f "$MARKER" && ! -e "$RETEST" ]] \
    && ok "failed canary keeps marker and releases canary slot" \
    || bad "failed canary did not preserve the fault"

record_auth_exit() {
    local n="$1" dispatched=3000
    printf '1\n' > "$FLEET_STATE_DIR/target-dispatch-counts/task-engine-6238"
    printf '{"role":"worker","pane":"%%%s","class":"opus","runtime":"claude","target":"task:engine:6238","agent":"pool-2","dispatched_epoch":%s,"claim_marker":1}\n' \
        "$n" "$dispatched" > "$FLEET_STATE_DIR/dispatch/pane-$n.json"
    printf '%s\n' "$dispatched" > "$FLEET_STATE_DIR/rate-limit/pane-$n.auth.ts"
    "$DISPATCHER" --complete-dispatches 2>&1 >/dev/null || true
}

echo "T5: five auth-latched exits blame neither target nor lane"
rm -f "$ALERT"
rm -f "$FLEET_STATE_DIR/empty-streak/"* 2>/dev/null || true
logs=""
for n in 1 2 3 4 5; do
    logs+="$(record_auth_exit "$n")"
done
assert_absent "$logs" "abandoned" "auth exits never enter abandonment handling"
[[ ! -e "$FLEET_STATE_DIR/target-dispatch-counts/task-engine-6238" ]] \
    && ok "every pre-launch target count was handed back" || bad "target dispatch count survived"
[[ ! -e "$FLEET_STATE_DIR/abandoned/task-engine-6238" ]] \
    && ok "abandon ledger untouched" || bad "abandon ledger written"
[[ ! -e "$FLEET_STATE_DIR/empty-streak/worker__opus" ]] \
    && ok "lane empty streak untouched" || bad "lane empty streak written"
assert_eq "$(find "$FLEET_ALERTS_DIR" -type f | wc -l | tr -d ' ')" "1" "five exits still raise one alert file"
[[ ! -s "$GH_LOG" ]] && ok "auth exits write no labels" || bad "auth exits called gh"

echo "T6: control — five ordinary grants still park the target"
rm -f "$MARKER" "$RETEST"
rm -f "$FLEET_STATE_DIR/target-dispatch-counts/task-engine-6238"
if grep -q 'DISPATCH_CLASS="${4:-' "$DISPATCHER"; then
    control=""
    for _ in 1 2 3 4 5; do
        control+=$("$DISPATCHER" --claim-target task:engine:6238 pool-2 opus)
    done
    control+=$("$DISPATCHER" --claim-target task:engine:6238 pool-2 opus 2>&1)
    assert_contains "$control" "dispatch cap reached; parked" "ordinary control reaches the circuit breaker"
    assert_contains "$(cat "$GH_LOG")" "labels --method POST" "ordinary control writes fleet:needs-human"
    [[ ! -e "$FLEET_STATE_DIR/target-dispatch-counts/task-engine-6238" ]] \
        && ok "ordinary control clears the counter after parking" \
        || bad "ordinary control left the counter"
else
    bad "ordinary control reaches the circuit breaker"
    bad "ordinary control writes fleet:needs-human"
    bad "ordinary control clears the counter after parking"
fi

summarize "dispatcher Claude auth fault"
