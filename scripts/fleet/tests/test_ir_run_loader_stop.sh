#!/usr/bin/env bash
# Tests for how ir-run (engine/tools/bin/ir-run) reports a program the dynamic
# loader stopped before main:
#
#   RESULT=CRASH exe=<name> exit=<rc> signal=<..> reason=missing-library library=<file>
#
# and the same two fields in the --result-file JSON. The reason needs the
# loader's own line on stderr beside the status that loader exits with; every
# other failure keeps the plain CRASH line. Reading stderr puts a copy between
# the program and the caller, so the suite also pins stdin, live streaming and
# a descendant that outlives the run.
#
# Hermetic: tiny scripts stand in for programs. They print what dyld and glibc
# print and end the way each does, so every host runs every case; none of them
# proves what a host's real loader prints.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=lib_preflight.sh
source "$SCRIPT_DIR/lib_preflight.sh"
# shellcheck source=lib_assert.sh
source "$SCRIPT_DIR/lib_assert.sh"

IR_RUN="$(cd "$SCRIPT_DIR/../../.." && pwd)/engine/tools/bin/ir-run"

FAKE_BUILD="$(mktemp -d)"
trap 'rm -rf "$FAKE_BUILD"' EXIT
export IR_LOCK_ROOT="$FAKE_BUILD/locks"
export IR_HOST_TOML="$FAKE_BUILD/no-host.toml"
export IR_STUB_DIR="$FAKE_BUILD"
# The capture case launches a shell stub, which needs no display.
export FLEET_DISPLAY_PLATFORM=linux
# Every way ir-run waits for a program is covered, so neither watchdog default
# may come from the caller's environment.
unset FLEET_UNATTENDED FLEET_RUN_DEFAULT_TIMEOUT

make_exe() {
    printf '#!/usr/bin/env bash\n%s\n' "$2" > "$FAKE_BUILD/$1"
    chmod +x "$FAKE_BUILD/$1"
}
run_ir() {
    OUT="$("$IR_RUN" --build-dir "$FAKE_BUILD" "$@" 2>&1)"
    RC=$?
}

make_exe dyld-stop 'echo "dyld[$$]: Library not loaded: @rpath/libfmtd.10.dylib" >&2
echo "  Referenced from: <0000> /build/dyld-stop" >&2; kill -ABRT $$'
make_exe dyld-old 'echo "dyld: Library not loaded: /opt/lib/libspdlogd.1.14.dylib" >&2; kill -ABRT $$'
make_exe glibc-stop 'echo "./glibc-stop: error while loading shared libraries: libfmtd.so.10: cannot open shared object file: No such file or directory" >&2; exit 127'
make_exe exit127 'exit 127'
make_exe plain-abort 'echo "assertion failed" >&2; kill -ABRT $$'
make_exe dyld-text-clean 'echo "dyld[1]: Library not loaded: @rpath/libfmtd.10.dylib" >&2; exit 0'
make_exe dyld-text-exit3 'echo "dyld[1]: Library not loaded: @rpath/libfmtd.10.dylib" >&2; exit 3'
make_exe dyld-text-127 'echo "dyld[1]: Library not loaded: @rpath/libfmtd.10.dylib" >&2; exit 127'
make_exe glibc-text-abort 'echo "./x: error while loading shared libraries: libfmtd.so.10: cannot open shared object file: No such file or directory" >&2; kill -ABRT $$'
make_exe dyld-stdout 'echo "dyld[1]: Library not loaded: @rpath/libfmtd.10.dylib"; kill -ABRT $$'
make_exe dyld-quoted 'echo "log: dyld[1]: Library not loaded: @rpath/libfmtd.10.dylib" >&2; kill -ABRT $$'
make_exe glibc-other 'echo "./glibc-other: error while loading shared libraries: libfmtd.so.10: file too short" >&2; exit 127'
make_exe dyld-hostile 'printf "dyld[1]: Library not loaded: @rpath/a\"b c\\\\\033[31m.dylib\n" >&2; kill -ABRT $$'
make_exe dyld-long 'printf "dyld[1]: Library not loaded: @rpath/%0400d.dylib\n" 0 >&2; kill -ABRT $$'

JSON="$FAKE_BUILD/loader.json"
json_field() {
    python3 -c 'import json,sys; v=json.load(open(sys.argv[1])).get(sys.argv[2]); print("-" if v is None else v)' \
        "$JSON" "$1" | tr -d '\r'
}
# The RESULT line as printed, without ir-run's own prefix.
result_line() { grep -o 'RESULT=.*' <<<"$OUT" | tr -d '\r'; }

