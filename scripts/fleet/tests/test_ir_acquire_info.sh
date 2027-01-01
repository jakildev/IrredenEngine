#!/usr/bin/env bash
# Verifies --info attributes live holders without relying on the host lock root.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
ACQUIRE="$REPO_ROOT/engine/tools/bin/ir-acquire"

# shellcheck source=lib_assert.sh
source "$SCRIPT_DIR/lib_assert.sh"

if [[ ! -x "$ACQUIRE" ]]; then
    echo "SKIP: ir-acquire not found at $ACQUIRE" >&2
    exit 3
fi

LOCK_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/ir-acquire-info.XXXXXX")
PS_STUB=$(mktemp -d "${TMPDIR:-/tmp}/ir-acquire-info-ps.XXXXXX")
holder_pid=""
gate_pid=""
slots_pid=""
cleanup() {
    [[ -n "$slots_pid" ]] && kill -TERM -- "-$slots_pid" 2>/dev/null || true
    [[ -n "$holder_pid" ]] && kill -TERM -- "-$holder_pid" 2>/dev/null || true
    [[ -n "$gate_pid" ]] && kill "$gate_pid" 2>/dev/null || true
    set +m
    [[ -n "$holder_pid" ]] && wait "$holder_pid" 2>/dev/null || true
    [[ -n "$slots_pid" ]] && wait "$slots_pid" 2>/dev/null || true
    rm -rf "$LOCK_ROOT" "$PS_STUB"
}
trap cleanup EXIT

set -m
IR_LOCK_ROOT="$LOCK_ROOT" "$ACQUIRE" gpu -- sleep 30 >/dev/null 2>&1 &
holder_pid=$!
set +m
for _ in $(seq 1 20); do
    [[ -d "$LOCK_ROOT/gpu/lock" ]] && break
    sleep 0.1
done

cat > "$PS_STUB/ps" <<'EOF'
#!/usr/bin/env bash
if [[ "$*" == *"-o command="* && "$*" == *"-p "* ]]; then
    printf 'sleep 30\n'
    exit 0
fi
exit 2
EOF
chmod +x "$PS_STUB/ps"

info="$(PATH="$PS_STUB:$PATH" IR_LOCK_ROOT="$LOCK_ROOT" "$ACQUIRE" --info)"
assert_contains "$info" "gpu lock: held by pid $holder_pid" "--info names the gpu holder pid"
assert_absent "$info" "cpu walk gate" "--info prints no walk-gate line while the gate is free"
if grep -Eq "gpu lock: held by pid $holder_pid \\(age [0-9]+s, command: .*sleep 30\\)" <<<"$info"; then
    ok "--info names a non-negative holder age and command"
else
    bad "--info names a non-negative holder age and command"
    printf '        info: %s\n' "$info"
fi

cat > "$PS_STUB/ps" <<'EOF'
#!/usr/bin/env bash
for arg in "$@"; do
    [[ "$arg" == "-o" ]] && exit 2
done
exit 2
EOF
chmod +x "$PS_STUB/ps"

stub_info="$(PATH="$PS_STUB:$PATH" IR_LOCK_ROOT="$LOCK_ROOT" "$ACQUIRE" --info)"
stub_rc=$?
assert_eq "$stub_rc" "0" "--info succeeds when ps rejects -o"
assert_contains "$stub_info" "gpu lock: held by pid $holder_pid (age " "fallback keeps holder pid and age"
assert_absent "$stub_info" "command:" "fallback omits unavailable command"

# A holder of several slots runs one command, and that command is often a whole
# launch script with the program at its end.
SLOT_ROOT="$LOCK_ROOT/slots-root"
set -m
IR_LOCK_ROOT="$SLOT_ROOT" IR_CPU_BUDGET=4 "$ACQUIRE" cpu 3 -- sleep 30 >/dev/null 2>&1 &
slots_pid=$!
set +m
for _ in $(seq 1 50); do
    [[ -d "$SLOT_ROOT/cpu/slot-3" ]] && break
    sleep 0.1
done
cat > "$PS_STUB/ps" <<'EOF'
#!/usr/bin/env bash
if [[ "$*" == *"-o command="* ]]; then
    printf 'bash -lc set -e\n'
    for i in $(seq 1 60); do printf 'export SETUP_STEP_%s=value\n' "$i"; done
    printf 'exec run_the_build MARKER_TOKEN\n'
    exit 0
