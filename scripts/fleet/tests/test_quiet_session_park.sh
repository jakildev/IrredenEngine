#!/usr/bin/env bash
# A dispatched session's quiet window evidence when its held calls come and go.
#
# Every case owns a lock root and runs beside the others. In a case with held
# calls the lease holder is a stand-in runtime that launches the real hook once
# per call, each in its own process group, and runs the call only when the hook
# does not refuse it.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
source "$SCRIPT_DIR/lib_assert.sh"

TMP_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/quiet-session-park.XXXXXX")
cleanup() {
    local pids
    pids=$(jobs -p)
    [[ -z "$pids" ]] || kill $pids 2>/dev/null
    wait 2>/dev/null
    rm -rf "$TMP_ROOT"
}
trap cleanup EXIT

unset IR_QUIET_OWNER IR_QUIET_REPORT_FILE IR_QUIET_NOW IR_QUIET_MEASURE_ROOT
unset IR_QUIET_SETTLE_QUIET
export IR_HOST_TOML="$TMP_ROOT/no-host.toml"
export IR_QUIET_LINGER=0 IR_QUIET_MAX=120 IR_QUIET_DRAIN=45
# A burst of work must read busy on a loaded host, and a hook start must not.
export IR_QUIET_SETTLE_CPU=.3 IR_QUIET_SETTLE_SAMPLE=1
export PATH="$REPO_ROOT/engine/tools/bin:$REPO_ROOT/scripts/fleet:$PATH"

# A parker that must carry CPU of its own burns it at interpreter start.
mkdir -p "$TMP_ROOT/heavy"
cat > "$TMP_ROOT/heavy/sitecustomize.py" <<'PY'
import os
import pathlib
import time

pathlib.Path(os.environ["HEAVY_PID"]).write_text(f"{os.getpid()}\n")
while time.process_time() < 1.5:
    pass
PY

# A session parker started with this directory on its path fails a read of its
# lease file, or a listing of the records, as often as <case>/fault-<name> says.
mkdir -p "$TMP_ROOT/faulty"
cat > "$TMP_ROOT/faulty/sitecustomize.py" <<'PY'
import errno
import os
import pathlib
import sys

if "--session" in sys.orig_argv:
    root = os.environ["FAULT_ROOT"]
    real_open, real_iterdir = pathlib.Path.open, pathlib.Path.iterdir

    def fault(name):
        left = os.path.join(root, f"fault-{name}")
        try:
            with open(left, encoding="utf-8") as handle:
                count = int(handle.read())
        except FileNotFoundError:
            return
        if count > 1:
            with open(left, "w", encoding="utf-8") as handle:
                handle.write(f"{count - 1}\n")
        else:
            os.unlink(left)
        with open(os.path.join(root, f"fired-{name}"), "a", encoding="utf-8") as handle:
            handle.write("fired\n")
        raise OSError(errno.EIO, "injected")

    def faulty_open(path, *args, **kwargs):
        if path.name == "lease.json":
            fault("lease")
        return real_open(path, *args, **kwargs)

    def faulty_iterdir(path):
        if path.name == "records":
            fault("records")
        return real_iterdir(path)

    pathlib.Path.open, pathlib.Path.iterdir = faulty_open, faulty_iterdir
PY

mkdir -p "$TMP_ROOT/work-sample"
cat > "$TMP_ROOT/work-sample/sitecustomize.py" <<'PY'
import os
import pathlib
import sys
import time

root = pathlib.Path(os.environ["FAULT_ROOT"])
armed = False
deadline = None


def coordinate_sample(frame, event, value):
    global armed, deadline
    if frame.f_code.co_name == "excluded_roots" and event == "call":
        armed = (root / "arm-sample").exists()
        stale_row = root / "stale-row.json"
        if armed and stale_row.exists():
            # A prior poll's cleanup must not remove this row before exclusion reads it.
            directory = frame.f_globals["parker_dir"](frame.f_locals["path"], frame.f_locals["meta"])
            pid = (root / "worker.pid").read_text().strip()
            stale_row.replace(directory / f"{pid}.json")
            (root / "stale-row-published").touch()
    if frame.f_code.co_name != "sample_cores":
        return
    if event == "c_call" and value is time.sleep and armed:
        deadline = time.monotonic() + 9
        (root / "sample-started").touch()
    elif event == "c_return" and value is time.sleep and deadline is not None:
        # Keep the ending snapshot after the work even when the fixture is
        # descheduled. The real sampler still divides by the full elapsed time.
        while time.monotonic() < deadline and not (root / "work-done").exists():
            time.sleep(.02)
    elif event == "return" and deadline is not None:
        sys.setprofile(None)
        if value is not None and (root / "work-done").exists() and time.monotonic() <= deadline:
            cores, started, finished = value
            (root / "work-sample").write_text(f"{cores:.3f} {started:.6f}-{finished:.6f}\n")
            (root / "sample-finished").write_text(f"{finished!r}\n")


