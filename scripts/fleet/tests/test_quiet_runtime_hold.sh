#!/usr/bin/env bash
# A leased session's registered runtime across a quiet window's hold.
#
# Every case owns a lock root and runs beside the others. Its lease holder
# stands in for the dispatch wrapper and launches the stand-in runtime: a
# process that waits on one call and takes a turn of work when it returns,
# which no hook gates.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
source "$SCRIPT_DIR/lib_assert.sh"

TMP_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/quiet-runtime-hold.XXXXXX")
cleanup() {
    local pids
    pids=$(jobs -p)
    # A stopped stand-in ignores the plain kill until it is continued.
    [[ -z "$pids" ]] || kill -CONT $pids 2>/dev/null
    for pid_file in "$TMP_ROOT"/*/runtime.pid; do
        [[ -f "$pid_file" ]] && kill -KILL "$(cat "$pid_file")" 2>/dev/null
    done
    [[ -z "$pids" ]] || kill $pids 2>/dev/null
    wait 2>/dev/null
    rm -rf "$TMP_ROOT"
}
trap cleanup EXIT

unset IR_QUIET_OWNER IR_QUIET_REPORT_FILE IR_QUIET_NOW IR_QUIET_MEASURE_ROOT
unset IR_QUIET_HOLD_RUNTIMES
export IR_HOST_TOML="$TMP_ROOT/no-host.toml"
export IR_QUIET_LINGER=0 IR_QUIET_MAX=120 IR_QUIET_DRAIN=45
# No case holds a call in a hook, so no hook start has to read quiet, and a
# turn that a loaded host gives a small share of a core must still read busy.
export IR_QUIET_SETTLE_CPU=.03 IR_QUIET_SETTLE_SAMPLE=1 IR_QUIET_SETTLE_QUIET=4
export PATH="$REPO_ROOT/engine/tools/bin:$REPO_ROOT/scripts/fleet:$PATH"

echo "The front-end's arguments"
out=$(IR_LOCK_ROOT="$TMP_ROOT/args-locks" ir-acquire --quiet-lease pane runtime abc 2>&1)
assert_eq "$?" "2" "a runtime that is not a pid exits 2"
assert_contains "$out" "expected <pid>" "the refusal names the missing pid"
out=$(IR_LOCK_ROOT="$TMP_ROOT/args-locks" ir-acquire --quiet-lease pane bogus 2>&1)
assert_eq "$?" "2" "an unknown lease action exits 2"
assert_contains "$out" "create|drop|runtime" "the refusal lists the runtime action"
out=$(IR_LOCK_ROOT="$TMP_ROOT/args-locks" IR_QUIET_HOLD_RUNTIMES=maybe \
    ir-acquire --quiet-guard benchmark -- true 2>&1)
assert_eq "$?" "2" "a switch that is neither on nor off exits 2"
assert_contains "$out" "hold_runtimes must be on or off, got 'maybe'" "the refusal names the value"
IR_LOCK_ROOT="$TMP_ROOT/args-locks" ir-acquire --quiet-lease absent runtime "$$"
assert_eq "$?" "0" "a runtime named to no lease is not an error"

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        echo "skip: native Windows has no stop signal; a runtime there is only sampled"
        summarize "quiet runtime hold tests"
        exit $?
        ;;
esac

cat > "$TMP_ROOT/runtime.py" <<'PY'
"""The stand-in runtime: waits on one call, then takes one turn of work."""
import pathlib
import sys
import time

root = pathlib.Path(sys.argv[1])
while not (root / "call-returned").exists():
    time.sleep(0.05)
(root / "turn-started").write_text("started\n")
# Runnable for the whole turn, so it is sampled at whatever share the host gives.
end = time.monotonic() + 4
while time.monotonic() < end:
    pass
(root / "turn-done").write_text("done\n")
while not (root / "end").exists():
    time.sleep(0.05)
PY

# wait_until <seconds> <command...>
wait_until() {
    local deadline=$(( SECONDS + $1 ))
    shift
    until "$@"; do
        (( SECONDS < deadline )) || return 1
        sleep 0.05
    done
}

# open_case <name> [unregistered] — a lease, its holder, the holder's runtime
# and the lease's session parker on their own lock root.
open_case() {
    CASE="$TMP_ROOT/$1"
    mkdir -p "$CASE/locks/quiet"
    export IR_LOCK_ROOT="$CASE/locks"
    (
        python3 "$TMP_ROOT/runtime.py" "$CASE" &
        echo "$!" > "$CASE/runtime.pid"
        wait
        # The holder outlives a runtime that is killed, as the wrapper does,
        # and spends nothing while it does.
        exec sleep 600
    ) 2>/dev/null &
    HOLDER_PID=$!
    wait_until 30 test -s "$CASE/runtime.pid"
    RUNTIME_PID=$(cat "$CASE/runtime.pid")
    ir-acquire --quiet-lease pane create "$HOLDER_PID"
    [[ "${2:-}" == unregistered ]] || ir-acquire --quiet-lease pane runtime "$RUNTIME_PID"
    ir-acquire --quiet-session pane "$HOLDER_PID" >/dev/null 2>&1 &
}

record_open() { compgen -G "$IR_LOCK_ROOT/quiet/records/*/record.json" >/dev/null; }

# request_hold [<owner>] — a guarded benchmark that holds until <case>/release.
request_hold() {
    IR_QUIET_OWNER="${1:-}" IR_QUIET_REPORT_FILE="$CASE/report" \
        ir-acquire --quiet-guard benchmark -- \
        sh -c "touch '$CASE/held'; until [ -f '$CASE/release' ]; do sleep .05; done" \
        >"$CASE/bench.out" 2>&1 &
    BENCH_PID=$!
    wait_until 30 record_open
    wait_until 90 test -f "$CASE/held"
}

runtime_stopped() {
    case "$(ps -o stat= -p "$RUNTIME_PID" 2>/dev/null | tr -d ' \r')" in
        T*) return 0 ;;
    esac
    return 1
}

