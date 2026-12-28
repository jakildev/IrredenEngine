#!/usr/bin/env bash
# The dispatch budget of guarded quiet windows, and `ir-acquire --quiet-report`.
#
# Most cases drive the helper with the clock injected through IR_QUIET_NOW. The
# cases that run ir-acquire end to end use the real clock and a small budget.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
# shellcheck source=lib_assert.sh
source "$SCRIPT_DIR/lib_assert.sh"
# shellcheck source=lib_quiet_record.sh
source "$SCRIPT_DIR/lib_quiet_record.sh"

TMP_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/quiet-budget.XXXXXX")
export IR_HOST_TOML="$TMP_ROOT/no-host.toml"
export FLEET_STATE_DIR="$TMP_ROOT/fleet-state"
export FLEET_CONF=/dev/null
export IR_QUIET_LINGER=0 IR_QUIET_MAX=60 IR_QUIET_DRAIN=30
export IR_QUIET_SETTLE_CPU=0.25 IR_QUIET_SETTLE_SAMPLE=0.05
export PATH="$REPO_ROOT/engine/tools/bin:$REPO_ROOT/scripts/fleet:$PATH"
unset IR_QUIET_GUARD IR_QUIET_OWNER IR_QUIET_REPORT_FILE IR_QUIET_NOW \
    IR_QUIET_BUDGET IR_QUIET_BUDGET_PERIOD
IR_ACQUIRE="$REPO_ROOT/engine/tools/bin/ir-acquire"
HELPER="$REPO_ROOT/engine/tools/lib/quiet_window.py"
HELPERS="$REPO_ROOT/engine/tools/lib/concurrency_helpers.sh"
BUDGET=1800
PERIOD=7200
MAXIMUM=1200
PIDS=()

cleanup() {
    local pid
    for pid in ${PIDS[@]+"${PIDS[@]}"}; do
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    done
    rm -rf "$TMP_ROOT"
}
trap cleanup EXIT

# fresh <name> — an empty lock root, so a case reads only its own spending.
fresh() {
    export IR_LOCK_ROOT="$TMP_ROOT/locks-$1"
    LEDGER="$IR_LOCK_ROOT/quiet/ledger"
}

at() {
    local stamp="$1"
    shift
    IR_QUIET_NOW="$stamp" python3 "$HELPER" "$@"
}

# create <now> <owner> [pid] — raise a window; its id on stdout.
create() {
    IR_QUIET_NOW="$1" create_quiet_record "${3:-$$}" --owner "$2" --linger 30 \
        --maximum "$MAXIMUM" --drain 600 --budget "$BUDGET" --budget-period "$PERIOD"
}

# spend <from> <seconds> — a window that closed the gate for that long.
spend() {
    local id
    id=$(MAXIMUM=$PERIOD; create "$1" "")
    at "$(( $1 + $2 ))" refuse "$id"
}

# field <now> <key> — one key of the status JSON; whole seconds for a number.
field() {
    at "$1" status --json --budget "$BUDGET" --budget-period "$PERIOD" | python3 -c '
import json, sys
value = json.load(sys.stdin)
for key in sys.argv[1].split("."):
    value = value[key]
print(round(value) if isinstance(value, float) else value)' "$2" | tr -d '\r'
}

record_field() {
    python3 -c 'import json, sys; print(round(json.load(open(sys.argv[1]))[sys.argv[2]]))' \
        "$IR_LOCK_ROOT/quiet/records/$1/record.json" "$2" | tr -d '\r'
}

count() {
    find "$1" -mindepth 1 -maxdepth 1 2>/dev/null | wc -l | tr -d ' '
}

lease() {
    sleep 300 &
    PIDS+=("$!")
    "$IR_ACQUIRE" --quiet-lease "$1" create "$!"
}

fresh config
resolve() {
    bash -c 'source "$1"; printf "%s %s\n" "$(ir_quiet_budget)" "$(ir_quiet_budget_period)"' \
        _ "$HELPERS" | tr -d '\r'
}
assert_eq "$(resolve)" "1800 7200" "concurrency.toml gives the budget and its period"
printf '[quiet]\nbudget_seconds = 900\nbudget_period_seconds = 3600\n' > "$TMP_ROOT/host.toml"
assert_eq "$(IR_HOST_TOML="$TMP_ROOT/host.toml" resolve)" "900 3600" \
    "the host file overrides both keys"