if "--session" in sys.orig_argv:
    sys.setprofile(coordinate_sample)
PY

cat > "$TMP_ROOT/runtime.py" <<'PY'
"""The stand-in runtime: one command per stdin line, ends with its input."""
import os
import pathlib
import signal
import subprocess
import sys
import threading
import time

root = pathlib.Path(sys.argv[1])
heavy = sys.argv[2]
hooks = {}
worker = None


def burn(seconds):
    end = time.process_time() + seconds
    while time.process_time() < end:
        pass


def sample_work(kill=None):
    deadline = time.monotonic() + 30
    while not (root / "sample-started").exists():
        if time.monotonic() >= deadline:
            return
        time.sleep(.02)
    if kill is not None:
        stop_call(kill)
        (root / "park-ended").write_text(f"{time.time():.6f}\n")
    burn(1)
    (root / "work-done").touch()


def stop_call(name):
    hook, waiter = hooks[name]
    os.killpg(hook.pid, signal.SIGKILL)
    waiter.join()


def call(name, bound, weight="light"):
    """Hold one call in the hook; run it, by writing <name>.ran, unless refused."""
    env = dict(os.environ)
    if weight == "heavy":
        env["PYTHONPATH"] = heavy
        env["HEAVY_PID"] = str(root / "heavy.pid")
    hook = subprocess.Popen(
        ["fleet-quiet-wait", "--park-seconds", bound],
        env=env, start_new_session=True, stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
    )

    def finish():
        out = hook.communicate()[0]
        (root / f"{name}.out").write_text(out)
        if hook.returncode == 0 and '"deny"' not in out:
            (root / f"{name}.ran").write_text("ran\n")
        (root / f"{name}.done").write_text(f"{hook.returncode}\n")

    waiter = threading.Thread(target=finish, daemon=True)
    waiter.start()
    hooks[name] = (hook, waiter)


if len(sys.argv) > 3:
    while not (root / "arm-sample").exists():
        if (root / "release").exists():
            sys.exit(0)
        time.sleep(.02)
    sample_work()
    # Keep this PID in the holder's tree through the ending snapshot.
    sys.stdin.read()
    sys.exit(0)


for line in sys.stdin:
    verb, *args = line.split()
    if verb == "call":
        call(*args)
    elif verb == "kill":
        stop_call(args[0])
    elif verb == "join":
        hooks[args[0]][1].join()
    elif verb == "burn":
        burn(float(args[0]))
    elif verb == "sample-work":
        sample_work(*args)
    elif verb == "worker":
        worker = subprocess.Popen(
            [sys.executable, __file__, str(root), heavy, "worker"],
            stdin=subprocess.PIPE,
        )
        (root / "worker.pid").write_text(f"{worker.pid}\n")
    (root / "last").write_text(line)
if worker is not None:
    worker.communicate()
for hook, _ in hooks.values():
    try:
        os.killpg(hook.pid, signal.SIGKILL)
    except ProcessLookupError:
        pass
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

told() { [[ "$(cat "$CASE/last" 2>/dev/null)" == "$1" ]]; }
tell() {
    echo "$1" >&3
    wait_until 60 told "$1"
}

# rows <expression> — evaluates over the lease's rows on disk, `alive(row)` included.
rows() {
    python3 - "$REPO_ROOT/engine/tools/lib/quiet_window.py" "$1" <<'PY' | tr -d '\r'
import importlib.util
import sys

spec = importlib.util.spec_from_file_location("quiet_window", sys.argv[1])
helper = importlib.util.module_from_spec(spec)
spec.loader.exec_module(helper)
path = helper.lease_path("pane")
meta = helper.read_json(path / "lease.json") or {}
found = [helper.read_json(entry) for entry in helper.parker_dir(path, meta).glob("*.json")]
rows = [row for row in found if row]
print(eval(sys.argv[2], {"rows": rows, "alive": helper.parker_alive, "sum": sum}))
PY
}
rows_say() { [[ "$(rows "$1")" == "True" ]]; }

