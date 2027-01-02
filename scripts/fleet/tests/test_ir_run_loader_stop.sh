#!/usr/bin/env bash
# Tests for how ir-run (engine/tools/bin/ir-run) reports a program the dynamic
# loader stopped before main:
#
#   RESULT=CRASH exe=<name> exit=<rc> signal=<..> reason=missing-library library=<file>
#
# and the same two fields in the --result-file JSON. The reason needs the
# loader's own message about this launch to be all of its stderr, for a file
# that is absent, beside the status that loader exits with; every other failure
# keeps the plain CRASH line. Reading stderr puts a copy between the program and
# the caller, so the suite also pins stdin, live streaming, the size of what is
# saved and a descendant that outlives the run.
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

ROOT="$(mktemp -d)"
trap 'rm -rf "$ROOT"' EXIT
# ir-run searches a whole build directory for a program, so builds that hold
# programs of one name sit side by side.
FAKE_BUILD="$ROOT/build"
mkdir "$FAKE_BUILD" "$ROOT/same" "$ROOT/direct"
export IR_TEST_RUN="$IR_RUN"
export IR_LOCK_ROOT="$FAKE_BUILD/locks"
export IR_HOST_TOML="$FAKE_BUILD/no-host.toml"
export IR_STUB_DIR="$FAKE_BUILD"
# ir-run's own scratch files, so a case can find the saved stderr.
export TMPDIR="$FAKE_BUILD/tmp"
mkdir "$TMPDIR"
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
make_exe dyld-old 'printf "%s\n" "dyld: Library not loaded: /opt/lib/libspdlogd.1.14.dylib" \
    "  Referenced from: /build/./dyld-old" "  Reason: image not found" >&2; kill -ABRT $$'
make_exe dyld-old-other 'printf "%s\n" "dyld: Library not loaded: /opt/lib/libspdlogd.1.14.dylib" \
    "  Referenced from: /build/dyld-child" "  Reason: image not found" >&2; kill -ABRT $$'
make_exe dyld-tried 'printf "%s\n" "dyld[$$]: Library not loaded: @rpath/libfmtd.10.dylib" \
    "  Referenced from: <0000> /build/libInner.dylib" \
    "  Reason: tried: '\''/a/libfmtd.10.dylib'\'' (no such file), '\''/usr/lib/libfmtd.10.dylib'\'' (no such file, not in dyld cache)" >&2
kill -ABRT $$'
make_exe dyld-unusable 'printf "%s\n" "dyld[$$]: Library not loaded: @rpath/libfmtd.10.dylib" \
    "  Referenced from: <0000> /build/dyld-unusable" \
    "  Reason: tried: '\''/a/libfmtd.10.dylib'\'' (no such file), '\''/b/libfmtd.10.dylib'\'' (not a mach-o file)" >&2