# call_returns — the waited-on call returns inside the hold; records whether
# the runtime was stopped when the hold began and whether it took its turn.
call_returns() {
    # The benchmark command has started, so the barrier has returned.
    runtime_stopped && echo yes > "$CASE/stopped-inside"
    touch "$CASE/call-returned"
    if [[ -f "$CASE/stopped-inside" ]]; then
        sleep 4
        runtime_stopped || echo yes > "$CASE/continued-inside"
    else
        wait_until 60 test -f "$CASE/turn-done"
        # The samples that follow close over the turn's last CPU.
        sleep 2.5
    fi
    [[ -f "$CASE/turn-started" ]] && echo yes > "$CASE/turn-inside"
}

close_case() {
    touch "$CASE/release"
    wait "$BENCH_PID"
    echo "$?" > "$CASE/rc"
    wait_until 60 test -f "$CASE/turn-done" && echo yes > "$CASE/turn-after"
    end_case
}

end_case() {
    touch "$CASE/end"
    kill "$HOLDER_PID" 2>/dev/null
    wait "$HOLDER_PID" 2>/dev/null
}

# case_turn <name> [<switch>] [unregistered] — the call returns inside the hold.
case_turn() {
    [[ -z "${2:-}" ]] || export IR_QUIET_HOLD_RUNTIMES="$2"
    open_case "$1" "${3:-}"
    request_hold
    call_returns
    close_case
}

case_stale_row() {
    open_case stale-row
    python3 - "$IR_LOCK_ROOT/quiet/leases/pane/runtime.json" <<'PY'
import json
import pathlib
import sys

path = pathlib.Path(sys.argv[1])
row = json.loads(path.read_text())
row["lease"] = "an-earlier-lease"
path.write_text(json.dumps(row))
PY
    request_hold
    call_returns
    close_case
}

case_requester() {
    open_case requester
    request_hold pane
    call_returns
    close_case
}

case_owner_killed() {
    open_case owner-killed
    request_hold
    call_returns
    kill -KILL "$BENCH_PID"
    wait "$BENCH_PID" 2>/dev/null
    wait_until 60 test -f "$CASE/turn-done" && echo yes > "$CASE/turn-after-kill"
    [[ -f "$IR_LOCK_ROOT/quiet/leases/pane/runtime-held.json" ]] || echo yes > "$CASE/stop-cleared"
    touch "$CASE/release"
    end_case
}

case_lease_dropped() {
    open_case lease-dropped
    request_hold
    call_returns
    ir-acquire --quiet-lease pane drop
    wait_until 60 test -f "$CASE/turn-done" && echo yes > "$CASE/turn-after-drop"
    close_case
}