# open_case <name> — a lease, its holder and its session parker on their own lock root.
open_case() {
    CASE="$TMP_ROOT/$1"
    mkdir -p "$CASE/locks/quiet"
    export IR_LOCK_ROOT="$CASE/locks"
    mkfifo "$CASE/commands"
    IR_QUIET_OWNER=pane python3 "$TMP_ROOT/runtime.py" "$CASE" "$TMP_ROOT/heavy" <"$CASE/commands" &
    HOLDER_PID=$!
    exec 3>"$CASE/commands"
    ir-acquire --quiet-lease pane create "$HOLDER_PID"
    FAULT_ROOT="$CASE" PYTHONPATH="${PARKER_PYTHONPATH:-}" \
        ir-acquire --quiet-session pane "$HOLDER_PID" >/dev/null 2>&1 3>&- &
    SESSION_PID=$!
}

record_open() { compgen -G "$IR_LOCK_ROOT/quiet/records/*/record.json" >/dev/null; }

request_hold() {
    IR_QUIET_REPORT_FILE="$CASE/report" ir-acquire --quiet-guard benchmark -- \
        sh -c "touch '$CASE/held'; until [ -f '$CASE/release' ]; do sleep .05; done" \
        >"$CASE/bench.out" 2>&1 3>&- &
    BENCH_PID=$!
    wait_until 30 record_open
}

hold_settled() { [[ -f "$CASE/held" ]] || ! kill -0 "$BENCH_PID" 2>/dev/null; }

end_hold() {
    touch "$CASE/release"
    wait "$BENCH_PID"
    echo "$?" > "$CASE/rc"
}

close_case() {
    end_hold
    exec 3>&-
    wait "$HOLDER_PID" 2>/dev/null
}

case_reentered() {
    open_case reentered
    request_hold
    tell "call first 100"
    wait_until 60 test -f "$CASE/held"
    tell "kill first"
    tell "call second 100"
    sleep 1.5
    tell "kill second"
    tell "call third 2"
    wait_until 12 test -f "$CASE/third.done"
    [[ -f "$CASE/third.done" ]] && echo yes > "$CASE/third.ended-inside"
    [[ -f "$CASE/third.ran" ]] && echo yes > "$CASE/third.ran-inside"
    sleep 1.5
    tell "call reissued 100"
    sleep 1
    [[ -f "$CASE/reissued.done" ]] || echo yes > "$CASE/reissued.held"
    touch "$CASE/release"
    wait_until 30 test -f "$CASE/reissued.done"
    close_case
}

# Spanning alone can open the barrier while the heavy hook still burns startup CPU.
start_heavy() {
    tell "call heavy $1 heavy"
    local pid
    if wait_until 25 test -s "$CASE/heavy.pid"; then
        pid=$(cat "$CASE/heavy.pid")
        if wait_until 40 compgen -G "$IR_LOCK_ROOT/quiet/leases/pane/parkers/*/$pid.json" >/dev/null &&
                [[ ! -f "$CASE/held" ]]; then
            echo yes > "$CASE/heavy.registered"
        fi
    fi
    tell "call spanning 100"
    wait_until 60 test -f "$CASE/held"
}

case_heavy_bound() {
    open_case heavy-bound
    request_hold
    start_heavy 40
    [[ -f "$CASE/heavy.done" ]] || echo yes > "$CASE/heavy.live-at-barrier"
    wait_until 50 test -f "$CASE/heavy.done"
    [[ -f "$CASE/heavy.done" ]] && echo yes > "$CASE/heavy.ended-inside"
    sleep 2.5
    close_case
}

case_killed_then_work() {
    use_work_sample
    open_case killed-then-work
    request_hold
    tell "call first 100"
    wait_until 60 test -f "$CASE/held"
    tell "kill first"
    sleep 3.5
    rows "sum(not alive(row) for row in rows)" > "$CASE/dead-rows"
    tell "call second 100"
    wait_until 15 rows_say "any(not row.get('session') and alive(row) for row in rows)"
    echo "sample-work" >&3
    finish_work_sample
    close_case
}