kill -ABRT $$'
make_exe glibc-stop 'echo "./glibc-stop: error while loading shared libraries: libfmtd.so.10: cannot open shared object file: No such file or directory" >&2; exit 127'
make_exe exit127 'exit 127'
make_exe plain-abort 'echo "assertion failed" >&2; kill -ABRT $$'
make_exe dyld-text-clean 'echo "dyld[$$]: Library not loaded: @rpath/libfmtd.10.dylib" >&2; exit 0'
make_exe dyld-text-exit3 'echo "dyld[$$]: Library not loaded: @rpath/libfmtd.10.dylib" >&2; exit 3'
make_exe dyld-text-127 'echo "dyld[$$]: Library not loaded: @rpath/libfmtd.10.dylib" >&2; exit 127'
make_exe glibc-text-abort 'echo "./glibc-text-abort: error while loading shared libraries: libfmtd.so.10: cannot open shared object file: No such file or directory" >&2; kill -ABRT $$'
make_exe dyld-stdout 'echo "dyld[$$]: Library not loaded: @rpath/libfmtd.10.dylib"; kill -ABRT $$'
make_exe dyld-quoted 'echo "log: dyld[$$]: Library not loaded: @rpath/libfmtd.10.dylib" >&2; kill -ABRT $$'
make_exe glibc-other 'echo "./glibc-other: error while loading shared libraries: libfmtd.so.10: file too short" >&2; exit 127'
make_exe glibc-denied 'echo "./glibc-denied: error while loading shared libraries: libfmtd.so.10: cannot open shared object file: Permission denied" >&2; exit 127'
# Programs that reached main, launched another one through ir-run, and failed
# with the status that one's loader left.
make_exe dyld-child 'echo "dyld[$$]: Library not loaded: @rpath/libChild.dylib" >&2; kill -ABRT $$'
make_exe glibc-child 'echo "./glibc-child: error while loading shared libraries: libChild.so: cannot open shared object file: No such file or directory" >&2; exit 127'
make_exe dyld-parent '"$IR_TEST_RUN" --build-dir "$IR_STUB_DIR" --result-file "$IR_STUB_DIR/child.json" dyld-child
echo "assertion failed" >&2; kill -ABRT $$'
make_exe glibc-parent '"$IR_TEST_RUN" --build-dir "$IR_STUB_DIR" --result-file "$IR_STUB_DIR/child.json" glibc-child
echo "child failed" >&2; exit 127'
# The same, with a child of the parent's own name: in another build directory,
# through ir-run or started directly.
export IR_SAME_DIR="$ROOT/same"
make_exe ../same/dyld-same 'printf "%s\n" "dyld: Library not loaded: @rpath/libChild.dylib" \
    "  Referenced from: /build/same/dyld-same" "  Reason: image not found" >&2; kill -ABRT $$'
make_exe ../same/glibc-same 'echo "./glibc-same: error while loading shared libraries: libChild.so: cannot open shared object file: No such file or directory" >&2; exit 127'
make_exe dyld-same '"$IR_TEST_RUN" --build-dir "$IR_SAME_DIR" --result-file "$IR_STUB_DIR/child.json" dyld-same
kill -ABRT $$'
make_exe glibc-same '"$IR_TEST_RUN" --build-dir "$IR_SAME_DIR" --result-file "$IR_STUB_DIR/child.json" glibc-same
exit 127'
make_exe ../direct/glibc-same '(cd "$IR_SAME_DIR" && ./glibc-same); echo "parent resumed" >&2; exit 127'
make_exe glibc-late 'echo "main started" >&2; (cd "$IR_SAME_DIR" && ./glibc-late); exit 127'
make_exe ../same/glibc-late 'echo "./glibc-late: error while loading shared libraries: libChild.so: cannot open shared object file: No such file or directory" >&2; exit 127'
# What the ir-acquire around a launch writes beside the loader's message.
make_exe acquired 'echo "ir-acquire: QUIET-UNGUARDED (quiet window disabled)" >&2
echo "dyld[$$]: Library not loaded: @rpath/libfmtd.10.dylib" >&2
echo "/tools/bin/ir-acquire: line 461: $$ Abort trap: 6              \"\$@\"" >&2; kill -ABRT $$'
make_exe dyld-denied 'printf "%s\n" "dyld[$$]: Library not loaded: @rpath/libfmtd.10.dylib" \
    "  Referenced from: <0000> /build/dyld-denied" "  Reason: Permission denied" >&2; kill -ABRT $$'
make_exe dyld-hostile 'printf "dyld[%d]: Library not loaded: @rpath/a\"b c\\\\\033[31m.dylib\n" $$ >&2; kill -ABRT $$'
make_exe dyld-long 'printf "dyld[%d]: Library not loaded: @rpath/%0400d.dylib\n" $$ 0 >&2; kill -ABRT $$'

JSON="$FAKE_BUILD/loader.json"
# json_field <field> [<result-file>]
json_field() {
    python3 -c 'import json,sys; v=json.load(open(sys.argv[1])).get(sys.argv[2]); print("-" if v is None else v)' \
        "${2:-$JSON}" "$1" | tr -d '\r'
}
# The RESULT line as printed, without ir-run's own prefix.
result_line() { grep -o "RESULT=.* exe=$1 .*" <<<"$OUT" | tr -d '\r'; }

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
    assert_eq "$(result_line "$exe")" "RESULT=CRASH exe=$exe exit=$status signal=$signal$cause" \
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
assert_loader dyld-tried 134 SIGABRT libfmtd.10.dylib

