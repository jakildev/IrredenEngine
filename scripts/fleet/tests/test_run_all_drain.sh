#!/usr/bin/env bash
# Tests for run_all.sh: a suite passes only once nothing it started is left running.
#
# Hermetic: every case runs a copy of run_all.sh beside SYNTHETIC fixture
# suites in a temp dir, as test_run_all.sh does.
set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
source "$SCRIPT_DIR/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all.sh
source "$SCRIPT_DIR/lib_run_all.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all_processes.sh
source "$SCRIPT_DIR/lib_run_all_processes.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all_leftovers.sh
source "$SCRIPT_DIR/lib_run_all_leftovers.sh"
# shellcheck source=scripts/fleet/tests/lib_run_all_detached.sh
source "$SCRIPT_DIR/lib_run_all_detached.sh"

echo "T44: a suite passes only when the process table has shown that it left nothing running"
d=$(new_repo_sandbox t44)
no_table=$(no_table_bin no-table)
for result in 0 1 3; do
    write_leftover_suite "$d/test_exit$result.sh" "$result"
done
commit_sandbox "$d"
# $1 = arm, $2 = directory with the arm's ps, rest = runner arguments. The
# survivors are counted before the check that ends them.
passed_run_of() {
    local bin="$2"
    tree_env "$d" "undrained-$1"
    shift 2
    out=$(PATH="$bin:$PATH" bash "$d/run_all.sh" "$@" 2>&1); rc=$?
    lines=$(result_lines "$out")
    left=$(tree_running | wc -l | tr -d ' ')
}
undrained_lines="FAIL  test_exit0.sh (cleanup incomplete)
FAIL  test_exit1.sh (exit 1)
FAIL  test_exit3.sh (cleanup incomplete)"
note="      | cleanup incomplete: processes this suite started may still run"
for arm in timed untimed jobs; do
    case "$arm" in
        timed)   run_args=(--timeout 600) ;;
        untimed) run_args=(--timeout 0) ;;
        jobs)    run_args=(--jobs 2 --timeout 600) ;;
    esac
    OWN_GROUP=1 passed_run_of "$arm" "$no_table" "${run_args[@]}"
    tree_survivors >/dev/null
    assert_eq "$rc" "1" "T44 $arm: the run fails with no process table"
    assert_eq "$lines" "$undrained_lines" "T44 $arm: a passed and a skipped suite both count as failed"
    assert_eq "$(grep -cFx "$note" <<<"$out")" "3" "T44 $arm: each result block says that processes may still run"
    assert_eq "$(grep -cFx '      | the process table could not be read' <<<"$out")" "3" "T44 $arm: ... and why"
    assert_eq "$left" "$(tree_started | grep -c .)" "T44 $arm: control: what the suites left did still run"
done

# The process this ps adds is in the suite's group and does not end.
real_ps=$(command -v ps || echo false)
if "$real_ps" -ax -o pid= >/dev/null 2>&1; then
    ghost=$(no_table_bin ghost "$real_ps \"\$@\"
echo \"4999999 1 \$($real_ps -o pgid= -p \$\$) S 00:01 Mon Jan  1 00:00:00 2024 will-not-end\"")
    passed_run_of ghost "$ghost" --only exit0
    assert_eq "$rc:$lines" "1:FAIL  test_exit0.sh (cleanup incomplete)" "T44 a process that outlives KILL fails the suite"
    assert_contains "$out" "$note" "T44 the result block says so"
    assert_eq "$(sed -n 's/^      | *4999999 .* //p' <<<"$out")" "will-not-end" "T44 ... and names the process"
    assert_eq "$(tree_survivors)" "" "T44 what could be ended is gone"
else
    echo "T44: the arms that need ps did not run"
fi

if [[ -n "${TREE_OWN_GROUP:-}" ]]; then
    passed_run_of late "$(late_table_bin late 2)" --only exit0
    assert_eq "$rc:$lines" "0:PASS  test_exit0.sh" "T44 a reading that failed twice is made again"
    [[ "$(cat "$TREE_DIR/reads")" -gt 2 ]] && ok "T44 control: there were readings after the failed ones" \
        || bad "T44 control: there were readings after the failed ones"
    assert_eq "$left:$(tree_survivors)" "0:" "T44 ... and the suite's processes are gone"