# case_work_beside_end <bound|kill> — the work shares a sample with a park's end.
case_work_beside_end() {
    if [[ "$1" == kill ]]; then
        use_work_sample
    fi
    open_case "work-beside-$1"
    request_hold
    if [[ "$1" == bound ]]; then
        start_heavy 40
        printf 'join heavy\nburn 1.5\n' >&3
        wait_until 60 told "burn 1.5" || true
        sleep 1.5
    else
        start_heavy 100
        echo "sample-work heavy" >&3
        finish_work_sample
    fi
    close_case
}

# For a case that holds no call while its work is measured: no hook start has to
# read quiet there, and work spread thin by a loaded host must still read busy.
low_threshold() { export IR_QUIET_SETTLE_CPU=.1; }

use_work_sample() {
    low_threshold
    PARKER_PYTHONPATH="$TMP_ROOT/work-sample"
}

session_sampled_through() {
    rows_say "any(row.get('session') and row['covered_through'] >= $1 for row in rows)"
}

finish_work_sample() {
    touch "$CASE/arm-sample"
    wait_until 20 test -s "$CASE/sample-finished" &&
        wait_until 10 session_sampled_through "$(cat "$CASE/sample-finished")" &&
        touch "$CASE/sample-covered"
}

session_reads_parked() { rows_say "[row['state'] for row in rows] == ['parked']"; }

case_waiting() {
    export IR_QUIET_SETTLE_QUIET=4
    open_case waiting
    request_hold
    wait_until 60 hold_settled
    sleep 1.5
    close_case
}

case_waiting_then_work() {
    export IR_QUIET_SETTLE_QUIET=4
    low_threshold
    open_case waiting-then-work
    request_hold
    wait_until 60 hold_settled
    tell "burn 1.5"
    sleep 1.5
    close_case
}

case_waiting_then_call() {
    export IR_QUIET_SETTLE_QUIET=4
    open_case waiting-then-call
    request_hold
    wait_until 60 hold_settled
    tell "call late 100"
    sleep 3
    [[ -f "$CASE/late.done" ]] || echo yes > "$CASE/late.held"
    close_case
}

case_between_calls() {
    export IR_QUIET_SETTLE_QUIET=10 IR_QUIET_DRAIN=15
    low_threshold
    open_case between-calls
    request_hold
    until hold_settled; do
        tell "burn 1"
        sleep 2.5
        session_reads_parked && echo yes > "$CASE/session-parked"
    done
    close_case
}

case_short_quiet() {
    export IR_QUIET_DRAIN=5
    open_case short-quiet
    request_hold
    python3 - "$IR_LOCK_ROOT/quiet/records" > "$CASE/quiet-time" <<'PY'
import json
import pathlib
import sys

for path in pathlib.Path(sys.argv[1]).glob("*/record.json"):
    print("%g" % json.loads(path.read_text()).get("settle_quiet_seconds", -1))
PY
    wait_until 5 session_reads_parked && echo yes > "$CASE/session-parked"
    wait_until 30 hold_settled
    close_case
}

case_recycled_row() {
    use_work_sample
    open_case recycled-row
    tell "worker"
    request_hold
    tell "call spanning 100"
    wait_until 60 test -f "$CASE/held"
    python3 - "$CASE" <<'PY'
import json
import pathlib
import sys

root = pathlib.Path(sys.argv[1])
pid = int((root / "worker.pid").read_text())
row = {"pid": pid, "owner_token": str(pid), "start_time": 1, "state": "parked",
       "quiet_since": 0, "covered_through": 9999999999, "measurement_root": 0}
(root / "stale-row.json").write_text(json.dumps(row))
PY
    finish_work_sample
    close_case
}

HOLDS_RUNTIMES=$(python3 -c 'import signal; print(hasattr(signal, "SIGSTOP"))' | tr -d '\r')

# A host that stops no runtime has nothing to read here.
runtime_stopped() {
    [[ "$HOLDS_RUNTIMES" == True ]] || return 0
    PYTHONPATH="$REPO_ROOT/engine/tools/lib" python3 -c '
import quiet_window, sys
sys.exit(quiet_window.process_state(int(sys.argv[1]))[1] != "T")
' "$RUNTIME_PID"
}

