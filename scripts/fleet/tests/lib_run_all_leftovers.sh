# Fixtures for what a suite leaves running, and for a runner that cannot see it.
# Sourced after lib_run_all_processes.sh, never executed; the name keeps it out
# of the test_*.sh glob.

# Prints a directory that goes in front of PATH. The `ps` in it runs the shell
# code $2, and `suite_anchor.py table`, the other way to the table, fails.
no_table_bin() {  # $1 = name, $2 = code of ps (default: fail)
    local bin="$TMPROOT/$1"
    mkdir "$bin"
    printf '#!/usr/bin/env bash\n%s\n' "${2:-exit 1}" > "$bin/ps"
    printf '#!/usr/bin/env bash\n[[ "${*: -1}" != table ]] || exit 1\nexec "%s" "$@"\n' \
        "$(command -v python3)" > "$bin/python3"
    chmod +x "$bin/ps" "$bin/python3"
    echo "$bin"
}

# Prints a directory that goes in front of PATH, with which the first $2 readings
# of the process table fail. $TREE_DIR/reads counts the readings.
late_table_bin() {  # $1 = name, $2 = count
    local bin
    bin=$(no_table_bin "$1" 'reads=$(cat "$TREE_DIR/reads" 2>/dev/null || echo 0)
[[ "$1" != -axww ]] || echo $((reads = reads + 1)) > "$TREE_DIR/reads"
[[ "$reads" -gt '"$2"' ]] || exit 1
exec "'"$(command -v ps || echo false)"'" "$@"')
    printf '#!/usr/bin/env bash\n[[ "${*: -1}" != table || $(cat "$TREE_DIR/reads") -gt %s ]] || exit 1\nexec "%s" "$@"\n' \
        "$2" "$(command -v python3)" > "$bin/python3"
    echo "$bin"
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
[[ -z "$DETACH" ]] || python3 - "$TREE_DIR/pids" <<'PY'
import subprocess, sys
child = subprocess.Popen(["sleep", "60"], start_new_session=True, stdin=subprocess.DEVNULL,
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
open(sys.argv[1], "a").write(f"detached {child.pid}\n")
PY
disown -a
EOF
    echo "exit $2" >> "$1"
}
# By default a suite leaves what a runner on this host has to find.
DETACH="" OWN_GROUP="" leftovers=1
if anchors_work; then DETACH=1 OWN_GROUP=1 leftovers=2; fi
export DETACH OWN_GROUP