fi

if [[ "$(uname -s)" == Darwin ]] && anchors_work; then
    # The runner's own look for an anchor asks for a mark that names no suite.
    mkdir "$TMPROOT/no-marks"
    printf '#!/usr/bin/env bash\n[[ "$*" != *" marked "*.test_* ]] || exit 1\nexec "%s" "$@"\n' \
        "$(command -v python3)" > "$TMPROOT/no-marks/python3"
    chmod +x "$TMPROOT/no-marks/python3"
    passed_run_of no-marks "$TMPROOT/no-marks" --only exit0
    tree_survivors >/dev/null
    assert_absent "$out" "no process anchor" "T44 control: the anchor itself works"
    assert_eq "$rc:$lines" "1:FAIL  test_exit0.sh (cleanup incomplete)" \
        "T44 a table whose marked processes cannot be told fails the suite"
fi

if [[ "$(uname -s)" == Darwin ]]; then
    echo "T45: where macOS refuses ps, the runner reads the process table itself"
    mkdir "$TMPROOT/no-ps"
    printf '#!/bin/sh\nexit 1\n' > "$TMPROOT/no-ps/ps"
    chmod +x "$TMPROOT/no-ps/ps"
    passed_run_of no-ps "$TMPROOT/no-ps" --only exit0
    assert_eq "$rc:$lines" "0:PASS  test_exit0.sh" "T45 the suite passes"
    assert_eq "$(grep -c . "$TREE_DIR/pids")" "$leftovers" "T45 control: it left processes running"
    assert_eq "$left:$(tree_survivors)" "0:" "T45 they are gone"
    (exec -a "two  words" sleep 60) &
    named=$!
    until [[ "$(python3 -B "$SCRIPT_DIR/suite_anchor.py" table | awk -v pid="$named" '$1 == pid && /two  words 60$/')" ]] \
        || ! kill -0 "$named" 2>/dev/null || [[ $((tries = ${tries:-0} + 1)) -gt 50 ]]; do sleep 0.05; done
    row=$(python3 -B "$SCRIPT_DIR/suite_anchor.py" table | awk -v pid="$named" '$1 == pid')
    if "$real_ps" -p "$named" >/dev/null 2>&1; then
        without_age() { awk '{ $4 = $5 = ""; print }'; }
        assert_eq "$(without_age <<<"$row")" \
            "$(LC_ALL=C "$real_ps" -axww -o pid=,ppid=,pgid=,stat=,etime=,lstart=,command= | awk -v pid="$named" '$1 == pid' | without_age)" \
            "T45 a row has the parent, group, start time and command that ps gives"
    else
        assert_contains "$row" "two  words 60" "T45 a row ends with the command"
    fi
    kill -KILL "$named"
    wait "$named" 2>/dev/null
    # $1 = the error the lookup of an ended, not yet awaited child gives: 0 for none.
    table_with() {
        python3 -B - "$SCRIPT_DIR" "$1" <<'PY'
import contextlib, ctypes, io, os, subprocess, sys
sys.path.insert(0, sys.argv[1])
import suite_anchor
child = subprocess.Popen(["true"])
os.waitid(os.P_PID, child.pid, os.WEXITED | os.WNOWAIT)
error, load = int(sys.argv[2]), ctypes.CDLL
def library(*args, **options):
    lib = load(*args, **options)
    lookup = lib.proc_pidinfo
    def proc_pidinfo(pid, *rest):
        if error and pid == child.pid:
            ctypes.set_errno(error)
            return 0
        return lookup(pid, *rest)
    lib.proc_pidinfo = proc_pidinfo
    return lib
ctypes.CDLL = library
with contextlib.redirect_stdout(io.StringIO()) as rows:
    status = suite_anchor.table()
print(status, *[row.split()[3] for row in rows.getvalue().splitlines() if row.split()[0] == str(child.pid)])
PY
    }
    assert_eq "$(table_with 0)" "0 Z" "T45 an ended process that was not awaited has a row"
    assert_eq "$(table_with 3)" "0" "T45 a process that is gone (ESRCH) has none"
    assert_eq "$(table_with 5)" "1" "T45 any other failed lookup fails the table"