assert_eq "$(IR_HOST_TOML="$TMP_ROOT/host.toml" IR_QUIET_BUDGET=5 IR_QUIET_BUDGET_PERIOD=50 \
    resolve)" "5 50" "the environment overrides the host file"

echo "admission:"
fresh admitted
lease requester
OUT=$(IR_QUIET_OWNER=requester "$IR_ACQUIRE" --quiet-guard --quiet-report "$TMP_ROOT/admitted" \
    benchmark -- true 2>&1)
RC=$?
assert_eq "$RC" "0" "a leased requester with budget left runs guarded"
assert_eq "$(tr -d '\r' < "$TMP_ROOT/admitted")" "GUARDED" "its report reads GUARDED"

fresh spent
lease requester
spend 1000000 1800
OUT=$(IR_QUIET_NOW=1002000 IR_QUIET_OWNER=requester "$IR_ACQUIRE" --quiet-guard \
    --quiet-report "$TMP_ROOT/spent" benchmark -- touch "$TMP_ROOT/spent.ran" 2>&1)
RC=$?
assert_eq "$RC" "75" "a leased requester with no budget left is refused"
assert_eq "$(tr -d '\r' <<<"$OUT")" "ir-acquire: QUIET-BUDGET guarded windows closed dispatch for \
1800s of 1800s in the last 7200s; budget frees in 5201s" \
    "the refusal is one line that gives the seconds until budget frees"
assert_eq "$(tr -d '\r' < "$TMP_ROOT/spent")" $'REFUSED\n- budget' \
    "the report keeps the token and names the cause after it"
assert_eq "$([[ -e "$TMP_ROOT/spent.ran" ]] && echo ran || echo no)" "no" \
    "the refused command never runs"
assert_eq "$(count "$IR_LOCK_ROOT/quiet/records")" "0" "the refusal raises no window"
assert_eq "$(find "$IR_LOCK_ROOT/quiet/leases" -path '*parkers*' | wc -l | tr -d ' ')" "0" \
    "the refusal starts no parker"
assert_eq "$(find "$IR_LOCK_ROOT/cpu" "$IR_LOCK_ROOT/gpu" "$IR_LOCK_ROOT/perf" -name owner \
    | wc -l | tr -d ' ')" "0" "the refusal takes no lock"
assert_contains "$(create 1007200 requester 2>&1)" "QUIET-BUDGET" \
    "one second before the time it names, the budget is still spent"
ID=$(create 1007201 requester 2>&1)
assert_eq "$([[ -d "$IR_LOCK_ROOT/quiet/records/$ID" ]] && echo raised || echo no)" "raised" \
    "at the time the refusal named, the request is admitted"

fresh unleased
spend 1000000 1800
ID=$(create 1001800 stranger)
assert_eq "$([[ -d "$IR_LOCK_ROOT/quiet/records/$ID" ]] && echo raised || echo no)" "raised" \
    "a requester with no lease is admitted with no budget left"
assert_eq "$(field 1001900 budget_spent_seconds)" "1900" "and its window is counted"

fresh zero
lease requester
assert_contains "$(BUDGET=0; create 1000000 requester 2>&1)" "no budget frees: it is 0" \
    "a budget of 0 refuses a leased requester without naming a wait"

fresh invalid
OUT=$(IR_QUIET_BUDGET=lots "$IR_ACQUIRE" --quiet-guard benchmark -- echo ran 2>&1)
RC=$?
assert_eq "$RC" "2" "a budget that is not a number of seconds refuses a guarded call"
assert_absent "$OUT" "ran" "and its command does not run"
OUT=$(IR_QUIET_BUDGET=lots "$IR_ACQUIRE" --quiet-status)
RC=$?
assert_eq "$RC" "1" "a bad budget is never a status failure"
assert_contains "$OUT" "budget=invalid" "status reports the bad budget"

echo "what is spent:"
fresh union
lease one
lease two
ONE=$(create 1000000 one)
TWO=$(create 1000100 two)
assert_eq "$(field 1000200 budget_spent_seconds)" "200" \
    "two overlapping windows are charged as their union"
