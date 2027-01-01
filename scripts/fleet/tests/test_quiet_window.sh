#!/usr/bin/env bash
# Engine benchmark quiet-window integration tests.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
source "$SCRIPT_DIR/lib_assert.sh"
source "$SCRIPT_DIR/lib_quiet_record.sh"

TMP_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/quiet-window.XXXXXX")
HELPERS="$REPO_ROOT/engine/tools/lib/concurrency_helpers.sh"
mkdir -p "$TMP_ROOT/default-runtime"
DEFAULT_ROOT_EXPORTED=false
if env -u IR_LOCK_ROOT XDG_RUNTIME_DIR="$TMP_ROOT/default-runtime" bash -c \
    'source "$1"; env | grep -qx "IR_LOCK_ROOT=$XDG_RUNTIME_DIR/irreden/locks"' _ "$HELPERS"; then
    DEFAULT_ROOT_EXPORTED=true
fi
assert_eq "$DEFAULT_ROOT_EXPORTED" "true" \
    "the default lock root is exported to quiet helper children"
export IR_LOCK_ROOT="$TMP_ROOT/locks"
export FLEET_STATE_DIR="$TMP_ROOT/fleet-state"
export FLEET_CONF=/dev/null
# Every window asserted here is opted in; test_quiet_guard.sh owns the default.
export IR_QUIET_GUARD=on
export IR_HOST_TOML="$TMP_ROOT/no-host.toml"
export IR_QUIET_LINGER=0
# The cap ends a request that still waits for its locks, so it outlasts the
# lock queue of a slow host; the cap case sets its own.
export IR_QUIET_MAX=60
export IR_QUIET_DRAIN=1
export IR_QUIET_SETTLE_CPU=0.25
export IR_QUIET_SETTLE_SAMPLE=0.05
export PATH="$REPO_ROOT/engine/tools/bin:$REPO_ROOT/scripts/fleet:$PATH"
IR_ACQUIRE="$REPO_ROOT/engine/tools/bin/ir-acquire"
HOLDER_PID=""
SIBLING_PIDS=()
PARK_PID=""
BENCH_PID=""
BUILD_PID=""
GPU_HOLD_PID=""
HOG_MARKER="$TMP_ROOT/hog"
HOG_START="$TMP_ROOT/hog.start"
HOG_END="$TMP_ROOT/hog.end"

stop_siblings() {
    local pid
    for pid in ${SIBLING_PIDS[@]+"${SIBLING_PIDS[@]}"}; do
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    done
    SIBLING_PIDS=()
}

cleanup() {
    stop_siblings
    [[ -n "$PARK_PID" ]] && kill "$PARK_PID" 2>/dev/null || true
    [[ -n "$BENCH_PID" ]] && kill "$BENCH_PID" 2>/dev/null || true
    [[ -n "$BUILD_PID" ]] && kill "$BUILD_PID" 2>/dev/null || true
    [[ -n "$GPU_HOLD_PID" ]] && kill "$GPU_HOLD_PID" 2>/dev/null || true
    [[ -n "$HOLDER_PID" ]] && kill "$HOLDER_PID" 2>/dev/null || true
    wait "$PARK_PID" 2>/dev/null || true
    wait "$BENCH_PID" 2>/dev/null || true
    wait "$BUILD_PID" 2>/dev/null || true
    wait "$GPU_HOLD_PID" 2>/dev/null || true
    wait "$HOLDER_PID" 2>/dev/null || true
    rm -rf "$TMP_ROOT"
}
trap cleanup EXIT

# parker_dir <tag> — where the parkers of the lease now holding <tag> keep rows.
parker_dir() {
    python3 - "$IR_LOCK_ROOT/quiet/leases/$1" <<'PY' | tr -d '\r'
import json
import pathlib
import sys

lease = pathlib.Path(sys.argv[1])
print((lease / "parkers" / json.loads((lease / "lease.json").read_text())["id"]).as_posix())
PY
}

start_holder() {
    rm -f "$HOG_MARKER" "$HOG_START" "$HOG_END"
    python3 - "$HOG_MARKER" "$HOG_START" "$HOG_END" <<'PY' &
import pathlib
import sys
import time

marker, started, ended = map(pathlib.Path, sys.argv[1:])
while True:
    if marker.exists():
        started.write_text(str(time.time()))
        value = 0
        while marker.exists():
            value = (value + 1) % 1000003
        ended.write_text(str(time.time()))
    time.sleep(0.01)
PY
    HOLDER_PID=$!
}

wait_for_file() {
    local path="$1"
    for _attempt in $(seq 1 1000); do
        [[ -e "$path" ]] && return 0
        sleep 0.02
    done
    return 1
}

# A benchmark command that hands back the gpu lock, creates $1, and holds its
# window until $2 exists.
HOLD_WITHOUT_GPU='"$IR_ACQUIRE_TOOL" --lease-release "$IR_RUN_LOCK_TOKEN"; touch "$1"; while [[ ! -e "$2" ]]; do sleep .05; done'

# Only the barrier child sees the fault. Refusal and sweep use the real files.
mkdir -p "$TMP_ROOT/inject"
cat > "$TMP_ROOT/inject/sitecustomize.py" <<'PY'
import json
import os
import sys
from pathlib import Path

if sys.argv[1:2] == ["barrier"]:
    fault = os.environ["BARRIER_FAULT"]
    leases = Path(os.environ["IR_LOCK_ROOT"]) / "quiet" / "leases"
    lease = leases / "pane"
    rows = lease / "parkers" / "one"
    rows.mkdir(parents=True)
    owner = {"owner_token": str(os.getpid())}
    (lease / "lease.json").write_text(json.dumps(dict(
        owner, tag="pane", id="one", holder_pid=os.getpid(), created_at=0)))
    for state in ("busy", "parked"):
        (rows / (state + ".json")).write_text(json.dumps(dict(
            owner, pid=os.getpid(), state=state)))

    original_open, original_replace, original_list = Path.open, os.replace, Path.iterdir

    def read(path, *args, **kwargs):
        if fault == "exit" and path.name == "record.json":
            raise SystemExit(1)
        if path.name == fault:
            raise OSError(5, "injected read", str(path))
        return original_open(path, *args, **kwargs)

    def replace(source, dest):
        if fault == "write" and Path(dest).name == "record.json":
            raise OSError(5, "injected write", str(dest))
        return original_replace(source, dest)

    def entries(path):
        if fault == "leases" and path == leases:
            raise OSError(5, "injected listing", str(path))
        return original_list(path)

    Path.open, os.replace, Path.iterdir = read, replace, entries