fi

echo "T46: the run says when this host ties no process to a suite"
NO_ANCHOR="no process anchor on this host"
d=$(new_sandbox t46)
fixture_pass "$d" quick
out=$(bash "$d/run_all.sh" --only quick 2>&1)
if anchors_work; then
    assert_absent "$out" "$NO_ANCHOR" "T46 no word of it where the anchor works"
else
    assert_contains "$out" "$NO_ANCHOR" "T46 it does on this host"
fi
no_anchor=$(no_anchor_bin)
out=$(PATH="$no_anchor:$PATH" bash "$d/run_all.sh" --only quick 2>&1)
assert_contains "${out%%RUN *}" "$NO_ANCHOR" "T46 with no anchor the run says so before its first suite"

if [[ -n "${TREE_OWN_GROUP:-}" ]]; then
    echo "T47: with no anchor, a process that lost its parent is found while it stays in the suite's group"
    cat > "$d/test_orphan.sh" <<'EOF'
#!/usr/bin/env bash
(sleep 60 & echo "orphan $!" >> "$TREE_DIR/pids")
: > "$TREE_DIR/ready"
sleep 50
EOF
    tree_env "$d" orphan
    out=$(PATH="$no_anchor:$tree_repo/fixture:$PATH" bash "$d/run_all.sh" --only orphan --timeout 3 2>&1)
    assert_contains "$out" "FAIL  test_orphan.sh (timed out after 3s)" "T47 the suite is timed out"
    assert_contains "$(sed -n "s/^      | *$(tree_pid orphan) //p" <<<"$out")" "sleep 60" "T47 the process is in the tree"
    assert_eq "$(tree_survivors)" "" "T47 it does not survive"
fi

if [[ -n "${TREE_OWN_GROUP:-}" ]]; then
    echo "T48: with no anchor, a process stays the suite's when the runner has ended its parent"
    d=$(new_repo_sandbox t48)
    # The holder is in the suite's group and its child is not. The holder ends at
    # the first TERM, and its child outlives it. A late child's parent heads the
    # group the child is in.
    cat > "$d/test_holder.sh" <<'EOF'
#!/usr/bin/env bash
bash "$FIXTURE_DIR/holder" &
until [[ -e "$TREE_DIR/ready" ]]; do "$REAL_SLEEP" 0.05; done
[[ "$HOLDER_SUITE" == ends ]] || wait
EOF
    mkdir "$d/fixture"
    cp "$tree_repo/fixture/sleep" "$d/fixture/"
    cat > "$d/fixture/holder" <<'EOF'
#!/usr/bin/env bash
echo "holder $$" >> "$TREE_DIR/pids"
set -m
bash "$FIXTURE_DIR/$HOLDER_CHILD" "$$" &
wait
EOF
    cat > "$d/fixture/held" <<'EOF'
#!/usr/bin/env bash
echo "held $$" >> "$TREE_DIR/pids"
on_term() {
    trap '' TERM
    while kill -0 "$1" 2>/dev/null; do "$REAL_SLEEP" 0.02; done
    : > "$TREE_DIR/orphaned"
}
trap 'on_term "$1"' TERM
: > "$TREE_DIR/ready"
for (( i = 0; i < 300; i++ )); do "$REAL_SLEEP" 0.2; done
EOF
    cat > "$d/fixture/late" <<'EOF'
#!/usr/bin/env bash
if [[ "$1" == started ]]; then
    echo "held $$" >> "$TREE_DIR/pids"
    while kill -0 "$2" 2>/dev/null; do "$REAL_SLEEP" 0.02; done
    : > "$TREE_DIR/orphaned"
else
    trap 'bash "$FIXTURE_DIR/late" started "$$" & exit' TERM
    : > "$TREE_DIR/ready"
fi
for (( i = 0; i < 300; i++ )); do "$REAL_SLEEP" 0.2; done
EOF
    commit_sandbox "$d"
    # Runs its arguments as a command that prints the process table. Once the child
    # has lost its parent, the first $HOLDER_HIDES tables leave out its group, and
    # the table after those comes with a stop of the runner, if the case asks for it.
    hiding="$TMPROOT/hiding"
    mkdir "$hiding"
    cp "$no_anchor/sandbox-exec" "$hiding/"
    cat > "$hiding/reading" <<'EOF'
