#!/usr/bin/env bash
# Tests for the job count ir-build asks for when its caller names no -j
# (ir_fit_build_jobs in engine/tools/lib/concurrency_helpers.sh, and its use
# in engine/tools/bin/ir-build).
#
# A cpu request is all or nothing, so a build wider than the free slots would
# wait for every slot it names at once. These cases pin that such a build
# takes the widest count free now, that a request no wider than the floor is
# left as asked, that an explicit -j is left as asked, and that a build which
# must wait says how many slots it waits for.
#
# Hermetic: the lock root is a temp dir, slots are held by real ir-acquire
# holders that exit when their release file appears, and cmake is a stub that
# models the one shape ir-build issues here (`--build <dir> -j<N> --target
# <T>`) and fails closed on any other. No real cmake, no compiler, no network.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_ACQUIRE="$SCRIPT_DIR/engine/tools/bin/ir-acquire"
HELPERS="$SCRIPT_DIR/engine/tools/lib/concurrency_helpers.sh"

if [[ ! -x "$IR_BUILD" || ! -x "$IR_ACQUIRE" || ! -f "$HELPERS" ]]; then
    echo "SKIP: ir-build, ir-acquire or the helpers are missing under $SCRIPT_DIR" >&2
    exit 3
fi

FAKE="$(mktemp -d)"
IR_LOCK_ROOT="$FAKE/locks"
export IR_LOCK_ROOT
export IR_CPU_BUDGET=14
export IR_HOST_TOML="$FAKE/no-host.toml"
unset IR_FLEET_WORKERS IR_BUILD_JOBS IR_QUIET_OWNER IR_QUIET_GUARD
unset IR_ACQUIRE_HOLDER_PID IR_ACQUIRE_HELD_VERB IR_ACQUIRE_HOLDER_WINPID

# shellcheck source=../../../engine/tools/lib/concurrency_helpers.sh
source "$HELPERS"
# shellcheck source=lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"

TIMEOUT_CMD=""
if command -v timeout >/dev/null 2>&1; then
    TIMEOUT_CMD="timeout"
elif command -v gtimeout >/dev/null 2>&1; then
    TIMEOUT_CMD="gtimeout"
fi

HOLDER_PID=""
RELEASE_FILE=""

# hold_slots <count> — a live ir-acquire holder owns <count> CPU slots until
# release_slots. Returns once the slots read as held.
hold_slots() {
    local count="$1" tries=0
    RELEASE_FILE="$FAKE/release.$RANDOM"
    "$IR_ACQUIRE" cpu "$count" -- bash -c 'until [[ -e "$1" ]]; do sleep 0.1; done' _ "$RELEASE_FILE" &
    HOLDER_PID=$!
    while _ir_cpu_slots_free "$(( IR_CPU_BUDGET - count + 1 ))" "$IR_CPU_BUDGET"; do
        tries=$(( tries + 1 ))
        if (( tries > 100 )); then
            echo "test setup: $count slots never read as held" >&2
            exit 1
        fi
        sleep 0.1
    done
}

release_slots() {
    [[ -n "$HOLDER_PID" ]] || return 0
    : > "$RELEASE_FILE"
    wait "$HOLDER_PID" 2>/dev/null || true
    HOLDER_PID=""
}

cleanup() {
    release_slots
    rm -rf "$FAKE"
}
trap cleanup EXIT

fit() {
    ir_fit_build_jobs "$1" 2>&1 || true
}

# --- the count --------------------------------------------------------------

echo "T1: every slot free — the build keeps the width it wanted"
assert_eq "$(fit 10)" "10 14" "T1: 10 wanted, 14 free"
assert_eq "$(fit 20)" "14 14" "T1: a width past the budget is the budget"

echo "T2: fewer slots free than wanted — the build takes what is free"
hold_slots 9
assert_eq "$(fit 10)" "5 5" "T2: 10 wanted, 5 free"
assert_eq "$(fit 4)" "4 5" "T2: a width that fits is left as asked"
release_slots

echo "T3: fewer slots free than the floor — the build waits for the floor"
hold_slots 13
assert_eq "$(fit 10)" "2 1" "T3: 10 wanted, 1 free"
assert_eq "$(fit 2)" "2 1" "T3: a pooled build's width is never narrowed"
assert_eq "$(fit 1)" "1 1" "T3: a one-job build stays one job"
release_slots

# --- ir-build ----------------------------------------------------------------

