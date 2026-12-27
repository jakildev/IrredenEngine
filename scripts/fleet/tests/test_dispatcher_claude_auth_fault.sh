#!/usr/bin/env bash
# Hermetic coverage for the dispatcher's host-wide Claude authentication fault.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
export FLEET_LOAD_AVG=0
source "$SCRIPT_DIR/tests/lib_assert.sh"
source "$SCRIPT_DIR/tests/lib_hermetic.sh"
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"
[[ -x "$DISPATCHER" ]] || { echo "SKIP: missing $DISPATCHER" >&2; exit 3; }

TMPROOT=$(mktemp -d)
trap 'rm -rf "$TMPROOT"' EXIT
hermetic_poison_gh_env "$TMPROOT"
export HOME="$TMPROOT/home"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
export FLEET_CONF=/dev/null
export FLEET_DISPATCHER_TEST_AUTH=1
export FLEET_CLAUDE_AUTH_RETRY_SECS=300
export FLEET_DISPATCHER_NOW_FILE="$TMPROOT/now"
export FLEET_DISPATCH_ROLES=worker
export FLEET_RUNTIMES=claude
export FLEET_DISPATCH_MIN_GAP_SECONDS=0
export DISPATCH_CLASS=opus
mkdir -p "$HOME" "$FLEET_STATE_DIR/dispatch" "$FLEET_STATE_DIR/rate-limit" \
    "$FLEET_STATE_DIR/target-dispatch-counts" "$FLEET_STATE_DIR/triggers" \
    "$FLEET_STATE_DIR/projections" "$FLEET_ALERTS_DIR" "$FLEET_SESSIONS_DIR"

mkdir -p "$TMPROOT/bin"
CLAIM_LOG="$TMPROOT/claim.log"
GH_LOG="$TMPROOT/gh.log"
TMUX_LOG="$TMPROOT/tmux.log"
REAL_PYTHON=$(command -v python3)
export CLAIM_LOG GH_LOG TMUX_LOG REAL_PYTHON
cat > "$TMPROOT/bin/fleet-claim" <<'SH'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$CLAIM_LOG"
[[ "${1:-}" == host ]] && printf 'mac\n'
exit 0
SH
cat > "$TMPROOT/bin/gh" <<'SH'
#!/usr/bin/env bash
[[ "$*" == "api repos/"*"/comments?per_page=100 --paginate" ]] && { echo '[]'; exit 0; }
printf '%s\n' "$*" >> "$GH_LOG"
if [[ "$*" == "api repos/jakildev/IrredenEngine/issues/6238" ]]; then
    printf '%s\n' '{"labels":[{"name":"fleet:claim-mac-pool-2"}],"updated_at":"2026-12-24T00:00:00Z"}'
elif [[ "$*" == "api -X GET repos/jakildev/IrredenEngine/issues/6238/comments "* ]]; then
    printf '[]\n'
elif [[ "$*" == "api --paginate repos/jakildev/IrredenEngine/issues/6238/timeline?per_page=100" ]]; then
    printf '[]\n'
elif [[ "$*" == "pr list --repo jakildev/IrredenEngine "* ]]; then
    printf '[]\n'
fi
exit 0
SH
cat > "$TMPROOT/bin/tmux" <<'SH'
#!/usr/bin/env bash
sub="$1"; shift
case "$sub" in
    has-session) exit 0 ;;
    list-panes) printf '%%1|%s|zsh\n%%2|%s|zsh\n' "${TMUX_ROLE:-worker}" "${TMUX_ROLE:-worker}" ;;
    display-message)
        pane="" fmt=""
        while [[ $# -gt 0 ]]; do
            case "$1" in
                -t) pane="$2"; shift 2 ;;
                -p) fmt="$2"; shift 2 ;;
                *) shift ;;
            esac
        done
        if [[ "$fmt" == *pane_current_path* ]]; then
            printf '/not-a-worktree/pool-%s\n' "${pane#%}"
        elif [[ "$fmt" == *pane_in_mode* ]]; then
            printf '0\n'
        else
            printf '1\n'
        fi
        ;;
    send-keys) printf '%s\n' "$*" >> "$TMUX_LOG" ;;