#!/usr/bin/env bash
table=$("$@") || exit 1
if [[ -e "$TREE_DIR/orphaned" ]]; then
    echo reading >> "$TREE_DIR/readings"
    count=$(grep -c . "$TREE_DIR/readings")
    stop_at=$((HOLDER_HIDES + 1))
    [[ "$HOLDER_HIDES" != 99 ]] || stop_at=1
    [[ -z "$HOLDER_STOPS" || "$count" -ne "$stop_at" ]] || kill -TERM "$(cat "$TREE_DIR/runner.pid")"
    [[ "$count" -gt "$HOLDER_HIDES" ]] || table=$(awk -v hidden="$(sed -n 's/^held //p' "$TREE_DIR/pids")" '$1 != hidden && $3 != hidden' <<<"$table")
fi
printf '%s\n' "$table"
EOF
    printf '#!/usr/bin/env bash\n[[ "$1" == -axww || "$1" == -e ]] || exec "%s" "$@"\nexec "%s/reading" "%s" "$@"\n' \
        "$real_ps" "$hiding" "$real_ps" > "$hiding/ps"
    printf '#!/usr/bin/env bash\n[[ "$3" != lead && "$3" != join ]] || exit 1\n[[ "$3" == table ]] || exec "%s" "$@"\nexec "%s/reading" "%s" "$@"\n' \
        "$(command -v python3)" "$hiding" "$(command -v python3)" > "$hiding/python3"
    chmod +x "$hiding/"*
    # $1 = whether the suite `ends` or `hangs`, $2 = `stops` when the runner is to
    # be stopped, $3 = serial or jobs, $4 = how many tables leave the child out,
    # $5 = the child: `held`, or `late`, which starts when its parent is ended.
    holder_name() { echo "holder-$1-${2:-runs}-$3-$4-$5"; }
    holder_run_of() {
        local args=(--timeout 3)
        [[ "$1" == hangs ]] || args=(--timeout 600)
        [[ "$3" == serial ]] || args+=(--jobs 2)
        tree_env "$d" "$(holder_name "$@")"
        # Written by the runner's own process before it becomes the runner.
        HOLDER_SUITE="$1" HOLDER_STOPS="$2" HOLDER_HIDES="$4" HOLDER_CHILD="$5" \
            PATH="$hiding:$FIXTURE_DIR:$PATH" bash -c \
            'echo "$$" > "$TREE_DIR/runner.pid"; exec bash "$@"' _ "$d/run_all.sh" "${args[@]}" \
            > "$TREE_DIR/runner.out" 2>&1
        echo "$?" > "$TREE_DIR/rc"
    }
    holder_cases=(
        "hangs stops serial 0 held" "ends stops serial 0 held" "ends - serial 0 held"
        "hangs stops jobs 0 held" "ends stops jobs 0 held" "ends - jobs 0 held"
        "hangs stops serial 1 held" "ends stops serial 1 held" "ends - serial 1 held"
        "hangs - serial 1 held" "ends - serial 2 held" "ends - serial 99 held"
        "hangs - serial 99 held" "ends stops serial 99 held"
    )
    # Only the leader's own session ties a late child to its suite by then.
    if [[ -n "$NATIVE_TOOL" ]]; then
        echo "T48: the late child was not run: with no anchor a leader has no session of its own on native Windows"
    else
        holder_cases+=("hangs stops serial 0 late" "ends stops serial 0 late" "ends - serial 0 late")
    fi
    running=0
    for holder_case in "${holder_cases[@]}"; do
        read -r suite stops arm hides child <<<"$holder_case"
        ( holder_run_of "$suite" "${stops#-}" "$arm" "$hides" "$child" ) &
        running=$((running + 1))
        [[ $((running % 5)) -ne 0 ]] || wait
    done
    wait
    for holder_case in "${holder_cases[@]}"; do
        read -r suite stops arm hides child <<<"$holder_case"
        TREE_DIR="$TMPROOT/tree-$(holder_name "$suite" "${stops#-}" "$arm" "$hides" "$child")"
        case_name="T48 $arm, a suite that $suite, $([[ "$stops" == - ]] && echo no || echo a) stop, $child child and its group left out of $hides tables:"
        [[ -e "$TREE_DIR/orphaned" && -n "$(tree_pid held)" ]] && ok "$case_name control: the child lost its parent" \
            || bad "$case_name control: the child lost its parent"
        out=$(cat "$TREE_DIR/runner.out")
        case "$stops:$suite:$hides" in
            stops:*) want="143:" ;;
            -:hangs:*) want="1:FAIL  test_holder.sh (timed out after 3s)" ;;
            -:ends:99) want="1:FAIL  test_holder.sh (cleanup incomplete)" ;;
            *) want="0:PASS  test_holder.sh" ;;
        esac
        assert_eq "$(cat "$TREE_DIR/rc"):$(result_lines "$out")" "$want" "$case_name the result"
        assert_eq "$(tree_survivors)" "" "$case_name nothing survives"
    done