PY
for fault in exit write leases lease.json busy.json; do
    root="$TMP_ROOT/fault-$fault"
    mkdir -p "$root"
    OUT=$(IR_LOCK_ROOT="$root" PYTHONPATH="$TMP_ROOT/inject" BARRIER_FAULT="$fault" \
        IR_QUIET_REPORT_FILE="$root/report" "$IR_ACQUIRE" benchmark -- touch "$root/ran" 2>&1)
    RC=$?
    assert_eq "$RC" 75 "$fault refuses the benchmark"
    assert_contains "$OUT" "QUIET-REFUSED" "$fault names a refusal"
    case "$fault" in
        exit|write) assert_contains "$OUT" "barrier status 1" "$fault reports the child status" ;;
        *) assert_contains "$OUT" "$fault" "$fault names the incomplete poll" ;;
    esac
    assert_eq "$(head -1 "$root/report" 2>/dev/null)" REFUSED "$fault reports REFUSED"
    assert_eq "$(test -e "$root/ran" && echo ran)" "" "$fault leaves the command unrun"
    assert_eq "$(find "$root/quiet/records" -name record.json)" "" "$fault retires the record"
done

OUT=$("$IR_ACQUIRE" --quiet-status 2>&1)
RC=$?
assert_eq "$RC" "1" "an empty lock root is not gated"
assert_contains "$OUT" "off" "empty status says off"
mkdir -p "$IR_LOCK_ROOT/quiet/records/malformed"
printf '{"phase":"held"}\n' > "$IR_LOCK_ROOT/quiet/records/malformed/record.json"
OUT=$("$IR_ACQUIRE" --quiet-status 2>&1)
RC=$?
assert_eq "$RC" "1" "malformed record is ignored by status"
assert_contains "$OUT" "off" "malformed record cannot crash the evaluator"
rm -rf "$IR_LOCK_ROOT/quiet/records/malformed"

"$IR_ACQUIRE" --quiet-disable test
SECONDS=0
GATE_JSON=$(fleet-gate-status --json)
GATE_STATUS_SECONDS=$SECONDS
GATE_STATUS_FAST=false
if (( GATE_STATUS_SECONDS < 10 )); then
    GATE_STATUS_FAST=true
fi
assert_eq "$GATE_STATUS_FAST" "true" \
    "fleet-gate-status avoids host GitHub probes"
GATE_IDENTITIES=$(python3 -c 'import json,sys; print(json.load(sys.stdin)["github_identities"])' <<< "$GATE_JSON")
assert_eq "$GATE_IDENTITIES" "{}" \
    "fleet-gate-status has no configured GitHub identities"
GATE_OUT=$(fleet-gate-status 2>&1)
assert_contains "$GATE_OUT" "Quiet window: disabled reason=test" \
    "fleet-gate-status human output shows the disabled switch"
GATE_STATE=$(python3 -c 'import json,sys; print(json.load(sys.stdin)["quiet_window"]["state"])' <<< "$GATE_JSON")
assert_eq "$GATE_STATE" "disabled" "fleet-gate-status JSON embeds the switch state"
REPORT="$TMP_ROOT/unguarded.report"
OUT=$(IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" benchmark -- true 2>&1)
RC=$?
assert_eq "$RC" "0" "disabled benchmark preserves command success"
assert_contains "$OUT" "QUIET-UNGUARDED" "disabled benchmark names the unguarded result"
assert_eq "$(head -1 "$REPORT")" "UNGUARDED" "disabled report is unguarded"
"$IR_ACQUIRE" --quiet-enable

start_holder
"$IR_ACQUIRE" --quiet-lease stand-in create "$HOLDER_PID"
touch "$HOG_MARKER"
wait_for_file "$HOG_START"
REPORT="$TMP_ROOT/guarded.report"
IR_QUIET_DRAIN=3 IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" benchmark -- \
    python3 -c 'import pathlib,sys,time
started, release = map(pathlib.Path, sys.argv[1:])
started.write_text(str(time.time()))
while not release.exists(): time.sleep(.05)' "$TMP_ROOT/guarded.start" "$TMP_ROOT/guarded.release" \
    >"$TMP_ROOT/guarded.out" 2>&1 &
BENCH_PID=$!
for _attempt in $(seq 1 40); do
    OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
    [[ "$OUT" == *'"state": "waiting"'* || "$OUT" == *'"state": "draining"'* ]] && break
    sleep 0.05
done
IR_QUIET_OWNER=stand-in fleet-quiet-wait &
PARK_PID=$!
sleep 0.2
assert_absent "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/guarded.start" \
    "foreign CPU work holds the benchmark behind the barrier"
rm -f "$HOG_MARKER"
wait_for_file "$HOG_END"
for _attempt in $(seq 1 40); do
    OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
    [[ "$OUT" == *'"parked": 1'* ]] && break
    sleep 0.05
done
assert_contains "$OUT" '"parked": 1' "a quiet leased session acknowledges parking"
wait_for_file "$TMP_ROOT/guarded.start"
GATE_JSON=$(fleet-gate-status --json)
case "$GATE_JSON" in
    *'"state": "draining"'*|*'"state": "held"'*) GATE_LIVE=true ;;
    *) GATE_LIVE=false ;;
esac
assert_eq "$GATE_LIVE" "true" "fleet-gate-status JSON follows the live evaluator"
touch "$TMP_ROOT/guarded.release"

