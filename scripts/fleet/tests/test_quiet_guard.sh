#!/usr/bin/env bash
# The benchmark quiet guard: `[quiet] guard` decides whether an unflagged
# `ir-acquire benchmark` raises the host-wide window, `--quiet-guard` raises
# it for one call, and the `--quiet-disable` switch overrides both.
#
# Every case pins IR_HOST_TOML to a file under the temp root and starts with
# IR_QUIET_GUARD unset, so a developer's own host.toml never flips the default.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
source "$SCRIPT_DIR/lib_assert.sh"

TMP_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/quiet-guard.XXXXXX")
export IR_LOCK_ROOT="$TMP_ROOT/locks"
export IR_HOST_TOML="$TMP_ROOT/host.toml"
: > "$IR_HOST_TOML"
export FLEET_STATE_DIR="$TMP_ROOT/fleet-state"
export FLEET_CONF=/dev/null
export IR_CPU_BUDGET=4
export IR_QUIET_LINGER=0
export IR_QUIET_MAX=20
export IR_QUIET_DRAIN=1
export IR_QUIET_SETTLE_CPU=0.25
export IR_QUIET_SETTLE_SAMPLE=0.05
unset IR_QUIET_GUARD IR_QUIET_OWNER IR_QUIET_REPORT_FILE IR_QUIET_MEASURE_ROOT
unset IR_QUIET_TEST_NO_QUEUE_PARK IR_ACQUIRE_HOLDER_PID IR_ACQUIRE_HELD_VERB
export PATH="$REPO_ROOT/engine/tools/bin:$REPO_ROOT/scripts/fleet:$PATH"
IR_ACQUIRE="$REPO_ROOT/engine/tools/bin/ir-acquire"

BG_PIDS=()
cleanup() {
    local pid
    for pid in ${BG_PIDS[@]+"${BG_PIDS[@]}"}; do
        kill "$pid" 2>/dev/null || true
    done
    for pid in ${BG_PIDS[@]+"${BG_PIDS[@]}"}; do
        wait "$pid" 2>/dev/null || true
    done
    rm -rf "$TMP_ROOT"
}
trap cleanup EXIT

wait_for_file() {
    local path="$1"
    for _attempt in $(seq 1 250); do
        [[ -e "$path" ]] && return 0
        sleep 0.02
    done
    return 1
}

# wait_for_state <state>... — polls --quiet-status until its first token is one
# of the given states; prints the last status line.
wait_for_state() {
    local line=""
    for _attempt in $(seq 1 250); do
        line=$("$IR_ACQUIRE" --quiet-status 2>/dev/null)
        local want
        for want in "$@"; do
            [[ "${line%% *}" == "$want" ]] && { echo "$line"; return 0; }
        done
        sleep 0.02
    done
    echo "$line"
    return 1
}

record_count() {
    find "$IR_LOCK_ROOT/quiet/records" -mindepth 1 -maxdepth 1 2>/dev/null | wc -l | tr -d ' '
}

# busy_lease <tag> — a lease whose holder never parks, so any window drains to 75.
busy_lease() {
    sleep 120 &
    BG_PIDS+=("$!")
    "$IR_ACQUIRE" --quiet-lease "$1" create "$!"
}

# unflagged_busy_run <label> — an unflagged benchmark against a busy lease must
# run: exit 0 and UNGUARDED.
unflagged_busy_run() {
    local label="$1" report="$TMP_ROOT/$1.report" rc
    busy_lease "after-$label"
    IR_QUIET_REPORT_FILE="$report" "$IR_ACQUIRE" benchmark -- true >/dev/null 2>&1
    rc=$?
    assert_eq "$rc" "0" "$label: the next unflagged busy-lease run exits 0"
    assert_eq "$(head -1 "$report" 2>/dev/null)" "UNGUARDED" "$label: the next unflagged run reports UNGUARDED"
    "$IR_ACQUIRE" --quiet-lease "after-$label" drop
}

echo "[1] the default is off"
OUT=$("$IR_ACQUIRE" --quiet-status 2>&1)
RC=$?
assert_eq "$RC" "1" "default status exits 1 (no window)"
assert_eq "${OUT%% *}" "off" "default status state is off"
assert_contains "$OUT" "guard=off" "default status reports guard=off"
OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
assert_contains "$OUT" '"guard": "off"' "default JSON status reports the guard off"
assert_contains "$(fleet-gate-status 2>&1)" "Quiet window: off guard=off" \
    "fleet-gate-status shows the guard"