assert_eq "$(record_field "$ONE" budget_ends_at) $(record_field "$TWO" budget_ends_at)" \
    "1001800 1001800" "two leased requesters share one budget end"
at 1000300 refuse "$ONE"
at 1000400 refuse "$TWO"
assert_eq "$(field 1000500 budget_spent_seconds)" "400" "the union still reads after both end"

fresh dead
sleep 300 &
DEAD=$!
create 1000000 gone "$DEAD" >/dev/null
kill "$DEAD"
wait "$DEAD" 2>/dev/null
assert_eq "$(field 1000250 budget_spent_seconds)" "250" \
    "a window whose holder died while waiting is charged until a reader clears it"
assert_eq "$(count "$IR_LOCK_ROOT/quiet/records")" "0" "the reader leaves no live record"
assert_eq "$(field 1000600 budget_spent_seconds) $(field 1000900 budget_spent_seconds)" \
    "250 250" "later readers neither lose nor add to it"

fresh linger
HOLD=$(create 1000000 "")
at 1000000 barrier "$HOLD"
at 1000100 finish "$HOLD" 0
assert_eq "$(field 1000110 state) $(field 1000110 budget_spent_seconds)" "linger 110" \
    "status during the linger shows the budget already reduced by it"
assert_eq "$(field 1000200 state) $(field 1000200 budget_spent_seconds)" "off 130" \
    "the linger is charged"
assert_eq "$(field 1000300 budget_spent_seconds)" "130" "and charged once"
assert_eq "$(field 1007250 budget_spent_seconds)" "80" "spending ages out with the period"
assert_eq "$(count "$LEDGER")" "1" "an entry partly inside the period is kept"
assert_eq "$(field 1007330 budget_spent_seconds) $(field 1007330 budget_left_seconds)" \
    "0 1800" "the budget is restored once the period has passed"
assert_eq "$(count "$LEDGER")" "0" "an entry wholly older than the period is removed"

fresh cap
HOLD=$(create 1000000 "")
at 1000000 barrier "$HOLD"
assert_eq "$(field 1002000 state) $(field 1002000 budget_spent_seconds)" "expired 1200" \
    "a hold past its cap no longer closes the gate and is not charged for it"

fresh older-helper
ID=$(create 1000000 "")
rm -rf "$IR_LOCK_ROOT/quiet/records/$ID"
assert_eq "$(field 1000040 budget_spent_seconds) $(field 1000400 budget_spent_seconds)" "40 40" \
    "a window whose record a helper without a ledger removed ends when it is missed"
printf '{"layout": 2}\n' > "$LEDGER/other.json"
assert_eq "$(field 1000400 budget_spent_seconds)" "40" "an entry of another layout is ignored"

fresh switch
ID=$(create 1000000 "")
at 1000100 disable test
assert_eq "$(field 1000400 budget_spent_seconds)" "100" "no time is charged under the switch"
at 1000500 enable
assert_eq "$(field 1000600 budget_spent_seconds)" "200" \
    "charging resumes when the switch is removed under a live window"

fresh untouched
"$IR_ACQUIRE" benchmark -- true 2>/dev/null
"$IR_ACQUIRE" --quiet-disable test
"$IR_ACQUIRE" --quiet-guard benchmark -- true 2>/dev/null
"$IR_ACQUIRE" --quiet-enable
assert_eq "$(count "$LEDGER")" "0" "unguarded benchmarks and the switch leave the ledger empty"
fresh unread
lease requester
spend 1000000 1800
IR_QUIET_NOW=1002000 IR_QUIET_OWNER=requester "$IR_ACQUIRE" benchmark -- true 2>/dev/null
assert_eq "$?" "0" "a spent budget does not refuse an unguarded benchmark"
at 1002000 disable test
IR_QUIET_NOW=1002000 IR_QUIET_OWNER=requester "$IR_ACQUIRE" --quiet-guard benchmark -- true \
    2>/dev/null
assert_eq "$?" "0" "nor a flagged one under the switch"

fresh refused-drain
lease busy
OUT=$(IR_QUIET_DRAIN=2 "$IR_ACQUIRE" --quiet-guard --quiet-report "$TMP_ROOT/drain" \
    benchmark -- true 2>&1)