esac
exit 0
SH
cat > "$TMPROOT/bin/python3" <<'SH'
#!/usr/bin/env bash
if [[ "${FAIL_ROUTE_ROLE:-}" == 1 && "$*" == *"fleet_runtime.py route-role"* ]]; then
    exit 1
fi
exec "$REAL_PYTHON" "$@"
SH
printf '#!/usr/bin/env bash\nexit 1\n' > "$TMPROOT/bin/pgrep"
chmod +x "$TMPROOT/bin/fleet-claim" "$TMPROOT/bin/gh" "$TMPROOT/bin/tmux" "$TMPROOT/bin/python3" "$TMPROOT/bin/pgrep"
export PATH="$TMPROOT/bin:$PATH"

MARKER="$FLEET_STATE_DIR/claude-auth-fault"
RETEST="$FLEET_STATE_DIR/claude-auth-retest"
ALERT="$FLEET_ALERTS_DIR/claude-auth-fault"

echo "T1: the retry window holds every Claude launch and keeps its trigger"
printf '1000\n' > "$MARKER"
printf '1100\n' > "$FLEET_DISPATCHER_NOW_FILE"
touch "$FLEET_STATE_DIR/triggers/worker"
printf 'live\n' > "$FLEET_STATE_DIR/dispatch-mode"
printf '%s\n' '{"tasks_open":[{"issue":"#6238","repo":"engine","number":6238,"model":"opus","owner":"free","blocked":false}],"feedback_prs":[],"semantic_conflict_prs":[],"needs_plan":[]}' \
    > "$FLEET_STATE_DIR/projections/worker.json"
out=$("$DISPATCHER" --dispatch-role worker 2>&1 || true)
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] && ok "pending trigger kept" || bad "pending trigger consumed"
assert_eq "$(cat "$TMUX_LOG" 2>/dev/null || true)" "" "retry window launches no pane"
[[ ! -e "$CLAIM_LOG" ]] && ok "closed auth route takes no claim" || bad "closed auth route called fleet-claim"
[[ -f "$ALERT" ]] && ok "one standing alert created" || bad "standing alert missing"
assert_contains "$(cat "$ALERT")" "claude auth login" "alert names the recovery command"
assert_eq "$(find "$FLEET_ALERTS_DIR" -type f | wc -l | tr -d ' ')" "1" "exactly one alert file exists"

echo "T2: after the window exactly one canary is admitted"
printf '1300\n' > "$FLEET_DISPATCHER_NOW_FILE"
out=$("$DISPATCHER" --dispatch-role worker 2>&1 || true)
assert_eq "$(wc -l < "$TMUX_LOG" | tr -d ' ')" "1" "two idle panes launch exactly one canary"
assert_eq "$(sed -n '1p' "$RETEST")" "pane-1" "canary ownership recorded"
assert_eq "$("$DISPATCHER" --auth-gate-acquire pane-2 2>/dev/null)" "held" "second pane is held by the single-flight canary"

echo "T3: a canary without the latch clears marker and alert"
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
[[ -f "$MARKER" && ! -e "$RETEST" && -f "$ALERT" ]] \
    && ok "refusal keeps the authentication fault and releases the canary slot" \
    || bad "refusal falsely cleared authentication state"
assert_eq "$("$DISPATCHER" --auth-gate-acquire pane-2 2>/dev/null)" "admitted" "another pane can retry after refusal"
"$DISPATCHER" --auth-canary-finish pane-2 yes >/dev/null 2>&1 || true

echo "T3c: a failed batch route releases its acquired canary slot"
touch "$FLEET_STATE_DIR/triggers/epic-steward"
TMUX_ROLE=epic-steward FAIL_ROUTE_ROLE=1 FLEET_RUNTIMES=claude,codex \
    "$DISPATCHER" --dispatch-role epic-steward >/dev/null 2>&1 || true