busy_lease busy-default
REPORT="$TMP_ROOT/default.report"
IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" benchmark -- \
    sh -c "touch '$TMP_ROOT/default.started'; while [ ! -f '$TMP_ROOT/default.release' ]; do sleep .05; done" \
    >"$TMP_ROOT/default.out" 2>&1 &
BENCH_PID=$!
BG_PIDS+=("$BENCH_PID")
wait_for_file "$TMP_ROOT/default.started"
assert_eq "$(record_count)" "0" "an unflagged benchmark creates no quiet record"
OUT=$("$IR_ACQUIRE" --quiet-status 2>&1)
assert_eq "${OUT%% *}" "off" "no window is raised while the unflagged command runs"
"$IR_ACQUIRE" --nonblock perf -- true >/dev/null 2>&1
assert_eq "$?" "1" "the unflagged benchmark still holds the perf lock"
"$IR_ACQUIRE" --nonblock gpu -- true >/dev/null 2>&1
assert_eq "$?" "1" "the unflagged benchmark still holds the gpu lock"
touch "$TMP_ROOT/default.release"
wait "$BENCH_PID"
RC=$?
assert_eq "$RC" "0" "an unflagged benchmark runs despite a busy lease"
assert_eq "$(head -1 "$REPORT")" "UNGUARDED" "an unflagged benchmark reports UNGUARDED"
assert_contains "$(cat "$TMP_ROOT/default.out")" "QUIET-UNGUARDED" "an unflagged benchmark says it is unguarded"
"$IR_ACQUIRE" --quiet-lease busy-default drop

echo "[2] each config layer"
printf '[quiet]\nguard = "on"\n' > "$IR_HOST_TOML"
OUT=$("$IR_ACQUIRE" --quiet-status 2>&1)
assert_contains "$OUT" "guard=on" "host.toml guard = on shows in status"
busy_lease busy-layers
REPORT="$TMP_ROOT/host-on.report"
IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" benchmark -- touch "$TMP_ROOT/host-on.ran" >/dev/null 2>&1
assert_eq "$?" "75" "host.toml guard = on refuses the busy-lease run"
assert_eq "$(head -1 "$REPORT")" "REFUSED" "host.toml guard = on reports REFUSED"
REPORT="$TMP_ROOT/env-off.report"
IR_QUIET_GUARD=off IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" benchmark -- true >/dev/null 2>&1
assert_eq "$?" "0" "IR_QUIET_GUARD=off beats host.toml"
assert_eq "$(head -1 "$REPORT")" "UNGUARDED" "IR_QUIET_GUARD=off reports UNGUARDED"
"$IR_ACQUIRE" --quiet-lease busy-layers drop
: > "$IR_HOST_TOML"

OUT=$(IR_QUIET_GUARD=bogus "$IR_ACQUIRE" --quiet-status 2>&1)
RC=$?
assert_eq "$RC" "1" "a bad guard value keeps the status exit code"
assert_contains "$OUT" "guard=invalid" "a bad guard value is reported as invalid"
"$IR_ACQUIRE" cpu 4 -- sh -c "touch '$TMP_ROOT/cpu-hog.started'; while [ ! -f '$TMP_ROOT/cpu-hog.release' ]; do sleep .05; done" \
    >/dev/null 2>&1 &
CPU_HOG_PID=$!
BG_PIDS+=("$CPU_HOG_PID")
wait_for_file "$TMP_ROOT/cpu-hog.started"
SECONDS=0
OUT=$(IR_QUIET_GUARD=bogus IR_QUEUE_TIMEOUT=5 "$IR_ACQUIRE" benchmark -- touch "$TMP_ROOT/bogus.ran" 2>&1)
RC=$?
assert_eq "$RC" "2" "IR_QUIET_GUARD=bogus exits 2"
assert_eq "$(( SECONDS < 3 ))" "1" "a bad guard value exits before queueing on a lock"
assert_contains "$OUT" "must be on or off" "a bad guard value names the valid values"
assert_absent "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/bogus.ran" \
    "a bad guard value runs no command"
