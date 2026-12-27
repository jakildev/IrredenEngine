#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
source "$SCRIPT_DIR/lib_preflight.sh"
source "$SCRIPT_DIR/lib_assert.sh"

ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
IR_RUN="$ROOT/engine/tools/bin/ir-run"
FLEET_RUN="$ROOT/scripts/fleet/fleet-run"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/ir-run-unattended.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/build/bin"

unset FLEET_UNATTENDED FLEET_RUN_DEFAULT_TIMEOUT IR_RUN_RESULT_FILE FLEET_PERF_WITNESS_FILE
unset IR_ACQUIRE_HOLDER_PID IR_ACQUIRE_HELD_VERB
export IR_LOCK_ROOT="$tmp/locks" IR_RUN_GL_EXCLUSIVE=0 FLEET_DISPLAY_PLATFORM=linux

printf '#!/bin/sh\nexit 0\n' > "$tmp/build/bin/QuickStub"
printf '#!/bin/sh\nexit 7\n' > "$tmp/build/bin/CrashStub"
chmod +x "$tmp/build/bin/QuickStub" "$tmp/build/bin/CrashStub"

run() {
    local runner="$1"
    shift
    rc=0
    output=$("$runner" --build-dir "$tmp/build" "$@" 2>&1) || rc=$?
}

check_fallback() {
    local shape="$1"
    assert_contains "$output" "applying the 60s unattended watchdog" "$shape: reports fallback"
    assert_contains "$output" "(timeout: 60s)" "$shape: starts watchdog path"
}

FLEET_UNATTENDED=1 run "$IR_RUN" QuickStub
check_fallback "marked ir-run"
assert_eq "$rc" 0 "marked ir-run: self-terminating child completes"

run "$FLEET_RUN" QuickStub
check_fallback "fleet-run shim"

FLEET_RUN_DEFAULT_TIMEOUT=20 run "$FLEET_RUN" --timeout 0 QuickStub
check_fallback "explicit zero overrides configured budget"

for args in '--exit-after-frames 0' '--exit-after-frames=-1' '--auto-profile=0' \
    '--exit-after-frames 10 --exit-after-frames=0'; do
    read -r -a child_args <<< "$args"
    run "$FLEET_RUN" QuickStub "${child_args[@]}"
    check_fallback "$args"
    if [[ "$args" == "--auto-profile=0" ]]; then
        assert_contains "$output" "ir-acquire benchmark --" "disabled profile still selects its lock"
    fi
done

for args in '--exit-after-frames 10' '--exit-after-frames=10' '--auto-profile=10' '--auto-profile' \
    '--auto-screenshot 1' '--auto-record=1'; do
    read -r -a child_args <<< "$args"
    run "$FLEET_RUN" QuickStub "${child_args[@]}"
    assert_eq "$rc" 0 "$args: self-terminating child completes"
    assert_absent "$output" "(timeout:" "$args: no fallback"
done

FLEET_RUN_DEFAULT_TIMEOUT=20 run "$FLEET_RUN" --timeout 5 QuickStub
assert_contains "$output" "(timeout: 5s)" "positive explicit budget wins"
FLEET_RUN_DEFAULT_TIMEOUT=20 run "$FLEET_RUN" QuickStub
assert_contains "$output" "(timeout: 20s)" "positive configured budget applies"

run "$FLEET_RUN" --result-file "$tmp/crash.json" CrashStub
check_fallback "early exit with result file"
assert_eq "$rc" 7 "fallback preserves child exit status"
assert_eq "$(jq -r .exit "$tmp/crash.json")" 7 "result file preserves child exit status"

run "$FLEET_RUN" --timeout 5 --result-file "$tmp/explicit.json" CrashStub
assert_eq "$rc" 1 "explicit watchdog retains its early failure status"
assert_eq "$(jq -r .exit "$tmp/explicit.json")" 7 "explicit watchdog records the actual child status"

run "$IR_RUN" CrashStub
assert_eq "$rc" 7 "unmarked ir-run preserves exec status"
assert_absent "$output" "(timeout:" "unmarked ir-run has no watchdog"
assert_absent "$output" "RESULT=" "unmarked ir-run uses plain exec"

# Advance only the watchdog ticks. The child must still finish on an unbounded runner.
printf '#!/bin/sh\n[ "$1" = 1 ] || exec /bin/sleep "$@"\n' > "$tmp/sleep"
printf '#!/bin/sh\nexec /bin/sleep 5\n' > "$tmp/build/bin/SlowStub"
chmod +x "$tmp/sleep" "$tmp/build/bin/SlowStub"
PATH="$tmp:$PATH" run "$FLEET_RUN" --result-file "$tmp/slow.json" SlowStub
assert_eq "$rc" 124 "fallback expiry fails an incomplete run"
assert_contains "$output" "RESULT=FALLBACK-TIMEOUT" "fallback expiry has a distinct verdict"
assert_contains "$output" "--timeout N" "fallback expiry explains how to set a budget"
assert_eq "$(jq -r .verdict "$tmp/slow.json" | tr -d '\r')" FALLBACK-TIMEOUT "JSON records fallback expiry"
assert_eq "$(jq -r .exit "$tmp/slow.json" | tr -d '\r')" 124 "JSON records fallback failure"

FLEET_RUN_DEFAULT_TIMEOUT=1 run "$FLEET_RUN" SlowStub
assert_eq "$rc" 0 "configured smoke budget still succeeds on expiry"
assert_contains "$output" "RESULT=ALIVE-TIMEOUT" "configured smoke verdict"

summarize