RC=$?
assert_eq "$RC" "75" "a drain that runs out is refused"
assert_absent "$OUT" "QUIET-BUDGET" "a busy host is not reported as a spent budget"
assert_eq "$(tr -d '\r' < "$TMP_ROOT/drain")" "REFUSED" "its report has no cause line"
# `date` drops the fraction of a second, so the next whole one is past the drain's end.
SPENT=$(field "$(( $(date +%s) + 1 ))" budget_spent_seconds)
assert_eq "$(( SPENT >= 2 ))" "1" "the refused drain spends the time the gate was closed ($SPENT s)"

echo "the end of a budget:"
fresh late-barrier
lease requester
ID=$(BUDGET=100; create 1000000 requester)
OUT=$(at 1000150 barrier "$ID" 2>&1)
RC=$?
assert_eq "$RC" "75" "a barrier reached after the budget's end refuses"
assert_contains "$OUT" "QUIET-BUDGET" "and says that the budget ended it"
assert_eq "$(BUDGET=100; field 1000099 state) $(BUDGET=100; field 1000100 state)" \
    "waiting expired" "a waiting window stops closing the gate at its budget's end"

fresh queued
lease requester
IR_CPU_BUDGET=1 "$IR_ACQUIRE" cpu 1 -- sh -c "touch '$TMP_ROOT/slot'; sleep 4" &
SLOT_PID=$!
PIDS+=("$SLOT_PID")
for _ in $(seq 1 200); do [[ -e "$TMP_ROOT/slot" ]] && break; sleep 0.05; done
OUT=$(IR_CPU_BUDGET=1 IR_QUIET_BUDGET=1 IR_QUIET_OWNER=requester "$IR_ACQUIRE" --quiet-guard \
    --quiet-report "$TMP_ROOT/queued" benchmark -- touch "$TMP_ROOT/queued.ran" 2>&1)
RC=$?
wait "$SLOT_PID" 2>/dev/null || true
assert_eq "$RC" "75" "a call that queued past its budget's end is refused"
assert_contains "$OUT" "QUIET-BUDGET" "with the budget's line"
assert_eq "$(tr -d '\r' < "$TMP_ROOT/queued")" $'REFUSED\n- budget' "and the budget as its cause"
assert_eq "$([[ -e "$TMP_ROOT/queued.ran" ]] && echo ran || echo no)" "no" \
    "and its command does not run"

fresh overrun
lease requester
lease other
"$IR_ACQUIRE" --quiet-disable setup
rm -f "$TMP_ROOT/park.done"
cat > "$TMP_ROOT/overrun.sh" <<'SH'
"$1" --quiet-status > "$2/overrun.held"
for _ in $(seq 1 600); do
    [ -e "$2/park.done" ] && break
    sleep 0.1
done
"$1" --quiet-status > "$2/overrun.after"
echo "$?" > "$2/overrun.gate"
SH
"$IR_ACQUIRE" --quiet-enable
IR_QUIET_BUDGET=8 IR_QUIET_OWNER=requester "$IR_ACQUIRE" --quiet-guard \
    --quiet-report "$TMP_ROOT/overrun" benchmark -- \
    bash "$TMP_ROOT/overrun.sh" "$IR_ACQUIRE" "$TMP_ROOT" 2>/dev/null &
HOLD_PID=$!
PIDS+=("$HOLD_PID")
for _ in $(seq 1 200); do
    "$IR_ACQUIRE" --quiet-status >/dev/null && break
    sleep 0.05
done
( "$IR_ACQUIRE" --quiet-park other; touch "$TMP_ROOT/park.done" ) &
PIDS+=("$!")
wait "$HOLD_PID"
RC=$?
assert_eq "$RC" "76" "a hold that outlasts its budget is a breach"
assert_eq "$(head -1 "$TMP_ROOT/overrun" | tr -d '\r')" "BREACH" "its report reads BREACH"
assert_contains "$(cat "$TMP_ROOT/overrun")" "- budget" "and names the budget as a cause"
assert_contains "$(cat "$TMP_ROOT/overrun.held")" "held" "the hold began inside its budget"
assert_contains "$(cat "$TMP_ROOT/overrun.after")" "expired" \
    "the parked session resumes while the held command still runs"
assert_eq "$(tr -d '\r' < "$TMP_ROOT/overrun.gate")" "1" "and status reads the gate open"

