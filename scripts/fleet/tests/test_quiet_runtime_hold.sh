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
    local pid_file pid
    for pid_file in "$TMP_ROOT"/*/runtime.pid; do
        [[ -f "$pid_file" ]] || continue
        pid=$(cat "$pid_file")
        # A stand-in that ended may have given its pid to another process.
        [[ "$(ps -o command= -p "$pid" 2>/dev/null)" == *"$TMP_ROOT/runtime.py"* ]] \
            && kill -KILL "$pid" 2>/dev/null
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
printf '[quiet]\nhold_runtimes = "sometimes"\n' > "$TMP_ROOT/host.toml"
out=$(IR_LOCK_ROOT="$TMP_ROOT/args-locks" IR_HOST_TOML="$TMP_ROOT/host.toml" \
    ir-acquire --quiet-guard benchmark -- true 2>&1)
assert_eq "$?" "2" "an invalid host switch exits 2"
assert_contains "$out" "hold_runtimes must be on or off, got 'sometimes'" "the refusal names the host value"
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
import atexit
import pathlib
import signal
import subprocess
import sys
import time

root = pathlib.Path(sys.argv[1])


def wait_for(name):
    """Return once the case makes `name`; end when the case directory is gone."""
    while not (root / name).exists():
        if not root.exists():
            sys.exit()
        time.sleep(0.05)


def end_command_when_continued():
    """Start a command, and kill it as soon as the hold lets this process go on."""
    command = subprocess.Popen(["sleep", "300"])

    def continued(*_):
        # A drain tried again continues this process before any hold has begun.
        if (root / "held").exists():
            command.kill()
            (root / "ended").touch()

    atexit.register(command.kill)
    signal.signal(signal.SIGCONT, continued)
    (root / "ready").touch()


if sys.argv[2:] == ["ender"]:
    end_command_when_continued()
    wait_for("end")
    sys.exit()

if len(sys.argv) > 2:
    deadline = time.monotonic() + 12
    (root / "ready").touch()
    wait_for("held")
    if root.name == "child-cap":
        (root / ("expired" if time.monotonic() >= deadline else "early")).touch()
    else:
        end = time.monotonic() + 4
        while time.monotonic() < end:
            pass
    (root / "worked").touch()
    sys.exit()

if root.name in ("gpu", "perf"):
    subprocess.Popen(["ir-acquire", root.name, "--", "sh", str(root.parent / "hold_until.sh"),
                      str(root / "locked"), str(root / "unlock")])
if root.name.startswith("child-"):
    subprocess.Popen(["sh", "-c", '"$@" & wait', "sh", sys.executable, __file__, str(root), "child"])
if root.name == "ends-command":
    end_command_when_continued()
if root.name == "ends-deeper":
    subprocess.Popen([sys.executable, __file__, str(root), "ender"])
wait_for("call-returned")
(root / "turn-started").write_text("started\n")
# Runnable for the whole turn, so it is sampled at whatever share the host gives.
# A case that makes `light` asks for a turn too short to be sampled as work.
end = time.monotonic() + (0 if (root / "light").exists() else 4)
while time.monotonic() < end:
    pass
(root / "turn-done").write_text("done\n")
wait_for("end")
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
    SESSION_PID=$!
}

# session_parker — the pid that writes the lease's session row.
session_parker() {
    python3 - "$IR_LOCK_ROOT/quiet/leases/pane/parkers" <<'PY'
import json
import pathlib
import sys

for path in pathlib.Path(sys.argv[1]).glob("*/*.json"):
    row = json.loads(path.read_text())
    if row.get("session"):
        print(row["pid"])
PY
}

# sample_taken — returns just after the lease's session parker next writes its row.
sample_taken() {
    python3 - "$IR_LOCK_ROOT/quiet/leases/pane/parkers" <<'PY'
import json
import pathlib
import sys
import time


def written():
    for path in pathlib.Path(sys.argv[1]).glob("*/*.json"):
        try:
            if json.loads(path.read_text()).get("session"):
                return path.stat().st_mtime_ns
        except (OSError, ValueError):
            continue
    return None


first = written()
deadline = time.monotonic() + 10
while written() == first and time.monotonic() < deadline:
    time.sleep(0.01)
PY
}

# hold_until <held> <release> — a benchmark command: makes the first file, ends
# at the second or when the case directory is gone.
cat > "$TMP_ROOT/hold_until.sh" <<'HOLD'
touch "$1"
until [ -f "$2" ] || [ ! -d "$(dirname "$2")" ]; do sleep .05; done
HOLD

record_open() { compgen -G "$IR_LOCK_ROOT/quiet/records/*/record.json" >/dev/null; }

# start_hold [<owner>] — a guarded benchmark that will hold until
# <case>/release; returns once its window's record is open.
start_hold() {
    IR_QUIET_OWNER="${1:-}" IR_QUIET_REPORT_FILE="$CASE/report" \
        ir-acquire --quiet-guard benchmark -- \
        sh "$TMP_ROOT/hold_until.sh" "$CASE/held" "$CASE/release" \
        >"$CASE/bench.out" 2>&1 &
    BENCH_PID=$!
    wait_until 30 record_open
}

# request_hold [<owner>] — the same, returning once the window holds.
request_hold() {
    start_hold "${1:-}"
    wait_until 90 test -f "$CASE/held"
}

runtime_stopped() {
    PYTHONPATH="$REPO_ROOT/engine/tools/lib" python3 -c '
import quiet_window, sys
sys.exit(quiet_window.process_state(int(sys.argv[1]))[1] != "T")
' "$RUNTIME_PID"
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
    # It takes the hold lock as it ends, which makes the lock root again.
    wait "$SESSION_PID" 2>/dev/null
}

# case_turn <name> [<switch>] [unregistered] — the call returns inside the hold.
case_turn() {
    [[ -z "${2:-}" ]] || export IR_QUIET_HOLD_RUNTIMES="$2"
    open_case "$1" "${3:-}"
    request_hold
    call_returns
    close_case
}