echo "a nested run's loader stop is not charged to the program that launched it:"
# The child takes no gpu lock: the parent's run holds it on native Windows.
for watchdog in "" "--timeout 30"; do
    for loader in "dyld 134 SIGABRT libChild.dylib" "glibc 127 none libChild.so"; do
        read -r kind status signal library <<<"$loader"
        rm -f "$FAKE_BUILD/child.json"
        # shellcheck disable=SC2086
        assert_loader "$kind-parent" "$status" "$signal" - $watchdog
        assert_contains "$(result_line "$kind-child")" "reason=missing-library library=$library" \
            "$kind-parent ${watchdog:-with no watchdog}: the child's own line names the library"
        assert_eq "$(json_field library "$FAKE_BUILD/child.json")" "$library" \
            "$kind-parent ${watchdog:-with no watchdog}: so does the child's result file"
    done
done
assert_loader dyld-old-other 134 SIGABRT -
for watchdog in "" "--timeout 30"; do
    for loader in "dyld 134 SIGABRT libChild.dylib" "glibc 127 none libChild.so"; do
        read -r kind status signal library <<<"$loader"
        rm -f "$FAKE_BUILD/child.json" "$JSON"
        # shellcheck disable=SC2086
        run_ir $watchdog --result-file "$JSON" "$kind-same"
        cause="RESULT=CRASH exe=$kind-same exit=$status signal=$signal"
        assert_eq "$(result_line "$kind-same")" "$cause reason=missing-library library=$library
$cause" "$kind-same ${watchdog:-with no watchdog}: only the child of the same name has the reason"
        assert_eq "$(json_field library "$FAKE_BUILD/child.json") $(json_field library)" "$library -" \
            "$kind-same ${watchdog:-with no watchdog}: so do the result files"
    done
done
run_ir --build-dir "$ROOT/direct" --result-file "$JSON" glibc-same
assert_eq "$(result_line glibc-same) $(json_field library)" "RESULT=CRASH exe=glibc-same exit=127 signal=none -" \
    "a child of the same name started without ir-run, then a line of the parent's: no reason"
assert_loader glibc-late 127 none -
assert_loader acquired 134 SIGABRT libfmtd.10.dylib

echo "a library that is there but cannot be used is no missing library:"
for watchdog in "" "--timeout 10"; do
    # shellcheck disable=SC2086
    assert_loader glibc-denied 127 none - $watchdog
    # shellcheck disable=SC2086
    assert_loader dyld-unusable 134 SIGABRT - $watchdog
    # shellcheck disable=SC2086
    assert_loader dyld-denied 134 SIGABRT - $watchdog
done

echo "the loader's text counts only on stderr, whole, beside its own status:"
assert_loader dyld-text-exit3 3 none -
assert_loader dyld-text-127 127 none -
assert_loader glibc-text-abort 134 SIGABRT -
assert_loader dyld-stdout 134 SIGABRT -
assert_loader dyld-quoted 134 SIGABRT -
assert_loader glibc-other 127 none -
run_ir --result-file "$JSON" dyld-text-clean
assert_eq "$(result_line dyld-text-clean)" "RESULT=CLEAN exe=dyld-text-clean exit=0" "a clean run carries no reason"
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