touch "$TMP_ROOT/cpu-hog.release"
wait "$CPU_HOG_PID"
"$IR_ACQUIRE" --quiet-guard gpu -- true >/dev/null 2>&1
assert_eq "$?" "2" "--quiet-guard with a non-benchmark verb exits 2"

echo "[3] guarded outcomes under --quiet-guard alone"
sleep 120 &
PARKED_HOLDER=$!
BG_PIDS+=("$PARKED_HOLDER")
"$IR_ACQUIRE" --quiet-lease parked-session create "$PARKED_HOLDER"
REPORT="$TMP_ROOT/guarded.report"
IR_QUIET_DRAIN=5 IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" --quiet-guard benchmark -- \
    sh -c "'$IR_ACQUIRE' --quiet-status > '$TMP_ROOT/guarded.inside'" \
    >"$TMP_ROOT/guarded.out" 2>&1 &
BENCH_PID=$!
BG_PIDS+=("$BENCH_PID")
wait_for_state waiting draining >/dev/null
IR_QUIET_OWNER=parked-session "$IR_ACQUIRE" --quiet-park &
BG_PIDS+=("$!")
wait "$BENCH_PID"
RC=$?
assert_eq "$RC" "0" "a flagged run with every lease parked exits 0"
assert_eq "$(head -1 "$REPORT")" "GUARDED" "a flagged run with every lease parked reports GUARDED"
assert_eq "$(cut -d' ' -f1 "$TMP_ROOT/guarded.inside")" "held" \
    "status read inside a flagged run shows held"
"$IR_ACQUIRE" --quiet-lease parked-session drop

busy_lease busy-flagged
REPORT="$TMP_ROOT/refused.report"
IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" --quiet-guard benchmark -- \
    touch "$TMP_ROOT/refused.ran" >/dev/null 2>&1
assert_eq "$?" "75" "a flagged run with a busy lease exits 75"
assert_eq "$(head -1 "$REPORT")" "REFUSED" "a flagged run with a busy lease reports REFUSED"
"$IR_ACQUIRE" --quiet-lease busy-flagged drop

# The holder idles until it sees the go file, then spins until the stop file.
python3 - "$TMP_ROOT/hog.go" "$TMP_ROOT/hog.stop" <<'PY' &
import pathlib, sys, time
go, stop = map(pathlib.Path, sys.argv[1:])
while not go.exists():
    time.sleep(0.01)
value = 0
while not stop.exists():
    value = (value + 1) % 1000003
PY
HOG_PID=$!
BG_PIDS+=("$HOG_PID")
"$IR_ACQUIRE" --quiet-lease breacher create "$HOG_PID"
REPORT="$TMP_ROOT/breach.report"
IR_QUIET_DRAIN=5 IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" --quiet-guard benchmark -- \
    sh -c "touch '$TMP_ROOT/breach.started'; while [ ! -f '$TMP_ROOT/breach.release' ]; do sleep .05; done" \
    >"$TMP_ROOT/breach.out" 2>&1 &
BENCH_PID=$!
BG_PIDS+=("$BENCH_PID")
wait_for_state waiting draining >/dev/null
IR_QUIET_OWNER=breacher "$IR_ACQUIRE" --quiet-park &
BG_PIDS+=("$!")
wait_for_file "$TMP_ROOT/breach.started"
touch "$TMP_ROOT/hog.go"
for _attempt in $(seq 1 250); do
    [[ -n "$(find "$IR_LOCK_ROOT/quiet/records" -path '*/events/*.json' -print 2>/dev/null)" ]] && break
    sleep 0.02
done
touch "$TMP_ROOT/hog.stop" "$TMP_ROOT/breach.release"
wait "$BENCH_PID"
RC=$?
assert_eq "$RC" "76" "activity after a flagged run's barrier exits 76"
assert_eq "$(head -1 "$REPORT")" "BREACH" "activity after a flagged run's barrier reports BREACH"
"$IR_ACQUIRE" --quiet-lease breacher drop

