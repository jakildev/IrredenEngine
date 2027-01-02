#!/usr/bin/env bash
# Tests for the worker lane's bound on how long a plannable issue waits: past
# FLEET_PLAN_WAIT_BOUND_SECONDS the longest-waiting plan takes the next free
# pane ahead of claimable work of any class, one planning dispatch at a time
# (promote_overdue_plan, fed by fleet_task_class.py --overdue-plans). Also for
# the effort of each worker launch: a plan runs at its own class's plan effort
# whichever item elected the class, and the launch line prints the effort the
# pane runs at.
#
# Whole --dispatch-role ticks against a stubbed tmux and a stubbed fleet-claim
# that grants every claim STUB_REFUSE does not name. The resolver's clock is
# pinned, so each wait is exact.

set -euo pipefail
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME \
    FLEET_PLAN_WAIT_BOUND_SECONDS FLEET_WORKER_HOST_PINNED_ONLY \
    FLEET_DISPATCH_TARGET FLEET_PLAN_ISSUE \
    FLEET_CODEX_EFFORT_OPUS FLEET_CODEX_EFFORT_SONNET FLEET_CODEX_EFFORT_FABLE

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

TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/dispatcher-plan-wait.XXXXXX")
trap 'rm -rf "$TMPROOT"' EXIT
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"

export HOME="$TMPROOT/home"
export FLEET_ENGINE_ROOT="$TMPROOT/engine"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_CONF="$TMPROOT/fleet-up.conf"
export CLAIM_LOG="$TMPROOT/fleet-claim.log"
export SEND_LOG="$TMPROOT/send-keys.log"
mkdir -p "$HOME" "$FLEET_ENGINE_ROOT" "$FLEET_ALERTS_DIR" "$FLEET_SESSIONS_DIR" \
    "$FLEET_RESERVATIONS_DIR" "$FLEET_STATE_DIR"/{projections,dispatch,triggers}
: > "$FLEET_CONF"

export FLEET_MODEL_FABLE=fable FLEET_MODEL_OPUS=opus FLEET_MODEL_SONNET=sonnet
export FLEET_CONCURRENCY_MODEL_FABLE=1 FLEET_CONCURRENCY_WORKER=5
export FLEET_DISPATCH_MIN_GAP_SECONDS=0 FLEET_DISPATCHER_CLAIM_SETTLE_SECONDS=0
export FLEET_DISPATCHER_BOOT_FANOUT_WINDOW_SECONDS=0
export FLEET_SESSION="fleet-test-$$"
export FLEET_TEST_HOST=linux

# 2027-01-15T08:00:00Z, and stamps either side of the default 7200 s bound.
export FLEET_TASK_CLASS_NOW=1800000000
PAST_BOUND=2027-01-15T05:59:59Z     # 7201 s
UNDER_BOUND=2027-01-15T06:00:01Z    # 7199 s
LONG_PAST=2027-01-15T04:00:00Z      # 14400 s

STUB_BIN="$TMPROOT/bin"
mkdir -p "$STUB_BIN"
cat > "$STUB_BIN/fleet-claim" <<'STUB'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$CLAIM_LOG"
[[ "$1" != "--repo" ]] || shift 2
case "$1" in
    claim|planning-claim)
        [[ " ${STUB_REFUSE:-} " != *" $2 "* ]] || { echo "held by another host" >&2; exit 1; } ;;
esac
exit 0
STUB
cat > "$STUB_BIN/tmux" <<'STUB'
#!/usr/bin/env bash
sub="$1"; shift
case "$sub" in
    list-panes)
        for i in $(seq 1 "${STUB_PANES:-5}"); do printf '%%%s|pool|zsh\n' "$i"; done ;;
    display-message)
        pane="" fmt=""
        while [[ $# -gt 0 ]]; do
            case "$1" in
                -t) pane="$2"; shift 2 ;;
                -p) fmt="$2"; shift 2 ;;
                *)  shift ;;
            esac
        done
        case "$fmt" in
            *pane_current_path*) echo "/fake/worktrees/pool-${pane#%}" ;;
            *pane_pid*) echo 1 ;;
        esac ;;
    send-keys)
        for arg in "$@"; do
            [[ "$arg" != *fleet-dispatch-wrap* ]] || printf '%s\n' "$arg" >> "$SEND_LOG"
        done ;;