[[ ! -e "$RETEST" ]] && ok "route failure rolls back the canary slot" || bad "route failure leaked the canary slot"

echo "T4: an auth-latched canary refresh keeps the host fault"
printf '2000\n' > "$MARKER"
printf '2300\n' > "$FLEET_DISPATCHER_NOW_FILE"
"$DISPATCHER" --auth-gate-acquire pane-1 >/dev/null 2>&1 || true
"$DISPATCHER" --auth-canary-finish pane-1 yes >/dev/null 2>&1 || true
[[ -f "$MARKER" && ! -e "$RETEST" ]] \
    && ok "failed canary keeps marker and releases canary slot" \
    || bad "failed canary did not preserve the fault"

record_target_exit() {
    local n="$1" auth_latched="$2" dispatched
    dispatched=$(date +%s)
    "$DISPATCHER" --claim-target task:engine:6238 pool-2 opus >/dev/null
    printf '{"role":"worker","pane":"%%%s","class":"opus","runtime":"claude","target":"task:engine:6238","agent":"pool-2","dispatched_epoch":%s,"claim_marker":1}\n' \
        "$n" "$dispatched" > "$FLEET_STATE_DIR/dispatch/pane-$n.json"
    if [[ "$auth_latched" == yes ]]; then
        printf '%s\n' "$dispatched" > "$FLEET_STATE_DIR/rate-limit/pane-$n.auth.ts"
    fi
    "$DISPATCHER" --complete-dispatches 2>&1 >/dev/null || true
}

echo "T5: five auth-latched exits blame neither target nor lane"
rm -f "$ALERT"
rm -f "$FLEET_STATE_DIR/target-dispatch-counts/task-engine-6238"
rm -f "$FLEET_STATE_DIR/empty-streak/"* 2>/dev/null || true
: > "$GH_LOG"
logs=""
for n in 1 2 3 4 5; do
    logs+="$(record_target_exit "$n" yes)"
done
assert_absent "$logs" "abandoned" "auth exits never enter abandonment handling"
[[ ! -e "$FLEET_STATE_DIR/target-dispatch-counts/task-engine-6238" ]] \
    && ok "every pre-launch target count was handed back" || bad "target dispatch count survived"
"$DISPATCHER" --claim-target task:engine:6238 pool-2 opus >/dev/null
[[ ! -e "$FLEET_STATE_DIR/abandoned/task-engine-6238" ]] \
    && ok "abandon ledger untouched" || bad "abandon ledger written"
[[ ! -e "$FLEET_STATE_DIR/empty-streak/worker__opus" ]] \
    && ok "lane empty streak untouched" || bad "lane empty streak written"
assert_eq "$(find "$FLEET_ALERTS_DIR" -type f | wc -l | tr -d ' ')" "1" "five exits still raise one alert file"
assert_absent "$(cat "$GH_LOG")" "labels --method POST" "auth exits write no labels"

echo "T6: control — five ordinary grants still park the target"
rm -f "$MARKER" "$RETEST" "$ALERT"
rm -f "$FLEET_STATE_DIR/target-dispatch-counts/task-engine-6238" "$FLEET_STATE_DIR/abandoned/task-engine-6238"
rm -f "$FLEET_STATE_DIR/empty-streak/"* 2>/dev/null || true
: > "$GH_LOG"
control=""
for n in 1 2 3 4 5; do
    control+="$(record_target_exit "$n" no)"
done
control+=$("$DISPATCHER" --claim-target task:engine:6238 pool-2 opus 2>&1)
assert_contains "$control" "dispatch cap reached; parked" "ordinary exits reach the circuit breaker"
assert_contains "$(cat "$GH_LOG")" "labels --method POST" "ordinary exits write fleet:needs-human"
[[ ! -e "$FLEET_STATE_DIR/target-dispatch-counts/task-engine-6238" ]] \
    && ok "ordinary control clears the counter after parking" \
    || bad "ordinary control left the counter"

summarize "dispatcher Claude auth fault"