echo "[3b] an unguarded benchmark from a leased session parks while it queues"
# mixed_run <label> [extra env for the unflagged run] — a flagged run holds cpu
# behind lease L's barrier while L's own session queues an unflagged benchmark.
mixed_run() {
    local label="$1"
    shift
    local dir="$TMP_ROOT/$label"
    mkdir -p "$dir"
    # The lease holder is the session: idle until go, then it runs the
    # unflagged benchmark as L in the foreground.
    bash -c 'dir="$1" acquire="$2"
        shift 2
        while [ ! -f "$dir/go" ]; do sleep .05; done
        env "$@" IR_QUIET_OWNER=L IR_QUIET_REPORT_FILE="$dir/unflagged.report" \
            "$acquire" benchmark -- touch "$dir/unflagged.ran"
        echo $? > "$dir/unflagged.rc"' _ "$dir" "$IR_ACQUIRE" "$@" 2>"$dir/unflagged.err" &
    local session=$!
    BG_PIDS+=("$session")
    "$IR_ACQUIRE" --quiet-lease L create "$session"
    IR_QUIET_DRAIN=4 IR_QUIET_REPORT_FILE="$dir/flagged.report" "$IR_ACQUIRE" --quiet-guard benchmark -- \
        touch "$dir/flagged.ran" >"$dir/flagged.out" 2>&1 &
    local flagged=$!
    BG_PIDS+=("$flagged")
    wait_for_state draining >/dev/null
    touch "$dir/go"
    wait "$flagged"
    echo $? > "$dir/flagged.rc"
    wait "$session"
    "$IR_ACQUIRE" --quiet-lease L drop
}
mixed_run mixed
assert_eq "$(cat "$TMP_ROOT/mixed/flagged.rc")" "0" "the flagged run is not refused by a queued unflagged benchmark"
assert_eq "$(head -1 "$TMP_ROOT/mixed/flagged.report")" "GUARDED" "the flagged run reports GUARDED"
assert_eq "$(cat "$TMP_ROOT/mixed/unflagged.rc")" "0" "the queued unflagged run then completes"
assert_eq "$(head -1 "$TMP_ROOT/mixed/unflagged.report")" "UNGUARDED" "the queued unflagged run reports UNGUARDED"
mixed_run mixed-control IR_QUIET_TEST_NO_QUEUE_PARK=1
assert_eq "$(cat "$TMP_ROOT/mixed-control/flagged.rc")" "75" \
    "control: without the unguarded parker the flagged run is refused"
assert_eq "$(find "$IR_LOCK_ROOT/quiet/leases" -path '*/parkers/*.json' 2>/dev/null | wc -l | tr -d ' ')" "0" \
    "the unguarded parker leaves no row behind"