wait "$BENCH_PID"
RC=$?
BENCH_PID=""
OUT=$(cat "$TMP_ROOT/guarded.out")
assert_eq "$RC" "0" "benchmark runs after every lease is parked"
assert_eq "$(head -1 "$REPORT")" "GUARDED" "covered hold reports guarded"
ORDERED=$(python3 - "$HOG_END" "$TMP_ROOT/guarded.start" <<'PY'
import pathlib, sys
print(float(pathlib.Path(sys.argv[2]).read_text()) >= float(pathlib.Path(sys.argv[1]).read_text()))
PY
)
assert_eq "$ORDERED" "True" "measurement starts after the foreign hog ends"
wait "$PARK_PID" 2>/dev/null || true
PARK_PID=""
"$IR_ACQUIRE" --quiet-lease stand-in drop
kill "$HOLDER_PID" 2>/dev/null || true
wait "$HOLDER_PID" 2>/dev/null || true
HOLDER_PID=""

# A quiet lease that becomes busy after the barrier invalidates the hold even
# when it settles again before command exit.
start_holder
"$IR_ACQUIRE" --quiet-lease contaminator create "$HOLDER_PID"
REPORT="$TMP_ROOT/breach.report"
IR_QUIET_DRAIN=3 IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" benchmark -- \
    sh -c "touch '$TMP_ROOT/hold.started'; while [ ! -f '$TMP_ROOT/hold.release' ]; do sleep .05; done" \
    >"$TMP_ROOT/breach.out" 2>&1 &
BENCH_PID=$!
for _attempt in $(seq 1 100); do
    OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
    [[ "$OUT" == *'"state": "waiting"'* || "$OUT" == *'"state": "draining"'* ]] && break
    sleep 0.02
done
IR_QUIET_OWNER=contaminator fleet-quiet-wait &
PARK_PID=$!
wait_for_file "$TMP_ROOT/hold.started"
OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
assert_contains "$OUT" '"parked": 1' "lease is parked when the hold begins"
touch "$HOG_MARKER"
wait_for_file "$HOG_START"
for _attempt in $(seq 1 100); do
    OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
    [[ "$OUT" == *'"busy": 1'* ]] && break
    sleep 0.02
done
assert_contains "$OUT" '"busy": 1' "post-barrier hog makes the lease busy"
EVENT_COUNT=0
EVENT_SEEN=false
for _attempt in $(seq 1 100); do
    EVENT_COUNT=$(find "$IR_LOCK_ROOT/quiet/records" -path '*/events/*.json' -print | wc -l | tr -d ' ')
    if (( EVENT_COUNT > 0 )); then EVENT_SEEN=true; break; fi
    sleep 0.02
done
assert_eq "$EVENT_SEEN" "true" "post-barrier activity appends a breach event"
rm -f "$HOG_MARKER"
wait_for_file "$HOG_END"
touch "$TMP_ROOT/hold.release"
wait "$BENCH_PID"
RC=$?
BENCH_PID=""
wait "$PARK_PID" 2>/dev/null || true
PARK_PID=""
OUT=$(cat "$TMP_ROOT/breach.out")
assert_eq "$RC" "76" "post-barrier CPU activity invalidates the acquisition"
assert_eq "$(head -1 "$REPORT")" "BREACH" "contamination is machine-readable"
assert_contains "$OUT" "QUIET-BREACH contaminator busy" "breach names the active lease"
"$IR_ACQUIRE" --quiet-lease contaminator drop
kill "$HOLDER_PID" 2>/dev/null || true
wait "$HOLDER_PID" 2>/dev/null || true
HOLDER_PID=""

# A requester's own lease is sampled too. Sibling work outside ir-acquire's
# measurement subtree refuses, while work inside the command is excluded.
# A loaded host gives a busy process a small share of a core, so the threshold
# is low, the sample is long, and several siblings run.
requester_benchmark() {  # requester_benchmark <marker> <report>
    IR_QUIET_REPORT_FILE="$2" \
        IR_QUIET_DRAIN=5 IR_QUIET_SETTLE_CPU=.03 IR_QUIET_SETTLE_SAMPLE=.5 IR_QUIET_OWNER=requester \
        bash -c 'export IR_QUIET_MEASURE_ROOT=$$; "$1" benchmark -- touch "$2"' \
        _ "$IR_ACQUIRE" "$1" 2>&1
}
"$IR_ACQUIRE" --quiet-lease requester create "$BASHPID"
REPORT="$TMP_ROOT/requester-idle.report"
OUT=$(requester_benchmark "$TMP_ROOT/self-idle-ran" "$REPORT")
assert_eq "$?" "0" "a requester with no sibling work is admitted (control)"
assert_eq "$(head -1 "$REPORT")" "GUARDED" "the admitted requester run is guarded (control)"
assert_contains "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/self-idle-ran" \
    "the admitted requester command runs (control)"
for sibling in 1 2 3 4; do
    python3 -c 'import pathlib,sys
pathlib.Path(sys.argv[1]).write_text("running")
x=0
while True: x=(x+1)%1000003' "$TMP_ROOT/sibling-$sibling.running" &
    SIBLING_PIDS+=("$!")
