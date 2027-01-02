#!/usr/bin/env bash
# Fast-path and release behavior for fleet-quiet-wait.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
source "$SCRIPT_DIR/lib_assert.sh"
source "$SCRIPT_DIR/lib_quiet_record.sh"

TMP_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/fleet-quiet-wait.XXXXXX")
HOLDER_PID=""
BENCH_PID=""
HOOK_PID=""
cleanup() {
    [[ -n "$HOOK_PID" ]] && kill "$HOOK_PID" 2>/dev/null || true
    [[ -n "$BENCH_PID" ]] && kill "$BENCH_PID" 2>/dev/null || true
    [[ -n "$HOLDER_PID" ]] && kill "$HOLDER_PID" 2>/dev/null || true
    wait "$HOOK_PID" 2>/dev/null || true
    wait "$BENCH_PID" 2>/dev/null || true
    wait "$HOLDER_PID" 2>/dev/null || true
    rm -rf "$TMP_ROOT"
}
trap cleanup EXIT
export IR_LOCK_ROOT="$TMP_ROOT/locks"
# Every window asserted here is opted in; test_quiet_guard.sh owns the default.
export IR_QUIET_GUARD=on
export IR_HOST_TOML="$TMP_ROOT/no-host.toml"
export IR_QUIET_LINGER=0 IR_QUIET_MAX=10 IR_QUIET_DRAIN=3
export IR_QUIET_SETTLE_CPU=.25 IR_QUIET_SETTLE_SAMPLE=.05
export PATH="$REPO_ROOT/engine/tools/bin:$REPO_ROOT/scripts/fleet:$PATH"