fi

if [[ -n "$NATIVE_TOOL" ]]; then
    echo "T49: a fault of the job object fails the suite, unless a later reading works"
    d=$(new_repo_sandbox t49)
    write_leftover_suite "$d/test_exit0.sh" 0
    printf '#!/usr/bin/env bash\npython3 -c pass\nenv python3 -c pass\n' > "$d/test_python.sh"
    mkdir "$d/fixture"
    cp "$tree_repo/fixture/tree-late" "$d/fixture/"
    cat > "$d/test_handover.sh" <<'EOF'
#!/usr/bin/env bash
: > "$TREE_DIR/pids"
python3 -c 'import subprocess, sys
subprocess.Popen([sys.executable, "-B", *sys.argv[1:]], creationflags=0x8, stdin=subprocess.DEVNULL,
                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)' "$CHAIN_TOOL" "$CHAIN_TESTS" 1
until [[ -e "$TREE_DIR/chain.1" ]]; do "$REAL_SLEEP" 0.05; done
EOF
    commit_sandbox "$d"
    # Fails the first $2 calls of suite_anchor.py with verb $1 for a suite's job.
    failing() {
        echo 'if [[ " $* " == *" '"$1"' "*.test_* ]]; then
    echo call >> "$TREE_DIR/calls"
    [[ $(grep -c . "$TREE_DIR/calls") -gt '"$2"' ]] || exit 1
fi'
    }
    # The name passes to another process before the leader asks for it.
    taken='if [[ "$3:$4" == join:*.test_* ]]; then
    "$REAL_SLEEP" 60 &
    "$real" "$1" "$2" join "$4" "$(cat "/proc/$!/winpid")" "$6"
    "$real" "$@"
    status=$?
    kill -KILL "$!"
    exit "$status"
fi'
    FAILED="1:FAIL  test_exit0.sh (exit 1)" UNDRAINED="1:FAIL  test_exit0.sh (cleanup incomplete)" PASSED="0:PASS  test_exit0.sh"
    faults=0
    # $1 = name, $2 = code of python3, $3 = the result, $4 = text in the output,
    # $5 = whether what the suite left is `gone`, still `there` or `unstarted`.
    fault_case() {
        faults=$((faults + 1))
        passed_run_of "$1" "$(python_bin "fault-$1" "$2")" --only exit0
        tree_survivors > /dev/null
        assert_eq "$rc:$lines" "$3" "T49 $1: the result"
        assert_contains "$out" "$4" "T49 $1: the output says so"
        assert_absent "$out" "$NO_ANCHOR" "T49 $1: control: the runner had found its anchor"
        case "$5" in
            gone) assert_eq "$left:$(tree_started | grep -c .)" "0:3" "T49 $1: what the suite left is gone" ;;
            there) assert_eq "$left" "3" "T49 $1: control: what the suite left did still run" ;;
            unstarted) assert_eq "$(tree_started)" "" "T49 $1: the suite did not start" ;;
        esac
    }
    fault_case join-refused "$(failing join 99)" "$FAILED" "not started: nothing would hold the processes" unstarted
    fault_case name-taken "$taken" "$FAILED" "cannot create job object" unstarted
    fault_case first-look-fails-twice "$(failing holds 2)" "$PASSED" "PASS" gone
    fault_case second-look-fails-twice "$(failing rows 2)" "$PASSED" "PASS" gone
    fault_case first-look-always-fails "$(failing holds 99)" "$UNDRAINED" "$note" there
    fault_case second-look-always-fails "$(failing rows 99)" "$UNDRAINED" "$note" there

    # Runs suite_anchor.py with a kernel32 whose function $1 is refused the native
    # process the suite left, the first $2 times.
    cat > "$TMPROOT/unreadable.py" <<'PY'