echo "[3c] the unguarded parker outlives a closed window"
# B (unflagged, lease L) queues on cpu before any window exists, so its parker
# starts with nothing to park for. A flagged run then reaches its barrier while
# B is still queued. Slots are taken lowest first: a hog on slots 2-3 with
# slot 1 free blocks B's three-slot take but fits A's one-slot take.
dir="$TMP_ROOT/follow"
mkdir -p "$dir"
hold_cpu() {
    "$IR_ACQUIRE" cpu "$1" -- sh -c "touch '$dir/$2.started'; while [ ! -f '$dir/$2.release' ]; do sleep .05; done" \
        >/dev/null 2>&1 &
    BG_PIDS+=("$!")
    wait_for_file "$dir/$2.started"
}
hold_cpu 1 slot1
SLOT1_PID=${BG_PIDS[${#BG_PIDS[@]}-1]}
hold_cpu 2 slots23
SLOTS23_PID=${BG_PIDS[${#BG_PIDS[@]}-1]}
touch "$dir/slot1.release"
wait "$SLOT1_PID"
bash -c 'dir="$1" acquire="$2"
    while [ ! -f "$dir/go" ]; do sleep .05; done
    IR_QUIET_OWNER=L IR_QUEUE_TIMEOUT=60 IR_QUIET_REPORT_FILE="$dir/unflagged.report" \
        "$acquire" benchmark -- true
    echo $? > "$dir/unflagged.rc"' _ "$dir" "$IR_ACQUIRE" 2>"$dir/unflagged.err" &
SESSION_PID=$!
BG_PIDS+=("$SESSION_PID")
"$IR_ACQUIRE" --quiet-lease L create "$SESSION_PID"
touch "$dir/go"
for _attempt in $(seq 1 250); do
    [[ -n "$(find "$IR_LOCK_ROOT/quiet/leases/L/parkers" -name '*.json' 2>/dev/null)" ]] && break
    sleep 0.02
done
sleep 0.5
assert_eq "$(record_count)" "0" "the queued unguarded run's parker started with no window open"
IR_CPU_BUDGET=2 IR_QUEUE_TIMEOUT=10 IR_QUIET_DRAIN=4 IR_QUIET_REPORT_FILE="$dir/flagged.report" \
    "$IR_ACQUIRE" --quiet-guard benchmark -- true >"$dir/flagged.out" 2>&1
assert_eq "$?" "0" "a flagged run is not refused by an unguarded run queued before its window"
assert_eq "$(head -1 "$dir/flagged.report" 2>/dev/null)" "GUARDED" "that flagged run reports GUARDED"
touch "$dir/slots23.release"
wait "$SLOTS23_PID"
wait "$SESSION_PID"
assert_eq "$(cat "$dir/unflagged.rc" 2>/dev/null)" "0" "the early unguarded run then completes"
assert_eq "$(head -1 "$dir/unflagged.report" 2>/dev/null)" "UNGUARDED" "the early unguarded run reports UNGUARDED"
"$IR_ACQUIRE" --quiet-lease L drop

echo "[3d] the unguarded parker ends with its launcher and its lease"
# parker_rows <tag> — the parker rows under lease <tag>, one path per line.
parker_rows() {
    find "$IR_LOCK_ROOT/quiet/leases/$1/parkers" -name '*.json' 2>/dev/null
}
# leased_unflagged <label> — an unflagged benchmark from lease L's session that
# runs until killed; prints the acquire's pid and its follow parker's pid.
leased_unflagged() {
    local label="$1" row="" acquire
    rm -f "$TMP_ROOT/$label.pid" "$TMP_ROOT/$label.started"
    IR_QUIET_OWNER=L "$IR_ACQUIRE" benchmark -- \
        sh -c "echo \$\$ > '$TMP_ROOT/$label.pid'; touch '$TMP_ROOT/$label.started'; while :; do sleep .05; done" \
        >/dev/null 2>&1 &
    acquire=$!
    BG_PIDS+=("$acquire")
    wait_for_file "$TMP_ROOT/$label.started"
    for _attempt in $(seq 1 250); do
        row=$(parker_rows L | head -1)
        [[ -n "$row" ]] && break
        sleep 0.02
    done
    row=$(basename "${row:-0-.json}")
    echo "$acquire ${row%%-*}"
}
# wait_gone <pid> — polls up to 5 s for <pid> to exit; 0 when it did.
wait_gone() {
    for _attempt in $(seq 1 250); do
        kill -0 "$1" 2>/dev/null || return 0
        sleep 0.02
    done
    return 1
}

busy_lease L
read -r ACQ_PID PARKER_PID <<< "$(leased_unflagged follow-kill)"
assert_eq "$([[ "$PARKER_PID" -gt 0 ]] && kill -0 "$PARKER_PID" 2>/dev/null && echo live)" "live" \
    "SIGKILL: the leased unguarded run starts a follow parker"
kill -KILL "$ACQ_PID" "$(cat "$TMP_ROOT/follow-kill.pid")" 2>/dev/null
wait "$ACQ_PID" 2>/dev/null
wait_gone "$PARKER_PID"
assert_eq "$?" "0" "SIGKILL: the follow parker exits once its launcher is gone"
assert_eq "$(parker_rows L | wc -l | tr -d ' ')" "0" "SIGKILL: the follow parker's row is gone"
"$IR_ACQUIRE" --quiet-lease L drop

busy_lease L
read -r ACQ_PID PARKER_PID <<< "$(leased_unflagged follow-drop)"
"$IR_ACQUIRE" --quiet-lease L drop
wait_gone "$PARKER_PID"
assert_eq "$?" "0" "lease drop: the follow parker exits"
sleep 0.5
assert_eq "$([[ -e "$IR_LOCK_ROOT/quiet/leases/L" ]] && echo present || echo absent)" "absent" \
    "lease drop: the follow parker does not recreate the lease"
kill "$ACQ_PID" "$(cat "$TMP_ROOT/follow-drop.pid")" 2>/dev/null
wait "$ACQ_PID" 2>/dev/null

busy_lease L
read -r ACQ_PID PARKER_PID <<< "$(leased_unflagged follow-replace)"
"$IR_ACQUIRE" --quiet-lease L drop
busy_lease L
wait_gone "$PARKER_PID"
assert_eq "$?" "0" "lease replacement: the old follow parker exits"
assert_eq "$(kill -0 "$ACQ_PID" 2>/dev/null && echo live)" "live" \
    "lease replacement: its launcher is still running"
assert_eq "$(parker_rows L | wc -l | tr -d ' ')" "0" \
    "lease replacement: the old parker leaves no row in the new lease"
assert_contains "$("$IR_ACQUIRE" --quiet-status --json 2>&1)" '"tag": "L"' \
    "lease replacement: the new lease stands"
kill "$ACQ_PID" "$(cat "$TMP_ROOT/follow-replace.pid")" 2>/dev/null
wait "$ACQ_PID" 2>/dev/null
"$IR_ACQUIRE" --quiet-lease L drop

echo "[4] the flag does not outlive its call"
"$IR_ACQUIRE" --quiet-guard benchmark -- true >/dev/null 2>&1
assert_eq "$?" "0" "a flagged run with no leases exits 0"
OUT=$("$IR_ACQUIRE" --quiet-status 2>&1)
assert_eq "${OUT%% *}" "off" "after a clean flagged run the status is off"
assert_eq "$(record_count)" "0" "after a clean flagged run no record is left"
unflagged_busy_run clean-exit

for signal in KILL TERM; do
    rm -f "$TMP_ROOT/sig.pid" "$TMP_ROOT/sig.started"
    "$IR_ACQUIRE" --quiet-guard benchmark -- \
        sh -c "echo \$\$ > '$TMP_ROOT/sig.pid'; touch '$TMP_ROOT/sig.started'; while :; do sleep .05; done" \
        >/dev/null 2>&1 &
    ACQ_PID=$!
    BG_PIDS+=("$ACQ_PID")
    wait_for_file "$TMP_ROOT/sig.started"
    OUT=$(wait_for_state held)
    assert_eq "${OUT%% *}" "held" "SIG$signal: the flagged run holds the window"
    kill "-$signal" "$ACQ_PID" "$(cat "$TMP_ROOT/sig.pid")" 2>/dev/null
    wait "$ACQ_PID" 2>/dev/null
    OUT=$(wait_for_state off)
    assert_eq "${OUT%% *}" "off" "SIG$signal: the status reads off afterwards"
    assert_eq "$(record_count)" "0" "SIG$signal: no record is left"
    unflagged_busy_run "sig-$signal"
done

echo "[5] the kill switch wins"
"$IR_ACQUIRE" --quiet-disable r
OUT=$("$IR_ACQUIRE" --quiet-guard benchmark -- \
    sh -c "find '$IR_LOCK_ROOT/quiet/records' -mindepth 1 -maxdepth 1 | wc -l > '$TMP_ROOT/switch.records'" 2>&1)
assert_eq "$?" "0" "a flagged run under the switch exits 0"
assert_contains "$OUT" "QUIET-UNGUARDED" "a flagged run under the switch is unguarded"
assert_eq "$(tr -d ' ' < "$TMP_ROOT/switch.records")" "0" "a flagged run under the switch creates no record"
OUT=$(IR_QUIET_GUARD=on "$IR_ACQUIRE" --quiet-status 2>&1)
assert_eq "${OUT%% *}" "disabled" "status under the switch reads disabled"
assert_contains "$OUT" "reason=r" "status under the switch names its reason"
assert_contains "$OUT" "guard=off" "status under the switch reports guard=off"
"$IR_ACQUIRE" --quiet-enable
busy_lease busy-reenabled
IR_QUIET_REPORT_FILE="$TMP_ROOT/reenabled.report" "$IR_ACQUIRE" --quiet-guard benchmark -- true >/dev/null 2>&1
assert_eq "$?" "75" "after --quiet-enable a flagged busy-lease run exits 75"
"$IR_ACQUIRE" --quiet-lease busy-reenabled drop

summarize "quiet-guard tests"
