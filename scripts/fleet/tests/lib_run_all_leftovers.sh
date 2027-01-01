# Fixtures for a runner that cannot read the process table.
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
