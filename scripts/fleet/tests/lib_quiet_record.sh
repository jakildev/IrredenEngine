# Raises quiet-window records for a suite's own processes. Sourced, never executed.
#
# The helper is a native Python on Windows, so a bare Bash pid names no process
# to it there and it sweeps the record as ended. The owner token carries the
# Windows pid; it is empty on every other host.

_quiet_record_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)

# owner_token <pid> — the token of a process that is still running.
# An `exec` gives a process a new Windows pid, so read the token of a pid that
# has done its last one. The shared helpers turn on `set -e`, hence the child.
owner_token() {
    bash -c 'source "$1"; ir_owner_token_for_pid "$2"' \
        _ "$_quiet_record_root/engine/tools/lib/concurrency_helpers.sh" "$1"
}

# create_quiet_record <pid> <record-create option>... — a window owned by <pid>;
# its id on stdout.
create_quiet_record() {
    local pid="$1"
    shift
    python3 "$_quiet_record_root/engine/tools/lib/quiet_window.py" record-create \
        --pid "$pid" --owner-token "$(owner_token "$pid")" \
        --settle-cpu .25 --settle-sample .05 "$@" | tr -d '\r'
}
