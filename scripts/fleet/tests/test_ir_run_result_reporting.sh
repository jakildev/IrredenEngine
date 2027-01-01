#!/usr/bin/env bash
# Tests for ir-run's clean-exit RESULT reporting (engine/tools/bin/ir-run).
#
# The fleet's clean-exit policy (docs/agents/FLEET.md §"Clean-exit policy")
# keys off ir-run's one-line verdicts, so their shape and exit-code
# propagation are contract, not cosmetics:
#
#   RESULT=CLEAN exe=<name> exit=0                — ran + exited 0
#   RESULT=CRASH exe=<name> exit=<rc> signal=<..> — FAILED, code propagated
#   RESULT=ALIVE-TIMEOUT exe=<name> ...           — watchdog kill, healthy
#   RESULT=TERM-IGNORED exe=<name> exit=1 ...     — TERM did not stop it;
#                                                   SIGKILLed, FAILED
#   RESULT=HOST-CLOSED exe=<name> exit=<rc> event=Application-Hang/1002 at=<t>
#                                                 — Windows hang handling
#                                                   closed it; re-run
#
# Hermetic: a fake build dir with tiny scripts stands in for real demos.
# The plain --timeout cases take no ir-acquire lock off Windows (on native
# Windows ir-run wraps every run); every case uses an isolated IR_LOCK_ROOT
# so none touches the host's real locks. Every case also runs the
# HOST-CLOSED check against stubbed seams (identity, clock, event query,
# one attempt), so none reads the host's Application log or sleeps between
# query attempts; the default query returns no events.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
IR_RUN="$REPO_ROOT/engine/tools/bin/ir-run"
IR_ACQUIRE="$REPO_ROOT/engine/tools/bin/ir-acquire"

# shellcheck source=lib_assert.sh
source "$SCRIPT_DIR/lib_assert.sh"

if [[ ! -x "$IR_RUN" ]]; then
    echo "test setup: ir-run not found at $IR_RUN" >&2
    exit 1
fi