esac
exit 0
STUB
printf '#!/usr/bin/env bash\nexit 1\n' > "$STUB_BIN/pgrep"
chmod +x "$STUB_BIN"/*
cat > "$STUB_BIN/gh" <<'WAITGH'
#!/usr/bin/env bash
[[ "$*" == "api repos/"*"/comments?per_page=100 --paginate" ]] && { echo '[]'; exit 0; }
exit 99
WAITGH
chmod +x "$STUB_BIN/gh"
export PATH="$STUB_BIN:$PATH"
# The dispatcher's Codex lookup reads this override ahead of PATH. A value
# the host exported reaches no tick; the Codex ticks name their own stub.
unset FLEET_CODEX_BIN

# --- Fixture ----------------------------------------------------------------

tasks() { # $1 = model[:effort], rest = issue numbers -> tasks_open rows
    local model="${1%%:*}" effort=null n sep=""
    [[ "$1" != *:* ]] || effort="\"${1#*:}\""
    shift
    for n in "$@"; do
        printf '%s{"issue":"#%s","model":"%s","effort":%s,"owner":"free","blocked":false,"repo":"engine"}' \
            "$sep" "$n" "$model" "$effort"
        sep=,
    done
}
plan() { # $1 = number  $2 = model  $3 = plannable_since  [$4 = label]
    printf '{"number":%s,"repo":"engine","labels":[%s],"model":"%s","blocked":false,"plannable_since":"%s"}' \
        "$1" "${4:+\"$4\"}" "$2" "$3"
}
slice() { # $1 = tasks_open rows  $2 = needs_plan rows
    printf '{"tasks_open":[%s],"feedback_prs":[],"needs_plan":[%s]}\n' "$1" "$2" \
        > "$FLEET_STATE_DIR/projections/worker.json"
}
in_flight_plan() { # $1 = issue number, held by a pane the stub does not list
    printf '{"role":"worker","pane":"%%9","class":"sonnet","dispatched_at":"x","dispatched_epoch":1,"claim_marker":1,"target":"plan:engine:%s"}\n' \
        "$1" > "$FLEET_STATE_DIR/dispatch/pane-9.json"
}
run_ticks() { # $1 = tick count, rest = env assignments; keeps dispatch records
    local n="$1"; shift
    rm -rf "$FLEET_STATE_DIR/target-dispatch-counts"
    : > "$CLAIM_LOG"
    : > "$SEND_LOG"
    : > "$FLEET_STATE_DIR/triggers/worker"
    env "$@" "$DISPATCHER" --dispatch-role worker "$n" 2>&1 >/dev/null
}
tick() { rm -f "$FLEET_STATE_DIR/dispatch"/*.json; run_ticks 1 "$@"; }
launches() { sed -n 's/.*dispatching worker -> %[0-9]* \[\(.*\)\] runtime.*/\1/p' <<< "$1"; }
first_launch() { launches "$1" | head -n 1; }
plan_launches() { launches "$1" | grep -c 'target=plan:' || true; }

sent_efforts() { awk '{ print $4 }' "$SEND_LOG" | paste -sd' ' -; }
line_efforts() { launches "$1" | sed 's/.* effort=\([a-z]*\).*/\1/' | paste -sd' ' -; }
# The effort the first pane's session gets: the command sent to it, through
# fleet-dispatch-wrap's own launch decision in a worktree of the pane's name.
wrapped_effort() {
    git init -q "$TMPROOT/worktrees/pool-1"
    (
        cd "$TMPROOT/worktrees/pool-1"
        fleet-dispatch-wrap() { "$SCRIPT_DIR/fleet-dispatch-wrap" "$@"; }
        export FLEET_DISPATCH_PRINT_LAUNCH=1
        eval "$(head -n 1 "$SEND_LOG")"
    ) | sed -n -e 's/.* --effort \([a-z]*\) .*/\1/p' -e 's/.* effort=\([a-z]*\) .*/\1/p'
}
session_sidecar() { # $1 = effort  $2 = target; a worker session left on pool-1
    printf '{"session_id":"S1","role":"worker","model":"opus","effort":"%s","runtime":"claude","target":"%s","class":"opus"}\n' \
        "$1" "$2" > "$FLEET_SESSIONS_DIR/pool-1.session.json"
}

SIX_OPUS=$(tasks opus 10 11 12 13 14 15)
OPUS_10="class=opus effort=high target=task:engine:10"
PLAN_90="class=sonnet effort=high target=plan:engine:90"

# --- Cases ------------------------------------------------------------------