case_runtime_lost() {
    open_case runtime-lost
    request_hold
    call_returns
    kill -KILL "$RUNTIME_PID"
    sleep 1.5
    touch "$CASE/release"
    wait "$BENCH_PID"
    echo "$?" > "$CASE/rc"
    end_case
}

CASE_PIDS=()
for spec in "turn held" "turn switched-off off" "turn unregistered on unregistered" \
        stale_row requester owner_killed lease_dropped runtime_lost; do
    # shellcheck disable=SC2086
    case_$spec &
    CASE_PIDS+=("$!")
done
wait "${CASE_PIDS[@]}"

read_case() { cat "$TMP_ROOT/$1" 2>/dev/null; }

echo "A registered runtime whose call returns inside the hold"
assert_eq "$(read_case held/stopped-inside)" "yes" "the runtime is stopped inside the hold"
assert_eq "$(read_case held/continued-inside)" "" "it stays stopped while the hold lasts"
assert_eq "$(read_case held/turn-inside)" "" "it takes no turn inside the hold"
assert_eq "$(read_case held/rc)" "0" "the hold exits 0"
assert_eq "$(read_case held/report)" "GUARDED" "the hold reads GUARDED with no cause line"
assert_eq "$(read_case held/turn-after)" "yes" "the runtime takes its turn after the release"

echo "The same session with the hold switched off"
assert_eq "$(read_case switched-off/stopped-inside)" "" "the runtime is not stopped"
assert_eq "$(read_case switched-off/turn-inside)" "yes" "it takes its turn inside the hold"
assert_eq "$(read_case switched-off/rc)" "76" "the hold exits 76"
assert_contains "$(read_case switched-off/report)" "BREACH" "the hold reads BREACH"
assert_contains "$(read_case switched-off/report)" "pane busy" "the turn is named"

echo "A session that registered no runtime"
assert_eq "$(read_case unregistered/turn-inside)" "yes" "it takes its turn inside the hold"
assert_eq "$(read_case unregistered/rc)" "76" "the hold exits 76"
assert_contains "$(read_case unregistered/report)" "pane busy" "the turn is named"

echo "A runtime row left by an earlier lease of the tag"
assert_eq "$(read_case stale-row/stopped-inside)" "" "the process it names is not stopped"
assert_eq "$(read_case stale-row/turn-inside)" "yes" "the lease's runtime takes its turn"
assert_eq "$(read_case stale-row/rc)" "76" "the hold exits 76"

echo "The session that asked for the window"
assert_eq "$(read_case requester/stopped-inside)" "" "its runtime is not stopped"
assert_eq "$(read_case requester/turn-inside)" "yes" "its runtime stays able to work"
assert_eq "$(read_case requester/rc)" "76" "its work inside its own hold exits 76"
assert_contains "$(read_case requester/report)" "pane busy" "the work is named"

echo "A window whose owner is killed while it holds a runtime"
assert_eq "$(read_case owner-killed/stopped-inside)" "yes" "the runtime was stopped inside the hold"
assert_eq "$(read_case owner-killed/turn-after-kill)" "yes" "the session parker continues it"
assert_eq "$(read_case owner-killed/stop-cleared)" "yes" "the recorded stop is cleared"

echo "A lease dropped while its runtime is stopped"
assert_eq "$(read_case lease-dropped/stopped-inside)" "yes" "the runtime was stopped inside the hold"
assert_eq "$(read_case lease-dropped/turn-after-drop)" "yes" "the drop continues it"
assert_eq "$(read_case lease-dropped/rc)" "76" "the hold exits 76"
assert_contains "$(read_case lease-dropped/report)" "pane lease-dropped" "the dropped lease is named"

echo "A runtime that dies while it is stopped"
assert_eq "$(read_case runtime-lost/stopped-inside)" "yes" "the runtime was stopped inside the hold"
assert_eq "$(read_case runtime-lost/rc)" "76" "the hold exits 76"
assert_contains "$(read_case runtime-lost/report)" "pane runtime-gone" "the lost runtime is named by tag"
assert_contains "$(read_case runtime-lost/bench.out)" "QUIET-BREACH pane runtime-gone" \
    "the loss is printed with the breach"

if (( FAIL > 0 )); then
    for dir in "$TMP_ROOT"/*/; do
        [[ -f "$dir/rc" ]] || continue
        echo "--- $(basename "$dir"): rc=$(cat "$dir/rc")"
        cat "$dir/report" "$dir/bench.out" 2>/dev/null
    done
fi
summarize "quiet runtime hold tests"