FAKE_BUILD="$(mktemp -d)"
HOLDER_PID=""
release_holder() {
    if [[ -n "$HOLDER_PID" ]]; then
        kill "$HOLDER_PID" 2>/dev/null
        wait "$HOLDER_PID" 2>/dev/null
        HOLDER_PID=""
    fi
}
# Every stub that can outlive a broken ir-run records its pid here, so a
# failing case never leaves a process behind.
kill_recorded_pids() {
    local f
    for f in "$FAKE_BUILD"/*.pid; do
        [[ -s "$f" ]] && kill -KILL "$(<"$f")" 2>/dev/null
    done
    return 0
}
trap 'release_holder; kill_recorded_pids; rm -rf "$FAKE_BUILD"' EXIT
# Shell stubs have no display dependency, including in a sandboxed session.
export FLEET_DISPLAY_PLATFORM=linux
export IR_LOCK_ROOT="$FAKE_BUILD/locks"
# Every window asserted here is opted in; test_quiet_guard.sh owns the default.
export IR_QUIET_GUARD=on
export IR_HOST_TOML="$FAKE_BUILD/no-host.toml"
export IR_QUIET_DRAIN=1
export IR_QUIET_LINGER=0
export IR_QUIET_MAX=10
export IR_QUIET_SETTLE_SAMPLE=0.05

make_exe() {
    local name="$1" body="$2"
    printf '#!/usr/bin/env bash\n%s\n' "$body" > "$FAKE_BUILD/$name"
    chmod +x "$FAKE_BUILD/$name"
}

make_exe clean-exit 'exit 0'
make_exe plain-fail 'exit 3'
# Real signal death (not `exit 139`): the reporter decodes 128+N.
make_exe segfaulter 'kill -SEGV $$'
make_exe sleeper 'sleep 30'
# exec so the watchdog's kill lands on the sleep itself, not a parent shell.
make_exe hang 'exec sleep 30'
make_exe short-run 'sleep 1; exit 0'
make_exe ran-marker 'touch "$IR_STUB_DIR/ran-marker.ran"'
make_exe breach-hold 'touch "$IR_BREACH_STARTED"; while [[ ! -f "$IR_BREACH_RELEASE" ]]; do sleep .02; done'
# The status both Windows bashes report for a hang-closed process.
make_exe exit127 'exit 127'
# Ignores the watchdog's TERM; only SIGKILL stops it.
make_exe term-ignorer 'echo $$ > "$IR_STUB_DIR/term-ignorer.pid"; trap "" TERM; while true; do sleep 1; done'
# Leaves a descendant holding stdout/stderr open after the stub itself is gone.
make_exe fd-holder 'sleep 300 & echo $! > "$IR_STUB_DIR/fd-holder-child.pid"; echo $$ > "$IR_STUB_DIR/fd-holder.pid"; exec sleep 30'
make_exe fd-holder-ignorer 'sleep 300 & echo $! > "$IR_STUB_DIR/fd-ignorer-child.pid"; echo $$ > "$IR_STUB_DIR/fd-ignorer.pid"; trap "" TERM; while true; do sleep 1; done'
make_exe fd-holder-clean 'sleep 300 & echo $! > "$IR_STUB_DIR/fd-clean-child.pid"; exit 0'
make_exe no-display-ignorer 'echo $$ > "$IR_STUB_DIR/nd-ignorer.pid"; echo "Discovered 0 display monitors"; trap "" TERM; while true; do sleep 1; done'
make_exe no-display-honours 'echo $$ > "$IR_STUB_DIR/nd-honours.pid"; echo "Discovered 0 display monitors"; exec sleep 30'
export IR_STUB_DIR="$FAKE_BUILD"

# --- HOST-CLOSED seams ------------------------------------------------------
# The launch identity is a fixed native pid + creation FILETIME; the clock
# stamps the child start, then its exit (10.5 s later); the query prints
# $HC_EVENTS from attempt $HC_FIRST_ATTEMPT on, logging its argv per attempt.
STUBS="$FAKE_BUILD/stubs"
mkdir -p "$STUBS"
printf '#!/usr/bin/env bash\necho "$HC_NATIVE_PID $HC_FILETIME"\n' > "$STUBS/identity"
printf '#!/usr/bin/env bash\nif [[ -e "$HC_CLOCK_STATE" ]]; then echo "$HC_END"; else : > "$HC_CLOCK_STATE"; echo "$HC_START"; fi\n' \
    > "$STUBS/clock"
printf '#!/usr/bin/env bash\necho "$*" >> "$HC_QUERY_LOG"\n(( $1 >= ${HC_FIRST_ATTEMPT:-1} )) && [[ -s "$HC_EVENTS" ]] && cat "$HC_EVENTS"\nexit 0\n' \
    > "$STUBS/query"
chmod +x "$STUBS/identity" "$STUBS/clock" "$STUBS/query"
export IR_RUN_HOST_CLOSE_IDENTITY="$STUBS/identity"
export IR_RUN_HOST_CLOSE_CLOCK="$STUBS/clock"
export IR_RUN_HOST_CLOSE_QUERY="$STUBS/query"
export IR_RUN_HOST_CLOSE_ATTEMPTS=1
export IR_RUN_HOST_CLOSE_INTERVAL=0
export HC_CLOCK_STATE="$STUBS/clock-state"
export HC_QUERY_LOG="$STUBS/query.log"
export HC_EVENTS="$STUBS/events.xml"
export HC_NATIVE_PID=4660                         # 0x1234
export HC_FILETIME=134348514173385979             # 0x01dd4d430767fcfb
export HC_START=1790337600.000                    # 2026-09-25T12:00:00Z
export HC_END=1790337610.500                      # 2026-09-25T12:00:10.5Z
HC_START_HEX=01dd4d430767fcfb
# Accepted event times: [max(start, end - 3), end + 1].
HC_TIME_CURRENT=2026-09-25T12:00:10.3757442Z      # end - 0.125, as measured
FIXTURE="$SCRIPT_DIR/fixtures/application_hang_1002.xml"

native_path() {
    local p
    p="$(cd "$FAKE_BUILD" && pwd)/$1"
    cygpath -w "$p" 2>/dev/null || echo "$p"
}

# event <exe> <native-path> <pid-hex> <start-hex> <SystemTime>: one fixture
# event with its identity fields filled in.
event() {
    local xml
    xml="$(<"$FIXTURE")"
    xml="${xml//@EXE@/"$1"}"
    xml="${xml//@PATH@/"$2"}"
    xml="${xml//@PID_HEX@/"$3"}"
    xml="${xml//@START_HEX@/"$4"}"
    xml="${xml//@TIME@/"$5"}"
    printf '%s\n' "$xml"
}

set_events() {
    printf '%s' "$1" > "$HC_EVENTS"
}

run_ir() {
    # Runs ir-run with the fake build dir; captures combined output and rc.
    rm -f "$HC_CLOCK_STATE" "$HC_QUERY_LOG"
    OUT="$("$IR_RUN" --build-dir "$FAKE_BUILD" "$@" 2>&1)"
    RC=$?
}

echo "clean exit before timeout:"
run_ir --timeout 10 clean-exit
assert_eq "$RC" "0" "clean exit propagates rc 0"
assert_contains "$OUT" "RESULT=CLEAN exe=clean-exit exit=0" "CLEAN verdict line"
assert_contains "$OUT" "ir-run: run clock started" \
    "a no-acquire launch emits the run-clock marker"

SLOW_SHIM="$FAKE_BUILD/slow-shim.sh"
printf '[[ "$0" == ir-run-launch ]] && sleep 1.5\n' > "$SLOW_SHIM"
echo "unlocked slow launch with the host-closed check:"
export BASH_ENV="$SLOW_SHIM"
run_ir --timeout 10 clean-exit
unset BASH_ENV
assert_eq "$RC" "0" "slow unlocked launch propagates rc 0"
assert_contains "$OUT" "RESULT=CLEAN exe=clean-exit exit=0" \
    "slow unlocked launch reports CLEAN"
assert_absent "$OUT" "queued on the" \
    "slow unlocked launch does not report lock contention"
assert_absent "$OUT" "unbound variable" \
    "slow unlocked launch does not read an unset lock bound"

echo "guarded benchmark result:"
run_ir clean-exit --auto-profile 1
assert_eq "$RC" "0" "guarded auto-profile exits cleanly"
assert_contains "$OUT" "QUIET=guarded exe=clean-exit" "guarded state is reported"
assert_contains "$OUT" "benchmark lock granted after" \
    "a benchmark grant emits the run-clock marker"
assert_contains "$OUT" "run clock started" "the benchmark marker names the clock boundary"

echo "unguarded benchmark result:"
"$IR_ACQUIRE" --quiet-disable test
run_ir clean-exit --auto-profile 1
assert_eq "$RC" "0" "disabled auto-profile preserves success"
assert_contains "$OUT" "QUIET=unguarded exe=clean-exit" "unguarded state is reported"
"$IR_ACQUIRE" --quiet-enable

echo "contaminated benchmark result:"
export IR_BREACH_STARTED="$FAKE_BUILD/breach.started"
export IR_BREACH_RELEASE="$FAKE_BUILD/breach.release"
rm -f "$IR_BREACH_STARTED" "$IR_BREACH_RELEASE"
"$IR_RUN" --build-dir "$FAKE_BUILD" breach-hold --auto-profile 5 \
    >"$FAKE_BUILD/breach.log" 2>&1 &
breach_pid=$!
# The lease must land after the run is admitted, or ir-acquire refuses it
# (exit 75) instead of reporting a breach. Native Windows takes seconds to
# get through ir-acquire to the exe, so the wait is a deadline, not a count.
breach_deadline=$((SECONDS + 60))
until [[ -f "$IR_BREACH_STARTED" ]] || (( SECONDS >= breach_deadline )); do
    sleep .02
done
assert_eq "$([[ -f "$IR_BREACH_STARTED" ]] && echo started)" "started" \
    "breach-hold is running before the late lease"
sleep 30 &
HOLDER_PID=$!
"$IR_ACQUIRE" --quiet-lease late-session create "$HOLDER_PID"
touch "$IR_BREACH_RELEASE"
wait "$breach_pid"
RC=$?
OUT=$(cat "$FAKE_BUILD/breach.log")
assert_eq "$RC" "76" "quiet breach propagates exit 76"
assert_contains "$OUT" "RESULT=CONTAMINATED exe=breach-hold exit=76" \
    "quiet breach has its own result class"
assert_absent "$OUT" "RESULT=CLEAN" "contaminated run never reports clean"
"$IR_ACQUIRE" --quiet-lease late-session drop
release_holder

echo "refused benchmark result:"
sleep 30 &
HOLDER_PID=$!
"$IR_ACQUIRE" --quiet-lease busy-session create "$HOLDER_PID"
run_ir clean-exit --auto-profile 1
assert_eq "$RC" "75" "quiet refusal propagates exit 75"
assert_contains "$OUT" "RESULT=HOST-NOT-QUIET exe=clean-exit exit=75" \
    "quiet refusal has its own result class"
"$IR_ACQUIRE" --quiet-lease busy-session drop
release_holder

echo "benchmark refused on a spent dispatch budget:"
sleep 30 &
HOLDER_PID=$!
"$IR_ACQUIRE" --quiet-lease spent-session create "$HOLDER_PID"
export IR_QUIET_OWNER=spent-session IR_QUIET_BUDGET=0
run_ir clean-exit --auto-profile 1
unset IR_QUIET_OWNER IR_QUIET_BUDGET
assert_eq "$RC" "75" "a budget refusal exits 75"
assert_contains "$OUT" "QUIET=refused exe=clean-exit" "it reads refused, never unguarded"
assert_contains "$OUT" "RESULT=HOST-NOT-QUIET exe=clean-exit exit=75" \
    "it has the refusal's result class"
assert_contains "$OUT" "QUIET-BUDGET" "the run log carries the budget's mark"
assert_absent "$OUT" "RESULT=CLEAN" "no run is reported"
"$IR_ACQUIRE" --quiet-lease spent-session drop
release_holder

echo "plain non-zero exit:"
run_ir --timeout 10 plain-fail
assert_eq "$RC" "1" "crash exits 1 in timeout mode"
assert_contains "$OUT" "RESULT=CRASH exe=plain-fail exit=3 signal=none" \
    "CRASH verdict names the code, signal=none"
assert_contains "$OUT" "clean-exit policy" "failure text cites the policy"

echo "signal death:"
run_ir --timeout 10 segfaulter
assert_eq "$RC" "1" "signal death exits 1 in timeout mode"
assert_contains "$OUT" "RESULT=CRASH exe=segfaulter exit=139 signal=SIGSEGV" \
    "CRASH verdict decodes SIGSEGV from 139"

echo "watchdog kill of a healthy process:"
run_ir --timeout 1 sleeper
assert_eq "$RC" "0" "watchdog kill stays exit 0 (healthy for smoke)"
assert_contains "$OUT" "RESULT=ALIVE-TIMEOUT exe=sleeper" "ALIVE-TIMEOUT verdict"

# assert_gone <pid-file> <label>: the process the stub recorded is not alive.
assert_gone() {
    if [[ ! -s "$1" ]]; then
        bad "$2 (stub never recorded its pid)"
    elif kill -0 "$(<"$1")" 2>/dev/null; then
        bad "$2 (pid $(<"$1") still alive)"
    else
        ok "$2"
    fi
}

# timed_run_ir <args...>: run_ir, recording the wall time in ELAPSED.
timed_run_ir() {
    local start=$SECONDS
    run_ir "$@"
    ELAPSED=$((SECONDS - start))
}

# --timeout 1, grace 1: the watchdog fires at 1 s, TERM -> SIGKILL takes one
# grace, the launch's exit and the output drain one more each, plus 5 s slack.
KILL_BOUND=$((1 + 3 * 1 + 5))
export IR_RUN_KILL_GRACE=1

echo "watchdog escalates a TERM-ignoring process to SIGKILL:"
timed_run_ir --timeout 1 term-ignorer
assert_eq "$RC" "1" "TERM-ignoring run exits 1"
assert_contains "$OUT" "RESULT=TERM-IGNORED exe=term-ignorer exit=1" "TERM-IGNORED verdict"
assert_contains "$OUT" "reaped by SIGKILL" "verdict says SIGKILL reaped it"
assert_absent "$OUT" "RESULT=ALIVE-TIMEOUT" "a TERM-ignoring run is not reported healthy"
if (( ELAPSED <= KILL_BOUND )); then ok "returned in ${ELAPSED}s (bound ${KILL_BOUND}s)"
else bad "returned in ${ELAPSED}s, over the ${KILL_BOUND}s bound"; fi
assert_gone "$FAKE_BUILD/term-ignorer.pid" "no TERM-ignoring stub left alive"

echo "a wrapped TERM-ignoring run releases the gpu lock once SIGKILL reaps it:"
timed_run_ir --timeout 1 term-ignorer --auto-screenshot 1
assert_eq "$RC" "1" "wrapped TERM-ignoring run exits 1"
assert_contains "$OUT" "RESULT=TERM-IGNORED exe=term-ignorer exit=1" "wrapped TERM-IGNORED verdict"
if (( ELAPSED <= KILL_BOUND )); then ok "wrapped run returned in ${ELAPSED}s"
else bad "wrapped run returned in ${ELAPSED}s, over the ${KILL_BOUND}s bound"; fi
assert_gone "$FAKE_BUILD/term-ignorer.pid" "no wrapped TERM-ignoring stub left alive"
if [[ -d "$IR_LOCK_ROOT/gpu/lock" ]]; then
    bad "gpu lock released after SIGKILL reaped the exe"
else
    ok "gpu lock released after SIGKILL reaped the exe"
fi

echo "output drain is bounded when a descendant holds the output open:"
timed_run_ir --timeout 1 fd-holder
assert_eq "$RC" "0" "TERM-honouring stub with a held output stays exit 0"
assert_contains "$OUT" "RESULT=ALIVE-TIMEOUT exe=fd-holder" "verdict stays ALIVE-TIMEOUT"
assert_contains "$OUT" "a descendant still holds it" "held output is reported"
if (( ELAPSED <= KILL_BOUND )); then ok "held-output run returned in ${ELAPSED}s"
else bad "held-output run returned in ${ELAPSED}s, over the ${KILL_BOUND}s bound"; fi
assert_gone "$FAKE_BUILD/fd-holder.pid" "no fd-holder stub left alive"
assert_gone "$FAKE_BUILD/fd-holder-child.pid" "no output-holding descendant left alive"

timed_run_ir --timeout 1 fd-holder-ignorer
assert_eq "$RC" "1" "TERM-ignoring stub with a held output exits 1"
assert_contains "$OUT" "RESULT=TERM-IGNORED exe=fd-holder-ignorer exit=1" "TERM-IGNORED beside a held output"
if (( ELAPSED <= KILL_BOUND )); then ok "TERM-ignoring held-output run returned in ${ELAPSED}s"
else bad "TERM-ignoring held-output run returned in ${ELAPSED}s, over the ${KILL_BOUND}s bound"; fi
assert_gone "$FAKE_BUILD/fd-ignorer.pid" "no TERM-ignoring fd-holder left alive"
assert_gone "$FAKE_BUILD/fd-ignorer-child.pid" "its output-holding descendant is gone too"

timed_run_ir --timeout 30 fd-holder-clean
assert_eq "$RC" "0" "clean exit leaving a held output stays exit 0"
assert_contains "$OUT" "RESULT=CLEAN exe=fd-holder-clean exit=0" "verdict stays CLEAN"
if (( ELAPSED <= 1 + 2 * 1 + 5 )); then ok "clean held-output run returned in ${ELAPSED}s"
else bad "clean held-output run returned in ${ELAPSED}s, not bounded by the drain grace"; fi
assert_gone "$FAKE_BUILD/fd-clean-child.pid" "the clean run's output-holding descendant is gone"

echo "NO-DISPLAY stops through the same bounded kill:"
IR_RUN_NO_DISPLAY_GRACE=1 timed_run_ir --timeout 60 no-display-ignorer
assert_eq "$RC" "1" "TERM-ignoring no-display run exits 1"
assert_contains "$OUT" "RESULT=TERM-IGNORED exe=no-display-ignorer exit=1" \
    "cleanup failure wins over NO-DISPLAY"
assert_absent "$OUT" "RESULT=NO-DISPLAY" "no NO-DISPLAY verdict beside TERM-IGNORED"
assert_contains "$OUT" "stopped for NO-DISPLAY" "TERM-IGNORED names why it was stopped"
if (( ELAPSED <= KILL_BOUND + 1 )); then ok "no-display TERM-ignorer returned in ${ELAPSED}s"
else bad "no-display TERM-ignorer returned in ${ELAPSED}s, over the bound"; fi
assert_gone "$FAKE_BUILD/nd-ignorer.pid" "no TERM-ignoring no-display stub left alive"

IR_RUN_NO_DISPLAY_GRACE=1 run_ir --timeout 60 no-display-honours
assert_eq "$RC" "69" "TERM-honouring no-display run keeps exit 69"
assert_contains "$OUT" "RESULT=NO-DISPLAY exe=no-display-honours exit=69" "NO-DISPLAY verdict kept"
assert_gone "$FAKE_BUILD/nd-honours.pid" "no TERM-honouring no-display stub left alive"
unset IR_RUN_KILL_GRACE

echo "a non-integer kill grace is a usage error:"
IR_RUN_KILL_GRACE=soon run_ir --timeout 1 clean-exit
assert_eq "$RC" "2" "IR_RUN_KILL_GRACE=soon exits 2"
assert_contains "$OUT" "IR_RUN_KILL_GRACE must be a non-negative integer" "usage error names the variable"

hold_gpu_lock() {
    # Holds the gpu lock from a second process for $1 seconds; returns once
    # the lock dir exists so the caller is guaranteed to queue behind it.
    "$IR_ACQUIRE" gpu -- sleep "$1" &
    HOLDER_PID=$!
    local i
    for i in $(seq 1 50); do
        [[ -s "$IR_LOCK_ROOT/gpu/lock/pid" ]] && return 0
        sleep 0.1
    done
    bad "test setup: gpu lock holder never acquired the lock"
}

echo "watchdog budget excludes time queued on the lock:"
hold_gpu_lock 4
run_ir --timeout 2 short-run --auto-screenshot 1
release_holder
assert_eq "$RC" "0" "run queued longer than --timeout still exits 0"
assert_contains "$OUT" "RESULT=CLEAN exe=short-run exit=0" \
    "queued run reports CLEAN, not ALIVE-TIMEOUT"
assert_absent "$OUT" "ALIVE-TIMEOUT exe=short-run" \
    "no watchdog verdict for a run that fits its budget"
assert_contains "$OUT" "ir-run: queued on the gpu lock for" \
    "a queued run says it is waiting on the lock"
assert_contains "$OUT" "behind gpu sleep pid" "queue line names the GPU holder"
assert_contains "$OUT" "(age " "queue line gives the holder age"
assert_contains "$OUT" "gpu lock granted after" "and says when the run clock starts"

echo "watchdog still fires after the lock is granted:"
run_ir --timeout 1 hang --auto-screenshot 1
assert_eq "$RC" "0" "watchdog kill of a wrapped run stays exit 0"
assert_contains "$OUT" "RESULT=ALIVE-TIMEOUT exe=hang" \
    "wrapped run that outlives --timeout reports ALIVE-TIMEOUT"
# ir-run subtracts whole-second stamps, so an immediate grant can read 0s or 1s.
assert_contains "$(printf '%s\n' "$OUT" | sed 's/granted after [01]s;/granted after <=1s;/')" \
    "gpu lock granted after <=1s; run clock started" \
    "an uncontended grant emits the run-clock marker"
if [[ -d "$IR_LOCK_ROOT/gpu/lock" ]]; then
    bad "gpu lock released after the watchdog kill"
else
    ok "gpu lock released after the watchdog kill"
fi

echo "lock wait stays bounded by ir-acquire's own timeout:"
hold_gpu_lock 8
OUT="$(IR_QUEUE_TIMEOUT=1 "$IR_RUN" --build-dir "$FAKE_BUILD" --timeout 30 \
    short-run --auto-screenshot 1 2>&1)"
RC=$?
release_holder
assert_eq "$RC" "1" "lock never granted exits 1"
assert_contains "$OUT" "timeout waiting for lock lock (gpu, 1s)" \
    "failure names the lock ir-acquire could not get"
assert_contains "$OUT" "RESULT=LOCK-FAILED exe=short-run" \
    "LOCK-FAILED verdict, not a watchdog verdict"
assert_absent "$OUT" "ALIVE-TIMEOUT" "lock failure is not reported as ALIVE-TIMEOUT"

echo "a self-terminating run that never gets its lock reports LOCK-FAILED:"
rm -f "$FAKE_BUILD/ran-marker.ran"
hold_gpu_lock 8
OUT="$(IR_QUEUE_TIMEOUT=1 "$IR_RUN" --build-dir "$FAKE_BUILD" \
    ran-marker --auto-screenshot 1 2>&1)"
RC=$?
release_holder
assert_eq "$RC" "1" "no-timeout run whose lock is never granted exits 1"
assert_contains "$OUT" "RESULT=LOCK-FAILED exe=ran-marker" \
    "no-timeout lock failure reports LOCK-FAILED"
assert_absent "$OUT" "RESULT=CRASH" "no-timeout lock failure is not reported as a crash"
if [[ -e "$FAKE_BUILD/ran-marker.ran" ]]; then
    bad "the exe never ran when its lock was not granted"
else
    ok "the exe never ran when its lock was not granted"
fi

echo "a quiet-window park does not consume the lock wait's bound:"
sleep 30 &
LEASE_PID=$!
"$IR_ACQUIRE" --quiet-lease irrun-waiter create "$LEASE_PID"
rm -f "$FAKE_BUILD/quiet-window.started" "$FAKE_BUILD/quiet-window.release"
# The drain leaves a loaded host time to park the waiter.
IR_QUIET_DRAIN=9 "$IR_ACQUIRE" benchmark -- sh -c \
    "touch '$FAKE_BUILD/quiet-window.started'; while [ ! -f '$FAKE_BUILD/quiet-window.release' ]; do sleep .05; done" \
    >/dev/null 2>&1 &
BENCH_PID=$!
for _attempt in $(seq 1 100); do
    STATE=$("$IR_ACQUIRE" --quiet-status 2>&1)
    [[ "$STATE" == waiting* || "$STATE" == draining* ]] && break
    sleep 0.05
done
WAIT_START=$SECONDS
IR_QUIET_OWNER=irrun-waiter IR_QUEUE_TIMEOUT=1 "$IR_RUN" --build-dir "$FAKE_BUILD" \
    --timeout 30 short-run --auto-screenshot 1 >"$FAKE_BUILD/quiet-run.out" 2>&1 &
QUIET_RUN_PID=$!
for _attempt in $(seq 1 100); do
    [[ -e "$FAKE_BUILD/quiet-window.started" ]] && break
    sleep 0.05
done
# Over 2 s, so whole-second stamps read more than the 1 s bound at any phase.
sleep 2.2
if kill -0 "$QUIET_RUN_PID" 2>/dev/null; then
    ok "quiet-deferred run remains queued beyond its eligible contention bound"
else
    bad "quiet-deferred run remains queued beyond its eligible contention bound"
fi
touch "$FAKE_BUILD/quiet-window.release"
wait "$BENCH_PID"
BENCH_PID=""
wait "$QUIET_RUN_PID"
RC=$?
OUT=$(cat "$FAKE_BUILD/quiet-run.out")
WAIT_ELAPSED=$(( SECONDS - WAIT_START ))
"$IR_ACQUIRE" --quiet-lease irrun-waiter drop
kill "$LEASE_PID" 2>/dev/null; wait "$LEASE_PID" 2>/dev/null
assert_eq "$RC" "0" "parked run grants after the window closes"
assert_contains "$OUT" "RESULT=CLEAN exe=short-run exit=0" "parked run subsequently runs"
assert_contains "$OUT" "queued on the gpu lock" "parked run reports it is queued"
assert_absent "$(grep 'queued on the' <<<"$OUT" | grep -v 'eligible contention bound IR_QUEUE_TIMEOUT=1s; quiet deferral excluded)')" \
    "eligible contention bound" "queued lines distinguish eligible and quiet time"
assert_eq "$(( WAIT_ELAPSED > 1 ))" "1" \
    "parked run wall wait exceeds its eligible bound (${WAIT_ELAPSED}s > 1s)"

echo "the printed and enforced bounds both come from host.toml:"
HOST_TOML="$FAKE_BUILD/host.toml"
printf '[concurrency]\nqueue_timeout_seconds = 2\n' > "$HOST_TOML"
hold_gpu_lock 8
WAIT_START=$SECONDS
OUT="$(env -u IR_QUEUE_TIMEOUT IR_HOST_TOML="$HOST_TOML" "$IR_RUN" --build-dir "$FAKE_BUILD" \
    --timeout 30 short-run --auto-screenshot 1 2>&1)"
RC=$?
WAIT_ELAPSED=$(( SECONDS - WAIT_START ))
release_holder
assert_eq "$RC" "1" "host.toml-bounded run exits 1"
assert_contains "$OUT" "(eligible contention bound IR_QUEUE_TIMEOUT=2s; quiet deferral excluded)" \
    "queued line prints the host.toml eligible bound"
assert_contains "$OUT" "timeout waiting for lock lock (gpu, 2s)" "ir-acquire enforces the host.toml bound"
assert_eq "$(( WAIT_ELAPSED <= 2 + 5 ))" "1" \
    "host.toml-bounded run ends within its bound (${WAIT_ELAPSED}s <= 7s)"

echo "verb-less run and the host's gpu-lock default:"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        run_ir --timeout 10 clean-exit
        assert_contains "$OUT" "ir-acquire gpu --"             "native Windows wraps a verb-less run in the gpu lock"
        OUT="$(IR_RUN_GL_EXCLUSIVE=0 "$IR_RUN" --build-dir "$FAKE_BUILD"             --timeout 10 clean-exit 2>&1)"
        RC=$?
        assert_absent "$OUT" "ir-acquire gpu"             "IR_RUN_GL_EXCLUSIVE=0 opts a verb-less run out of the lock"
        assert_contains "$OUT" "RESULT=CLEAN exe=clean-exit exit=0"             "opted-out run still reports CLEAN"
        ;;
    *)
        run_ir --timeout 10 clean-exit
        assert_absent "$OUT" "ir-acquire gpu"             "verb-less run takes no lock off native Windows"
        ;;
esac

# --- HOST-CLOSED: an Application Hang/1002 event naming this process --------
P127="$(native_path exit127)"
PSEGV="$(native_path segfaulter)"
MATCH_127="$(event exit127.exe "$P127" 1234 "$HC_START_HEX" "$HC_TIME_CURRENT")"
DECOY="$(event other.exe "$(native_path other.exe)" 1234 "$HC_START_HEX" "$HC_TIME_CURRENT")"

echo "host-closed: exact path/pid/creation/time match at exit 127:"
set_events "$DECOY$MATCH_127"
run_ir --timeout 10 exit127
assert_eq "$RC" "1" "host-closed early exit still exits 1 in timeout mode"
assert_contains "$OUT" \
    "RESULT=HOST-CLOSED exe=exit127 exit=127 event=Application-Hang/1002 at=$HC_TIME_CURRENT" \
    "HOST-CLOSED verdict names the rc, the event, and its time"
assert_contains "$OUT" "not a demo failure and not a green run" "directive says re-run, not green"
assert_absent "$OUT" "RESULT=CRASH" "no CRASH verdict for a host closure"

echo "host-closed: verb path propagates the child rc:"
run_ir exit127 --auto-screenshot 1
assert_eq "$RC" "127" "verb path propagates 127"
assert_contains "$OUT" "RESULT=HOST-CLOSED exe=exit127 exit=127" "verb path reports HOST-CLOSED"

echo "host-closed: the event wins over a signal exit:"
set_events "$(event segfaulter.exe "$PSEGV" 1234 "$HC_START_HEX" "$HC_TIME_CURRENT")"
run_ir --timeout 10 segfaulter
assert_contains "$OUT" "RESULT=HOST-CLOSED exe=segfaulter exit=139" "exact event at exit 139 is HOST-CLOSED"
assert_absent "$OUT" "RESULT=CRASH" "no CRASH verdict beside it"

echo "host-closed: no event stays CRASH:"
set_events ""
run_ir --timeout 10 exit127
assert_contains "$OUT" "RESULT=CRASH exe=exit127 exit=127 signal=none" "empty query is CRASH"
assert_absent "$OUT" "HOST-CLOSED" "no HOST-CLOSED without an event"

# assert_crash <label>: the current events must leave exit127 a CRASH.
assert_crash() {
    run_ir --timeout 10 exit127
    assert_contains "$OUT" "RESULT=CRASH exe=exit127 exit=127 signal=none" "$1"
    assert_absent "$OUT" "HOST-CLOSED" "$1: no HOST-CLOSED"
}

echo "host-closed: each identity field is required:"
set_events "$(event exit127.exe "$(native_path elsewhere/exit127)" 1234 "$HC_START_HEX" "$HC_TIME_CURRENT")"
assert_crash "same basename, different full path"
set_events "$(event exit127.exe "$P127" 1235 "$HC_START_HEX" "$HC_TIME_CURRENT")"
assert_crash "different pid"
set_events "$(event exit127.exe "$P127" 1234 01dd4d430767fcfc "$HC_TIME_CURRENT")"
assert_crash "different creation FILETIME"

echo "host-closed: the event time must sit around the observed exit:"
set_events "$(event exit127.exe "$P127" 1234 "$HC_START_HEX" 2026-09-25T12:00:05.5Z)"
assert_crash "exact identity, event before exit - pre-exit slack"
set_events "$(event exit127.exe "$P127" 1234 "$HC_START_HEX" 2026-09-25T12:00:12.5Z)"
assert_crash "exact identity, event after exit + post-exit slack"

echo "host-closed: same path + pid from another launch stays CRASH:"
set_events "$(event exit127.exe "$P127" 1234 01dd4d42e0ebf096 2026-09-25T11:59:00Z)"
assert_crash "stale event from an earlier launch"
set_events "$(event exit127.exe "$P127" 1234 01dd4d4400000000 2026-09-25T12:00:11Z)"
assert_crash "later launch reusing the pid, event inside the post-exit slack"

echo "host-closed: no captured identity stays CRASH:"
set_events "$MATCH_127"
IR_RUN_HOST_CLOSE_IDENTITY="$STUBS/no-such-identity" run_ir --timeout 10 exit127
assert_contains "$OUT" "RESULT=CRASH exe=exit127 exit=127" "identity lookup failure fails closed"

echo "host-closed: a late-published event is found by polling:"
set_events "$MATCH_127"
export HC_FIRST_ATTEMPT=2 IR_RUN_HOST_CLOSE_ATTEMPTS=3
run_ir --timeout 10 exit127
unset HC_FIRST_ATTEMPT
export IR_RUN_HOST_CLOSE_ATTEMPTS=1
assert_contains "$OUT" "RESULT=HOST-CLOSED exe=exit127 exit=127" "event withheld until attempt 2 is found"
mapfile -t QUERIES < "$HC_QUERY_LOG"
assert_eq "${#QUERIES[@]}" "2" "polling stops at the first match"
assert_eq "${QUERIES[0]#1 }" "${QUERIES[1]#2 }" "every attempt queries the same identity and bounds"
assert_eq "${QUERIES[0]#1 }" "$P127 $HC_NATIVE_PID $HC_FILETIME 1790337607.500000 1790337611.500000" \
    "bounds are [max(start, exit - 3), exit + 1]"
set_events ""

# The capturer polls /proc/<pid>/winexename and winpid; the exe can exit
# between its `-r` test and the read. Run the shipped read lines against a
# pid with no /proc entry (the post-race state) and require a silent stderr.
echo "identity capturer: a /proc read that loses the race stays silent:"
RACE_PID=999999999
mapfile -t PROC_READS < <(grep -F '/proc/$msys/win' "$IR_RUN" | grep -F "tr -d" | grep -v '^[[:space:]]*#')
assert_eq "${#PROC_READS[@]}" "2" "ir-run has the winexename and winpid reads"
RACE_ERR="$(msys=$RACE_PID bash -c '
    ir_lower() { printf "%s" "$1" | tr "[:upper:]" "[:lower:]"; }
    run_line() { eval "$1"; }
    for line in "$@"; do run_line "$line"; done
' _ "${PROC_READS[@]}" 2>&1 >/dev/null)"
assert_eq "$RACE_ERR" "" "a vanished /proc entry leaks no redirection error"
OLD_READ='exe="$(tr -d "\0" < "/proc/$msys/winexename" 2>/dev/null || true)"'
OLD_ERR="$(msys=$RACE_PID bash -c "$OLD_READ" 2>&1 >/dev/null)"
assert_contains "$OLD_ERR" "No such file or directory" "control: the ungrouped form leaks the error"

summarize "ir-run result-reporting tests"