echo "T1: a plan past the bound takes the first pane ahead of another class's work"
slice "$SIX_OPUS" "$(plan 90 sonnet "$PAST_BOUND")"
out=$(tick)
launches "$out" | sed 's/^/        launch: /'
assert_eq "$(first_launch "$out")" "$PLAN_90" "the overdue sonnet plan is launched first"
assert_eq "$(launches "$out" | tail -n +2 | grep -c '^class=opus effort=high target=task:engine:1' || true)" "4" \
    "the other four panes take opus tasks"
assert_contains "$out" "plan:engine:90 goes ahead of class=opus work: plannable for 7201s (bound 7200s)" \
    "the log names the target and its wait"
assert_contains "$(cat "$FLEET_STATE_DIR/dispatch/pane-1.json")" '"class":"sonnet"' \
    "the dispatch record carries the plan's class"

echo "T2: under the bound, or with the bound at 0, the order is work first"
slice "$SIX_OPUS" "$(plan 90 sonnet "$UNDER_BOUND")"
out=$(tick)
assert_eq "$(first_launch "$out")" "$OPUS_10" "one second under the bound: an opus task goes first"
assert_eq "$(launches "$out" | wc -l | tr -d ' ')/$(plan_launches "$out")" "5/0" "five launches, no plan"
slice "$SIX_OPUS" "$(plan 90 sonnet "$LONG_PAST")"
out=$(tick FLEET_PLAN_WAIT_BOUND_SECONDS=0)
assert_eq "$(launches "$out" | wc -l | tr -d ' ')/$(plan_launches "$out")" "5/0" "bound 0: five launches, no plan"

echo "T3: two overdue plans go one at a time, longest wait first"
slice "$SIX_OPUS" "$(plan 70 sonnet "$PAST_BOUND"),$(plan 80 sonnet "$LONG_PAST")"
out=$(tick)
assert_eq "$(first_launch "$out")/$(plan_launches "$out")" \
    "class=sonnet effort=high target=plan:engine:80/1" "the earlier stamp goes first, alone"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
in_flight_plan 80
out=$(run_ticks 1 STUB_PANES=1)
assert_eq "$(launches "$out")" "$OPUS_10" "while its record stands, a free pane takes work"
slice "$SIX_OPUS" "$(plan 70 sonnet "$PAST_BOUND"),$(plan 80 sonnet "$LONG_PAST" fleet:planning-mac-pool-9)"
out=$(tick STUB_PANES=1)
assert_eq "$(launches "$out")" "class=sonnet effort=high target=plan:engine:70" \
    "once the record is gone, the second plan is launched"

echo "T4: a held plan costs no claim; a refused one falls through"
slice "$SIX_OPUS" "$(plan 80 sonnet "$LONG_PAST" fleet:planning-linux-pool-2)"
out=$(tick STUB_PANES=1)
assert_eq "$(launches "$out")" "$OPUS_10" "the only overdue plan is held: the pane takes an opus task"
assert_absent "$(cat "$CLAIM_LOG")" "planning-claim" "no planning claim was attempted"
slice "$SIX_OPUS" "$(plan 70 sonnet "$PAST_BOUND"),$(plan 80 sonnet "$LONG_PAST")"
out=$(tick STUB_PANES=1 STUB_REFUSE=80)
assert_eq "$(launches "$out")" "class=sonnet effort=high target=plan:engine:70" \
    "a refused claim falls to the next overdue plan"
out=$(tick STUB_PANES=1 STUB_REFUSE="70 80")
assert_eq "$(launches "$out")" "$OPUS_10" "with none left, the pane takes an opus task at its own class"

echo "T5: a plan of the elected class goes ahead of that class's work"
slice "$SIX_OPUS" "$(plan 90 opus "$PAST_BOUND")"
out=$(tick)
assert_eq "$(first_launch "$out")" "class=opus effort=xhigh target=plan:engine:90" \
    "the opus plan is launched first, at the planning effort"
assert_eq "$(launches "$out" | sed -n 2p)" "$OPUS_10" "the next pane is back at the work effort"

echo "T6: a claimable red-master task outranks an overdue plan"
red=$(tasks opus 20 | sed 's/"blocked"/"master_red":true,"blocked"/')
slice "$SIX_OPUS,$red" "$(plan 90 sonnet "$LONG_PAST")"
out=$(tick)
assert_eq "$(first_launch "$out")/$(plan_launches "$out")" \
    "class=opus effort=high target=task:engine:20/0" "the incident goes first and nothing is promoted"

