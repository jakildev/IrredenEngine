#!/usr/bin/env bash
# fleet-dispatcher: a usage window that meters one model family gates only
# launches on that family.
#
# Covers, against a latched Fable-only weekly wall
# (`seven_day_overage_included` rejected) and the real class resolver and
# claim walk (`--resolve-class`, `--assign`, fleet-claim stubbed):
#   - the worker lane serves the walled fable class like a saturated fable
#     cap: a fable-only task slice defers, a fable task yields to the opus
#     task behind it, and a fable-tagged plan degrades from fable to opus
#   - a claude-routed sonnet reviewer and an opus task still claim
#   - an `account` scope override turns the same wall back into a
#     Claude-wide one: nothing is claimed
#   - a claude-only host (no FLEET_RUNTIMES) gates the claim walk on the
#     window scoped to the launch model: an opus wall holds an opus task and
#     leaves a sonnet task running
#   - a reserved Claude worker is gated on the model its sidecar resumes,
#     not the model the current slice resolves: a Fable session holds at the
#     Fable wall while the slice serves opus (whole --dispatch-role ticks
#     against a stubbed tmux), and holds only its own pane: a free pane
#     behind it still claims and launches the opus task
#   - a per-type threshold above 1.0 never pre-empts, but the latched
#     rejection still holds fable (reviewers and opus keep running)
#   - at the Fable wall a fleet:fable feedback fix resolves and is claimed as
#     opus work
#   - the family breaker: a fresh rejection seen by a Fable session holds
#     fable with no live window behind it, and lets go after LIMIT_DELAY or
#     once a reset it predates has passed
#   - controls: with no wall latched the fable class is served as fable; an
#     opus sidecar, or a sidecar the wrapper would not resume, launches

set -euo pipefail
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME FLEET_MODEL_FABLE_PROBED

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

TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/scoped-gate.XXXXXX")
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_CONF="$TMPROOT/fleet-up.conf"
export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
mkdir -p "$FLEET_SESSIONS_DIR" "$FLEET_STATE_DIR/projections" \
    "$FLEET_STATE_DIR/dispatch" "$FLEET_STATE_DIR/usage"
touch "$FLEET_CONF"
for _v in $(compgen -A variable | grep -E '^FLEET_DISPATCHER_USAGE_(GATE|SCOPE)' || true); do
    unset "$_v"
done
unset _v

# Pin the class table so assertions don't depend on host env.
export FLEET_MODEL_FABLE='claude-fable-5[1m]'
export FLEET_MODEL_OPUS='claude-opus-4-8[1m]'
export FLEET_MODEL_SONNET='sonnet'
export FLEET_CONCURRENCY_MODEL_FABLE=2
# The family breaker's window (T5d derives its ages from it).
export FLEET_DISPATCHER_LIMIT_DELAY=900

export FLEET_CLAIM_LOG="$TMPROOT/fleet-claim.log"
STUB_BIN="$TMPROOT/bin"; mkdir -p "$STUB_BIN"
cat > "$STUB_BIN/fleet-claim" <<'EOF'
#!/usr/bin/env bash
[[ "$1" == reservation-role ]] && { echo worker; exit 0; }
printf '%s\n' "$*" >> "$FLEET_CLAIM_LOG"
EOF
chmod +x "$STUB_BIN/fleet-claim"
cat > "$STUB_BIN/gh" <<'WAITGH'
#!/usr/bin/env bash
[[ "$*" == "api repos/"*"/comments?per_page=100 --paginate" ]] && { echo '[]'; exit 0; }
exit 99
WAITGH
chmod +x "$STUB_BIN/gh"
export PATH="$STUB_BIN:$PATH"

write_slice() { printf '%s\n' "$2" > "$FLEET_STATE_DIR/projections/$1.json"; }
resolve() { "$DISPATCHER" --resolve-class "$1"; }
assign() { : > "$FLEET_CLAIM_LOG"; "$DISPATCHER" --assign "$1" pool-3; }
claims() { grep -c . "$FLEET_CLAIM_LOG" 2>/dev/null || true; }

