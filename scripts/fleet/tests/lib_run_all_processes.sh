# Fixtures of the run_all.sh process suites: suites that leave processes a runner
# has to find, and readers for what still runs. Sourced after lib_run_all.sh,
# never executed; the name keeps it out of the test_*.sh glob.

# A suite that outlives TERM, as does its child, and whose grandchild heads a process group
# of its own. Each records its pid; the grandchild then signals ready. On TERM
# the child starts one process more, so a process table read after the first
# signal would show it.
write_tree_fixture() {  # $1 = sandbox dir
    local d="$1"
    mkdir "$d/fixture"
    cat > "$d/test_tree.sh" <<'EOF'
#!/usr/bin/env bash
echo "tree suite output"
echo "suite $$" >> "$TREE_DIR/pids"
trap : TERM
bash "$FIXTURE_DIR/tree-child" 2>/dev/null &
while kill -0 "$!" 2>/dev/null; do wait "$!"; done
EOF
    cat > "$d/fixture/tree-child" <<'EOF'
#!/usr/bin/env bash
echo "child $$" >> "$TREE_DIR/pids"
trap '[[ -e "$TREE_DIR/termed" ]] || { : > "$TREE_DIR/termed"; bash "$FIXTURE_DIR/tree-late" & }' TERM
[[ -z "${TREE_OWN_GROUP:-}" ]] || set -m
bash "$FIXTURE_DIR/tree-grandchild" &
set +m
for (( i = 0; i < 300; i++ )); do sleep 0.2; done
EOF
    cat > "$d/fixture/tree-grandchild" <<'EOF'
#!/usr/bin/env bash
echo "grandchild $$" >> "$TREE_DIR/pids"
: > "$TREE_DIR/ready"
sleep 60
exit
EOF
    cat > "$d/fixture/tree-late" <<'EOF'
#!/usr/bin/env bash
echo "late $$" >> "$TREE_DIR/pids"
sleep 120
exit
EOF
    # The deadline falls once the tree is up, however slow the host is.
    cat > "$d/fixture/sleep" <<'EOF'
#!/usr/bin/env bash
[[ "$1" == "$TREE_DEADLINE" ]] || exec "$REAL_SLEEP" "$@"
for (( i = 0; i < 1200; i++ )); do
    [[ ! -e "$TREE_DIR/ready" ]] || exit 0
    "$REAL_SLEEP" 0.05
done
EOF
    chmod +x "$d/fixture/sleep"
}
tree_env() {  # $1 = sandbox dir, $2 = the run's name
    local d="$1"
    export TREE_DIR="$TMPROOT/tree-$2" FIXTURE_DIR="$d/fixture" TREE_DEADLINE=3
    mkdir -p "$TREE_DIR/tmp"
    : > "$TREE_DIR/pids"
}
tree_pid() { sed -n "s/^$1 //p" "$TREE_DIR/pids" | head -n 1; }
tree_running() {
    local role pid
    while read -r role pid; do
        kill -0 "$pid" 2>/dev/null && echo "$role $pid"
    done < "$TREE_DIR/pids"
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
    while read -r role pid; do kill -KILL "$pid" 2>/dev/null; done <<<"$left"
}
start_bystander() {
    bash "$FIXTURE_DIR/tree-late" 2>/dev/null &
    bystander=$!
    until grep -q "^late $bystander$" "$TREE_DIR/pids"; do sleep 0.05; done
    : > "$TREE_DIR/pids"
}
end_bystander() {  # $1 = case label
    if kill -0 "$bystander" 2>/dev/null; then
        ok "$1 a process the runner did not start is left alone"
    else
        bad "$1 a process the runner did not start is left alone"
    fi
    pkill -KILL -P "$bystander" 2>/dev/null
    kill -KILL "$bystander" 2>/dev/null
    wait "$bystander" 2>/dev/null
}
export REAL_SLEEP
REAL_SLEEP=$(command -v sleep)
tree_repo=$(new_repo_sandbox tree)
write_tree_fixture "$tree_repo"
commit_sandbox "$tree_repo"
# A sandbox can refuse the process table; the runner then reports that and ends
# the suite by process group, so the fixture keeps to one group.
if { ps -ax -o pid= || ps -e || python3 -B "$SCRIPT_DIR/suite_anchor.py" table; } >/dev/null 2>&1; then
    export TREE_OWN_GROUP=1
else
    unset TREE_OWN_GROUP
fi

# Whether the runner has to find an anchor here. This asks nothing of the runner:
# one that stops finding its anchor then fails the cases that need it.
anchors_work() {
    case "$(uname -s)" in
        Linux|Darwin) return 0 ;;
        *) return 1 ;;
    esac
}
# The anchor the runner selects here, for the cases about one kind of anchor.
host_anchor=$(
    work="$TMPROOT/host-anchor" mark="fleet-test.host" PROG=host-anchor ANCHOR_TOOL="$SCRIPT_DIR/suite_anchor.py"
    mkdir "$work"
    for name in find_anchor mark_profile owner_works; do
        eval "$(sed -n "/^$name() {\$/,/^}/p" "$RUNNER")"
    done
    find_anchor
    echo "$anchor"
)
echo "EVIDENCE: the runner's process anchor on this host: $host_anchor"
# A process with neither link to its suite: it left the suite's group, and the
# Python that started it has ended. It is a system program with its output
# closed, so neither its environment nor its open files name the suite.
write_detach_fixture() {  # $1 = sandbox dir
    cat > "$1/test_detach.sh" <<'EOF'
#!/usr/bin/env bash
python3 - "$TREE_DIR/detached" <<'PY'
import subprocess, sys
child = subprocess.Popen(["sleep", "60"], start_new_session=True, stdin=subprocess.DEVNULL,
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
open(sys.argv[1], "w").write(str(child.pid))
PY
echo "detached $(cat "$TREE_DIR/detached")" >> "$TREE_DIR/pids"
: > "$TREE_DIR/ready"
sleep 60
EOF
    mkdir "$1/fixture"
    cp "$tree_repo/fixture/sleep" "$tree_repo/fixture/tree-late" "$1/fixture/"
}
