# Fixtures for processes that only the host's anchor ties to their suite, and
# the checks for what still runs. Sourced after the other lib_run_all files,
# never executed; the name keeps it out of the test_*.sh glob.
#
# $TREE_DIR/pids has a line `role pid` for each process a fixture started, in the
# numbers bash's `kill` takes. On native Windows $TREE_DIR/natives has the same
# for native programs that a native program started, which `kill` cannot name.

# Whether the runner has to find an anchor here. A macOS sandbox can allow a
# plain second one and refuse one with a `deny` rule, which the runner's mark
# needs.
anchors_work() {
    case "$(uname -s)" in
        Linux) return 0 ;;
        Darwin) sandbox-exec -p '(version 1)(allow default)(deny mach-lookup (global-name "fleet-test.probe"))' true 2>/dev/null ;;
        MINGW*|MSYS*|CYGWIN*) return 0 ;;
        *) return 1 ;;
    esac
}

export NATIVE_TOOL="" REAL_PS DETACH_TOOL="$TMPROOT/detach"
REAL_PS=$(command -v ps || echo false)
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) NATIVE_TOOL="$TMPROOT/native.py" ;; esac

# `start` leaves a native process whose native parent, this program, has ended,
# and adds it to the file as `native pid/start time`. `running` prints the lines
# of the file whose process still runs, and `end` ends those processes.
[[ -z "$NATIVE_TOOL" ]] || cat > "$NATIVE_TOOL" <<'PY'
import ctypes, subprocess, sys

library = ctypes.WinDLL("kernel32")
library.OpenProcess.restype = ctypes.c_void_p
TERMINATE, QUERY_LIMITED, STILL_ACTIVE, DETACHED_PROCESS = 0x1, 0x1000, 259, 0x8


def started(handle):
    code, times = ctypes.c_uint32(), [ctypes.c_uint64() for _ in range(4)]
    library.GetExitCodeProcess(ctypes.c_void_p(handle), ctypes.byref(code))
    library.GetProcessTimes(ctypes.c_void_p(handle), *map(ctypes.byref, times))
    return times[0].value if code.value == STILL_ACTIVE else None


verb, path = sys.argv[1:]
if verb == "start":
    child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(120)"],
                             creationflags=DETACHED_PROCESS, stdin=subprocess.DEVNULL,
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    with open(path, "a", newline="\n") as stream:
        print(f"native {child.pid}/{started(int(child._handle))}", file=stream)
    sys.exit()
sys.stdout.reconfigure(newline="\n")
for line in open(path):
    pid, start = line.split()[1].split("/")
    handle = library.OpenProcess(TERMINATE | QUERY_LIMITED, False, int(pid))
    if handle and started(handle) == int(start):
        if verb == "running":
            print(line.strip())
        else:
            library.TerminateProcess(ctypes.c_void_p(handle), 1)
PY