echo "T7: a promoted launch leaves the trigger for the work it displaced"
slice "$(tasks opus 10)" "$(plan 90 sonnet "$PAST_BOUND")"
out=$(tick STUB_PANES=1)
assert_eq "$(launches "$out")" "$PLAN_90" "the one free pane takes the plan"
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] && ok "the worker trigger still stands" \
    || bad "the worker trigger was consumed with a task unlaunched"
slice "$(tasks opus 10)" "$(plan 90 opus "$PAST_BOUND")"
out=$(tick STUB_PANES=1)
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] && ok "it stands when the plan is of the same class" \
    || bad "the worker trigger was consumed with a same-class task unlaunched"
# Two sonnet workers still settling cover that class, so opus is elected with no
# other class queued: only the opus task's own coverage can keep the trigger.
slice "$(tasks sonnet 30),$(tasks opus 10)" "$(plan 90 sonnet "$PAST_BOUND")"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
for n in 30 31; do
    printf '{"role":"worker","pane":"%%%s","class":"sonnet","dispatched_at":"x","dispatched_epoch":%s,"claim_marker":1,"target":"task:engine:%s"}\n' \
        "$n" "$(date +%s)" "$n" > "$FLEET_STATE_DIR/dispatch/pane-$n.json"
done
out=$(run_ticks 1 STUB_PANES=1 FLEET_DISPATCHER_CLAIM_SETTLE_SECONDS=600)
assert_eq "$(launches "$out")" "$PLAN_90" "a plan of a covered class still takes the pane"
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] && ok "and does not count as covering the opus task" \
    || bad "the promoted plan was counted as the opus task's launch"

echo "T8: refusal memos outlive a promoted walk"
slice "$(tasks opus 10 11)" "$(plan 70 opus "$PAST_BOUND"),$(plan 80 opus "$LONG_PAST")"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
out=$(run_ticks 4 STUB_PANES=1 STUB_REFUSE="70 80 10" FLEET_DISPATCHER_CLAIM_ATTEMPTS_PER_TICK=1)
assert_eq "$(grep -c '^planning-claim 80 ' "$CLAIM_LOG")/$(grep -c '^claim 10 ' "$CLAIM_LOG")" "1/1" \
    "each refused target is attempted once across four ticks"
assert_eq "$(launches "$out")" "class=opus effort=high target=task:engine:11" \
    "the fourth tick's one attempt reaches the claimable task"

echo "T9: a promoted fable plan counts against the fable cap in its own tick"
slice "$(tasks fable 10),$(tasks opus 11)" "$(plan 90 fable "$PAST_BOUND")"
out=$(tick)
assert_eq "$(launches "$out")" "class=fable effort=xhigh target=plan:engine:90" \
    "cap 1: no fable task is launched beside the fable plan"
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] && ok "the trigger stands for the queued work" \
    || bad "the trigger was consumed with work queued"

echo "T10: the bound comes from the conf file"
slice "$SIX_OPUS" "$(plan 90 sonnet "$UNDER_BOUND")"
echo 'FLEET_PLAN_WAIT_BOUND_SECONDS=7198' > "$FLEET_CONF"
assert_eq "$(first_launch "$(tick)")" "$PLAN_90" "a conf bound below the wait promotes the plan"
echo 'FLEET_PLAN_WAIT_BOUND_SECONDS=2h' > "$FLEET_CONF"
out=$(tick)
assert_eq "$(first_launch "$out")" "$OPUS_10" "a non-integer value leaves a 7199 s wait unpromoted"
assert_eq "$(grep -c 'FLEET_PLAN_WAIT_BOUND_SECONDS=2h is not a non-negative integer; falling back to 7200' <<< "$out" || true)" \
    "1" "and says so once"
slice "$SIX_OPUS" "$(plan 90 sonnet "$PAST_BOUND")"
assert_eq "$(first_launch "$(tick)")" "$PLAN_90" "and promotes a 7201 s one"
: > "$FLEET_CONF"
assert_contains "$(cat "$SCRIPT_DIR/fleet-up.conf.sample")" "# FLEET_PLAN_WAIT_BOUND_SECONDS=7200" \
    "fleet-up.conf.sample names the setting with that default"