# The host's switch goes off and on again inside the hold, with a status call
# between them that lets the runtime go. The turn it then takes is too short
# to be sampled as work, so the switch is all that tells of it.
case_switch_flip() {
    open_case switch-flip
    touch "$CASE/light"
    request_hold
    runtime_stopped && echo yes > "$CASE/stopped-inside"
    touch "$CASE/call-returned"
    # The session parker reads the switch as each sample begins, and a switch it
    # finds off ends its coverage, which breaches the hold without this.
    sample_taken
    sleep 0.15
    ir-acquire --quiet-disable test
    ir-acquire --quiet-status >/dev/null
    ir-acquire --quiet-enable
    echo "$?" > "$CASE/enable-rc"
    ir-acquire --quiet-status | head -n 1 > "$CASE/state-after"
    wait_until 30 test -f "$CASE/turn-done" && echo yes > "$CASE/turn-inside"
    stop_record_gone && echo yes > "$CASE/stop-cleared"
    # The samples that follow would name the turn, were it work.
    sleep 2.5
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

# The lease's session parker is gone, so one call's park is all that covers
# the session at the barrier, and the window's owner is then killed. Nothing of
# the session is left to undo the stop; the park's own read of the records does.
case_orphaned_stop() {
    open_case orphaned-stop
    kill -KILL "$SESSION_PID"
    wait "$SESSION_PID" 2>/dev/null
    start_hold
    ir-acquire --quiet-park pane >/dev/null 2>&1 &
    local park_pid=$!
    wait_until 90 test -f "$CASE/held"
    call_returns
    kill -KILL "$BENCH_PID"
    wait "$BENCH_PID" 2>/dev/null
    wait_until 60 test -f "$CASE/turn-done" && echo yes > "$CASE/turn-after-kill"
    [[ -d "$IR_LOCK_ROOT/quiet/leases/pane" ]] && echo yes > "$CASE/lease-kept"
    stop_record_gone && echo yes > "$CASE/stop-cleared"
    wait "$park_pid"
    echo "$?" > "$CASE/park-rc"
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

stop_record_gone() { [[ ! -e "$IR_LOCK_ROOT/quiet/leases/pane/runtime-held.json" ]]; }

case_live_past_cap() {
    export IR_QUIET_MAX=20
    open_case live-past-cap
    request_hold
    call_returns
    wait_until 60 test -f "$CASE/turn-done" && kill -0 "$BENCH_PID" 2>/dev/null \
        && echo yes > "$CASE/turn-before-release"
    close_case
}

# The window passes its cap with its command still running, so the session
# parker lets the stop go, and finds the runtime dead, before the finish.
case_lost_past_cap() {
    export IR_QUIET_MAX=20
    open_case lost-past-cap
    request_hold
    call_returns
    kill -KILL "$RUNTIME_PID"
    wait_until 60 stop_record_gone && echo yes > "$CASE/parker-let-go"
    touch "$CASE/release"
    wait "$BENCH_PID"
    echo "$?" > "$CASE/rc"
    end_case
}

# A runtime dies stopped, and another process lets its stop go around the
# finish: while the finish releases, or cut short before or after the loss is
# written to the window, or cut short after it and followed by a second reader.
# In the last moment nothing else lets it go, and its parent has not collected
# it when the finish reads it.
case_lost_by_another() {
    CASE="$TMP_ROOT/lost-by-another"
    mkdir -p "$CASE"
    local moment
    for moment in during-release cut-before-event cut-after-event cut-then-read unreaped; do
        IR_LOCK_ROOT="$CASE/$moment" python3 - "$REPO_ROOT/engine/tools/lib/quiet_window.py" \
            "$moment" "$$" "$CASE/$moment.report" >"$CASE/$moment.out" 2>&1 <<'PY'
import contextlib
import importlib.util
import io
import subprocess
import sys
import threading
import time

helper, moment, owner_pid, report = sys.argv[1:]
spec = importlib.util.spec_from_file_location("quiet_window", helper)
quiet = importlib.util.module_from_spec(spec)
spec.loader.exec_module(quiet)
# These holds begin with no sweep before them, so each lease reads as swept.
quiet.unswept_lease = lambda *_: False


def run(*args):
    sys.argv = [helper, *args]
    printed = io.StringIO()
    with contextlib.redirect_stdout(printed):
        status = quiet.main()
    return status, printed.getvalue().strip()


def let_go():
    with quiet.hold_lock():
        quiet.let_runtime_go(quiet.lease_path("pane"))


class CutShort(Exception):
    pass


def ended_unreaped(pid):
    return quiet.process_state(pid)[1] == "Z"


runtime = subprocess.Popen(["sleep", "60"])
run("lease-create", "pane", "--pid", owner_pid)
run("lease-runtime", "pane", "--pid", str(runtime.pid))
_, window = run("record-create", "--pid", owner_pid, "--linger", "0", "--maximum", "120",
                "--drain", "45", "--settle-cpu", ".03", "--settle-sample", "1",
                "--settle-quiet", "4")
# With no lease in the snapshot the finish waits for no parker's sample.
print("held", quiet.enter_hold(window, []))
runtime.kill()
if moment == "unreaped":
    deadline = time.monotonic() + 60
    while not ended_unreaped(runtime.pid) and time.monotonic() < deadline:
        time.sleep(0.05)
    print("unreaped", ended_unreaped(runtime.pid))
else:
    runtime.wait()

if moment == "during-release":
    release = quiet.release_runtimes

    def release_beside_another(record):
        other = threading.Thread(target=let_go)
        other.start()
        # Long enough for one that no lock keeps out.
        other.join(2)
        return release(record)

    quiet.release_runtimes = release_beside_another
elif moment != "unreaped":
    write = quiet.write_event

    def write_cut_short(*args):
        if moment != "cut-before-event":
            write(*args)
        raise CutShort

    quiet.write_event = write_cut_short
    try:
        let_go()
    except CutShort:
        print("cut short")
    quiet.write_event = write
    if moment == "cut-then-read":
        let_go()
print("finish", run("finish", window, "0", "--report", report)[0])
PY
    done
}

# A window's owner is killed while the lease has no parker, so nothing of the
# session or the window is left to undo the stop. Each reader does it alone:
# another benchmark's barrier, a status call with the switch off, and another
# lease's session parker once no record is left.
case_orphan_readers() {
    CASE="$TMP_ROOT/orphan-readers"
    mkdir -p "$CASE"
    local reader
    for reader in barrier status-switched-off other-session; do
        IR_LOCK_ROOT="$CASE/$reader" python3 - "$REPO_ROOT/engine/tools/lib/quiet_window.py" \
            "$reader" "$$" >"$CASE/$reader.out" 2>&1 <<'PY'
import contextlib
import importlib.util
import io
import shutil
import subprocess
import sys
import time

helper, reader, suite_pid = sys.argv[1:]
spec = importlib.util.spec_from_file_location("quiet_window", helper)
quiet = importlib.util.module_from_spec(spec)
spec.loader.exec_module(quiet)
# These holds begin with no sweep before them, so each lease reads as swept.
quiet.unswept_lease = lambda *_: False
WINDOW = ("--linger", "0", "--maximum", "120", "--settle-cpu", ".03", "--settle-sample", "1",
          "--settle-quiet", "4")


def run(*args):
    sys.argv = [helper, *args]
    printed = io.StringIO()
    with contextlib.redirect_stdout(printed):
        status = quiet.main()
    return status, printed.getvalue().strip()


def stopped(pid):
    try:
        return quiet.process_state(pid)[1] == "T"
    except (FileNotFoundError, ProcessLookupError):
        return False


def wait_while(condition):
    deadline = time.monotonic() + 20
    while condition() and time.monotonic() < deadline:
        time.sleep(0.05)


owner = subprocess.Popen(["sleep", "60"])
runtime = subprocess.Popen(["sleep", "60"])
run("lease-create", "pane", "--pid", suite_pid)
run("lease-runtime", "pane", "--pid", str(runtime.pid))
_, window = run("record-create", "--pid", str(owner.pid), "--drain", "45", *WINDOW)
print("held", quiet.enter_hold(window, []))
owner.kill()
owner.wait()
wait_while(lambda: not stopped(runtime.pid))
print("stopped", stopped(runtime.pid))
parker = None
if reader == "barrier":
    # The lease has no parker, so this barrier is refused when its drain ends.
    _, second = run("record-create", "--pid", suite_pid, "--drain", "1", *WINDOW)
    print("barrier", run("barrier", second)[0])
elif reader == "status-switched-off":
    run("disable")
    run("status")
else:
    shutil.rmtree(quiet.RECORDS / window)
    run("lease-create", "other", "--pid", suite_pid)
    parker = subprocess.Popen(
        [sys.executable, helper, "park", "other", "--session", "--launcher-pid", suite_pid])
wait_while(lambda: stopped(runtime.pid))
print("continued", not stopped(runtime.pid))
print("stop-record", (quiet.lease_path("pane") / quiet.RUNTIME_HELD_FILE).exists())
for process in (runtime, parker):
    if process:
        process.kill()
        process.wait()
PY
    done
}

# The first process to try the continue cannot reach the runtime: it may not
# signal it, or may not read it, as a reader in a sandbox or under another user
# may not. The stop must stay for a reader that can, and the runtime is not
# written off as gone. The moments: a sweep after the owner is killed, the
# same with the runtime unreadable, a sweep past the cap, the window's own
# finish, a lease drop, a stop that was itself refused, and a second window
# that reaches its barrier while the first one's stop is still pending: one
# that a capable reader finishes, one that can write no stop, one whose own
# finish is refused too, one whose inherited runtime dies inside it, one whose
# lease has registered another runtime since, one whose lease is gone, and one
# asked for by the stopped lease itself. Then the reads those rules rest on,
# each failing in turn: the stop's own entry, the list of kept stops, a link in
# the requester's line of parents, a window's record, the removal of an ended
# owner's record, and a finish's read of its own record, at its start or inside
# the hold lock.
case_undelivered() {
    CASE="$TMP_ROOT/undelivered"
    mkdir -p "$CASE"
    local moment
    for moment in sweep unreadable expiry own-finish lease-dropped lease-dropped-unstatable \
            stop-refused next-barrier refuse-unread refuse-reread refuse-unsettled \
            next-unwritable next-refused next-lost next-replaced next-dropped own-lease \
            own-dropped own-reused own-above own-gap own-unlisted own-unstatable \
            late-finish late-refuse late-unswept unread finish-unread finish-retried \
            finish-reread finish-reread-lost finish-unlisted finish-unlisted-lost \
            finish-unmarked; do
        IR_LOCK_ROOT="$CASE/$moment" python3 - "$REPO_ROOT/engine/tools/lib/quiet_window.py" \
            "$moment" "$$" "$CASE/$moment.report" >"$CASE/$moment.out" 2>&1 <<'PY'
import contextlib
import errno
import importlib.util
import io
import os
import pathlib
import shutil
import signal
import subprocess
import sys
import time

helper, moment, suite_pid, report = sys.argv[1:]
spec = importlib.util.spec_from_file_location("quiet_window", helper)
quiet = importlib.util.module_from_spec(spec)
spec.loader.exec_module(quiet)
# These holds begin with no sweep before them, so each lease reads as swept.
quiet.unswept_lease = lambda *_: False
WINDOW = ("--linger", "0", "--drain", "45", "--settle-cpu", ".03", "--settle-sample", "1",
          "--settle-quiet", "4")


def run(*args):
    sys.argv = [helper, *args]
    printed = io.StringIO()
    with contextlib.redirect_stdout(printed):
        status = quiet.main()
    return status, printed.getvalue().strip()


def stopped(pid):
    try:
        return quiet.process_state(pid)[1] == "T"
    except (FileNotFoundError, ProcessLookupError):
        return False


def wait_while(condition):
    deadline = time.monotonic() + 20
    while condition() and time.monotonic() < deadline:
        time.sleep(0.05)


@contextlib.contextmanager
def restricted(pid, refused=(signal.SIGCONT,), unreadable=False):
    """This process as one that may not send `refused` to `pid`, or may not read it either."""
    kill, start = quiet.os.kill, quiet.process_start

    def kill_refused(target, sent):
        if target == pid and sent in refused:
            raise PermissionError(errno.EPERM, "Operation not permitted")
        return kill(target, sent)

    quiet.os.kill = kill_refused
    # Read by name: a helper without the function still runs the case, and
    # fails it for what it does to the stop.
    ended = getattr(quiet, "process_ended", None)
    if unreadable:
        quiet.process_start = lambda target, token="": (
            None if target == pid else start(target, token))
        if ended:
            quiet.process_ended = lambda target: False if target == pid else ended(target)
    try:
        yield
    finally:
        quiet.os.kill, quiet.process_start = kill, start
        if ended:
            quiet.process_ended = ended


@contextlib.contextmanager
def disk_full_for_stops(full):
    """No stop record can be written; everything else can."""
    write = quiet.replace_json

    def write_refused(path, value):
        if path.name == quiet.RUNTIME_HELD_FILE:
            raise OSError(errno.ENOSPC, "No space left on device")
        write(path, value)

    if full:
        quiet.replace_json = write_refused
    try:
        yield
    finally:
        quiet.replace_json = write


UNLINK = ((os, "unlink"), (pathlib.Path, "unlink"))
OPEN = ((pathlib.Path, "open"),)
STAT = ((os, "stat"), (os, "lstat"))
LISTING = ((os, "scandir"), (os, "listdir"))


@contextlib.contextmanager
def io_error(calls, matches, once=False, wanted=True):
    """Each of `calls` fails with EIO on a path `matches` accepts; with `once`, the first only."""
    spent, patched = [], []

    def failing(real):
        def call(path, *args, **kwargs):
            name = os.fspath(path) if isinstance(path, (str, os.PathLike)) else ""
            if matches(name) and not (once and spent):
                spent.append(name)
                raise OSError(errno.EIO, "Input/output error")
            return real(path, *args, **kwargs)
        return call

    for holder, name in calls if wanted else ():
        patched.append((holder, name, getattr(holder, name)))
        setattr(holder, name, failing(patched[-1][2]))
    try:
        yield
    finally:
        for holder, name, real in patched:
            setattr(holder, name, real)


owner = subprocess.Popen(["sleep", "120"])
below = middle = None
if moment in ("own-above", "stop-refused"):
    # A runtime with a process below it, which asks for the second window.
    runtime = subprocess.Popen([shutil.which("bash") or "bash", "-c", "sleep 120 & echo $!; wait"],
                               stdout=subprocess.PIPE, text=True)
    below = int(runtime.stdout.readline())
elif moment == "own-gap":
    # Two processes below the runtime. The lower one asks for the second
    # window, and the process table has no row for the one between.
    script = "\"$BASH\" -c 'sleep 120 & echo below $!; wait' & echo middle $!; wait"
    runtime = subprocess.Popen([shutil.which("bash") or "bash", "-c", script],
                               stdout=subprocess.PIPE, text=True)
    named = dict(runtime.stdout.readline().split() for _ in range(2))
    below, middle = int(named["below"]), int(named["middle"])
    table = quiet.process_parents
    quiet.process_parents = lambda *roots: {
        pid: parent for pid, parent in table(*roots).items() if pid != middle}
else:
    runtime = subprocess.Popen(["sleep", "120"])
run("lease-create", "pane", "--pid", suite_pid)
run("lease-runtime", "pane", "--pid", str(runtime.pid))
stop = quiet.lease_path("pane") / quiet.RUNTIME_HELD_FILE
_, window = run("record-create", "--pid", str(owner.pid),
                "--maximum", "2" if moment == "expiry" else "120", *WINDOW)


def kept_stops():
    return list((quiet.ROOT / "stops").glob("*.json"))


def after_refusal():
    print("refused still-stopped", stopped(runtime.pid))
    print("refused stop-kept", stop.exists() or bool(kept_stops()))
    events = quiet.reported_events(quiet.RECORDS / window)
    print("refused named-gone", any(quiet.RUNTIME_GONE in line for line in events))


if moment == "stop-refused":
    with restricted(below, refused=(signal.SIGSTOP,)):
        try:
            print("held", quiet.enter_hold(window, []))
        except quiet.InvalidRecord as error:
            print("refused", error)
    print("partial", bool(kept_stops()))
    time.sleep(0.5)
    print("stopped", stopped(runtime.pid))
    print("stop-record", stop.exists())
elif moment == "unread":
    # The record of a window that holds cannot be read: by a sweep, then by a
    # second window's barrier.
    print("held", quiet.enter_hold(window, []))
    wait_while(lambda: not stopped(runtime.pid))
    print("stopped", stopped(runtime.pid))
    _, second = run("record-create", "--pid", suite_pid, "--maximum", "120", *WINDOW,
                    "--drain", "1")
    with io_error(OPEN, lambda path: path == str(quiet.RECORDS / window / "record.json")):
        run("status")
        time.sleep(0.5)
        print("stopped-through-unread", stopped(runtime.pid))
        print("stop-through-unread", (quiet.read_json(stop) or {}).get("pid") == runtime.pid)
        print("second unreached", quiet.enter_hold(second, []))
        print("barrier", run("barrier", second)[0])
    run("refuse", second)
    print("finish", run("finish", window, "0", "--report", report)[0])
    wait_while(lambda: stopped(runtime.pid))
    print("continued", not stopped(runtime.pid))
    print("stop-left", stop.exists() or bool(kept_stops()))
elif moment.startswith("refuse-"):
    # A refusal reaches a window that holds, and cannot read its record, at its
    # start (`refuse-unread`) or inside the hold lock (`refuse-reread`), or
    # cannot read the stop (`refuse-unsettled`). The record then stays: the
    # window still holds, no second one is admitted beside it, and the sweep
    # after its owner's end settles the stop.
    print("held", quiet.enter_hold(window, []))
    wait_while(lambda: not stopped(runtime.pid))
    print("stopped", stopped(runtime.pid))
    record = quiet.RECORDS / window / "record.json"
    opened = []

    def second_open(path):
        opened.extend([path] * (path == str(record)))
        return path == str(record) and len(opened) == 2

    failing = {
        "refuse-unread": io_error(OPEN, lambda path: path == str(record), once=True),
        "refuse-reread": io_error(OPEN, second_open),
        "refuse-unsettled": io_error(OPEN, lambda path: path == str(stop)),
    }[moment]
    with failing:
        print("refuse", run("refuse", window)[0])
    print("stopped-after", stopped(runtime.pid))
    print("stop-after", (quiet.read_json(stop) or {}).get("pid") == runtime.pid)
    print("still-held", (quiet.read_json(record) or {}).get("phase") == "held")
    _, second = run("record-create", "--pid", suite_pid, "--maximum", "120", *WINDOW)
    print("second unreached", quiet.enter_hold(second, []))
    run("refuse", second)
    owner.kill()
    owner.wait()
    run("status")
    wait_while(lambda: stopped(runtime.pid))
    print("continued", not stopped(runtime.pid))
    print("stop-left", stop.exists() or bool(kept_stops()))
elif moment.startswith("finish-"):
    # The command ran, and its finish cannot read the window's record: at its
    # start, or (`finish-reread`) only inside the hold lock, which is the first
    # read after the wait for coverage. The stops are then recovered by a
    # finish run again, or by the sweep that follows the owner's end. In
    # `finish-unlisted` the record reads and the directory of leases cannot be
    # listed. Where the moment ends in `-lost` the runtime has died stopped,
    # and the finish run again has to say so. In `finish-unmarked` the one read
    # that fails is the last: the hold is closed, and the record cannot be read
    # again to be marked released.
    print("held", quiet.enter_hold(window, []))
    wait_while(lambda: not stopped(runtime.pid))
    print("stopped", stopped(runtime.pid))
    record = quiet.RECORDS / window / "record.json"
    inside = moment.startswith("finish-reread")
    unlisted = moment.startswith("finish-unlisted")
    if moment.endswith("-lost"):
        runtime.kill()
        runtime.wait()
    waited, closed = [], []
    wait, close = quiet.uncovered_leases, quiet.close_hold

    def noting(step, reached):
        def call(*args):
            try:
                return step(*args)
            finally:
                reached.append(True)
        return call

    quiet.uncovered_leases = noting(wait, waited)
    quiet.close_hold = noting(close, closed)
    failing = io_error(OPEN, lambda path: path == str(record) and bool(waited or not inside),
                       once=inside)
    if unlisted:
        failing = io_error(LISTING, lambda path: path == str(quiet.LEASES))
    if moment == "finish-unmarked":
        failing = io_error(OPEN, lambda path: path == str(record) and bool(closed), once=True)
    with failing:
        try:
            print("finish", run("finish", window, "0", "--report", report)[0])
        except OSError as error:
            print("finish raised", error)
    quiet.uncovered_leases, quiet.close_hold = wait, close
    print("stopped-after", stopped(runtime.pid))
    print("stop-after", (quiet.read_json(stop) or {}).get("pid") == runtime.pid)
    print("still-held", (quiet.read_json(record) or {}).get("phase") == "held")
    if moment == "finish-unread":
        owner.kill()
        owner.wait()
        run("status")
    else:
        print("retry", run("finish", window, "0", "--report", report + ".retry")[0])
    # A record released with no linger may be swept at once.
    print("released", (quiet.read_json(record) or {}).get("phase", "released") == "released")
    wait_while(lambda: stopped(runtime.pid))
    print("continued", not stopped(runtime.pid))
    print("stop-left", stop.exists() or bool(kept_stops()))
elif moment in ("late-finish", "late-refuse", "late-unswept"):
    print("held", quiet.enter_hold(window, []))
    wait_while(lambda: not stopped(runtime.pid))
    print("stopped", stopped(runtime.pid))
    _, second = run("record-create", "--pid", suite_pid, "--maximum", "120", *WINDOW)
    # The owner ends, and the second window asks for its hold, at the one point
    # where the first window's command has read its record and does not yet
    # have the hold lock: the wait for coverage, or the ledger write. In
    # `late-unswept` that is after the wait, so the first finish sweeps nothing
    # more, and the first removal of the ended owner's record fails.
    seam = "write_ledger" if moment == "late-refuse" else "uncovered_leases"
    unpatched = getattr(quiet, seam)
    admitted = {}

    def owner_ends_here(*args, **kwargs):
        setattr(quiet, seam, unpatched)
        waited = unpatched(*args, **kwargs) if moment == "late-unswept" else None
        owner.kill()
        owner.wait()
        with io_error(UNLINK, lambda path: os.path.basename(path) == "record.json", once=True,
                      wanted=moment == "late-unswept"):
            admitted["second"] = quiet.enter_hold(second, [])
        return waited if moment == "late-unswept" else unpatched(*args, **kwargs)

    setattr(quiet, seam, owner_ends_here)
    ending = ("refuse", window) if moment == "late-refuse" else (
        "finish", window, "0", "--report", report)
    print("ended", run(*ending)[0])
    print("second held", admitted.get("second"))
    print("continued-inside", bool(admitted.get("second")) and not stopped(runtime.pid))
    print("first-swept", not (quiet.RECORDS / window).exists())
    print("stopped-after", stopped(runtime.pid))
    print("stop-after", (quiet.read_json(stop) or {}).get("pid") == runtime.pid)
    if moment == "late-unswept":
        print("second held-after", quiet.enter_hold(second, []))
        wait_while(lambda: not stopped(runtime.pid))
        print("stopped-again", stopped(runtime.pid))
    print("second finish", run("finish", second, "0", "--report", report + ".second")[0])
    wait_while(lambda: stopped(runtime.pid))
    print("continued", not stopped(runtime.pid))
    print("stop-left", stop.exists() or bool(kept_stops()))
else:
    # With no lease in the snapshot the finish waits for no parker's sample.
    print("held", quiet.enter_hold(window, []))
    wait_while(lambda: not stopped(runtime.pid))
    print("stopped", stopped(runtime.pid))
    following = moment.startswith("next-")
    displaced = moment in ("own-dropped", "own-reused", "own-above", "own-gap", "own-unlisted")
    own_lease = moment in ("own-lease", "own-unstatable")
    if moment in ("sweep", "unreadable") or own_lease or following or displaced:
        owner.kill()
        owner.wait()
    elif moment == "expiry":
        time.sleep(2.2)
    refused = (signal.SIGCONT, signal.SIGSTOP) if following else (signal.SIGCONT,)
    with restricted(runtime.pid, refused, unreadable=moment == "unreadable"):
        if following:
            run("status")
            if moment == "next-replaced":
                newer = subprocess.Popen(["sleep", "120"])
                run("lease-runtime", "pane", "--pid", str(newer.pid))
            elif moment == "next-dropped":
                run("lease-drop", "pane")
                print("lease-gone", not quiet.lease_path("pane").exists())
            _, second = run("record-create", "--pid", suite_pid, "--maximum", "120", *WINDOW)
            with disk_full_for_stops(moment == "next-unwritable"):
                print("second held", quiet.enter_hold(second, []))
            recorded = (quiet.read_json(stop) or {}).get("pid")
            if moment == "next-replaced":
                wait_while(lambda: not stopped(newer.pid))
                print("newer stopped", stopped(newer.pid))
                print("newer recorded", recorded == newer.pid)
                print("earlier kept", [quiet.read_json(entry).get("pid") for entry in kept_stops()]
                      == [runtime.pid])
            elif moment != "next-dropped":
                print("stop-stands", recorded == runtime.pid)
            if moment == "next-refused":
                print("second finish", run("finish", second, "0", "--report", report)[0])
        elif own_lease:
            run("status")
            _, second = run("record-create", "--pid", suite_pid, "--owner", "pane",
                            "--maximum", "120", *WINDOW, "--drain", "1")
            with io_error(STAT, lambda path: path == str(stop), wanted=moment == "own-unstatable"):
                print("second unreached", quiet.enter_hold(second, []))
                print("barrier", run("barrier", second)[0])
        elif displaced:
            run("lease-drop", "pane")
            print("lease-gone", not quiet.lease_path("pane").exists())
            print("stop-moved", [quiet.read_json(entry).get("pid") for entry in kept_stops()]
                  == [runtime.pid])
            if moment not in ("own-dropped", "own-unlisted"):
                # A later lease takes the tag.
                run("lease-create", "pane", "--pid", suite_pid)
            _, second = run("record-create", "--pid", str(below or suite_pid), "--owner", "pane",
                            "--maximum", "120", *WINDOW, "--drain", "1")
            if moment == "own-reused":
                print("second held", quiet.enter_hold(second, []))
            else:
                with io_error(LISTING, lambda path: path == str(quiet.ROOT / "stops"),
                              wanted=moment == "own-unlisted"):
                    print("second unreached", quiet.enter_hold(second, []))
                    print("barrier", run("barrier", second)[0])
        elif moment == "own-finish":
            print("finish", run("finish", window, "0", "--report", report)[0])
        elif moment.startswith("lease-dropped"):
            # In `lease-dropped-unstatable` the stop cannot be examined, and is
            # still not removed with its lease.
            with io_error(STAT, lambda path: path == str(stop), wanted=moment != "lease-dropped"):
                run("lease-drop", "pane")
            print("lease-gone", not quiet.lease_path("pane").exists())
        else:
            run("status")
        after_refusal()
    if moment.startswith("lease-dropped"):
        run("status")
        time.sleep(0.5)
        print("stopped-through-hold", stopped(runtime.pid))
        print("finish", run("finish", window, "0", "--report", report)[0])
    elif moment in ("next-barrier", "next-unwritable", "next-dropped", "own-reused"):
        # A reader that could continue it leaves it stopped while the second
        # window holds.
        run("status")
        time.sleep(0.5)
        print("stopped-through-second", stopped(runtime.pid))
        print("second finish", run("finish", second, "0", "--report", report)[0])
    elif moment == "next-lost":
        runtime.kill()
        runtime.wait()
        print("second finish", run("finish", second, "0", "--report", report)[0])
    elif moment == "next-replaced":
        run("status")
        time.sleep(0.5)
        print("both stopped-through", stopped(runtime.pid) and stopped(newer.pid))
        print("second finish", run("finish", second, "0", "--report", report)[0])
        wait_while(lambda: stopped(newer.pid) or stopped(runtime.pid))
        print("both continued", not stopped(newer.pid) and not stopped(runtime.pid))
        newer.kill()
        newer.wait()
    elif own_lease or moment in ("own-dropped", "own-above", "own-gap", "own-unlisted"):
        print("second held", quiet.enter_hold(second, []))
        print("running-at-hold", not stopped(runtime.pid))
        print("stop-at-hold", stop.exists() or bool(kept_stops()))
        print("second finish", run("finish", second, "0", "--report", report)[0])
    run("status")
    wait_while(lambda: stopped(runtime.pid))
    print("continued", not stopped(runtime.pid))
    print("stop-left", stop.exists() or bool(kept_stops()))
    if moment == "expiry":
        print("finish", run("finish", window, "0", "--report", report)[0])
for process in (runtime, owner):
    process.kill()
    process.wait()
for pid in (below, middle):
    if pid:
        with contextlib.suppress(ProcessLookupError):
            os.kill(pid, signal.SIGKILL)
PY
    done
}

# Two windows in a row over one runtime, with one disk step or signal of the
# whole sequence refused, or the process ended there. Every step is taken in
# turn, so no interleaving has to be thought of to be covered. A step is a
# signal, a file opened to read or write, a directory listed, a rename, or an
# unlink, those inside a tree removal included. The runtime and its signals are
# modelled: a stop or continue is a flag.
case_every_step() {
    CASE="$TMP_ROOT/every-step"
    mkdir -p "$CASE"
    IR_LOCK_ROOT="$CASE/locks" python3 - "$REPO_ROOT/engine/tools/lib/quiet_window.py" "$$" \
        >"$CASE/out" 2>&1 <<'PY'
import contextlib
import errno
import importlib.util
import io
import os
import pathlib
import shutil
import signal
import sys

helper, suite_pid = sys.argv[1:]
spec = importlib.util.spec_from_file_location("quiet_window", helper)
quiet = importlib.util.module_from_spec(spec)
spec.loader.exec_module(quiet)
# These holds begin with no sweep before them, so each lease reads as swept.
quiet.unswept_lease = lambda *_: False
WINDOW = ("--linger", "0", "--maximum", "120", "--drain", "45", "--settle-cpu", ".03",
          "--settle-sample", "1", "--settle-quiet", "4")
RUNTIME, OWNER = 999999001, 999999002
real = {"kill": os.kill, "replace": os.replace, "unlink": pathlib.Path.unlink,
        "mkstemp": quiet.tempfile.mkstemp, "open": pathlib.Path.open,
        "iterdir": pathlib.Path.iterdir, "rmtree": shutil.rmtree, "tree-unlink": os.unlink}
kinds = set()


class Ended(BaseException):
    """The process is killed at this step."""


class World:
    stopped = False
    dead = False
    owner_alive = True
    deliverable = True
    step = 0
    fail_at = 0
    fault = None
    struck = None

    def reach(self, target=None):
        self.step += 1
        if self.step == self.fail_at:
            self.struck = target
            raise self.fault


world = World()


def kill(pid, sent):
    if pid == OWNER:
        if world.owner_alive:
            return
        raise ProcessLookupError(pid)
    if pid != RUNTIME:
        return real["kill"](pid, sent)
    if world.dead:
        raise ProcessLookupError(pid)
    if sent:
        kinds.add("kill")
        world.reach("signal")
        if not world.deliverable:
            raise PermissionError(errno.EPERM, "Operation not permitted")
        world.stopped = sent == signal.SIGSTOP


def stepped(name):
    def call(*args, **kwargs):
        kinds.add(name)
        world.reach(args[0] if args else None)
        return real[name](*args, **kwargs)
    return call


def rmtree(path, ignore_errors=False):
    """The helper's tree removal, each unlink inside it a step."""
    os.unlink = stepped("tree-unlink")
    try:
        return real["rmtree"](path, ignore_errors=ignore_errors)
    finally:
        os.unlink = real["tree-unlink"]


start, ended = quiet.process_start, quiet.process_ended
quiet.os.kill = kill
quiet.process_state = lambda pid: (1, "T" if world.stopped else "S")
quiet.process_parents = lambda: {RUNTIME: 1}
quiet.process_start = lambda pid, token="": (
    (None if world.dead else 7) if pid == RUNTIME else start(pid, token))
quiet.process_ended = lambda pid: world.dead if pid == RUNTIME else ended(pid)
quiet.os.replace = stepped("replace")
quiet.tempfile.mkstemp = stepped("mkstemp")
quiet.shutil.rmtree = rmtree
pathlib.Path.unlink = stepped("unlink")
pathlib.Path.open = stepped("open")
pathlib.Path.iterdir = stepped("iterdir")


def run(*args):
    sys.argv = [helper, *args]
    printed = io.StringIO()
    with contextlib.redirect_stdout(printed), contextlib.redirect_stderr(io.StringIO()):
        status = quiet.main()
    return status, printed.getvalue().strip()


def attempt(action):
    """The action's result; None when the fault ended it."""
    try:
        return action()
    except (OSError, quiet.IncompletePoll, Ended):
        return None


def sequence(fail_at, fault, reader):
    """One stop left pending by a killed owner, then a second window's whole hold.

    `reader` is the second window's: `capable`, `refused-signals`, or refused
    signals with the lease dropped before that window (`lease-dropped`). The
    first window's own finish comes late, inside the second hold.
    """
    real["rmtree"](quiet.ROOT, ignore_errors=True)
    vars(world).clear()
    run("lease-create", "pane", "--pid", suite_pid)
    run("lease-runtime", "pane", "--pid", str(RUNTIME))
    _, first = run("record-create", "--pid", str(OWNER), *WINDOW)
    _, second = run("record-create", "--pid", suite_pid, *WINDOW)
    world.step, world.fail_at, world.fault = 0, fail_at, fault
    attempt(lambda: quiet.enter_hold(first, []))
    world.owner_alive = False
    world.deliverable = reader == "capable"
    if reader == "lease-dropped":
        attempt(lambda: run("lease-drop", "pane"))
    held = attempt(lambda: quiet.enter_hold(second, []))
    world.deliverable = True
    stopped_at_hold = world.stopped
    attempt(lambda: run("finish", first, "0"))
    attempt(lambda: run("status"))
    moved = bool(held and stopped_at_hold and not world.stopped)
    end = ("finish", second, "0") if held else ("refuse", second)
    finish = attempt(lambda: run(*end))
    steps = world.step
    # Whatever the fault left, the next sweep has to put right.
    world.fail_at = 0
    real["rmtree"](quiet.RECORDS / second, ignore_errors=True)
    run("status")
    left = [*quiet.ROOT.rglob("runtime-held.json"), *(quiet.ROOT / "stops").glob("*.json")]
    return steps, moved, world.stopped or bool(left), bool(held and finish == (0, ""))


def finish_sequence(fail_at, fault, loss):
    """A hold's finish with one step refused or fatal, and that finish run again.

    The runtime runs on (`alive`), has died stopped (`recorded`), or has died
    and another reader has moved the loss from the stop to the window
    (`written`). Its lease is in the hold's snapshot, covered throughout, with
    one busy sample the hold let pass, which a GUARDED report has to show. A
    GUARDED report also says the hold is over: the record released or swept,
    no stop recorded, the runtime running.
    """
    real["rmtree"](quiet.ROOT, ignore_errors=True)
    vars(world).clear()
    run("lease-create", "pane", "--pid", suite_pid)
    run("lease-runtime", "pane", "--pid", str(RUNTIME))
    lease = quiet.lease_path("pane")
    rows = quiet.bind_parker(lease, quiet.read_json(lease / "lease.json"))
    quiet.write_parker(rows / f"{suite_pid}.json", {
        "pid": int(suite_pid), "state": "parked", "session": True, "quiet_since": 0,
        "covered_through": 1e12})
    _, window = run("record-create", "--pid", suite_pid, *WINDOW)
    quiet.enter_hold(window, [{"tag": "pane"}])
    quiet.atomic_json(quiet.RECORDS / window / "exemptions" / "one.json",
                      {"tag": "pane", "detail": "sample"})
    world.dead = loss != "alive"
    if loss == "written":
        with quiet.hold_lock():
            quiet.settle_stop(lease / quiet.RUNTIME_HELD_FILE)
    reports = [quiet.ROOT.parent / f"finish-{turn}" for turn in (1, 2)]
    for report in reports:
        real["unlink"](report, missing_ok=True)
    world.step, world.fail_at, world.fault = 0, fail_at, fault
    first = attempt(lambda: run("finish", window, "0", "--report", str(reports[0])))
    steps = world.step
    world.fail_at = 0
    # A step refused to a finish that goes on: it exits by its report, and only
    # a report that could not be written is missing.
    text = reports[0].read_text() if reports[0].exists() else ""
    want = {"GUARDED": 0, "BREACH": 76}.get(text.partition("\n")[0])
    if world.struck == reports[0]:
        want = 76
    phase = (quiet.read_json(quiet.RECORDS / window / "record.json") or {}).get(
        "phase", "released")
    stops = [*quiet.ROOT.rglob("runtime-held.json"), *(quiet.ROOT / "stops").glob("*.json")]
    # A signal this process was refused leaves the stop to a reader that can
    # send it, and the sweep below is one.
    over = phase == "released" and (world.struck == "signal" or not (stops or world.stopped))
    answered = first is not None and first[0] == want and (
        want != 0 or ("pane exempt sample" in text and over))
    run("finish", window, "0", "--report", str(reports[1]))
    run("status")
    texts = [report.read_text() if report.exists() else "" for report in reports]
    left = [*quiet.ROOT.rglob("runtime-held.json"), *(quiet.ROOT / "stops").glob("*.json")]
    return (steps, answered, any(text.startswith("GUARDED") for text in texts),
            any("pane runtime-gone" in text for text in texts),
            bool(left) or (world.stopped and not world.dead))


FAULTS = (("refused", OSError(errno.EIO, "Input/output error")), ("ended", Ended()))
unanswered, guarded, unnamed, unsettled = [], [], [], []
for loss in ("alive", "recorded", "written"):
    steps, *clean = finish_sequence(0, None, loss)
    print(loss, "without a fault in the finish", clean, "steps",
          "enough" if steps >= 10 else "too few", steps)
    for kind, fault in FAULTS:
        for step in range(1, steps + 1):
            _, answered, was_guarded, was_named, was_left = finish_sequence(step, fault, loss)
            at = [f"{loss}:{kind}@{step}"]
            unanswered += at if kind == "refused" and not answered else []
            guarded += at if loss != "alive" and was_guarded else []
            unnamed += at if loss != "alive" and not was_named else []
            unsettled += at if was_left else []
print("finish that did not exit by its report:", " ".join(unanswered) or "none")
print("read GUARDED over a lost runtime:", " ".join(guarded) or "none")
print("loss never named:", " ".join(unnamed) or "none")
print("left recorded after the finish run again:", " ".join(unsettled) or "none")

moved, stranded = [], []
for reader in ("capable", "refused-signals", "lease-dropped"):
    steps, *clean = sequence(0, None, reader)
    print(reader, "without a fault", clean, "steps", "enough" if steps >= 10 else "too few", steps)
    for kind, fault in FAULTS:
        for step in range(1, steps + 1):
            _, was_moved, was_stranded, _ = sequence(step, fault, reader)
            moved += [f"{reader}:{kind}@{step}"] if was_moved else []
            stranded += [f"{reader}:{kind}@{step}"] if was_stranded else []

# A cleanup cut short after its continue: the record stands and the runtime runs.
sequence(0, None, "capable")
_, first = run("record-create", "--pid", suite_pid, *WINDOW)
quiet.enter_hold(first, [])
real["rmtree"](quiet.RECORDS / first)
world.stopped = False
_, second = run("record-create", "--pid", suite_pid, *WINDOW)
print("stopped again", quiet.enter_hold(second, []) and world.stopped)
print("steps taken:", " ".join(sorted(kinds)))
print("continued inside a hold:", " ".join(moved) or "none")
print("left stopped:", " ".join(stranded) or "none")
PY
}

case_holder_killed() {
    open_case holder-killed
    request_hold
    call_returns
    # A parker that outlives its launcher continues the runtime itself; with
    # both gone, only the sweep of the dead lease is left to do it.
    kill -KILL "$(session_parker)"
    kill -KILL "$HOLDER_PID"
    wait "$HOLDER_PID" 2>/dev/null
    runtime_stopped && echo yes > "$CASE/stopped-before-sweep"
    ir-acquire --quiet-status >/dev/null
    [[ -d "$IR_LOCK_ROOT/quiet/leases/pane" ]] || echo yes > "$CASE/lease-swept"
    wait_until 60 test -f "$CASE/turn-done" && echo yes > "$CASE/turn-after-sweep"
    close_case
}

case_tag_reused() {
    open_case tag-reused
    request_hold
    call_returns
    ir-acquire --quiet-lease pane create "$HOLDER_PID"
    wait_until 60 test -f "$CASE/turn-done" && echo yes > "$CASE/turn-after-reuse"
    close_case
}

# The lease is dropped between the record of its stop and the signal.
case_drop_during_stop() {
    open_case drop-during-stop
    python3 - "$REPO_ROOT/engine/tools/lib/quiet_window.py" "$$" >"$CASE/driver.out" 2>&1 <<'PY'
import contextlib
import importlib.util
import io
import subprocess
import sys
import time

helper, owner_pid = sys.argv[1:]
spec = importlib.util.spec_from_file_location("quiet_window", helper)
quiet = importlib.util.module_from_spec(spec)
spec.loader.exec_module(quiet)

create = ["record-create", "--pid", owner_pid, "--linger", "0", "--maximum", "120", "--drain", "45",
          "--settle-cpu", ".03", "--settle-sample", "1", "--settle-quiet", "4"]
printed = io.StringIO()
with contextlib.redirect_stdout(printed):
    sys.argv = [helper, *create]
    quiet.main()
write = quiet.replace_json
drops = []


def write_then_drop(path, value):
    write(path, value)
    if path.name == "runtime-held.json":
        drops.append(subprocess.Popen([sys.executable, helper, "lease-drop", "pane"]))
        time.sleep(2)


quiet.replace_json = write_then_drop
sys.argv = [helper, "barrier", printed.getvalue().strip()]
print("barrier", quiet.main())
print("drops", [drop.wait() for drop in drops])
PY
    touch "$CASE/call-returned"
    wait_until 30 test -f "$CASE/turn-done" && echo yes > "$CASE/turn-after-drop"
    end_case
}

# What one sample charges for a call that exits under a stopped runtime.
case_unreaped_call() {
    CASE="$TMP_ROOT/unreaped-call"
    mkdir -p "$CASE"
    IR_LOCK_ROOT="$CASE" python3 - "$REPO_ROOT/engine/tools/lib/quiet_window.py" \
        >"$CASE/charged" 2>&1 <<'PY'
import importlib.util
import os
import signal
import subprocess
import sys
import time
import types

spec = importlib.util.spec_from_file_location("quiet_window", sys.argv[1])
quiet = importlib.util.module_from_spec(spec)
spec.loader.exec_module(quiet)

BURN = """
import subprocess, sys, time
def burn(seconds):
    end = time.process_time() + seconds
    while time.process_time() < end: pass
"""
# Each stand-in burns, reports ready, waits for its start line, then goes on.
CALL = BURN + "burn(1); print('ready', flush=True); sys.stdin.readline(); burn(1)"
CHILD = BURN + "burn(1); print('ready', flush=True); sys.stdin.readline()"
PARENT = "import subprocess, sys; subprocess.run([sys.executable, '-c', sys.argv[1]])"
RUNTIME = """
import subprocess, sys, time
call = subprocess.Popen([sys.executable, '-c', *sys.argv[1:]])
print(call.pid, flush=True)
time.sleep(600)
"""


def charged(*call):
    runtime = subprocess.Popen([sys.executable, "-c", RUNTIME, *call], text=True,
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    lines = [runtime.stdout.readline().strip() for _ in range(2)]
    call_pid = next(line for line in lines if line != "ready")

    def exit_inside_sample(_):
        runtime.stdin.write("go\n")
        runtime.stdin.flush()
        deadline = time.time() + 60
        while time.time() < deadline:
            if quiet.process_state(int(call_pid))[1] == "Z":
                return
            time.sleep(0.1)
        raise SystemExit("the call did not exit unreaped")

    os.kill(runtime.pid, signal.SIGSTOP)
    quiet.time = types.SimpleNamespace(time=time.time, sleep=exit_inside_sample)
    try:
        cores, started, finished = quiet.sample_cores(runtime.pid, set(), 1)
        return cores * (finished - started)
    finally:
        runtime.kill()
        runtime.wait()


work = charged(CALL)
print(f"work {'charged' if work > 0.8 else 'missed'} {work:.2f}")
idle = charged(PARENT, CHILD)
print(f"earlier work {'charged' if idle > 0.5 else 'left out'} {idle:.2f}")
PY
}

# Two CPU slots let a second benchmark reach the barrier inside the first's hold.
case_two_windows() {
    export IR_CPU_BUDGET=2
    open_case two-windows
    request_hold
    runtime_stopped && echo yes > "$CASE/stopped-inside"
    # The timeout ends one that is let past the barrier and queues on the gpu lock.
    IR_QUIET_DRAIN=0 ir-acquire --timeout 10 --quiet-guard benchmark -- touch "$CASE/refused-ran" \
        >"$CASE/refused.out" 2>&1
    echo "$?" > "$CASE/refused-rc"
    runtime_stopped && echo yes > "$CASE/stopped-after-refusal"
    ir-acquire --quiet-guard benchmark -- \
        sh "$TMP_ROOT/hold_until.sh" "$CASE/second-held" "$CASE/second-release" \
        >"$CASE/second.out" 2>&1 &
    local second_pid=$!
    sleep 4
    [[ -f "$CASE/second-held" ]] && echo yes > "$CASE/second-overlapped"
    [[ "$(grep -l '"phase": "held"' "$IR_LOCK_ROOT"/quiet/records/*/record.json | wc -l | tr -d ' ')" == 1 ]] \
        && echo yes > "$CASE/one-held"
    touch "$CASE/release"
    wait "$BENCH_PID"
    echo "$?" > "$CASE/rc"
    wait_until 60 test -f "$CASE/second-held"
    runtime_stopped && echo yes > "$CASE/stopped-in-second"
    touch "$CASE/call-returned" "$CASE/second-release"
    wait "$second_pid"
    echo "$?" > "$CASE/second-rc"
    wait_until 60 test -f "$CASE/turn-done" && echo yes > "$CASE/turn-after"
    end_case
}

# A benchmark whose command leaves the directory of leases unlistable.
case_leases_unlisted() {
    CASE="$TMP_ROOT/leases-unlisted"
    mkdir -p "$CASE"
    local leases="$CASE/locks/quiet/leases"
    IR_LOCK_ROOT="$CASE/locks" ir-acquire --quiet-guard --quiet-report "$CASE/finish.report" \
        benchmark -- chmod 000 "$leases" >"$CASE/finish.out" 2>&1
    echo "$?" > "$CASE/finish-rc"
    chmod 755 "$leases"
}

case_lock() {
    export IR_QUEUE_TIMEOUT=12
    open_case "$1"
    wait_until 20 test -f "$CASE/locked"
    start_hold
    sleep 8
    runtime_stopped && touch "$CASE/frozen"
    touch "$CASE/unlock"
    wait_until 30 test -f "$CASE/held"
    touch "$CASE/light" "$CASE/call-returned"
    close_case
}

case_child() {
    export IR_QUIET_MAX=20
    open_case "child-$1"
    wait_until 15 test -f "$CASE/ready"
    request_hold
    sleep 6
    [[ -e "$CASE/worked" ]] && touch "$CASE/inside"
    if [[ "$1" == cap ]]; then
        wait_until 30 test -f "$CASE/expired" && kill -0 "$BENCH_PID" && touch "$CASE/recovered"
    elif [[ "$1" == death ]]; then
        kill -KILL "$BENCH_PID"
    fi
    touch "$CASE/release"
    wait "$BENCH_PID" 2>/dev/null
    echo "$?" > "$CASE/rc"
    wait_until 15 test -f "$CASE/worked" && touch "$CASE/completed"
    touch "$CASE/call-returned" "$CASE/light"
    end_case
}

# Loaded by the benchmark's own Python: a release that waits after each process it
# continues, so what that process does next comes before the next stop is read.
mkdir "$TMP_ROOT/slow-release"
cat > "$TMP_ROOT/slow-release/sitecustomize.py" <<'PY'
import os
import signal
import time

send = os.kill


def send_and_wait(pid, number):
    send(pid, number)
    if number == getattr(signal, "SIGCONT", None):
        time.sleep(1)


os.kill = send_and_wait
PY

# case_ends <command|deeper> — the session, or a command of it, ends the command
# below it as soon as the release continues it.
case_ends() {
    open_case "ends-$1"
    wait_until 30 test -f "$CASE/ready"
    export PYTHONPATH="$TMP_ROOT/slow-release"
    request_hold
    touch "$CASE/release"
    wait "$BENCH_PID"
    echo "$?" > "$CASE/rc"
    wait_until 30 test -f "$CASE/ended"
    kill -0 "$RUNTIME_PID" && ! runtime_stopped && touch "$CASE/runs-on"
    touch "$CASE/light" "$CASE/call-returned"
    end_case
}

CASE_PIDS=()
for spec in "lock gpu" "lock perf" "child wake" "child cap" "child death" \
        "ends command" "ends deeper" \
        "turn held" "turn switched-off off" "turn unregistered on unregistered" \
        stale_row requester owner_killed orphaned_stop orphan_readers undelivered every_step lease_dropped \
        switch_flip \
        runtime_lost live_past_cap lost_past_cap lost_by_another \
        holder_killed tag_reused drop_during_stop unreaped_call two_windows leases_unlisted; do
    # shellcheck disable=SC2086
    case_$spec &
    CASE_PIDS+=("$!")
done
wait "${CASE_PIDS[@]}"

read_case() { cat "$TMP_ROOT/$1" 2>/dev/null; }

for resource in gpu perf; do
    assert_eq "$(test -f "$TMP_ROOT/$resource/locked" && echo yes)" yes "$resource: nested command owned lock"
    assert_eq "$(test -f "$TMP_ROOT/$resource/frozen" && echo yes)" "" "$resource: owner can release"
    assert_eq "$(read_case "$resource/rc")" 0 "$resource: benchmark ran after release"
    assert_eq "$(read_case "$resource/report")" GUARDED "$resource: guarded after release"
done
for child in wake cap death; do
    assert_eq "$(test -f "$TMP_ROOT/child-$child/held" && echo yes)" yes "$child: benchmark started"
    assert_eq "$(test -f "$TMP_ROOT/child-$child/inside" && echo yes)" "" "$child: nested command stayed idle"
    assert_eq "$(test -f "$TMP_ROOT/child-$child/completed" && echo yes)" yes "$child: nested command resumed"
done
assert_eq "$(read_case child-wake/rc)" 0 "nested sleeper: one successful launch"
assert_eq "$(read_case child-wake/report)" GUARDED "nested sleeper: guarded"
assert_eq "$(read_case child-cap/rc)" 76 "child deadline: capped launch fails"
assert_contains "$(read_case child-cap/report)" "- cap" "child deadline: cap is named"
assert_eq "$(test -f "$TMP_ROOT/child-cap/recovered" && echo yes)" yes "deadline expired before benchmark release"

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

echo "The host's switch turned off and on again inside a hold"
assert_eq "$(read_case switch-flip/stopped-inside)" "yes" "the runtime is stopped when the hold begins"
assert_eq "$(read_case switch-flip/turn-inside)" "yes" "a status call under the switch lets it take its turn"
assert_eq "$(read_case switch-flip/stop-cleared)" "yes" "its stop is cleared"
assert_eq "$(read_case switch-flip/enable-rc)" "0" "the switch goes back on"
assert_absent "$(read_case switch-flip/state-after)" "disabled" "the host reads enabled before the finish"
assert_eq "$(read_case switch-flip/rc)" "76" "the hold exits 76"
assert_contains "$(read_case switch-flip/report)" "BREACH" "the hold reads BREACH"
assert_contains "$(read_case switch-flip/report)" "- disabled" "the switch is named"
assert_absent "$(read_case switch-flip/report)" "pane busy" "the turn is not what breached it"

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

echo "A window whose owner is killed when the lease has no session parker"
assert_eq "$(read_case orphaned-stop/stopped-inside)" "yes" "the runtime was stopped inside the hold"
assert_eq "$(read_case orphaned-stop/continued-inside)" "" \
    "it stays stopped while the window holds, under the park's reads"
assert_eq "$(read_case orphaned-stop/turn-after-kill)" "yes" "a read of the records continues it"
assert_eq "$(read_case orphaned-stop/lease-kept)" "yes" "no lease was dropped for that"
assert_eq "$(read_case orphaned-stop/stop-cleared)" "yes" "the recorded stop is cleared"
assert_eq "$(read_case orphaned-stop/park-rc)" "0" "the call's park ends with the window"

echo "The same stop, with each reader alone to undo it"
for reader in barrier status-switched-off other-session; do
    assert_contains "$(read_case "orphan-readers/$reader.out")" "held True" "$reader: the hold begins"
    assert_contains "$(read_case "orphan-readers/$reader.out")" "stopped True" \
        "$reader: the runtime is stopped when the owner is killed"
    assert_contains "$(read_case "orphan-readers/$reader.out")" "continued True" \
        "$reader: it continues the runtime"
    assert_contains "$(read_case "orphan-readers/$reader.out")" "stop-record False" \
        "$reader: the recorded stop is cleared"
done
assert_contains "$(read_case orphan-readers/barrier.out)" "barrier 75" \
    "barrier: the benchmark that read is itself refused, the session being uncovered"

echo "A continue the first reader cannot deliver"
for moment in sweep unreadable expiry own-finish lease-dropped lease-dropped-unstatable \
        next-barrier next-unwritable \
        next-refused next-lost next-replaced next-dropped own-lease own-dropped own-reused \
        own-above own-gap own-unlisted own-unstatable; do
    out="$(read_case "undelivered/$moment.out")"
    assert_contains "$out" "held True" "$moment: the hold begins"
    assert_contains "$out" "stopped True" "$moment: the runtime is stopped"
    assert_contains "$out" "refused still-stopped True" "$moment: the reader that cannot reach it leaves it stopped"
    assert_contains "$out" "refused stop-kept True" "$moment: the stop is kept for another reader"
    assert_contains "$out" "refused named-gone False" "$moment: a runtime that still runs is not named gone"
    [[ "$moment" == next-lost ]] \
        || assert_contains "$out" "continued True" "$moment: a reader that can reach it continues it"
    assert_contains "$out" "stop-left False" "$moment: the stop is then cleared"
done
for moment in lease-dropped lease-dropped-unstatable; do
    assert_contains "$(read_case "undelivered/$moment.out")" "lease-gone True" \
        "$moment: the lease is disposed of all the same"
    assert_contains "$(read_case "undelivered/$moment.out")" "stopped-through-hold True" \
        "$moment: a capable reader leaves its runtime stopped until the window releases"
    assert_contains "$(read_case "undelivered/$moment.report")" "pane lease-dropped" \
        "$moment: the report names the dropped lease"
done
for moment in refuse-unread refuse-reread refuse-unsettled; do
    out="$(read_case "undelivered/$moment.out")"
    assert_contains "$out" "stopped True" "$moment: the runtime is stopped"
    assert_contains "$out" "refuse 0" "$moment: the refusal returns"
    assert_contains "$out" "still-held True" "$moment: and leaves a record it could not settle"
    assert_contains "$out" "stopped-after True" "$moment: it continues nothing"
    assert_contains "$out" "stop-after True" "$moment: and the stop stays recorded"
    assert_contains "$out" "second unreached False" "$moment: no second window is admitted beside it"
    assert_contains "$out" "continued True" \
        "$moment: the sweep after the owner's end continues the runtime"
    assert_contains "$out" "stop-left False" "$moment: and clears the stop"
done
assert_contains "$(read_case undelivered/own-finish.out)" "finish 0" \
    "own-finish: the hold itself stayed quiet"
assert_contains "$(read_case undelivered/own-finish.report)" "GUARDED" "own-finish: and reads GUARDED"
assert_contains "$(read_case undelivered/expiry.out)" "finish 76" "expiry: the hold exits 76"
assert_contains "$(read_case undelivered/expiry.report)" "- cap" "expiry: for its cap"
assert_absent "$(read_case undelivered/expiry.report)" "runtime-gone" \
    "expiry: and not for a runtime that came back"
for moment in next-barrier next-unwritable next-dropped own-reused; do
    out="$(read_case "undelivered/$moment.out")"
    assert_contains "$out" "second held True" "$moment: a second window reaches its hold"
    assert_contains "$out" "stopped-through-second True" \
        "$moment: a reader that could continue the runtime leaves it stopped while the second holds"
    assert_contains "$out" "second finish 0" "$moment: the second hold stayed quiet"
    assert_contains "$(read_case "undelivered/$moment.report")" "GUARDED" "$moment: and reads GUARDED"
done
for moment in next-barrier next-unwritable next-refused next-lost; do
    assert_contains "$(read_case "undelivered/$moment.out")" "stop-stands True" \
        "$moment: the stop still names the runtime inside the second hold"
done
assert_contains "$(read_case undelivered/next-dropped.out)" "lease-gone True" \
    "next-dropped: the lease is gone before the second window"
out="$(read_case undelivered/next-refused.out)"
assert_contains "$out" "second finish 0" \
    "next-refused: a second finish that cannot continue it either stays quiet, the stop kept"
assert_contains "$(read_case undelivered/next-refused.report)" "GUARDED" "next-refused: and reads GUARDED"
out="$(read_case undelivered/next-lost.out)"
assert_contains "$out" "second finish 76" \
    "next-lost: a runtime that dies stopped inside the second hold ends it 76"
assert_contains "$(read_case undelivered/next-lost.report)" "pane runtime-gone" \
    "next-lost: and the second window's report names it"
out="$(read_case undelivered/next-replaced.out)"
assert_contains "$out" "newer stopped True" \
    "next-replaced: the runtime the lease registered since is stopped for the second window"
assert_contains "$out" "newer recorded True" "next-replaced: and the lease's stop names it"
assert_contains "$out" "earlier kept True" \
    "next-replaced: the earlier process's stop is kept where every sweep reads it"
assert_contains "$out" "both stopped-through True" \
    "next-replaced: a reader that could continue them leaves both stopped while the second holds"
assert_contains "$out" "second finish 0" "next-replaced: the second hold stayed quiet"
assert_contains "$out" "both continued True" "next-replaced: and its finish continues both"
# own-unstatable: the entry of the stop in the requester's lease cannot be read.
for moment in own-lease own-unstatable; do
    out="$(read_case "undelivered/$moment.out")"
    assert_contains "$out" "second unreached False" \
        "$moment: a window its own lease asked for does not begin while that runtime cannot be continued"
    assert_contains "$out" "barrier 75" "$moment: the barrier is refused at its deadline"
    assert_contains "$out" "QUIET-REFUSED pane runtime still stopped by an earlier window" \
        "$moment: and the refusal names the stopped runtime"
    assert_contains "$out" "second held True" "$moment: a reader that can continue it is admitted"
    assert_contains "$out" "running-at-hold True" "$moment: with the requester's runtime running"
    assert_contains "$out" "stop-at-hold False" "$moment: and its stop cleared before the hold"
    assert_contains "$out" "second finish 0" "$moment: the hold stayed quiet"
    assert_contains "$(read_case "undelivered/$moment.report")" "GUARDED" "$moment: and reads GUARDED"
done
# own-gap: a later lease has the tag, and the table of parents lacks a link
# between the requester and the stopped runtime. own-unlisted: the kept stops
# cannot be listed.
for moment in own-dropped own-above own-gap own-unlisted; do
    out="$(read_case "undelivered/$moment.out")"
    assert_contains "$out" "lease-gone True" "$moment: the requester's lease is gone"
    assert_contains "$out" "stop-moved True" "$moment: and its runtime's stop is kept outside it"
    assert_contains "$out" "second unreached False" \
        "$moment: its window does not begin while that runtime cannot be continued"
    assert_contains "$out" "barrier 75" "$moment: the barrier is refused at its deadline"
    refusal="runtime still stopped by an earlier window"
    [[ "$moment" == own-unlisted ]] && refusal="stops kept outside the leases could not be listed"
    assert_contains "$out" "QUIET-REFUSED pane $refusal" \
        "$moment: and the refusal names the stopped runtime"
    assert_contains "$out" "second held True" "$moment: a reader that can continue it is admitted"
    assert_contains "$out" "running-at-hold True" "$moment: with the requester's runtime running"
    assert_contains "$out" "stop-at-hold False" "$moment: and its stop cleared before the hold"
    assert_contains "$out" "second finish 0" "$moment: the hold stayed quiet"
    assert_contains "$(read_case "undelivered/$moment.report")" "GUARDED" "$moment: and reads GUARDED"
done
out="$(read_case undelivered/own-reused.out)"
assert_contains "$out" "lease-gone True" "own-reused: the earlier lease is gone"
assert_contains "$out" "stop-moved True" "own-reused: and its runtime's stop is kept outside it"
assert_contains "$out" "second held True" \
    "own-reused: a kept stop that names no process above the requester does not hold back the tag's later lease"
for moment in late-finish late-refuse; do
    out="$(read_case "undelivered/$moment.out")"
    assert_contains "$out" "held True" "$moment: the hold begins"
    assert_contains "$out" "stopped True" "$moment: the runtime is stopped"
    assert_contains "$out" "second held True" \
        "$moment: the owner ends before the release and another window begins its hold"
    assert_contains "$out" "first-swept True" "$moment: the first window's record is swept"
    assert_contains "$out" "stopped-after True" \
        "$moment: the first window's command leaves the second window's runtime stopped"
    assert_contains "$out" "stop-after True" "$moment: and its stop recorded"
    assert_contains "$out" "second finish 0" "$moment: the second hold stayed quiet"
    assert_contains "$(read_case "undelivered/$moment.report.second")" "GUARDED" \
        "$moment: and reads GUARDED"
    assert_contains "$out" "continued True" "$moment: its finish continues the runtime"
    assert_contains "$out" "stop-left False" "$moment: and clears the stop"
done
assert_contains "$(read_case undelivered/late-finish.out)" "ended 76" \
    "late-finish: a finish whose record was swept exits 76"
assert_contains "$(read_case undelivered/late-finish.report)" "- owner-gone" \
    "late-finish: and its report names the cause"
assert_contains "$(read_case undelivered/late-refuse.out)" "ended 0" \
    "late-refuse: a refusal whose record was swept still ends"
out="$(read_case undelivered/late-unswept.out)"
assert_contains "$out" "stopped True" "late-unswept: the runtime is stopped"
assert_contains "$out" "second held False" \
    "late-unswept: no window begins its hold while an ended owner's record could not be removed"
assert_contains "$out" "continued-inside False" \
    "late-unswept: so the first window's late finish continues no runtime inside another hold"
assert_contains "$out" "ended 0" "late-unswept: that finish releases its own stop and stays quiet"
assert_contains "$(read_case undelivered/late-unswept.report)" "GUARDED" \
    "late-unswept: and reads GUARDED"
assert_contains "$out" "second held-after True" \
    "late-unswept: the second window is admitted once the record is gone"
assert_contains "$out" "stopped-again True" "late-unswept: and stops the runtime for its own hold"
assert_contains "$out" "second finish 0" "late-unswept: the second hold stayed quiet"
assert_contains "$(read_case undelivered/late-unswept.report.second)" "GUARDED" \
    "late-unswept: and reads GUARDED too"
assert_contains "$out" "continued True" "late-unswept: its finish continues the runtime"
assert_contains "$out" "stop-left False" "late-unswept: and clears the stop"
out="$(read_case undelivered/unread.out)"
assert_contains "$out" "stopped True" "unread: the runtime is stopped"
assert_contains "$out" "stopped-through-unread True" \
    "unread: a sweep that cannot read the holding window's record continues nothing"
assert_contains "$out" "stop-through-unread True" "unread: and leaves the stop recorded"
assert_contains "$out" "second unreached False" \
    "unread: a second window does not begin its hold beside a record it cannot read"
assert_contains "$out" "barrier 75" "unread: its barrier is refused at its deadline"
assert_contains "$out" "QUIET-REFUSED window record" "unread: and the refusal names the record"
assert_contains "$out" "could not be read" "unread: and says it could not be read"
assert_contains "$out" "finish 0" "unread: the hold stayed quiet"
assert_contains "$(read_case undelivered/unread.report)" "GUARDED" "unread: and reads GUARDED"
assert_contains "$out" "continued True" "unread: its finish continues the runtime"
assert_contains "$out" "stop-left False" "unread: and clears the stop"
for moment in finish-unread finish-retried finish-reread finish-reread-lost finish-unlisted \
        finish-unlisted-lost; do
    cause="- record-unread"
    what="its record"
    [[ "$moment" == finish-unlisted* ]] && cause="- leases-unread" what="the leases"
    out="$(read_case "undelivered/$moment.out")"
    assert_contains "$out" "stopped True" "$moment: the runtime is stopped"
    assert_contains "$out" "finish 76" \
        "$moment: a finish that cannot read $what exits 76 after a command that passed"
    assert_contains "$(read_case "undelivered/$moment.report")" "BREACH" \
        "$moment: and its report reads BREACH"
    assert_contains "$(read_case "undelivered/$moment.report")" "$cause" \
        "$moment: and names the cause"
    assert_contains "$out" "stop-after True" "$moment: the stop stays recorded"
    assert_contains "$out" "still-held True" "$moment: under a record that still reads held"
    assert_contains "$out" "stop-left False" "$moment: the stop is then cleared"
    [[ "$moment" == *-lost ]] && continue
    assert_contains "$out" "stopped-after True" "$moment: the finish releases nothing"
    assert_contains "$out" "continued True" "$moment: the runtime is then continued"
done
for moment in finish-retried finish-reread finish-unlisted; do
    assert_contains "$(read_case "undelivered/$moment.out")" "retry 0" \
        "$moment: by the finish run again, which stays quiet"
    assert_contains "$(read_case "undelivered/$moment.report.retry")" "GUARDED" \
        "$moment: and reads GUARDED"
done
for moment in finish-reread-lost finish-unlisted-lost; do
    assert_contains "$(read_case "undelivered/$moment.out")" "retry 76" \
        "$moment: the finish run again exits 76 for a runtime that died stopped"
    assert_contains "$(read_case "undelivered/$moment.report.retry")" "pane runtime-gone" \
        "$moment: and its report names the lost runtime"
done
out="$(read_case undelivered/finish-unmarked.out)"
assert_contains "$out" "stopped True" "finish-unmarked: the runtime is stopped"
assert_contains "$out" "finish 76" \
    "finish-unmarked: a finish that cannot read its record again at the release exits 76"
assert_contains "$(read_case undelivered/finish-unmarked.report)" "BREACH" \
    "finish-unmarked: and its report reads BREACH, not GUARDED over a record left held"
assert_contains "$(read_case undelivered/finish-unmarked.report)" "- release-unwritten" \
    "finish-unmarked: and names the cause"
assert_contains "$out" "stopped-after False" "finish-unmarked: the hold was closed, so the runtime runs"
assert_contains "$out" "stop-after False" "finish-unmarked: and its stop is gone"
assert_contains "$out" "still-held True" "finish-unmarked: the record still reads held"
assert_contains "$out" "retry 0" "finish-unmarked: the finish run again stays quiet"
assert_contains "$(read_case undelivered/finish-unmarked.report.retry)" "GUARDED" \
    "finish-unmarked: and reads GUARDED"
assert_contains "$out" "released True" "finish-unmarked: over a record it has released"
out="$(read_case undelivered/stop-refused.out)"
assert_contains "$out" "refused runtime protection failed" "stop-refused: no benchmark admitted"
assert_contains "$out" "partial False" "stop-refused: child record cleared"
assert_contains "$out" "stopped False" "stop-refused: the runtime was continued"
assert_contains "$out" "stop-record False" "stop-refused: so no stop is recorded"

echo "Two windows in a row, with each disk step and signal refused or fatal in turn"
out="$(read_case every-step/out)"
assert_contains "$out" "steps taken: iterdir kill mkstemp open replace tree-unlink unlink" \
    "the steps are the signals, the reads, the listings, the renames and the unlinks"
for reader in capable refused-signals lease-dropped; do
    assert_contains "$out" "$reader without a fault [False, False, True] steps enough" \
        "$reader: with no fault the second hold is quiet and nothing is left stopped"
done
assert_contains "$out" "stopped again True" \
    "a runtime that runs under a recorded stop is stopped for the next hold"
assert_contains "$out" "continued inside a hold: none" \
    "no fault lets a sweep continue the runtime inside a hold"
assert_contains "$out" "alive without a fault in the finish [True, True, False, False] steps enough" \
    "alive: with no fault the finish reads GUARDED and leaves no stop"
for loss in recorded written; do
    assert_contains "$out" "$loss without a fault in the finish [True, False, True, False] steps enough" \
        "$loss: with no fault the finish names the runtime that died stopped and leaves no stop"
done
assert_contains "$out" "finish that did not exit by its report: none" \
    "a finish refused any one step still writes its report and exits by it, and reads GUARDED only over a hold it closed"
assert_contains "$out" "read GUARDED over a lost runtime: none" \
    "no fault in a finish lets it, or the finish run again, read GUARDED over a runtime that died stopped"
assert_contains "$out" "loss never named: none" \
    "no fault in a finish keeps the lost runtime out of both reports"
assert_contains "$out" "left recorded after the finish run again: none" \
    "no fault in a finish leaves a stop recorded after the finish run again"
assert_contains "$out" "left stopped: none" \
    "no fault leaves the runtime stopped after the next sweep"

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

echo "A session that ends its own command once the release continues it"
for depth in command deeper; do
    assert_eq "$(test -f "$TMP_ROOT/ends-$depth/ended" && echo yes)" yes "$depth: the command was ended"
    assert_eq "$(test -f "$TMP_ROOT/ends-$depth/runs-on" && echo yes)" yes "$depth: the session runs on"
    assert_eq "$(read_case "ends-$depth/rc")" 0 "$depth: the hold exits 0"
    assert_eq "$(read_case "ends-$depth/report")" GUARDED "$depth: the hold reads GUARDED with no cause line"
done

echo "A live runtime under a window that passes its cap"
assert_eq "$(read_case live-past-cap/stopped-inside)" "yes" "the live runtime was stopped"
assert_eq "$(read_case live-past-cap/turn-inside)" "" "it took no turn during the hold"
assert_eq "$(read_case live-past-cap/turn-before-release)" "yes" "it finished its turn before benchmark release"
assert_eq "$(read_case live-past-cap/rc)" "76" "the capped benchmark exits 76"
assert_contains "$(read_case live-past-cap/report)" "- cap" "the live runtime's report names the cap"

echo "A runtime that dies stopped under a window that then passes its cap"
assert_eq "$(read_case lost-past-cap/stopped-inside)" "yes" "the runtime was stopped inside the hold"
assert_eq "$(read_case lost-past-cap/parker-let-go)" "yes" "the session parker lets the stop go at the cap"
assert_eq "$(read_case lost-past-cap/rc)" "76" "the hold exits 76"
assert_contains "$(read_case lost-past-cap/report)" "- cap" "the cap is named"
assert_contains "$(read_case lost-past-cap/report)" "pane runtime-gone" \
    "the lost runtime is still named by tag"

echo "A runtime that dies stopped and is let go by another process around the finish"
for moment in during-release cut-before-event cut-after-event cut-then-read unreaped; do
    assert_contains "$(read_case "lost-by-another/$moment.out")" "held True" "$moment: the hold begins"
    assert_contains "$(read_case "lost-by-another/$moment.out")" "finish 76" "$moment: the hold exits 76"
    assert_eq "$(read_case "lost-by-another/$moment.report")" $'BREACH\npane runtime-gone' \
        "$moment: the lost runtime is named by tag, once"
done
assert_contains "$(read_case lost-by-another/cut-before-event.out)" "cut short" \
    "cut-before-event: the cleanup was cut short"
assert_contains "$(read_case lost-by-another/cut-after-event.out)" "cut short" \
    "cut-after-event: the cleanup was cut short"
assert_contains "$(read_case lost-by-another/cut-then-read.out)" "cut short" \
    "cut-then-read: the cleanup was cut short"
assert_contains "$(read_case lost-by-another/unreaped.out)" "unreaped True" \
    "unreaped: the finish read a runtime its parent had not collected"

echo "A session whose holder and parker are killed while its runtime is stopped"
assert_eq "$(read_case holder-killed/stopped-before-sweep)" "yes" "the runtime outlives them, stopped"
assert_eq "$(read_case holder-killed/lease-swept)" "yes" "the next lease read sweeps the lease"
assert_eq "$(read_case holder-killed/turn-after-sweep)" "yes" "the sweep continues the runtime"
assert_eq "$(read_case holder-killed/rc)" "76" "the hold exits 76"
assert_contains "$(read_case holder-killed/report)" "pane uncovered" "the lost session is named"

echo "A lease tag taken again while the earlier lease's runtime is stopped"
assert_eq "$(read_case tag-reused/stopped-inside)" "yes" "the runtime was stopped inside the hold"
assert_eq "$(read_case tag-reused/turn-after-reuse)" "yes" "the new lease continues it"
assert_eq "$(read_case tag-reused/rc)" "76" "the hold exits 76"

echo "A lease dropped between the record of its stop and the signal"
assert_contains "$(read_case drop-during-stop/driver.out)" "barrier 0" "the hold begins"
assert_contains "$(read_case drop-during-stop/driver.out)" "drops [0]" "the drop ran inside the stop"
assert_eq "$(read_case drop-during-stop/turn-after-drop)" "yes" "the runtime is not left stopped"

echo "A call that exits under a stopped runtime, which cannot reap it"
assert_contains "$(read_case unreaped-call/charged)" "work charged" \
    "its work inside the sample is charged"
assert_contains "$(read_case unreaped-call/charged)" "earlier work left out" \
    "its child's work before the sample is not"

echo "A second window that reaches its barrier inside the first's hold"
assert_eq "$(read_case two-windows/stopped-inside)" "yes" "the first window stops the runtime"
assert_eq "$(read_case two-windows/refused-rc)" "75" "a second one is refused at its drain deadline"
assert_eq "$(read_case two-windows/refused-ran)" "" "its command does not run"
assert_contains "$(read_case two-windows/refused.out)" "QUIET-REFUSED window pid=" \
    "the refusal names the window that holds"
assert_eq "$(read_case two-windows/stopped-after-refusal)" "yes" "its refusal leaves the runtime stopped"
assert_eq "$(read_case two-windows/one-held)" "yes" "one that waits longer is not held meanwhile"
assert_eq "$(read_case two-windows/second-overlapped)" "" "its command waits for the first's release"
assert_eq "$(read_case two-windows/rc)" "0" "the first hold exits 0"
assert_eq "$(read_case two-windows/report)" "GUARDED" "the first hold reads GUARDED"
assert_eq "$(read_case two-windows/stopped-in-second)" "yes" "the second then stops the runtime"
assert_eq "$(read_case two-windows/second-rc)" "0" "the second hold exits 0"
assert_eq "$(read_case two-windows/turn-after)" "yes" "the runtime works after the second release"

echo "Leases that cannot be listed"
if [[ "$(id -u)" == 0 ]]; then
    echo "skip: no mode keeps root from listing a directory"
else
    assert_eq "$(read_case leases-unlisted/finish-rc)" "76" \
        "a finish that cannot list them exits 76 after a command that passed"
    assert_contains "$(read_case leases-unlisted/finish.report)" "BREACH" "its report reads BREACH"
    assert_contains "$(read_case leases-unlisted/finish.report)" "- leases-unread" \
        "and names the cause"
fi

if (( FAIL > 0 )); then
    for dir in "$TMP_ROOT"/*/; do
        [[ -f "$dir/rc" ]] || continue
        echo "--- $(basename "$dir"): rc=$(cat "$dir/rc")"
        cat "$dir/report" "$dir/bench.out" 2>/dev/null
    done
fi
summarize "quiet runtime hold tests"