fault_count() { grep -c . "$CASE/fired-$1" 2>/dev/null; }
faults_spent() { [[ ! -e "$CASE/fault-$1" && "$(fault_count "$1")" == "$2" ]]; }

# case_faulty_read <lease|records> <count> — that many polls in a row fail inside a hold.
case_faulty_read() {
    local after
    export IR_QUIET_SETTLE_QUIET=4
    PARKER_PYTHONPATH="$TMP_ROOT/faulty"
    open_case "faulty-$1-$2"
    sleep 600 3>&- &
    RUNTIME_PID=$!
    ir-acquire --quiet-lease pane runtime "$RUNTIME_PID"
    request_hold
    wait_until 60 hold_settled
    sleep 1.5
    runtime_stopped && echo yes > "$CASE/stopped-before"
    echo "$2" > "$CASE/fault.new"
    mv "$CASE/fault.new" "$CASE/fault-$1"
    wait_until 20 faults_spent "$1" "$2" && echo yes > "$CASE/injected"
    after=$(python3 -c 'import time; print(time.time())' | tr -d '\r')
    wait_until 15 rows_say \
        "[row['state'] for row in rows if row['covered_through'] > $after] == ['parked']" &&
        echo yes > "$CASE/resumed"
    session_gone || echo yes > "$CASE/alive"
    runtime_stopped && echo yes > "$CASE/stopped-after"
    if (( $2 > 1 )); then
        end_hold
        mv "$CASE/report" "$CASE/first-report"
        rm -f "$CASE/held" "$CASE/release"
        request_hold
        wait_until 60 hold_settled
        sleep 1.5
    fi
    close_case
    kill -KILL "$RUNTIME_PID"
    wait 2>/dev/null
}

# An ir-acquire whose owner token read lasts until <case>/release appears.
mkdir -p "$TMP_ROOT/slow-token/bin" "$TMP_ROOT/slow-token/lib"
cp "$REPO_ROOT/engine/tools/bin/ir-acquire" "$TMP_ROOT/slow-token/bin/"
cat > "$TMP_ROOT/slow-token/lib/concurrency_helpers.sh" <<SH
source "$REPO_ROOT/engine/tools/lib/concurrency_helpers.sh"
ir_owner_token_for_pid() {
    touch "\$SLOW_TOKEN_CASE/reading"
    until [[ -f "\$SLOW_TOKEN_CASE/release" ]]; do sleep .05; done
}
SH

session_gone() { ! kill -0 "$SESSION_PID" 2>/dev/null; }

case_term_in_token_read() {
    CASE="$TMP_ROOT/term-in-token-read"
    mkdir -p "$CASE/locks/quiet"
    export IR_LOCK_ROOT="$CASE/locks" SLOW_TOKEN_CASE="$CASE"
    sleep 300 &
    HOLDER_PID=$!
    ir-acquire --quiet-lease pane create "$HOLDER_PID"
    "$TMP_ROOT/slow-token/bin/ir-acquire" --quiet-session pane "$HOLDER_PID" \
        >"$CASE/session.out" 2>&1 &
    SESSION_PID=$!
    wait_until 30 test -f "$CASE/reading" && echo yes > "$CASE/was-reading"
    kill -TERM "$SESSION_PID"
    touch "$CASE/release"
    if wait_until 20 session_gone; then
        wait "$SESSION_PID"
        echo "$?" > "$CASE/status"
    else
        echo "still running" > "$CASE/status"
        kill -KILL "$SESSION_PID"
    fi
    kill "$HOLDER_PID"
    wait 2>/dev/null
}

CASE_PIDS=()
for spec in reentered heavy_bound killed_then_work "work_beside_end bound" \
        "work_beside_end kill" waiting waiting_then_work waiting_then_call \
        between_calls short_quiet recycled_row term_in_token_read \
        "faulty_read lease 1" "faulty_read records 1" "faulty_read lease 2"; do
    # shellcheck disable=SC2086
    case_$spec &
    CASE_PIDS+=("$!")
done
wait "${CASE_PIDS[@]}"

read_case() { cat "$TMP_ROOT/$1" 2>/dev/null; }