echo "T11: a plan reached through the pick list runs at its own class's plan effort"
slice "$(tasks opus 10 11)" "$(plan 90 opus "$UNDER_BOUND")"
out=$(tick)
assert_eq "$(launches "$out")" "$OPUS_10
class=opus effort=high target=task:engine:11
class=opus effort=xhigh target=plan:engine:90" "opus tasks at high, then the opus plan at xhigh"
assert_eq "$(sent_efforts)" "high high xhigh" "and each pane's command carries the same effort"
slice "$(tasks sonnet:xhigh 10 11)" "$(plan 90 sonnet "$UNDER_BOUND")"
out=$(tick)
assert_eq "$(launches "$out" | tail -n 1)/$(line_efforts "$out")" "$PLAN_90/xhigh xhigh high" \
    "a sonnet plan does not take the xhigh of the sonnet task that elected the class"
slice "" "$(plan 90 opus "$UNDER_BOUND")"
out=$(tick STUB_PANES=1)
slice "$(tasks opus 10)" ""
out+=$'\n'$(tick STUB_PANES=1)
assert_eq "$(line_efforts "$out")" "xhigh high" "a task launched the tick after a plan is at high"
slice "$(tasks opus 10 11)" "$(plan 90 opus "$PAST_BOUND")"
out=$(tick STUB_PANES=2 STUB_REFUSE=90)
assert_eq "$(line_efforts "$out")/$(sent_efforts)" "high high/high high" \
    "a refused plan leaves its effort on no other pane"
slice "$(tasks opus 10)" "$(plan 90 opus "$UNDER_BOUND")"
out=$(tick FLEET_RUNTIMES=claude)
assert_eq "$(line_efforts "$out")/$(sent_efforts)" "high xhigh/high xhigh" \
    "the routed launch path settles the same efforts"

echo "T12: a Codex launch line prints the effort Codex runs at"
CODEX_BIN="$TMPROOT/codex-bin"
mkdir -p "$CODEX_BIN"
printf '#!/usr/bin/env bash\nexit 99\n' > "$CODEX_BIN/codex"
chmod +x "$CODEX_BIN/codex"
slice "$(tasks opus 10)" "$(plan 90 opus "$UNDER_BOUND")"
out=$(tick PATH="$CODEX_BIN:$PATH" FLEET_CODEX_BIN="$CODEX_BIN/codex" \
    FLEET_RUNTIMES=claude,codex FLEET_WORKER_RUNTIME=codex)
assert_eq "$(launches "$out")" "class=opus effort=medium target=task:engine:10
class=opus effort=medium target=plan:engine:90" "an opus task and an opus plan both read medium"
assert_eq "$(sent_efforts)" "medium medium" "as their commands do"

echo "T13: a resumed Claude session's launch line prints the session's own effort"
slice "$SIX_OPUS" ""
session_sidecar xhigh task:engine:77
echo '{}' > "$FLEET_RESERVATIONS_DIR/pool-1.json"
out=$(tick STUB_PANES=1)
assert_eq "$(launches "$out")/$(wrapped_effort)" "class=opus effort=xhigh/xhigh" "a reserved pane"
assert_contains "$(cat "$FLEET_STATE_DIR/dispatch/pane-1.json")" '"class":"opus"' \
    "its record keeps the elected class"
rm -f "$FLEET_RESERVATIONS_DIR/pool-1.json"
for runtimes in "" claude; do
    out=$(tick STUB_PANES=1 FLEET_RUNTIMES="$runtimes")
    assert_eq "$(launches "$out")/$(wrapped_effort)" "class=opus effort=xhigh target=task:engine:10/xhigh" \
        "an unreserved pane with a leftover session, FLEET_RUNTIMES='$runtimes'"
done
sed -i.bak 's/"role":"worker"/"role":"merger"/' "$FLEET_SESSIONS_DIR/pool-1.session.json"
out=$(tick STUB_PANES=1)
assert_eq "$(launches "$out")/$(wrapped_effort)" "$OPUS_10/high" "another role's session is not resumed"
for resumed in task:engine:10=xhigh task:engine:77=medium; do
    session_sidecar xhigh "${resumed%=*}"
    sed -i.bak 's/"runtime":"claude"/"runtime":"codex"/' "$FLEET_SESSIONS_DIR/pool-1.session.json"
    out=$(tick STUB_PANES=1 PATH="$CODEX_BIN:$PATH" FLEET_CODEX_BIN="$CODEX_BIN/codex" \
        FLEET_RUNTIMES=claude,codex FLEET_WORKER_RUNTIME=codex)
    assert_eq "$(launches "$out")/$(wrapped_effort)" \
        "class=opus effort=${resumed#*=} target=task:engine:10/${resumed#*=}" \
        "a Codex launch of task 10 over a session on ${resumed%=*}"
done

summarize "dispatcher plan-wait tests"
