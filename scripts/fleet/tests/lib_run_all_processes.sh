# Fixtures of the run_all.sh process suites: a suite that leaves processes a
# runner has to find. Sourced after lib_run_all.sh, never executed; the name
# keeps it out of the test_*.sh glob.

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