# The bound separates a hook that returns from one that waits. It has to clear
# the process starts of the path on native Windows, about 200 ms for each Python.
# The shell's own `time` adds no process start to the span.
assert_quick_wait() {
    local label="$1" limit_ms="$2" elapsed elapsed_ms rc
    local TIMEFORMAT=%3R
    elapsed=$( { time fleet-quiet-wait >"$TMP_ROOT/quick.out" 2>&1; } 2>&1 )
    rc=$?
    # Seconds with three decimals, in the locale's decimal mark.
    elapsed_ms=$(( 10#${elapsed//[!0-9]/} ))
    assert_eq "$rc" "0" "$label returns successfully"
    assert_eq "$(cat "$TMP_ROOT/quick.out")" "" "$label writes no output"
    if (( elapsed_ms < limit_ms )); then
        ok "$label stays below ${limit_ms} ms (${elapsed_ms} ms)"
    else
        bad "$label stays below ${limit_ms} ms (${elapsed_ms} ms)"
    fi
}

assert_quick_wait "unset-owner fast path" 500

# A bound the hook cannot read is no bound; a parker that fails is no refusal.
STUB_ROOT="$TMP_ROOT/stub"
mkdir -p "$STUB_ROOT/bin" "$STUB_ROOT/locks/quiet/records/open"
printf '{}\n' > "$STUB_ROOT/locks/quiet/records/open/record.json"
cat > "$STUB_ROOT/bin/ir-acquire" <<'STUB'
#!/usr/bin/env bash
printf '%s\n' "$*" > "$STUB_LOG"
echo "parker noise"
exit "$STUB_PARK_RC"
STUB
chmod +x "$STUB_ROOT/bin/ir-acquire"
bounded_wait() {
    local park_rc="$1"
    shift
    PATH="$STUB_ROOT/bin:$PATH" STUB_LOG="$STUB_ROOT/args" STUB_PARK_RC="$park_rc" \
        IR_LOCK_ROOT="$STUB_ROOT/locks" IR_QUIET_OWNER=stubbed fleet-quiet-wait "$@"
}
assert_contains "$(bounded_wait 3 --park-seconds 5)" '"permissionDecision": "deny"' \
    "a park that reaches its bound refuses the call"
assert_contains "$(cat "$STUB_ROOT/args")" "--deadline" "the bound reaches the parker"
for park_rc in 0 1 2 137 143; do
    assert_eq "$(bounded_wait "$park_rc" --park-seconds 5)" "" \
        "a parker exit of $park_rc writes no output"
done
for bound in "" "soon"; do
    bounded_wait 0 --park-seconds "$bound"
    assert_absent "$(cat "$STUB_ROOT/args")" "--deadline" \
        "the bound '$bound' parks without one"
done

export IR_QUIET_OWNER=missing-lease
mkdir -p "$IR_LOCK_ROOT/quiet/records/fake"
printf '{"phase":"held"}\n' > "$IR_LOCK_ROOT/quiet/records/fake/record.json"
OUT=$(fleet-quiet-wait 2>&1)
RC=$?
assert_eq "$RC" "0" "missing lease fails open"
assert_eq "$OUT" "" "missing lease writes no output"
rm -rf "$IR_LOCK_ROOT/quiet/records/fake"

# The holder outlives every assertion on its lease. A lease whose holder has
# exited is swept, and a loaded native-Windows host needs more than 30 s to
# reach the last of them: each status read there starts two processes.
sleep 300 &
HOLDER_PID=$!
export IR_QUIET_OWNER=live-lease
ir-acquire --quiet-lease "$IR_QUIET_OWNER" create "$HOLDER_PID"
HOOK_COMMAND=$(python3 -c 'import sys; sys.path.insert(0, sys.argv[1]); import fleet_codex; print(fleet_codex.quiet_hook_command())' \
    "$REPO_ROOT/scripts/fleet" | tr -d '\r')
IR_QUIET_REPORT_FILE="$TMP_ROOT/report" ir-acquire benchmark -- \
    sh -c "touch '$TMP_ROOT/command.started'; while [ ! -f '$TMP_ROOT/command.release' ]; do sleep .05; done" \
    >"$TMP_ROOT/benchmark.out" 2>&1 &
BENCH_PID=$!
for _attempt in $(seq 1 100); do
    STATUS=$(ir-acquire --quiet-status --json 2>&1)
    [[ "$STATUS" == *'"state": "waiting"'* || "$STATUS" == *'"state": "draining"'* ]] && break
    sleep 0.02
done
# Codex runs a hook through the host's command shell: Windows PowerShell on
# native Windows, sh elsewhere. The emptied environment proves that the
# command carries everything it needs. PowerShell itself needs the two system
# variables: without SystemDrive it writes a literal `%SystemDrive%` folder
# into the working directory.
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        env -i HOME="$HOME" SystemRoot="${SYSTEMROOT:-C:\\Windows}" SystemDrive="${SYSTEMDRIVE:-C:}" \
            "$(command -v powershell.exe)" -NoProfile -Command "$HOOK_COMMAND" \
            >"$TMP_ROOT/hook.out" 2>&1 &
        ;;
    *)
        env -i HOME="$HOME" "$(command -v sh)" -c "$HOOK_COMMAND" >"$TMP_ROOT/hook.out" 2>&1 &
        ;;
esac
HOOK_PID=$!
for _attempt in $(seq 1 100); do
    STATUS=$(ir-acquire --quiet-status --json 2>&1)
    [[ "$STATUS" == *'"parked": 1'* ]] && break
    sleep 0.02
done
assert_contains "$STATUS" '"parked": 1' "live foreign window parks the leased session"
if kill -0 "$HOOK_PID" 2>/dev/null; then
    ok "hook remains blocked while the foreign window is held"
else
    bad "hook remains blocked while the foreign window is held"
fi
for _attempt in $(seq 1 100); do
    [[ -f "$TMP_ROOT/command.started" ]] && break
    sleep 0.02
done
touch "$TMP_ROOT/command.release"
wait "$BENCH_PID"
RC=$?
BENCH_PID=""
wait "$HOOK_PID"
HOOK_RC=$?
HOOK_PID=""
assert_eq "$RC" "0" "benchmark with a parked hook is guarded"
assert_eq "$HOOK_RC" "0" "hook exits successfully after release"
assert_eq "$(cat "$TMP_ROOT/hook.out")" "" "live hook keeps stdout empty"
STATUS=$(ir-acquire --quiet-status --json 2>&1)
assert_contains "$STATUS" '"busy": 1' "lease becomes busy before the hook returns"

requester_pid="$BASHPID"
record_one=$(create_quiet_record "$requester_pid" --owner foreign-one --linger 0 --maximum 10 --drain 3)
IR_QUIET_TEST_UNPARK_HOLD="$TMP_ROOT/unpark-hold" \
    fleet-quiet-wait >"$TMP_ROOT/race-hook.out" 2>&1 &
HOOK_PID=$!
for _attempt in $(seq 1 100); do
    STATUS=$(ir-acquire --quiet-status --json 2>&1)
    [[ "$STATUS" == *'"parked": 1'* ]] && break
    sleep 0.02
done
python3 "$REPO_ROOT/engine/tools/lib/quiet_window.py" refuse "$record_one"
for _attempt in $(seq 1 100); do
    [[ -f "$TMP_ROOT/unpark-hold" ]] && break
    sleep 0.01
done
STATUS=$(ir-acquire --quiet-status --json 2>&1)
assert_contains "$STATUS" '"busy": 1' "hook writes busy before checking for a new window"
record_two=$(create_quiet_record "$requester_pid" --owner foreign-two --linger 0 --maximum 10 --drain 3)
touch "$TMP_ROOT/unpark-hold.release"
for _attempt in $(seq 1 100); do
    STATUS=$(ir-acquire --quiet-status --json 2>&1)
    [[ "$STATUS" == *'"parked": 1'* ]] && break
    sleep 0.02
done
assert_contains "$STATUS" '"parked": 1' "unpark race re-parks under the new record"
if kill -0 "$HOOK_PID" 2>/dev/null; then
    ok "unpark race does not let the hook return through a new window"
else
    bad "unpark race does not let the hook return through a new window"
fi
python3 "$REPO_ROOT/engine/tools/lib/quiet_window.py" refuse "$record_two"
wait "$HOOK_PID"
HOOK_PID=""
assert_eq "$(cat "$TMP_ROOT/race-hook.out")" "" "unpark-race hook keeps stdout empty"

record_expired=$(IR_QUIET_NOW=100 \
    create_quiet_record "$requester_pid" --owner expired-owner --linger 0 --maximum 1 --drain 1)
export IR_QUIET_NOW=102
assert_contains "$(ir-acquire --quiet-status --json 2>&1)" '"state": "expired"' \
    "the hook meets an expired window"
assert_quick_wait "expired hook" 1500
unset IR_QUIET_NOW
python3 "$REPO_ROOT/engine/tools/lib/quiet_window.py" refuse "$record_expired"

ir-acquire --quiet-disable hook-test
assert_quick_wait "disabled hook" 500
ir-acquire --quiet-enable
ir-acquire --quiet-lease "$IR_QUIET_OWNER" drop
kill "$HOLDER_PID" 2>/dev/null || true
wait "$HOLDER_PID" 2>/dev/null || true
HOLDER_PID=""

summarize "fleet-quiet-wait tests"