RESETS=$(( $(date +%s) + 86400 ))
wall() { # $1 = rate-limit type
    printf '{"rateLimitType":"%s","utilization":1.0,"resetsAt":%s,"observed_at":%s,"status":"rejected"}\n' \
        "$1" "$RESETS" "$(date +%s)" > "$FLEET_STATE_DIR/usage/$1.rejected.json"
}
clear_walls() { rm -f "$FLEET_STATE_DIR/usage"/*.json; }

FABLE_ONLY='{"tasks_open":[{"issue":"#10","model":"fable","effort":null,"owner":"free","blocked":false}],"feedback_prs":[],"needs_plan":[]}'
FABLE_THEN_OPUS='{"tasks_open":[{"issue":"#10","model":"fable","effort":null,"owner":"free","blocked":false},{"issue":"#11","model":"opus","effort":null,"owner":"free","blocked":false}],"feedback_prs":[],"needs_plan":[]}'
PLAN_ONLY='{"tasks_open":[],"feedback_prs":[],"needs_plan":[{"number":99,"repo":"engine","labels":["fleet:fable"]}]}'
OPUS_TASK='{"tasks_open":[{"issue":"#11","model":"opus","effort":null,"owner":"free","blocked":false}],"feedback_prs":[],"needs_plan":[]}'
SONNET_TASK='{"tasks_open":[{"issue":"#12","model":"sonnet","effort":null,"owner":"free","blocked":false}],"feedback_prs":[],"needs_plan":[]}'
REVIEW='{"candidate_prs":[{"number":3074,"repo":"engine","labels":["fleet:author-codex"]}]}'

echo "T1: control — no wall, the fable class is served as fable"
clear_walls
write_slice worker "$FABLE_ONLY"
assert_eq "$(resolve worker)" \
    "class=fable model=claude-fable-5[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "fable task resolves to the fable model"
write_slice worker "$PLAN_ONLY"
assert_eq "$(resolve worker)" \
    "class=fable model=claude-fable-5[1m] effort=xhigh more=0 defer=0 count=1 plan=1" \
    "fable-tagged plan elects fable"

echo "T2: a Fable-only wall serves the fable class like a saturated cap"
wall seven_day_overage_included
write_slice worker "$FABLE_ONLY"
assert_eq "$(resolve worker)" "class= model= effort= more=0 defer=1 count= plan=0" \
    "fable-only task slice defers instead of launching into the wall"
write_slice worker "$FABLE_THEN_OPUS"
assert_eq "$(resolve worker)" \
    "class=opus model=claude-opus-4-8[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "the fable task waits; the opus task behind it is served"
write_slice worker "$PLAN_ONLY"
assert_eq "$(resolve worker)" \
    "class=opus model=claude-opus-4-8[1m] effort=xhigh more=0 defer=0 count=1 plan=1" \
    "the plan degrades from fable to opus"

echo "T3: the Fable wall leaves Claude launches on other models running"
export FLEET_RUNTIMES=claude
write_slice sonnet-reviewer "$REVIEW"
assert_eq "$(assign sonnet-reviewer)" "target=review:engine:3074" \
    "a claude-routed sonnet review is claimed"
write_slice worker "$OPUS_TASK"
assert_eq "$(assign worker)" "target=task:engine:11" "an opus task is claimed"

echo "T4: an account scope override makes the same wall Claude-wide"
export FLEET_DISPATCHER_USAGE_SCOPE_SEVEN_DAY_OVERAGE_INCLUDED=account
write_slice sonnet-reviewer "$REVIEW"
assert_eq "$(assign sonnet-reviewer)" "target=" "the review is not claimed"
assert_eq "$(claims)" "0" "no fleet-claim call behind the closed gate"
write_slice worker "$OPUS_TASK"
assert_eq "$(assign worker)" "target=" "the opus task is not claimed"
unset FLEET_DISPATCHER_USAGE_SCOPE_SEVEN_DAY_OVERAGE_INCLUDED
unset FLEET_RUNTIMES

echo "T5: claude-only host — the claim walk reads the launch model's window"
clear_walls
wall seven_day_opus
write_slice worker "$OPUS_TASK"
assert_eq "$(assign worker)" "target=" "an opus wall holds the opus task"
assert_eq "$(claims)" "0" "held before the claim"
write_slice worker "$SONNET_TASK"
assert_eq "$(assign worker)" "target=task:engine:12" "a sonnet task runs through the opus wall"
clear_walls
write_slice worker "$OPUS_TASK"
assert_eq "$(assign worker)" "target=task:engine:11" "control: with no wall the opus task is claimed"

echo "T5b: a threshold above 1.0 never pre-empts, but the wall still binds"
clear_walls
export FLEET_DISPATCHER_USAGE_GATE_SEVEN_DAY_OVERAGE_INCLUDED=1.01
printf '{"rateLimitType":"seven_day_overage_included","utilization":0.99,"resetsAt":%s,"observed_at":%s,"status":"allowed_warning"}\n' \
    "$RESETS" "$(date +%s)" > "$FLEET_STATE_DIR/usage/seven_day_overage_included.json"
write_slice worker "$FABLE_ONLY"
assert_eq "$(resolve worker)" \
    "class=fable model=claude-fable-5[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "a 99% warning under a 1.01 threshold does not pre-empt"
wall seven_day_overage_included
assert_eq "$(resolve worker)" "class= model= effort= more=0 defer=1 count= plan=0" \
    "the latched rejection holds fable past the 1.01 threshold"
export FLEET_RUNTIMES=claude
write_slice sonnet-reviewer "$REVIEW"
assert_eq "$(assign sonnet-reviewer)" "target=review:engine:3074" \
    "the Fable wall leaves the sonnet reviewer running"
write_slice worker "$OPUS_TASK"
assert_eq "$(assign worker)" "target=task:engine:11" "and the opus task"
unset FLEET_RUNTIMES FLEET_DISPATCHER_USAGE_GATE_SEVEN_DAY_OVERAGE_INCLUDED

echo "T5c: a fable feedback fix degrades to opus at the Fable wall"
FABLE_FIX='{"tasks_open":[],"feedback_prs":[{"number":4867,"repo":"engine","labels":["fleet:fable","fleet:needs-fix"]}],"needs_plan":[]}'
clear_walls
write_slice worker "$FABLE_FIX"
assert_eq "$(resolve worker)" \
    "class=fable model=claude-fable-5[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "control: with no wall the fix is fable work"
wall seven_day_overage_included
assert_eq "$(resolve worker)" \
    "class=opus model=claude-opus-4-8[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "walled: the fix resolves to opus"
assert_eq "$(assign worker)" "target=feedback:engine:4867" "and the opus pick walk claims it"

echo "T5d: the family breaker holds the family a fresh rejection hit"
breaker_wall() { # $1 = type, $2 = observing model, $3 = age, $4 = seconds since its reset (7200)
    local now; now=$(date +%s)
    printf '{"rateLimitType":"%s","utilization":1.0,"resetsAt":%s,"observed_at":%s,"status":"rejected","model":"%s"}\n' \
        "$1" "$(( now - ${4:-7200} ))" "$(( now - $3 ))" "$2" > "$FLEET_STATE_DIR/usage/$1.rejected.json"
}
clear_walls
breaker_wall some_new_window claude-fable-5-1 30
write_slice worker "$FABLE_ONLY"
assert_eq "$(resolve worker)" "class= model= effort= more=0 defer=1 count= plan=0" \
    "a Fable session's fresh rejection holds fable even with no live window behind it"
export FLEET_RUNTIMES=claude
write_slice sonnet-reviewer "$REVIEW"
assert_eq "$(assign sonnet-reviewer)" "target=review:engine:3074" "the sonnet reviewer still runs"
write_slice worker "$OPUS_TASK"
assert_eq "$(assign worker)" "target=task:engine:11" "and the opus task"
unset FLEET_RUNTIMES
clear_walls
breaker_wall some_new_window claude-fable-5-1 $(( FLEET_DISPATCHER_LIMIT_DELAY + 100 ))
write_slice worker "$FABLE_ONLY"
assert_eq "$(resolve worker)" \
    "class=fable model=claude-fable-5[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "control: a rejection older than the breaker window lets one fable launch probe"
clear_walls
breaker_wall some_new_window claude-fable-5-1 800 700
assert_eq "$(resolve worker)" \
    "class=fable model=claude-fable-5[1m] effort=high more=0 defer=0 count=1 plan=0" \
    "a rejection seen before its own reset lets go once that reset plus grace passes"
clear_walls

echo "T6: a reserved Claude worker is gated on the model it resumes"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_SESSION="fleet-test-$$"
export FLEET_DISPATCH_MIN_GAP_SECONDS=0 BOOT_FANOUT_WINDOW_SECONDS=0
export FLEET_CONCURRENCY_WORKER=1
export SEND_LOG="$TMPROOT/send-keys.log"
mkdir -p "$FLEET_RESERVATIONS_DIR" "$FLEET_STATE_DIR/triggers"
cat > "$STUB_BIN/tmux" <<'EOF'
#!/usr/bin/env bash
sub="$1"; shift
case "$sub" in
    list-panes) printf '%s\n' "${STUB_PANES:-%1|pool|zsh}" ;;
    display-message)
        if [[ "$*" == *pane_current_path* && "$*" == *%2* ]]; then
            printf '/fake/.claude/worktrees/pool-2\n'
        elif [[ "$*" == *pane_current_path* ]]; then
            printf '/fake/.claude/worktrees/pool-1\n'
        elif [[ "$*" == *pane_pid* ]]; then
            printf '1\n'
        fi
        ;;
    send-keys) printf '%s\n' "$*" >> "$SEND_LOG" ;;
esac
exit 0
EOF
printf '#!/usr/bin/env bash\nexit 1\n' > "$STUB_BIN/pgrep"
chmod +x "$STUB_BIN/tmux" "$STUB_BIN/pgrep"
printf '{"task":"#11","role":"worker"}\n' > "$FLEET_RESERVATIONS_DIR/pool-1.json"
TRIGGER="$FLEET_STATE_DIR/triggers/worker"
sidecar() { # $1 = role, $2 = model
    printf '{"session_id":"sid","role":"%s","model":"%s","effort":"high","runtime":"claude"}\n' \
        "$1" "$2" > "$FLEET_SESSIONS_DIR/pool-1.session.json"
}
tick() {
    rm -f "$FLEET_STATE_DIR/dispatch"/*.json
    : > "$SEND_LOG"
    : > "$TRIGGER"
    "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null
}
clear_walls
wall seven_day_overage_included
write_slice worker "$OPUS_TASK"
sidecar worker "$FLEET_MODEL_FABLE"
out=$(tick)
assert_absent "$out" "dispatching worker" "a reserved Fable session does not launch into the Fable wall"
assert_eq "$(grep -c . "$SEND_LOG" || true)" "0" "no keys are sent to the reserved pane"
[[ -f "$TRIGGER" ]] && ok "the held resume keeps the trigger" || bad "the held resume consumed the trigger"
sidecar worker "$FLEET_MODEL_OPUS"
out=$(tick)
assert_contains "$out" "dispatching worker -> %1" "control: a reserved opus session launches through the Fable wall"
sidecar sonnet-reviewer "$FLEET_MODEL_FABLE"
out=$(tick)
assert_contains "$out" "dispatching worker -> %1" \
    "control: a sidecar the wrapper launches fresh is gated on the slice's model"
printf '{"session_id":"sid","role":"worker","model":"%s","effort":"high","runtime":"claude","created_epoch":%s}\n' \
    "$FLEET_MODEL_FABLE" "$(($(date +%s) - 9 * 86400))" > "$FLEET_SESSIONS_DIR/pool-1.session.json"
out=$(tick)
assert_contains "$out" "the interrupted session on pool-1 is too old to resume" "a session over the resume limit is given up"
assert_contains "$out" "dispatching worker -> %1" "and its pane launches fresh, gated on the slice's model"
[[ ! -e "$FLEET_SESSIONS_DIR/pool-1.session.json" ]] && ok "with no sidecar left for the wrapper" || bad "the wrapper would resume it"
clear_walls
sidecar worker "$FLEET_MODEL_FABLE"
out=$(tick)
assert_contains "$out" "dispatching worker -> %1" "control: with no wall the reserved Fable session launches"

echo "T7: a reserved Fable session held at the Fable wall holds only its own pane"
export FLEET_CONCURRENCY_WORKER=2
export STUB_PANES=$'%1|pool|zsh\n%2|pool|zsh'
TWO_OPUS='{"tasks_open":[{"issue":"#11","model":"opus","effort":null,"owner":"free","blocked":false},{"issue":"#13","model":"opus","effort":null,"owner":"free","blocked":false}],"feedback_prs":[],"needs_plan":[]}'
write_slice worker "$TWO_OPUS"
wall seven_day_overage_included
sidecar worker "$FLEET_MODEL_FABLE"
out=$(tick)
assert_contains "$out" "dispatching worker -> %2" "the free pane behind the held reservation dispatches"
assert_contains "$(cat "$SEND_LOG")" "-t %2" "keys are sent to the free pane"
assert_absent "$(cat "$SEND_LOG")" "-t %1" "no keys are sent to the reserved pane"
[[ -f "$TRIGGER" ]] && ok "the held resume keeps the trigger" || bad "the held resume consumed the trigger"
assert_absent "$out" "claude-quota-closed" "the hold is not reported as a closed lane"
unset STUB_PANES

summarize "fleet-dispatcher model-scoped gate tests"