echo "status:"
fresh states
status_line() {
    IR_QUIET_NOW="$1" "$IR_ACQUIRE" --quiet-status 2>&1
}
spend 999000 100
OUT=$(status_line 1000000); RC=$?
assert_eq "$RC ${OUT%% *}" "1 off" "off still reads an open gate"
assert_contains "$OUT" "budget_spent=100s budget_left=1700s" "off shows the budget"
ID=$(create 1000000 "")
OUT=$(status_line 1000010); RC=$?
assert_eq "$RC ${OUT%% *}" "0 waiting" "waiting still reads a closed gate"
at 1000020 barrier "$ID"
OUT=$(status_line 1000050); RC=$?
assert_eq "$RC ${OUT%% *}" "0 held" "held still reads a closed gate"
assert_contains "$OUT" "budget_spent=150s budget_left=1650s" "held shows the budget"
GATE_JSON=$(IR_QUIET_NOW=1000050 fleet-gate-status --json)
assert_eq "$(python3 -c '
import json, sys
window = json.load(sys.stdin)["quiet_window"]
print(window["state"], round(window["budget_left_seconds"]))' <<<"$GATE_JSON" | tr -d '\r')" \
    "held 1650" "fleet-gate-status reads the state and the budget by key"
at 1000100 finish "$ID" 0
OUT=$(status_line 1000110); RC=$?
assert_eq "$RC ${OUT%% *}" "0 linger" "linger still reads a closed gate"
assert_contains "$OUT" "budget_spent=210s budget_left=1590s" "linger shows the budget"
at 1000110 disable test
OUT=$(status_line 1000120); RC=$?
assert_eq "$RC ${OUT%% *}" "1 disabled" "disabled still reads an open gate"
assert_contains "$OUT" "budget_spent=210s budget_left=1590s" "disabled shows the budget"
assert_eq "$(field 1000120 budget_seconds) $(field 1000120 budget_period_seconds)" "1800 7200" \
    "the JSON form carries the budget and its period"

echo "--quiet-report:"
fresh report
lease late
"$IR_ACQUIRE" --quiet-lease late drop
IR_QUIET_REPORT_FILE="$TMP_ROOT/by-env" "$IR_ACQUIRE" --quiet-guard benchmark -- true 2>/dev/null
"$IR_ACQUIRE" --quiet-guard --quiet-report "$TMP_ROOT/by-flag" benchmark -- true 2>/dev/null
assert_eq "$(cat "$TMP_ROOT/by-flag")" "GUARDED" "a guarded hold's flag report reads GUARDED"
assert_eq "$(cat "$TMP_ROOT/by-flag")" "$(cat "$TMP_ROOT/by-env")" \
    "and is what the environment form writes"
BREACHING=("$IR_ACQUIRE" --quiet-lease late create "$$")
IR_QUIET_REPORT_FILE="$TMP_ROOT/by-env" "$IR_ACQUIRE" --quiet-guard benchmark -- \
    "${BREACHING[@]}" 2>/dev/null
assert_eq "$?" "76" "a lease raised inside the hold breaches it"
"$IR_ACQUIRE" --quiet-lease late drop
"$IR_ACQUIRE" --quiet-guard --quiet-report "$TMP_ROOT/by-flag" benchmark -- \
    "${BREACHING[@]}" 2>/dev/null
"$IR_ACQUIRE" --quiet-lease late drop
assert_eq "$(tr -d '\r' < "$TMP_ROOT/by-flag")" $'BREACH\nlate lease-created' \
    "a breach's flag report carries its cause"
assert_eq "$(cat "$TMP_ROOT/by-flag")" "$(cat "$TMP_ROOT/by-env")" \
    "and is what the environment form writes for it"
"$IR_ACQUIRE" --quiet-report "$TMP_ROOT/batch/quiet.report" benchmark -- \
    mkdir "$TMP_ROOT/batch" 2>/dev/null
assert_eq "$? $(tr -d '\r' < "$TMP_ROOT/batch/quiet.report")" "0 UNGUARDED" \
    "the report may sit in the directory the command creates"
"$IR_ACQUIRE" --quiet-report "$TMP_ROOT/gpu.report" gpu -- true 2>/dev/null
assert_eq "$?" "2" "--quiet-report is refused for another verb"

summarize "quiet budget tests"