assert_work_sample() {
    local name="$1" sample
    sample=$(read_case "$name/work-sample")
    assert_eq "$(test -f "$TMP_ROOT/$name/held" && echo yes)" "yes" "the benchmark entered its hold"
    assert_eq "$(test -f "$TMP_ROOT/$name/sample-covered" && echo yes)" "yes" "the coordinated sample completed in the hold"
    assert_contains "$(read_case "$name/report")" "pane busy ${sample:-missing sample}" "the coordinated sample is named busy"
    echo "EVIDENCE: $name sample=$sample kill=$(read_case "$name/park-ended") rc=$(read_case "$name/rc")"
}

echo "A session whose calls are killed, refused and reissued, with nothing run"
assert_eq "$(read_case reentered/rc)" "0" "the hold exits 0"
assert_eq "$(read_case reentered/report)" "GUARDED" "the hold reads GUARDED with no cause line"
assert_eq "$(read_case reentered/third.ended-inside)" "yes" "the third call left the hook inside the hold"

echo "A call whose park reaches its bound"
assert_eq "$(read_case reentered/third.done)" "0" "the hook exits 0"
assert_eq "$(python3 - "$TMP_ROOT/reentered/third.out" <<'PY' | tr -d '\r'
import json
import pathlib
import sys

try:
    output = json.loads(pathlib.Path(sys.argv[1]).read_text())["hookSpecificOutput"]
    print(output["hookEventName"], output["permissionDecision"],
          "benchmark quiet window" in output["permissionDecisionReason"])
except (ValueError, KeyError):
    print("no deny document")
PY
)" "PreToolUse deny True" "one deny document names the quiet window"
assert_eq "$(read_case reentered/third.ran-inside)" "" "the refused call never runs"
assert_eq "$(read_case reentered/reissued.held)" "yes" "the reissued call waits again"
assert_eq "$(read_case reentered/reissued.out)" "" "a call released by the window gets no document"
assert_eq "$(read_case reentered/reissued.ran)" "ran" "a call released by the window runs"

echo "A park that ends with CPU of its own above the sample threshold"
assert_eq "$(read_case heavy-bound/heavy.registered)" "yes" "the heavy row existed before the hold"
assert_eq "$(read_case heavy-bound/heavy.live-at-barrier)" "yes" "the park was live at the barrier"
assert_eq "$(read_case heavy-bound/heavy.ended-inside)" "yes" "the park ended inside the hold"
assert_eq "$(read_case heavy-bound/rc)" "0" "the hold exits 0"
assert_eq "$(read_case heavy-bound/report)" "GUARDED" "the park's own CPU is not read as work"

echo "Work after a killed park"
assert_eq "$(read_case killed-then-work/rc)" "76" "the hold exits 76"
assert_contains "$(read_case killed-then-work/report)" "BREACH" "the hold reads BREACH"
assert_contains "$(read_case killed-then-work/report)" "pane uncovered" "the lease is named uncovered"
assert_contains "$(read_case killed-then-work/report)" "pane busy" "the work is named"
assert_work_sample killed-then-work
assert_eq "$(read_case killed-then-work/dead-rows)" "0" "the killed park's row is gone within three samples"

for end in bound kill; do
    echo "Work in the sample in which a park ends ($end)"
    assert_eq "$(read_case "work-beside-$end/heavy.registered")" "yes" "the heavy row existed before the hold"
    assert_eq "$(read_case "work-beside-$end/rc")" "76" "the hold exits 76"
    assert_contains "$(read_case "work-beside-$end/report")" "pane busy" "the work is named"
done
assert_work_sample work-beside-kill
if awk -v killed="$(read_case work-beside-kill/park-ended)" '
    { split($2, endpoints, "-"); inside = (endpoints[1] < killed && killed < endpoints[2]) }
    END { exit !inside }
' "$TMP_ROOT/work-beside-kill/work-sample"; then
    ok "the park ended between the sample snapshots"
else
    bad "the park ended between the sample snapshots"
fi

echo "A session that waits with no held call for the quiet time"
assert_eq "$(read_case waiting/rc)" "0" "the hold exits 0"
assert_eq "$(read_case waiting/report)" "GUARDED" "the hold reads GUARDED with no cause line"
if [[ -f "$TMP_ROOT/waiting/held" ]]; then
    ok "the command runs"