import ctypes, os, sys
from pathlib import Path
name, refusals, tool, *arguments = sys.argv[1:]
sys.path.insert(0, str(Path(tool).parent))
import suite_anchor
ACCESS_DENIED = 5
natives = Path(os.environ["TREE_DIR"], "natives")
unreadable = [int(line.split()[1].split("/")[0]) for line in natives.open()] if natives.exists() else []
library, refusals = suite_anchor.windows(), int(refusals)
function = getattr(library, name)
def refusing(*given):
    global refusals
    pid = given[2] if name == "OpenProcess" else library.GetProcessId(ctypes.c_void_p(given[0]))
    if refusals and pid in unreadable:
        refusals -= 1
        ctypes.set_last_error(ACCESS_DENIED)
        return 0
    return function(*given)
setattr(library, name, refusing)
suite_anchor.windows = lambda: library
sys.exit(suite_anchor.main(arguments))
PY
    unreadable() { echo 'case "$3" in holds|rows|settle) exec "$real" -B "'"$TMPROOT"'/unreadable.py" '"$1 $2"' "$2" "${@:3}" ;; esac'; }
    for call in OpenProcess GetExitCodeProcess GetProcessTimes; do
        fault_case "unreadable-$call" "$(unreadable "$call" 9999)" "$UNDRAINED" "$note" there
    done
    fault_case unreadable-twice "$(unreadable OpenProcess 2)" "$PASSED" "PASS" gone

    # A process of the suite has ended since the first look, and another process
    # has its Windows pid by the time the table is read.
    tree_env "$d" undrained-recycled
    start_bystander
    export RECYCLED
    RECYCLED=$(cat "/proc/$bystander/winpid")
    fault_case recycled 'if [[ " $* " == *" holds "*.test_* ]]; then
    "$real" "$@" || exit
    echo "$RECYCLED 1"
    exit
fi' "$PASSED" "PASS" gone
    end_bystander "T49 recycled:"

    # Each process of the chain, all native, waits to be told to hand over: then
    # it starts the next one and ends. The python3 below tells it between the two
    # looks of a reading, so that neither look holds a process that is in both.
    cat > "$TMPROOT/chain.py" <<'PY'
import os, subprocess, sys, time
from pathlib import Path
tests, number = sys.argv[1], int(sys.argv[2])
sys.path.insert(0, tests)
import suite_anchor
tree = Path(os.environ["TREE_DIR"])
with open(tree / "natives", "a", newline="\n") as stream:
    print(f"native {os.getpid()}/{suite_anchor.started(suite_anchor.windows(), os.getpid())}", file=stream)