fi
exit 2
EOF
chmod +x "$PS_STUB/ps"
slot_info="$(PATH="$PS_STUB:$PATH" IR_LOCK_ROOT="$SLOT_ROOT" IR_CPU_BUDGET=4 "$ACQUIRE" --info)"
assert_eq "$(grep -c "cpu slot-[0-9]* lock: held by pid $slots_pid (age " <<<"$slot_info")" "3" \
    "--info names the pid and age on every held slot"
assert_eq "$(grep -o 'MARKER_TOKEN' <<<"$slot_info" | wc -l | tr -d ' ')" "1" \
    "--info prints a holder's command once"
command_line="$(grep -m1 'command: ' <<<"$slot_info")"
assert_contains "$command_line" "command: bash -lc set -e" \
    "the command keeps its start"
assert_contains "$command_line" " ... " "the middle of a long command is elided"
assert_contains "$command_line" "run_the_build MARKER_TOKEN)" \
    "the command keeps its end, on the same line"
assert_eq "$(awk 'length > 300' <<<"$slot_info" | wc -l | tr -d ' ')" "0" \
    "no line of --info is longer than 300 characters"
assert_contains "$slot_info" "cpu budget: 4 (3 in use, 1 free)" "the budget line is unchanged"

# The non-negative regex above also matches the `age 0s` an unreadable
# acquisition time falls back to.
sleep 2
aged_info="$(IR_LOCK_ROOT="$LOCK_ROOT" "$ACQUIRE" --info)"
if grep -Eq "gpu lock: held by pid $holder_pid \\(age [1-9][0-9]*s" <<<"$aged_info"; then
    ok "--info reports a non-zero age for a hold at least 2 s old"
else
    bad "--info reports a non-zero age for a hold at least 2 s old"
    printf '        info: %s\n' "$aged_info"
fi

sleep 30 & gate_pid=$!
IR_LOCK_ROOT="$LOCK_ROOT" bash -c 'source "$1"; _ir_try_lock "$IR_LOCK_ROOT/cpu/walk" "$2" ""' \
    _ "$REPO_ROOT/engine/tools/lib/concurrency_helpers.sh" "$gate_pid"
gate_info="$(IR_LOCK_ROOT="$LOCK_ROOT" "$ACQUIRE" --info)"
assert_contains "$gate_info" "cpu walk gate: held by pid $gate_pid" "--info names the walk-gate holder"
assert_contains "$gate_info" "gpu lock: held by pid $holder_pid" "a held gate leaves the gpu line unchanged"

blocker() {
    IR_LOCK_ROOT="$LOCK_ROOT" IR_QUIET_OWNER="$1" bash -c \
        'source "$1"; ir_queue_blocker "$2"' _ "$REPO_ROOT/engine/tools/lib/concurrency_helpers.sh" "$2"
}
assert_contains "$(blocker '' gpu)" "sleep pid $holder_pid (age " "queue names the command without arguments"
assert_absent "$(blocker '' gpu)" "same session" "an unset session never matches"
kill -TERM -- "-$holder_pid"
wait "$holder_pid" 2>/dev/null
holder_pid=""
mkdir -p "$LOCK_ROOT/gpu/lock"
echo "$$" > "$LOCK_ROOT/gpu/lock/pid"
date +%s > "$LOCK_ROOT/gpu/lock/acquired_at"
assert_contains "$(blocker pane gpu)" "pid $$ (age " "a legacy holder still has a pid and age"
rm -rf "$LOCK_ROOT/gpu/lock"
kill "$gate_pid"; wait "$gate_pid" 2>/dev/null
gate_pid=""
IR_LOCK_ROOT="$LOCK_ROOT" IR_QUIET_OWNER=pane IR_CPU_BUDGET=4 IR_ACQUIRE_COMMAND=ir-build \
    "$ACQUIRE" cpu 2 2>"$LOCK_ROOT/build.log" & holder_pid=$!
for _ in $(seq 1 100); do
    grep -q 'held;' "$LOCK_ROOT/build.log" 2>/dev/null && break
    sleep .05
done
mkdir -p "$LOCK_ROOT/cpu/slot-3"
echo "$$" > "$LOCK_ROOT/cpu/slot-3/pid"
echo 1 > "$LOCK_ROOT/cpu/slot-3/acquired_at"
assert_contains "$(blocker pane benchmark)" "cpu (3 slots taken) pid $$" "oldest slot wins over lower slot numbers"
rm -rf "$LOCK_ROOT/cpu/slot-3"
assert_contains "$(blocker pane benchmark)" "cpu (2 slots taken) ir-build pid $holder_pid" "benchmark names oldest slot holder and count"
assert_contains "$(blocker pane benchmark)" "same session" "matching session is called out"
assert_absent "$(blocker other benchmark)" "same session" "another session does not match"
kill "$holder_pid"; wait "$holder_pid" 2>/dev/null
holder_pid=""

summarize "ir-acquire info tests"