done
for _attempt in $(seq 1 500); do
    RUNNING=$(find "$TMP_ROOT" -maxdepth 1 -name 'sibling-*.running' -size +0 | wc -l | tr -d ' ')
    (( RUNNING == ${#SIBLING_PIDS[@]} )) && break
    sleep 0.02
done
assert_eq "$RUNNING" "${#SIBLING_PIDS[@]}" "every requester sibling is running"
OUT=$(requester_benchmark "$TMP_ROOT/self-ran" "$TMP_ROOT/requester-busy.report")
RC=$?
assert_eq "$RC" "75" "requester sibling work refuses its own benchmark"
assert_contains "$OUT" "QUIET-REFUSED requester pid=$BASHPID state=busy" \
    "the refusal names the busy requester"
assert_absent "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/self-ran" \
    "refused requester command never runs"
stop_siblings
"$IR_ACQUIRE" --quiet-lease requester drop
REPORT="$TMP_ROOT/self-guarded.report"
OUT=$(IR_QUIET_REPORT_FILE="$REPORT" bash -c '
    tag=requester-control
    "$1" --quiet-lease "$tag" create "$$"
    IR_QUIET_OWNER="$tag" IR_QUIET_DRAIN=5 IR_QUIET_SETTLE_CPU=1.5 \
        bash -c '\''export IR_QUIET_MEASURE_ROOT=$$; "$1" benchmark -- python3 -c "$2"'\'' \
        _ "$1" "$2"
    rc=$?
    "$1" --quiet-lease "$tag" drop
    exit "$rc"
' _ "$IR_ACQUIRE" 'import subprocess,sys
work="""import time
end=time.time()+.7; x=0
while time.time()<end: x=(x+1)%1000003"""
workers=[subprocess.Popen([sys.executable, "-c", work]) for _ in range(4)]
sys.exit(max(worker.wait() for worker in workers))' 2>&1)
RC=$?
assert_eq "$RC" "0" "work inside the measurement subtree remains guarded"
assert_eq "$(head -1 "$REPORT")" "GUARDED" "measurement-subtree control is guarded"

sleep 30 &
HOLDER_PID=$!
"$IR_ACQUIRE" --quiet-lease busy-session create "$HOLDER_PID"
REPORT="$TMP_ROOT/refused.report"
# The drain outlasts the three acquires below on a host where each takes seconds.
IR_QUIET_DRAIN=9 IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" benchmark -- \
    touch "$TMP_ROOT/ran" >"$TMP_ROOT/refused.out" 2>&1 &
BENCH_PID=$!
for _attempt in $(seq 1 100); do
    OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
    [[ "$OUT" == *'"state": "draining"'* ]] && break
    sleep 0.02
done
assert_contains "$OUT" '"state": "draining"' "busy lease holds the benchmark in its drain"
env -u IR_QUIET_OWNER "$IR_ACQUIRE" --nonblock gpu -- true
assert_eq "$?" "0" "a draining benchmark does not own the gpu lock"
env -u IR_QUIET_OWNER "$IR_ACQUIRE" --nonblock perf -- true
assert_eq "$?" "0" "a draining benchmark does not own the perf lock"
SECONDS=0
IR_QUIET_OWNER=busy-session "$IR_ACQUIRE" --nonblock gpu -- \
    touch "$TMP_ROOT/nonblock-window.ran" >/dev/null 2>&1
RC=$?
assert_eq "$RC" "1" "nonblocking gpu refuses an active quiet window"
assert_eq "$(( SECONDS < 2 ))" "1" "nonblocking quiet refusal is prompt"
assert_absent "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" \
    "$TMP_ROOT/nonblock-window.ran" "nonblocking quiet refusal runs no command"
assert_eq "$(find "$IR_LOCK_ROOT/quiet/leases/busy-session/parkers" -name '*.json' 2>/dev/null | wc -l | tr -d ' ')" \
    "0" "nonblocking quiet refusal leaves no parker"
wait "$BENCH_PID"
RC=$?
BENCH_PID=""
assert_eq "$RC" "75" "an undrained lease refuses the acquisition"
assert_absent "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/ran" \
    "a refused benchmark never runs its command"
assert_eq "$(head -1 "$REPORT")" "REFUSED" "refusal is machine-readable"
"$IR_ACQUIRE" --quiet-lease busy-session drop
kill "$HOLDER_PID" 2>/dev/null || true
wait "$HOLDER_PID" 2>/dev/null || true
HOLDER_PID=""

# The barrier's held phase covers the benchmark's post-barrier GPU wait.
"$IR_ACQUIRE" gpu -- sh -c \
    "while [ ! -f '$TMP_ROOT/post-barrier-holder.release' ]; do sleep .05; done" \
    >"$TMP_ROOT/post-barrier-holder.out" 2>&1 &
GPU_HOLD_PID=$!
for _attempt in $(seq 1 100); do
    [[ -e "$IR_LOCK_ROOT/gpu/lock/owner" ]] && break
    sleep 0.02
done
REPORT="$TMP_ROOT/post-barrier.report"
IR_QUEUE_TIMEOUT=3 IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" benchmark -- \
    touch "$TMP_ROOT/post-barrier.ran" >"$TMP_ROOT/post-barrier.out" 2>&1 &
BENCH_PID=$!
for _attempt in $(seq 1 100); do
    OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
    [[ "$OUT" == *'"state": "held"'* ]] && break
    sleep 0.02
done
assert_contains "$OUT" '"state": "held"' "post-barrier gpu contention remains in the held phase"
assert_absent "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/post-barrier.ran" \
    "benchmark command waits for its post-barrier gpu grant"
touch "$TMP_ROOT/post-barrier-holder.release"
wait "$GPU_HOLD_PID" 2>/dev/null || true
GPU_HOLD_PID=""
wait "$BENCH_PID"
RC=$?
BENCH_PID=""
assert_eq "$RC" "0" "benchmark runs once the post-barrier gpu lock is granted"
assert_eq "$(head -1 "$REPORT")" "GUARDED" "post-barrier gpu wait remains guarded"

"$IR_ACQUIRE" gpu -- sh -c \
    "while [ ! -f '$TMP_ROOT/post-barrier-timeout-holder.release' ]; do sleep .05; done" \
    >"$TMP_ROOT/post-barrier-timeout-holder.out" 2>&1 &
GPU_HOLD_PID=$!
for _attempt in $(seq 1 100); do
    [[ -e "$IR_LOCK_ROOT/gpu/lock/owner" ]] && break
    sleep 0.02
done
OUT=$(IR_QUEUE_TIMEOUT=1 "$IR_ACQUIRE" benchmark -- \
    touch "$TMP_ROOT/post-barrier-timeout.ran" 2>&1)
RC=$?
assert_eq "$RC" "1" "post-barrier gpu contention keeps the queue timeout"
assert_contains "$OUT" "timeout waiting for lock lock (gpu, 1s)" \
    "bounded post-barrier wait names the gpu timeout"
assert_absent "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" \
    "$TMP_ROOT/post-barrier-timeout.ran" "timed-out post-barrier benchmark never runs"
touch "$TMP_ROOT/post-barrier-timeout-holder.release"
wait "$GPU_HOLD_PID" 2>/dev/null || true
GPU_HOLD_PID=""

# Non-benchmark verbs never publish a quiet request, and dead holders are
# reaped by the evaluator.
OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
"$IR_ACQUIRE" cpu 1 -- true
"$IR_ACQUIRE" gpu -- true
"$IR_ACQUIRE" perf -- true
RECORD_COUNT=$(find "$IR_LOCK_ROOT/quiet/records" -name record.json -print | wc -l | tr -d ' ')
assert_eq "$RECORD_COUNT" "0" "cpu, gpu, and perf acquisitions write no quiet record"
"$IR_ACQUIRE" --quiet-lease dead-holder create 999999
OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
assert_absent "$OUT" 'dead-holder' "dead-holder leases are ignored and reaped"

sleep 30 &
HOLDER_PID=$!
"$IR_ACQUIRE" --quiet-lease killed-parker create "$HOLDER_PID"
PARKERS=$(parker_dir killed-parker)
mkdir -p "$PARKERS"
printf '{"pid":999999,"state":"parked","quiet_since":0,"covered_through":9999999999}\n' \
    > "$PARKERS/dead.json"
OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
assert_contains "$OUT" '"tag": "killed-parker"' "live lease remains visible after its parker dies"
assert_contains "$OUT" '"state": "busy"' "killed parker makes its lease busy"
"$IR_ACQUIRE" --quiet-lease killed-parker drop
kill "$HOLDER_PID" 2>/dev/null || true
wait "$HOLDER_PID" 2>/dev/null || true
HOLDER_PID=""

sleep 30 &
HOLDER_PID=$!
"$IR_ACQUIRE" --quiet-lease delayed-drain create "$HOLDER_PID"
# The request is stamped a minute in the past, so its queue time exceeds both
# bounds while the bounds stay far above the process starts of a loaded host.
RECORD=$(IR_QUIET_NOW=$(( $(date +%s) - 60 )) \
    create_quiet_record "$$" --owner delayed --linger 0 --maximum 30 --drain 30)
PARKERS=$(parker_dir delayed-drain)
mkdir -p "$PARKERS"
printf '{"pid":%s,"owner_token":"%s","state":"parked","quiet_since":0,"covered_through":9999999999}\n' \
    "$HOLDER_PID" "$(owner_token "$HOLDER_PID")" > "$PARKERS/$HOLDER_PID.json"
OUT=$(python3 "$REPO_ROOT/engine/tools/lib/quiet_window.py" barrier "$RECORD" 2>&1)
RC=$?
assert_eq "$RC" "0" "lock-queue time does not consume the drain deadline"
REPORT="$TMP_ROOT/delayed-drain.report"
python3 "$REPO_ROOT/engine/tools/lib/quiet_window.py" finish "$RECORD" 0 --report "$REPORT"
RC=$?
assert_eq "$RC" "0" "lock-queue time does not consume the hold cap"
assert_eq "$(head -1 "$REPORT")" "GUARDED" "post-queue hold gets its full cap"
"$IR_ACQUIRE" --quiet-lease delayed-drain drop
kill "$HOLDER_PID" 2>/dev/null || true
wait "$HOLDER_PID" 2>/dev/null || true
HOLDER_PID=""

TEST_PID="$BASHPID"
RECORD=$(IR_QUIET_NOW=100 \
    create_quiet_record "$TEST_PID" --owner edge --linger 0 --maximum 1 --drain 1)
OUT=$(IR_QUIET_NOW=102 "$IR_ACQUIRE" --quiet-status --json 2>&1)
assert_contains "$OUT" '"state": "expired"' "past the stamped cap the window is expired"
python3 "$REPO_ROOT/engine/tools/lib/quiet_window.py" refuse "$RECORD"

# A shell that stays a shell: its token is read as soon as it starts.
( while :; do sleep 1; done ) &
HOLDER_PID=$!
RECORD=$(create_quiet_record "$HOLDER_PID" --owner doomed --linger 0 --maximum 10 --drain 1)
OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
assert_contains "$OUT" '"state": "waiting"' "a live requester holds the gate closed"
kill -9 "$HOLDER_PID" 2>/dev/null || true
wait "$HOLDER_PID" 2>/dev/null || true
HOLDER_PID=""
OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
assert_contains "$OUT" '"state": "off"' "a killed requester is reaped to off"

RECORD=$(create_quiet_record "$TEST_PID" --owner linger-edge --linger .5 --maximum 10 --drain 1)
python3 "$REPO_ROOT/engine/tools/lib/quiet_window.py" barrier "$RECORD"
python3 "$REPO_ROOT/engine/tools/lib/quiet_window.py" finish "$RECORD" 0
RELEASED_AT=$(python3 - "$IR_LOCK_ROOT/quiet/records/$RECORD/record.json" <<'PY'
import json
import pathlib
import sys

print(json.loads(pathlib.Path(sys.argv[1]).read_text())["released_at"])
PY
)
LINGER_NOW=$(python3 - "$RELEASED_AT" <<'PY'
import sys

print(float(sys.argv[1]) + 0.25)
PY
)
OUT=$(IR_QUIET_NOW="$LINGER_NOW" "$IR_ACQUIRE" --quiet-status --json 2>&1)
assert_contains "$OUT" '"state": "linger"' "released request holds the stamped linger edge"
EXPIRED_NOW=$(python3 - "$RELEASED_AT" <<'PY'
import sys

print(float(sys.argv[1]) + 0.75)
PY
)
OUT=$(IR_QUIET_NOW="$EXPIRED_NOW" "$IR_ACQUIRE" --quiet-status --json 2>&1)
assert_contains "$OUT" '"state": "off"' "gate opens after linger expires"

REPORT="$TMP_ROOT/cap.report"
OUT=$(IR_QUIET_MAX=.3 IR_QUIET_REPORT_FILE="$REPORT" \
    "$IR_ACQUIRE" benchmark -- sleep .5 2>&1)
RC=$?
assert_eq "$RC" "76" "a hold that crosses the cap is contaminated"
assert_contains "$(cat "$REPORT")" "cap" "cap breach is reported"

# A cooperating queued build parks instead of taking the last free CPU slot.
# Quiet-window deferral is not charged to its own short queue timeout.
sleep 30 &
HOLDER_PID=$!
"$IR_ACQUIRE" --quiet-lease queued-build create "$HOLDER_PID"
IR_QUIET_DRAIN=3 "$IR_ACQUIRE" benchmark -- \
    sh -c "touch '$TMP_ROOT/queue-hold.started'; while [ ! -f '$TMP_ROOT/queue-hold.release' ]; do sleep .05; done" \
    >"$TMP_ROOT/queue-benchmark.out" 2>&1 &
BENCH_PID=$!
for _attempt in $(seq 1 100); do
    OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
    [[ "$OUT" == *'"state": "waiting"'* || "$OUT" == *'"state": "draining"'* ]] && break
    sleep 0.02
done
IR_QUIET_OWNER=queued-build "$IR_ACQUIRE" --timeout 1 cpu 1 -- \
    touch "$TMP_ROOT/queued-build.started" >"$TMP_ROOT/queued-build.out" 2>&1 &
BUILD_PID=$!
wait_for_file "$TMP_ROOT/queue-hold.started"
sleep 1.2
assert_absent "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/queued-build.started" \
    "queued build does not launch inside the held window"
touch "$TMP_ROOT/queue-hold.release"
wait "$BENCH_PID"
BENCH_RC=$?
BENCH_PID=""
wait "$BUILD_PID"
BUILD_RC=$?
BUILD_PID=""
assert_eq "$BENCH_RC" "0" "queued build parks without contaminating the benchmark"
assert_eq "$BUILD_RC" "0" "queued build grants after deferral exceeded its timeout"
assert_contains "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/queued-build.started" \
    "queued build launches after the window closes"
"$IR_ACQUIRE" --quiet-lease queued-build drop
kill "$HOLDER_PID" 2>/dev/null || true
wait "$HOLDER_PID" 2>/dev/null || true
HOLDER_PID=""

# A queued gpu waiter keeps its contention budget while a benchmark window is
# held, and can wait longer than that budget in wall time before it runs. The
# gpu lock is free when the window closes, so none of the budget goes on the
# benchmark's own cleanup. The drain leaves a loaded host time to park the waiter.
sleep 30 &
HOLDER_PID=$!
"$IR_ACQUIRE" --quiet-lease gpu-waiter create "$HOLDER_PID"
IR_QUIET_DRAIN=9 "$IR_ACQUIRE" benchmark -- bash -c "$HOLD_WITHOUT_GPU" \
    _ "$TMP_ROOT/gpu-window.started" "$TMP_ROOT/gpu-window.release" \
    >"$TMP_ROOT/gpu-bench.out" 2>&1 &
BENCH_PID=$!
for _attempt in $(seq 1 100); do
    OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
    [[ "$OUT" == *'"state": "waiting"'* || "$OUT" == *'"state": "draining"'* ]] && break
    sleep 0.02
done
WAIT_START=$(date +%s)
IR_QUIET_OWNER=gpu-waiter IR_QUEUE_TIMEOUT=1 "$IR_ACQUIRE" gpu -- \
    touch "$TMP_ROOT/gpu-waiter.ran" >"$TMP_ROOT/gpu-waiter.out" 2>&1 &
BUILD_PID=$!
wait_for_file "$TMP_ROOT/gpu-window.started"
# Over 2 s, so whole-second stamps read more than the 1 s budget at any phase.
sleep 2.2
assert_absent "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/gpu-waiter.ran" \
    "gpu waiter remains parked after its contention budget elapses"
touch "$TMP_ROOT/gpu-window.release"
wait "$BENCH_PID"
BENCH_RC=$?
BENCH_PID=""
wait "$BUILD_PID"
RC=$?
BUILD_PID=""
WAIT_ELAPSED=$(( $(date +%s) - WAIT_START ))
assert_eq "$BENCH_RC" "0" "gpu waiter parks without contaminating the benchmark"
assert_eq "$RC" "0" "gpu waiter runs after the benchmark window closes"
assert_eq "$(( WAIT_ELAPSED > 1 ))" "1" \
    "gpu wall wait exceeds its eligible contention bound (${WAIT_ELAPSED}s > 1s)"
assert_contains "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/gpu-waiter.ran" \
    "gpu waiter command runs after the window closes"
assert_eq "$(find "$IR_LOCK_ROOT/quiet/leases/gpu-waiter/parkers" -name '*.json' 2>/dev/null | wc -l | tr -d ' ')" \
    "0" "completed gpu deferral drops its parker row"
"$IR_ACQUIRE" --quiet-lease gpu-waiter drop
kill "$HOLDER_PID" 2>/dev/null || true
wait "$HOLDER_PID" 2>/dev/null || true
HOLDER_PID=""

# Eligible contention before and after a window shares one timeout budget.
sleep 30 &
HOLDER_PID=$!
"$IR_ACQUIRE" --quiet-lease budget-waiter create "$HOLDER_PID"
"$IR_ACQUIRE" gpu -- sh -c \
    "while [ ! -f '$TMP_ROOT/budget-holder-a.release' ]; do sleep .05; done" \
    >"$TMP_ROOT/budget-holder-a.out" 2>&1 &
GPU_HOLD_PID=$!
for _attempt in $(seq 1 100); do
    [[ -e "$IR_LOCK_ROOT/gpu/lock/owner" ]] && break
    sleep 0.02
done
ELIGIBLE_START=$(date +%s)
IR_QUIET_OWNER=budget-waiter IR_QUEUE_TIMEOUT=4 "$IR_ACQUIRE" gpu -- \
    touch "$TMP_ROOT/budget-waiter.ran" >"$TMP_ROOT/budget-waiter.out" 2>&1 &
BUILD_PID=$!
sleep 2.2
IR_QUIET_DRAIN=9 "$IR_ACQUIRE" benchmark -- bash -c "$HOLD_WITHOUT_GPU" \
    _ "$TMP_ROOT/budget-window.released" "$TMP_ROOT/budget-window.exit" \
    >"$TMP_ROOT/budget-benchmark.out" 2>&1 &
BENCH_PID=$!
for _attempt in $(seq 1 100); do
    OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
    [[ "$OUT" == *'"state": "held"'* ]] && break
    sleep 0.02
done
assert_contains "$OUT" '"state": "held"' "budget fixture reaches the held quiet phase"
touch "$TMP_ROOT/budget-holder-a.release"
wait "$GPU_HOLD_PID" 2>/dev/null || true
GPU_HOLD_PID=""
wait_for_file "$TMP_ROOT/budget-window.released"
"$IR_ACQUIRE" gpu -- sh -c \
    "while [ ! -f '$TMP_ROOT/budget-holder-b.release' ]; do sleep .05; done" \
    >"$TMP_ROOT/budget-holder-b.out" 2>&1 &
GPU_HOLD_PID=$!
for _attempt in $(seq 1 100); do
    owner_pid=$(head -1 "$IR_LOCK_ROOT/gpu/lock/owner" 2>/dev/null || true)
    [[ "$owner_pid" == "$GPU_HOLD_PID" ]] && break
    sleep 0.02
done
sleep 2.2
assert_absent "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/budget-waiter.ran" \
    "quiet time longer than the remaining budget does not time out the waiter"
touch "$TMP_ROOT/budget-window.exit"
wait "$BENCH_PID"
BENCH_RC=$?
BENCH_PID=""
POST_START=$(date +%s)
wait "$BUILD_PID"
RC=$?
BUILD_PID=""
POST_ELAPSED=$(( $(date +%s) - POST_START ))
TOTAL_ELAPSED=$(( $(date +%s) - ELIGIBLE_START ))
assert_eq "$BENCH_RC" "0" "budget fixture benchmark exits guarded"
assert_eq "$RC" "1" "pre-window plus post-window contention reaches one budget"
assert_contains "$(cat "$TMP_ROOT/budget-waiter.out")" \
    "timeout waiting for lock lock (gpu, 4s)" "combined eligible contention names the timeout"
# A waiter that forgot its pre-window contention would read at least 5 here.
assert_eq "$(( POST_ELAPSED < 5 ))" "1" \
    "pre-window contention is retained after the window (${POST_ELAPSED}s < 5s)"
assert_eq "$(( TOTAL_ELAPSED > 4 ))" "1" \
    "quiet time extends wall wait beyond the eligible budget (${TOTAL_ELAPSED}s > 4s)"
touch "$TMP_ROOT/budget-holder-b.release"
wait "$GPU_HOLD_PID" 2>/dev/null || true
GPU_HOLD_PID=""
"$IR_ACQUIRE" --quiet-lease budget-waiter drop
kill "$HOLDER_PID" 2>/dev/null || true
wait "$HOLDER_PID" 2>/dev/null || true
HOLDER_PID=""

# A parker that errors (any exit but its deadline status) never proves the
# window closed, so the waiter fails closed instead of taking the resource.
# The stubs stand in for an open window whose parker exits <park-rc>; rc 0 is
# the control that the stubbed path does grant.
park_probe() {
    local verb="$1" park_rc="$2" lock_root="$TMP_ROOT/park-fail-$1-$2"
    IR_LOCK_ROOT="$lock_root" IR_QUIET_OWNER=park-fail IR_QUIET_ACQUIRE_VERB="" \
        bash -c '
            set -euo pipefail
            source "$1"
            ir_quiet_status() { return 0; }
            ir_quiet_park() { return "$PARK_RC"; }
            case "$2" in
                gpu) ir_acquire_exclusive lock gpu --timeout 2 ;;
                cpu) ir_acquire_cpu 1 --timeout 2 ;;
            esac
            touch "$3"
        ' _ "$HELPERS" "$verb" "$lock_root.ran" 2>&1
}
for verb in gpu cpu; do
    for park_rc in 2 1 143; do
        OUT=$(PARK_RC=$park_rc park_probe "$verb" "$park_rc")
        RC=$?
        assert_eq "$RC" "1" "$verb waiter fails closed when its parker exits $park_rc"
        assert_contains "$OUT" "quiet-window park for park-fail failed (exit $park_rc)" \
            "$verb waiter names the failed parker (exit $park_rc)"
        assert_absent "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" \
            "$TMP_ROOT/park-fail-$verb-$park_rc.ran" \
            "$verb waiter never runs its command after a parker exit $park_rc"
        assert_eq "$(find "$TMP_ROOT/park-fail-$verb-$park_rc" -name owner 2>/dev/null | wc -l | tr -d ' ')" \
            "0" "$verb waiter holds no lock after a parker exit $park_rc"
    done
    OUT=$(PARK_RC=0 park_probe "$verb" 0)
    RC=$?
    assert_eq "$RC" "0" "$verb waiter grants after a clean park (stub control)"
    assert_contains "$(find "$TMP_ROOT" -maxdepth 1 -type f -print)" "$TMP_ROOT/park-fail-$verb-0.ran" \
        "$verb waiter runs its command after a clean park (stub control)"
done

sleep 30 & holder_a=$!
sleep 30 & holder_b=$!
"$IR_ACQUIRE" --quiet-lease requester-a create "$holder_a"
"$IR_ACQUIRE" --quiet-lease requester-b create "$holder_b"
# Each drain outlasts the other requester's cleanup and park.
(
    IR_QUIET_OWNER=requester-a IR_QUIET_DRAIN=10 "$IR_ACQUIRE" benchmark -- \
        python3 -c 'import pathlib,sys,time; time.sleep(.3); pathlib.Path(sys.argv[1]).write_text(str(time.time()))' \
        "$TMP_ROOT/a.end"
    a_rc=$?
    IR_QUIET_OWNER=requester-a fleet-quiet-wait
    exit "$a_rc"
) >"$TMP_ROOT/a.out" 2>&1 & a_pid=$!
for _attempt in $(seq 1 100); do
    OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
    [[ "$OUT" == *'"state": "draining"'* || "$OUT" == *'"state": "held"'* ]] && break
    sleep .02
done
IR_QUIET_OWNER=requester-b IR_QUIET_DRAIN=10 "$IR_ACQUIRE" benchmark -- \
    python3 -c 'import pathlib,sys,time; pathlib.Path(sys.argv[1]).write_text(str(time.time()))' \
    "$TMP_ROOT/b.start" \
    >"$TMP_ROOT/b.out" 2>&1 & b_pid=$!
wait "$b_pid"; b_rc=$?
wait "$a_pid"; a_rc=$?
assert_eq "$a_rc" "0" "first competing benchmark exits guarded"
assert_eq "$b_rc" "0" "queued competing benchmark exits guarded"
ORDERED=$(python3 - "$TMP_ROOT/a.end" "$TMP_ROOT/b.start" <<'PY'
import pathlib, sys
print(float(pathlib.Path(sys.argv[2]).read_text()) >= float(pathlib.Path(sys.argv[1]).read_text()))
PY
)
assert_eq "$ORDERED" "True" "second benchmark starts after the first ends"
"$IR_ACQUIRE" --quiet-lease requester-a drop
"$IR_ACQUIRE" --quiet-lease requester-b drop
kill "$holder_a" "$holder_b" 2>/dev/null || true
wait "$holder_a" 2>/dev/null || true
wait "$holder_b" 2>/dev/null || true

sleep 30 & holder_a=$!
sleep 30 & holder_b=$!
"$IR_ACQUIRE" --quiet-lease no-park-a create "$holder_a"
"$IR_ACQUIRE" --quiet-lease no-park-b create "$holder_b"
IR_QUIET_OWNER=no-park-a IR_QUIET_DRAIN=.4 "$IR_ACQUIRE" benchmark -- true \
    >"$TMP_ROOT/no-park-a.out" 2>&1 & a_pid=$!
sleep .1
IR_QUIET_TEST_NO_QUEUE_PARK=1 IR_QUIET_OWNER=no-park-b IR_QUIET_DRAIN=.4 \
    "$IR_ACQUIRE" benchmark -- true >"$TMP_ROOT/no-park-b.out" 2>&1 & b_pid=$!
wait "$a_pid"; a_rc=$?
wait "$b_pid"; b_rc=$?
assert_eq "$a_rc" "75" "competing requester without queue parking is bounded"
assert_contains "$(cat "$TMP_ROOT/no-park-a.out")" "QUIET-REFUSED no-park-b" \
    "no-queue-park control names the competing requester"
assert_eq "$b_rc" "75" "the no-queue-park competitor also exits without deadlock"
"$IR_ACQUIRE" --quiet-lease no-park-a drop
"$IR_ACQUIRE" --quiet-lease no-park-b drop
kill "$holder_a" "$holder_b" 2>/dev/null || true
wait "$holder_a" 2>/dev/null || true
wait "$holder_b" 2>/dev/null || true

REPORT="$TMP_ROOT/mid-disable.report"
IR_QUIET_REPORT_FILE="$REPORT" "$IR_ACQUIRE" benchmark -- \
    sh -c "touch '$TMP_ROOT/mid-disable.started'; while [ ! -f '$TMP_ROOT/mid-disable.release' ]; do sleep .05; done" \
    >"$TMP_ROOT/mid-disable.out" 2>&1 &
BENCH_PID=$!
wait_for_file "$TMP_ROOT/mid-disable.started"
"$IR_ACQUIRE" --quiet-disable mid-hold
OUT=$("$IR_ACQUIRE" --quiet-status --json 2>&1)
RC=$?
assert_eq "$RC" "1" "disabled evaluator is an open gate"
assert_contains "$OUT" '"state": "disabled"' "all readers see a mid-hold switch flip"
touch "$TMP_ROOT/mid-disable.release"
wait "$BENCH_PID"
RC=$?
BENCH_PID=""
assert_eq "$RC" "76" "disabling during a guarded hold contaminates it"
assert_contains "$(cat "$REPORT")" "disabled" "mid-hold switch reason is reported"
"$IR_ACQUIRE" --quiet-enable

sleep 30 &
HOLDER_PID=$!
"$IR_ACQUIRE" --quiet-lease reenabled-session create "$HOLDER_PID"
OUT=$(IR_QUIET_DRAIN=.2 "$IR_ACQUIRE" benchmark -- true 2>&1)
RC=$?
assert_eq "$RC" "75" "re-enabled quiet window refuses a busy session again"
assert_contains "$OUT" "QUIET-REFUSED reenabled-session" \
    "re-enabled refusal names the busy lease"
"$IR_ACQUIRE" --quiet-lease reenabled-session drop
kill "$HOLDER_PID" 2>/dev/null || true
wait "$HOLDER_PID" 2>/dev/null || true
HOLDER_PID=""

sleep 30 & HOLDER_PID=$!
"$IR_ACQUIRE" --quiet-lease early-gpu create "$HOLDER_PID"
"$IR_ACQUIRE" gpu -- sh -c 'until test -f "$1/free"; do sleep .05; done' _ "$TMP_ROOT" &
GPU_HOLD_PID=$!
wait_for_file "$IR_LOCK_ROOT/gpu/lock/pid"
IR_QUIET_OWNER=early-gpu "$IR_ACQUIRE" --timeout 8 gpu -- \
    sh -c 'echo capture >> "$1"' _ "$TMP_ROOT/order" & BUILD_PID=$!
for _attempt in $(seq 1 100); do
    grep -qx "$BUILD_PID" "$IR_LOCK_ROOT"/gpu/queue/[0-9]* 2>/dev/null && break
    sleep .05
done
assert_contains "$(cat "$IR_LOCK_ROOT"/gpu/queue/[0-9]*)" "$BUILD_PID" "capture queued before window"
IR_QUIET_DRAIN=4 "$IR_ACQUIRE" --timeout 8 benchmark -- \
    sh -c 'echo benchmark >> "$1"' _ "$TMP_ROOT/order" & BENCH_PID=$!
for _attempt in $(seq 1 100); do
    grep -q ' parked ' "$IR_LOCK_ROOT"/gpu/queue/[0-9]* 2>/dev/null && break
    sleep .05
done
touch "$TMP_ROOT/free"
wait "$GPU_HOLD_PID"; GPU_HOLD_PID=""
wait "$BENCH_PID"; BENCH_PID=""
wait "$BUILD_PID"; BUILD_PID=""
assert_eq "$(cat "$TMP_ROOT/order")" $'benchmark\ncapture' "parked earlier GPU place lets the guard finish"
"$IR_ACQUIRE" --quiet-lease early-gpu drop
kill "$HOLDER_PID"
wait "$HOLDER_PID" 2>/dev/null
HOLDER_PID=""

summarize "quiet-window tests"