# assert_loader <exe> <child-status> <signal> <library|-> [ir-run options...]:
# the RESULT line, the JSON and the child's stderr of one run, each on its own.
# The wrapper's status is 1 under --timeout, else the child's.
assert_loader() {
    local exe="$1" status="$2" signal="$3" library="$4" cause="" reason="-" how="no watchdog"
    local wrapper="$2"
    shift 4
    if [[ "$library" != - ]]; then
        reason="missing-library"
        cause=" reason=missing-library library=$library"
    fi
    if (( $# > 0 )); then how="$*"; wrapper=1; fi
    [[ -z "${FLEET_UNATTENDED:-}" ]] || how="unattended fallback"
    rm -f "$JSON"
    run_ir "$@" --result-file "$JSON" "$exe"
    assert_eq "$RC" "$wrapper" "$exe, $how: wrapper status"
    assert_eq "$(result_line)" "RESULT=CRASH exe=$exe exit=$status signal=$signal$cause" \
        "$exe, $how: RESULT line"
    assert_eq "$(json_field verdict) $(json_field exit) $(json_field reason) $(json_field library)" \
        "CRASH $status $reason $library" "$exe, $how: result file"
}

echo "a run the loader stopped names the library:"
for watchdog in "" "--timeout 10"; do
    # shellcheck disable=SC2086
    assert_loader dyld-stop 134 SIGABRT libfmtd.10.dylib $watchdog
    assert_contains "$OUT" "Referenced from: <0000> /build/dyld-stop" "the loader's own text is still printed"
    assert_contains "$OUT" "ir-build --target dyld-stop" "the run says how to rebuild"
    # shellcheck disable=SC2086
    assert_loader glibc-stop 127 none libfmtd.so.10 $watchdog
    # shellcheck disable=SC2086
    assert_loader plain-abort 134 SIGABRT - $watchdog
    assert_contains "$OUT" "assertion failed" "a plain abort's stderr is still printed"
    assert_absent "$OUT" "never reached main" "a plain abort reads as before"
    # shellcheck disable=SC2086
    assert_loader exit127 127 none - $watchdog
done
FLEET_UNATTENDED=1 assert_loader dyld-stop 134 SIGABRT libfmtd.10.dylib
assert_contains "$OUT" "unattended watchdog" "the fallback watchdog was the one waiting"
FLEET_UNATTENDED=1 assert_loader glibc-stop 127 none libfmtd.so.10
FLEET_UNATTENDED=1 assert_loader plain-abort 134 SIGABRT -
assert_loader dyld-old 134 SIGABRT libspdlogd.1.14.dylib

echo "the loader's text counts only on stderr, whole, beside its own status:"
assert_loader dyld-text-exit3 3 none -
assert_loader dyld-text-127 127 none -
assert_loader glibc-text-abort 134 SIGABRT -
assert_loader dyld-stdout 134 SIGABRT -
assert_loader dyld-quoted 134 SIGABRT -
assert_loader glibc-other 127 none -
run_ir --result-file "$JSON" dyld-text-clean
assert_eq "$(result_line)" "RESULT=CLEAN exe=dyld-text-clean exit=0" "a clean run carries no reason"
assert_eq "$(json_field reason)" "-" "nor does its result file"

echo "the library name is bounded and safe in both formats:"
assert_loader dyld-hostile 134 SIGABRT "a_b_c___31m.dylib"
assert_loader dyld-long 134 SIGABRT "$(printf '%0128d' 0)"

echo "a capture verb with no result file names the library too:"
run_ir dyld-stop --auto-screenshot 1
assert_eq "$RC" "134" "capture run propagates 134"
assert_contains "$OUT" "signal=SIGABRT reason=missing-library library=libfmtd.10.dylib" \
    "capture run's RESULT line names the library"

echo "a foreground run keeps stdin, streams stderr, and does not wait on a descendant:"
make_exe reads-stdin 'read -r line; echo "read: $line" >&2'
OUT="$("$IR_RUN" --build-dir "$FAKE_BUILD" --result-file "$JSON" reads-stdin 2>&1 <<<"from the caller")"
assert_contains "$OUT" "read: from the caller" "the program reads the caller's stdin"
make_exe streams 'echo first >&2; until [[ -e "$IR_STUB_DIR/stream.seen" ]]; do sleep .05; done'
rm -f "$FAKE_BUILD/stream.seen"
"$IR_RUN" --build-dir "$FAKE_BUILD" --result-file "$JSON" streams 2>"$FAKE_BUILD/stream.err" >/dev/null &
STREAM_PID=$!
stream_deadline=$((SECONDS + 20))
until grep -q first "$FAKE_BUILD/stream.err" 2>/dev/null || (( SECONDS >= stream_deadline )); do sleep .05; done
if kill -0 "$STREAM_PID" 2>/dev/null && grep -q first "$FAKE_BUILD/stream.err"; then
    ok "stderr arrives while the program still runs"
else
    bad "stderr arrives while the program still runs"
fi
touch "$FAKE_BUILD/stream.seen"
wait "$STREAM_PID"
make_exe leaves-writer '( sleep 4; echo "late line" >&2 ) & exit 134'
leave_start=$SECONDS
"$IR_RUN" --build-dir "$FAKE_BUILD" --result-file "$JSON" leaves-writer >/dev/null 2>"$FAKE_BUILD/leave.err"
RC=$?
assert_eq "$RC" "134" "a run leaving a writer behind keeps its status"
if (( SECONDS - leave_start < 4 )); then ok "it returns before the writer ends"
else bad "it returns before the writer ends"; fi
leave_deadline=$((SECONDS + 20))
until grep -q "late line" "$FAKE_BUILD/leave.err" || (( SECONDS >= leave_deadline )); do sleep .1; done
assert_contains "$(<"$FAKE_BUILD/leave.err")" "late line" "the writer's later stderr still arrives"

summarize "ir-run loader-stop tests"