# wait_for <text> <file>: 0 once <file> holds <text>, 1 after 20 s.
wait_for() {
    local deadline=$((SECONDS + 20))
    until grep -q "$1" "$2" 2>/dev/null; do
        (( SECONDS < deadline )) || return 1
        sleep .1
    done
}
file_bytes() { wc -c < "$1" | tr -d '[:space:]'; }
# 1 MiB in lines, then a last line. The program hard-links ir-run's saved copy
# under a second name, so its size stays readable once ir-run has removed it.
IR_KEEP_LIMIT=65536
make_exe flood 'ln "$TMPDIR"/ir-run-stderr.?????? "$IR_STUB_DIR/flood.saved"
head -c 1048576 /dev/zero | tr "\0" x | fold -w 127 >&2; echo "flood end" >&2; exit 134'
"$IR_RUN" --build-dir "$FAKE_BUILD" --result-file "$JSON" flood >/dev/null 2>"$FAKE_BUILD/flood.err"
RC=$?
assert_eq "$RC" "134" "a run that floods stderr keeps its status"
assert_contains "$(tail -n 20 "$FAKE_BUILD/flood.err")" "flood end" "its stderr arrives to the last line"
if (( $(file_bytes "$FAKE_BUILD/flood.err") > 1048576 )); then ok "and whole"
else bad "and whole" "$(file_bytes "$FAKE_BUILD/flood.err") bytes"; fi
assert_eq "$(file_bytes "$FAKE_BUILD/flood.saved")" "$IR_KEEP_LIMIT" "ir-run saves only the start of it"

# The writer waits to be released, so nothing here depends on how long ir-run
# itself takes; the loop's end is a fallback for a run that hangs.
make_exe leaves-writer 'ln "$TMPDIR"/ir-run-stderr.?????? "$IR_STUB_DIR/leave.saved"
echo "before the exit" >&2
( for _ in $(seq 600); do [[ -e "$IR_STUB_DIR/leave.go" ]] && break; sleep .1; done
  head -c 1048576 /dev/zero | tr "\0" x | fold -w 127 >&2; echo "late line" >&2 ) &
exit 134'
"$IR_RUN" --build-dir "$FAKE_BUILD" --result-file "$JSON" leaves-writer >/dev/null 2>"$FAKE_BUILD/leave.err"
RC=$?
assert_eq "$RC" "134" "a run leaving a writer behind keeps its status"
assert_absent "$(<"$FAKE_BUILD/leave.err")" "late line" "it returns before the writer ends"
saved="$(file_bytes "$FAKE_BUILD/leave.saved")"
assert_eq "$(<"$FAKE_BUILD/leave.saved")" "before the exit" "what came before the exit is saved"
touch "$FAKE_BUILD/leave.go"
if wait_for "late line" "$FAKE_BUILD/leave.err"; then ok "the writer's later stderr still arrives"
else bad "the writer's later stderr still arrives"; fi
if (( $(file_bytes "$FAKE_BUILD/leave.err") > 1048576 )); then ok "and whole"
else bad "and whole" "$(file_bytes "$FAKE_BUILD/leave.err") bytes"; fi
assert_eq "$(file_bytes "$FAKE_BUILD/leave.saved")" "$saved" "none of it is saved after ir-run returned"

# ir-run's copy of the start of stderr ends at its limit, and a long run leaves
# its pid to other programs. The exported function stands in for the builtin in
# ir-run and notes every signal it sends, a bare probe aside.
echo "only a live copy is stopped:"
export IR_KILL_LOG="$FAKE_BUILD/kills"
kill() {
    [[ "${1:-}" == -0 ]] || echo "$*" >> "$IR_KILL_LOG"
    builtin kill "$@"
}
export -f kill
make_exe flood-long 'head -c 1048576 /dev/zero | tr "\0" x | fold -w 127 >&2; sleep 1; exit 3'
: > "$IR_KILL_LOG"
"$IR_RUN" --build-dir "$FAKE_BUILD" --result-file "$JSON" flood-long >/dev/null 2>&1
assert_eq "$? $(<"$IR_KILL_LOG")" "3 " "a copy that ended during the run gets no signal"
rm -f "$FAKE_BUILD/hold.go"
make_exe holds-stderr '( for _ in $(seq 600); do [[ -e "$IR_STUB_DIR/hold.go" ]] && break; sleep .1; done ) & exit 3'
: > "$IR_KILL_LOG"
"$IR_RUN" --build-dir "$FAKE_BUILD" --result-file "$JSON" holds-stderr >/dev/null 2>"$FAKE_BUILD/hold.err"
RC=$?
touch "$FAKE_BUILD/hold.go"
unset -f kill
assert_eq "$RC $(grep -c '^-KILL [0-9]*$' "$IR_KILL_LOG")" "3 1" "a copy that is still waiting gets one"

summarize "ir-run loader-stop tests"