(tree / f"chain.{number}").touch()
for _ in range(2400):
    if (tree / f"hand.{number}").exists():
        subprocess.Popen([sys.executable, "-B", __file__, tests, str(number + 1)], creationflags=0x8,
                         stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        break
    time.sleep(0.05)
PY
    export CHAIN_TOOL="$TMPROOT/chain.py" CHAIN_TESTS="$SCRIPT_DIR"
    handing_over() {  # $1 = how many readings meet a handover
        echo 'if [[ "$3" == rows && " $* " == *".test_handover"* ]]; then
    last=$(grep -c . "$TREE_DIR/natives")
    if [[ $last -le '"$1"' ]]; then
        : > "$TREE_DIR/hand.$last"
        for (( i = 0; i < 200; i++ )); do
            [[ ! -e "$TREE_DIR/chain.$((last + 1))" ]] || break
            "$REAL_SLEEP" 0.05
        done
        until [[ "$("$real" "$NATIVE_TOOL" running "$TREE_DIR/natives" | grep -c .)" -le 1 ]]; do "$REAL_SLEEP" 0.05; done
    fi
fi'
    }
    # Runs suite_anchor.py so that the process the chain has come to hands over
    # once the job has been listed, and ends before the list is looked at: at the
    # first $2 lists of each run, for as long as the chain has at most $1.
    cat > "$TMPROOT/listed.py" <<'PY'
import os, sys, time
from pathlib import Path
most, lists, tool, *arguments = sys.argv[1:]
sys.path.insert(0, str(Path(tool).parent))
import suite_anchor
tree, lists, listing = Path(os.environ["TREE_DIR"]), int(lists), suite_anchor.pids_in
def handing_over(library, job):
    global lists
    listed = listing(library, job)
    chain = (tree / "natives").read_text().splitlines()
    if lists and len(chain) <= int(most):
        lists -= 1
        pid, start = map(int, chain[-1].split()[1].split("/"))
        (tree / f"hand.{len(chain)}").touch()
        for _ in range(1000):
            if (tree / f"chain.{len(chain) + 1}").exists() and suite_anchor.started(library, pid) != start:
                break
            time.sleep(0.01)
    return listed
suite_anchor.pids_in, suite_anchor.LOOKS = handing_over, 3
sys.exit(suite_anchor.main(arguments))
PY
    listed_handing_over() {
        echo 'if [[ "$3" == rows && " $* " == *".test_handover"* ]]; then
    exec "$real" -B "'"$TMPROOT"'/listed.py" '"$1 $2"' "$2" "${@:3}"
fi'
    }
    # $1 = name, $2 = code of python3, $3 = the result, $4 = what is left
    handover_case() {
        faults=$((faults + 1))
        passed_run_of "handover-$1" "$(python_bin "fault-handover-$1" "$2")" --only handover
        last=$(tail -n 1 "$TREE_DIR/natives" | sed 's/^native //; s|/.*||')
        tree_survivors > /dev/null
        assert_eq "$rc:$lines" "$3" "T49 handover $1: the result"
        assert_eq "$left" "$4" "T49 handover $1: what is left of the chain"
    }
    handover_case 2 "$(handing_over 2)" "0:PASS  test_handover.sh" 0
    assert_eq "$(grep -c . "$TREE_DIR/natives")" "3" "T49 handover 2: control: two readings in a row met a handover"
    handover_case listed-2 "$(listed_handing_over 2 1)" "0:PASS  test_handover.sh" 0
    assert_eq "$(grep -c . "$TREE_DIR/natives")" "3" "T49 handover listed-2: control: two readings in a row met a handover"
    handover_case listed-always "$(listed_handing_over 99 99)" "1:FAIL  test_handover.sh (cleanup incomplete)" 1
    handover_case 99 "$(handing_over 99)" "1:FAIL  test_handover.sh (cleanup incomplete)" 1
    assert_contains "$(grep -A 9 'last seen' <<<"$out")" "      | $(printf '%7s' "$last") " \
        "T49 handover 99: the result block names the process that is left"

    faults=$((faults + 1))
    passed_run_of python "$TMPROOT" --only python
    assert_eq "$rc:$lines" "0:PASS  test_python.sh" "T49 a suite that ran python3 from its shell leaves nothing to report"

    job="fleet-test.${TMPROOT##*/}"
    job_tool() { python3 -B "$SCRIPT_DIR/suite_anchor.py" "$@"; }
    winpid_of() { cat "/proc/$1/winpid"; }
    job_pids() { job_tool holds "$job" | cut -d' ' -f1 | sort; }
    bash -c 'until [[ -e "$1.go" ]]; do "$REAL_SLEEP" 0.05; done
        for i in 1 2 3; do "$REAL_SLEEP" 60 & echo "$!" >> "$1.up"; done
        : > "$1.ready"
        wait' _ "$TMPROOT/members" &
    member=$!
    "$REAL_SLEEP" 60 &
    outsider=$!
    faults=$((faults + 1))
    job_tool holds "$job" 2>/dev/null && bad "T49 a job that cannot be opened is no reading" \
        || ok "T49 a job that cannot be opened is no reading"
    job_tool join "$job" "$(winpid_of "$member")" "$(winpid_of "$$")"
    : > "$TMPROOT/members.go"
    until [[ -e "$TMPROOT/members.ready" ]]; do sleep 0.05; done
    sleep 0.2
    members=$(for pid in "$member" $(cat "$TMPROOT/members.up"); do winpid_of "$pid"; done | sort)
    faults=$((faults + 1))
    small_room=$(python3 -B - "$SCRIPT_DIR" "$job" <<'PY' | cut -d' ' -f1 | sort
import sys
sys.path.insert(0, sys.argv[1])
import suite_anchor
suite_anchor.FIRST_ROOM = 1
suite_anchor.main(["holds", sys.argv[2]])
PY
    )
    assert_eq "$small_room" "$members" "T49 a job with more processes than the first query has room for is read whole"
    faults=$((faults + 1))
    # Windows pid 1 is one process in both looks and 4 two; 5 is in neither.
    placed=$(python3 -B - "$SCRIPT_DIR" "$TMPROOT/placed" <<'PY'
import sys
sys.path.insert(0, sys.argv[1])
import suite_anchor
sys.stdout.reconfigure(newline="\n")
late = suite_anchor.place([(10 + image, image) for image in range(1, 6)], sys.argv[2],
                          {1: 7, 2: 7, 4: 7, 6: 7, 7: 7}, {1: 7, 3: 7, 4: 8, 6: 7, 7: 8, 8: 7})
print("unsettled", *open(f"{sys.argv[2]}.unsettled").read().split())
print("late", *late)
PY
    )
    # 6 is one process in both looks, 7 two, and 8 came between them; none has a row.
    assert_eq "$placed" "11
unsettled 12 13 14
late 7 8" "T49 a row is the suite's only when one process had its Windows pid in both looks"
    faults=$((faults + 1))
    # The MSYS process with the row has ended. Process 2 was late already, and 3
    # and 5 have come since; 4, late too, has ended.
    settled=$(python3 -B - "$SCRIPT_DIR" "$TMPROOT/settled" <<'PY'
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import suite_anchor
sys.stdout.reconfigure(newline="\n")
files = sys.argv[2]
Path(f"{files}.before").write_text("1 7\n2 7\n4 7\n")
Path(f"{files}.late").write_text("w2\tw2/7\tx\nw4\tw4/7\tx\n")
Path(f"{files}.again").write_text("")
suite_anchor.held = lambda library, names: {2: 7, 3: 7, 5: 7}
suite_anchor.settle(files, [])
print("late", *sorted(line.split("\t")[1] for line in open(f"{files}.late")))
PY
    )
    assert_eq "$settled" "late w2/7 w3/7 w5/7" "T49 a second look keeps what was late and finds what came since"
    faults=$((faults + 1))
    # The first look missed every member, and named the outsider's Windows pid.
    marked=$(
        eval "$(sed -n '/^mark_members() {$/,/^}$/p' "$RUNNER")"
        ANCHOR_TOOL="$SCRIPT_DIR/suite_anchor.py" job_names=("$job")
        echo "$(winpid_of "$outsider") 1" > "$TMPROOT/look.before"
        "$REAL_PS" -e > "$TMPROOT/look.table"
        mark_members "$TMPROOT/look" 2>/dev/null | sort
    )
    assert_eq "$marked" "$({ echo "$member"; cat "$TMPROOT/members.up"; } | sort)" \
        "T49 a second look finds the members the first one missed, and no other process"
    faults=$((faults + 1))
    first=$(winpid_of "$(head -n 1 "$TMPROOT/members.up")")
    job_tool end "$(winpid_of "$outsider"),$first" "$job"
    for (( i = 0; i < 50; i++ )); do [[ "$(job_pids)" == *"$first"* ]] || break; sleep 0.05; done
    assert_eq "$(job_pids)" "$(grep -vFx "$first" <<<"$members")" "T49 a process in the job is ended"
    kill -0 "$outsider" 2>/dev/null && ok "T49 ... and one outside it is not" || bad "T49 ... and one outside it is not"
    kill -KILL "$outsider" "$member" $(cat "$TMPROOT/members.up") 2>/dev/null
    wait "$outsider" "$member" 2>/dev/null
    echo "T49: $faults cases"
fi

summarize "run_all.sh drain tests"