# Leaves a process with no link to its suite: it left the suite's group, and the
# Python that started it has ended. It is a system program with its output
# closed, so neither its environment nor its open files name the suite. On
# native Windows it leaves a native process as well.
cat > "$DETACH_TOOL" <<'EOF'
#!/usr/bin/env bash
python3 - "$TREE_DIR/detached.$$" <<'PY'
import subprocess, sys
child = subprocess.Popen(["sleep", "60"], start_new_session=True, stdin=subprocess.DEVNULL,
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
open(sys.argv[1], "w").write(str(child.pid))
PY
pid=$(cat "$TREE_DIR/detached.$$")
if [[ -n "$NATIVE_TOOL" ]]; then
    # Python has the Windows pid.
    winpid=$pid pid=""
    for (( i = 0; i < 200 && ${#pid} == 0; i++ )); do
        pid=$("$REAL_PS" -e | awk -v winpid="$winpid" '{ sub(/^[^0-9]*/, "") } $4 == winpid { print $1 }')
    done
    python3 "$NATIVE_TOOL" start "$TREE_DIR/natives"
fi
echo "detached $pid" >> "$TREE_DIR/pids"
EOF

# Prints a directory that goes in front of PATH. Its python3 first runs the shell
# code $2, which finds the verb of suite_anchor.py in $3 and the job it is given
# first in $4, and the real python3 in $real.
python_bin() {  # $1 = name
    local bin="$TMPROOT/$1"
    mkdir "$bin"
    printf '#!/usr/bin/env bash\nreal="%s"\n%s\nexec "$real" "$@"\n' "$(command -v python3)" "$2" > "$bin/python3"
    chmod +x "$bin/python3"
    echo "$bin"
}

write_detach_fixture() {  # $1 = sandbox dir
    cat > "$1/test_detach.sh" <<'EOF'
#!/usr/bin/env bash
bash "$DETACH_TOOL"
: > "$TREE_DIR/ready"
sleep 60
EOF
    mkdir "$1/fixture"
    cp "$tree_repo/fixture/sleep" "$tree_repo/fixture/tree-late" "$1/fixture/"
}

# Writes suite $1, which exits with status $2 and leaves $leftovers processes: a
# job, and where DETACH is set a process that lost its parent as well as the
# suite's group. OWN_GROUP gives the job a group of its own, so that it too has
# no link to the suite once the suite has ended.
write_leftover_suite() {
    cat > "$1" <<'EOF'
#!/usr/bin/env bash
[[ -z "$OWN_GROUP" ]] || set -m
sleep 60 &
echo "job $!" >> "$TREE_DIR/pids"
[[ -z "$DETACH" ]] || bash "$DETACH_TOOL"
disown -a
EOF
    echo "exit $2" >> "$1"
}
# By default a suite leaves what a runner on this host has to find.
DETACH="" OWN_GROUP="" leftovers=1
if anchors_work; then DETACH=1 OWN_GROUP=1 leftovers=2; fi
export DETACH OWN_GROUP

tree_started() {
    cat "$TREE_DIR/pids"
    [[ ! -e "$TREE_DIR/natives" ]] || cat "$TREE_DIR/natives"
}
tree_running() {
    local role pid
    while read -r role pid; do
        kill -0 "$pid" 2>/dev/null && echo "$role $pid"
    done < "$TREE_DIR/pids"
    [[ ! -e "$TREE_DIR/natives" ]] || python3 "$NATIVE_TOOL" running "$TREE_DIR/natives"
}
# Allows a second for the last exits, then prints what still runs and ends it:
# a subject that leaks must not leave the leak on this host.
tree_survivors() {
    local tries left role pid
    for (( tries = 0; tries < 20; tries++ )); do
        left=$(tree_running)
        [[ -n "$left" ]] || return 0
        sleep 0.05
    done
    echo "$left"
    while read -r role pid; do [[ "$role" == native ]] || kill -KILL "$pid" 2>/dev/null; done <<<"$left"
    [[ ! -e "$TREE_DIR/natives" ]] || python3 "$NATIVE_TOOL" end "$TREE_DIR/natives"
}
start_bystander() {
    bash "$FIXTURE_DIR/tree-late" 2>/dev/null &
    bystander=$!
    until grep -q "^late $bystander$" "$TREE_DIR/pids"; do sleep 0.05; done
    : > "$TREE_DIR/pids"
    [[ -z "$NATIVE_TOOL" ]] || python3 "$NATIVE_TOOL" start "$TREE_DIR/bystander"
}
end_bystander() {  # $1 = case label
    if kill -0 "$bystander" 2>/dev/null; then
        ok "$1 a process the runner did not start is left alone"
    else
        bad "$1 a process the runner did not start is left alone"
    fi
    if [[ -n "$NATIVE_TOOL" ]]; then
        assert_eq "$(python3 "$NATIVE_TOOL" running "$TREE_DIR/bystander")" "$(cat "$TREE_DIR/bystander")" \
            "$1 a native process the runner did not start is left alone"
        python3 "$NATIVE_TOOL" end "$TREE_DIR/bystander"
        # Git Bash has no pkill.
        kill -KILL $("$REAL_PS" -e | awk -v parent="$bystander" '{ sub(/^[^0-9]*/, "") } $2 == parent { print $1 }') 2>/dev/null
    else
        pkill -KILL -P "$bystander" 2>/dev/null
    fi
    kill -KILL "$bystander" 2>/dev/null
    wait "$bystander" 2>/dev/null
}
