#!/usr/bin/env bash
# fleet_start_resumed.sh <pane's worktree name> <epoch> <agent> [<argument>...]
#
# Resumes the interrupted session of a pane: dates it at <epoch> in its sidecar
# and becomes <agent>, which Bash finds and runs as on any command line. When it
# cannot be started, the sidecar gives the time of the launch before again.
# Exit status: that of <agent>, or Bash's for a command it cannot start, or 75
# when the resume cannot be dated, and then nothing is started.
#
# A process of its own, because a subshell always ends when its `exec` fails.
set -uo pipefail

pane=$1 now=$2
shift 2

# date_session <epoch> — prints the time of the last launch before.
date_session() {
    python3 "$(dirname "${BASH_SOURCE[0]}")/fleet_dispatch_scratch.py" resumed --agent "$pane" --now "$1" | tr -d '\r'
}

# An exported function is no program to become, and always starts.
start=exec
[[ "$(type -t "$1")" != function ]] || start=""
shopt -s execfail

if ! before=$(date_session "$now"); then
    echo "resume not recorded: $before" >&2
    # keep in sync with RESUME_UNRECORDED in fleet_dispatch_scratch.py
    exit 75
fi
# Nothing in between: a kill there would leave a resume dated that never started.
$start "$@"
rc=$?
[[ -n "$start" ]] || exit "$rc"
echo "$1 cannot be started" >&2
date_session "$before" >/dev/null || echo "its session still counts as resumed at $now" >&2
exit "$rc"