STUB_BIN="$FAKE/stub-bin"
mkdir -p "$STUB_BIN"
cat > "$STUB_BIN/cmake" <<'STUB_EOF'
#!/usr/bin/env bash
set -euo pipefail
has_build=0
jobs=""
for arg in "$@"; do
    case "$arg" in
        --build) has_build=1 ;;
        -j*)     jobs="${arg#-j}" ;;
    esac
done
if (( has_build )) && [[ "$jobs" =~ ^[0-9]+$ ]]; then
    printf '%s\n' "$jobs" >> "$STUB_CALL_LOG"
    exit 0
fi
echo "stub cmake: unmodeled invocation shape: $*" >&2
exit 99
STUB_EOF
chmod +x "$STUB_BIN/cmake"

echo "T4: stub cmake fails closed on an unmodeled invocation"
rc=0
STUB_CALL_LOG="$FAKE/t4.calls" "$STUB_BIN/cmake" --version >/dev/null 2>"$FAKE/t4.err" || rc=$?
assert_eq "$rc" "99" "T4: unmodeled invocation exits 99"

ENGINE="$FAKE/engine-root"
mkdir -p "$ENGINE/engine" "$ENGINE/build"
touch "$ENGINE/CMakePresets.json" "$ENGINE/build/CMakeCache.txt"
git -C "$ENGINE" init -q

# run_ir_build <logfile> [ir-build args...] — the real ir-build from the
# fixture root with the stub cmake first on PATH. A short queue timeout bounds
# a build that waits.
run_ir_build() {
    local logfile="$1"
    shift
    (
        cd "$ENGINE" || exit 127
        export PATH="$STUB_BIN:$PATH"
        export IR_QUEUE_TIMEOUT=3
        if [[ -n "$TIMEOUT_CMD" ]]; then
            "$TIMEOUT_CMD" 60 "$IR_BUILD" --target FixtureTarget "$@"
        else
            "$IR_BUILD" --target FixtureTarget "$@"
        fi
    ) >"$logfile" 2>&1
}

echo "T5: a wide build on a busy host builds with the free slots and says so"
hold_slots 9
export STUB_CALL_LOG="$FAKE/t5.calls"; : > "$STUB_CALL_LOG"
rc=0
run_ir_build "$FAKE/t5.log" || rc=$?
assert_eq "$rc" "0" "T5: the build ran"
assert_eq "$(cat "$STUB_CALL_LOG")" "5" "T5: cmake got -j5"
assert_contains "$(cat "$FAKE/t5.log")" "14 jobs wanted, 5 CPU slots are free; building with 5" \
    "T5: ir-build names the narrower width"

echo "T6: an explicit -j is left as asked"
export STUB_CALL_LOG="$FAKE/t6.calls"; : > "$STUB_CALL_LOG"
rc=0
run_ir_build "$FAKE/t6.log" -j3 || rc=$?
assert_eq "$rc" "0" "T6: the build ran"
assert_eq "$(cat "$STUB_CALL_LOG")" "3" "T6: cmake got -j3"
assert_eq "$(grep -c "jobs wanted" "$FAKE/t6.log" || true)" "0" "T6: no width note"

echo "T7: a pooled build's width is left as asked"
export STUB_CALL_LOG="$FAKE/t7.calls"; : > "$STUB_CALL_LOG"
rc=0
IR_BUILD_JOBS=2 run_ir_build "$FAKE/t7.log" || rc=$?
assert_eq "$rc" "0" "T7: the build ran"
assert_eq "$(cat "$STUB_CALL_LOG")" "2" "T7: cmake got -j2"
assert_eq "$(grep -c "jobs wanted" "$FAKE/t7.log" || true)" "0" "T7: no width note"
release_slots

echo "T8: a build that must wait says what it waits for"
hold_slots 13
export STUB_CALL_LOG="$FAKE/t8.calls"; : > "$STUB_CALL_LOG"
rc=0
run_ir_build "$FAKE/t8.log" || rc=$?
assert_eq "$(cat "$STUB_CALL_LOG")" "" "T8: cmake never ran"
assert_contains "$(cat "$FAKE/t8.log")" "1 of 14 CPU slots are free; waiting for 2" \
    "T8: ir-build names the wait"
assert_contains "$(cat "$FAKE/t8.log")" "timeout waiting for 2 CPU slots" \
    "T8: the wait was for the floor, not for the wanted width"
release_slots

summarize "ir-build job fit"