else
    bad "the command runs"
fi

echo "Work inside the hold in a session that passed on its quiet time"
assert_eq "$(read_case waiting-then-work/rc)" "76" "the hold exits 76"
assert_contains "$(read_case waiting-then-work/report)" "BREACH" "the hold reads BREACH"
assert_contains "$(read_case waiting-then-work/report)" "pane busy" "the work is named"

echo "A call inside the hold in a session that passed on its quiet time"
assert_eq "$(read_case waiting-then-call/late.held)" "yes" "the call waits in the hook"
assert_eq "$(read_case waiting-then-call/rc)" "0" "the hold exits 0"
assert_eq "$(read_case waiting-then-call/report)" "GUARDED" "the hold reads GUARDED"

# assert_refused <case> — the session row read parked, and the barrier refused the lease.
assert_refused() {
    assert_eq "$(read_case "$1/session-parked")" "yes" "the session row alone reads parked"
    assert_eq "$(read_case "$1/rc")" "75" "the barrier refuses"
    assert_contains "$(read_case "$1/bench.out")" "QUIET-REFUSED pane" "the refusal names the lease"
    if [[ -f "$TMP_ROOT/$1/held" ]]; then
        bad "the command never runs"
    else
        ok "the command never runs"
    fi
}

echo "A session that works at intervals shorter than the quiet time"
assert_refused between-calls

echo "A session whose quiet run is shorter than the default quiet time"
assert_eq "$(read_case short-quiet/quiet-time)" "120" "the record carries the default quiet time"
assert_refused short-quiet

echo "A leftover row whose pid names another live process"
assert_eq "$(read_case recycled-row/rc)" "76" "the hold exits 76"
assert_contains "$(read_case recycled-row/report)" "pane busy" "work under that process is sampled"
assert_eq "$(test -f "$TMP_ROOT/recycled-row/stale-row-published" && echo yes)" "yes" "the recycled PID row was published"
assert_work_sample recycled-row

for read in lease records; do
    echo "One failed read of the $read in a session parker inside a hold"
    assert_eq "$(read_case "faulty-$read-1/injected")" "yes" "$read: the read failed once"
    assert_eq "$(read_case "faulty-$read-1/stopped-before")" "yes" "$read: the runtime was stopped before it"
    assert_eq "$(read_case "faulty-$read-1/alive")" "yes" "$read: the same parker is alive after it"
    assert_eq "$(read_case "faulty-$read-1/resumed")" "yes" "$read: sampling resumes"
    assert_eq "$(read_case "faulty-$read-1/stopped-after")" "yes" "$read: the runtime stays stopped until the release"
    assert_eq "$(read_case "faulty-$read-1/rc")" "0" "$read: the hold exits 0"
    assert_eq "$(read_case "faulty-$read-1/report")" "GUARDED" "$read: the hold reads GUARDED"
done

echo "Two failed reads in a row in a session parker inside a hold"
assert_eq "$(read_case faulty-lease-2/injected)" "yes" "two polls in a row failed"
assert_eq "$(read_case faulty-lease-2/alive)" "yes" "the same parker is alive after them"
assert_eq "$(read_case faulty-lease-2/stopped-after)" "yes" "the runtime stays stopped until the release"
assert_contains "$(read_case faulty-lease-2/first-report)" "BREACH" "the hold reads BREACH"
assert_contains "$(read_case faulty-lease-2/first-report)" "pane uncovered" "the lease is named uncovered"
assert_eq "$(read_case faulty-lease-2/report)" "GUARDED" "a later hold of the same dispatch reads GUARDED"

echo "A stop signal that lands while the session parker reads its owner token"
assert_eq "$(read_case term-in-token-read/was-reading)" "yes" "the signal was sent inside the read"
assert_eq "$(read_case term-in-token-read/status)" "143" "the session parker ends on the signal"

if (( FAIL > 0 )); then
    for dir in "$TMP_ROOT"/*/; do
        [[ -f "$dir/rc" ]] || continue
        echo "--- $(basename "$dir"): rc=$(cat "$dir/rc")"
        cat "$dir/report" "$dir/bench.out" 2>/dev/null
    done
fi
summarize "quiet session park tests"
