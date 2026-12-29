#!/usr/bin/env bash
# fleet_start_resumed.sh <pane's worktree name> <epoch> <note> <agent> [<argument>...]
#
# Resumes the interrupted session of a pane: dates it at <epoch> in its sidecar
# and becomes <agent>, which Bash finds and runs as on any command line. When it
# cannot be started, the sidecar gives the time of the launch before again.
# When the resume cannot be dated, nothing is started and the file <note> is
# emptied: an agent may exit with any status, so the status cannot say it.
# Exit status: that of <agent>, or Bash's for a command it cannot start, or 1
# when the resume cannot be dated.
#
# A process of its own, because a subshell always ends when its `exec` fails.
set -uo pipefail

pane=$1 now=$2 note=$3
shift 3

helper="$(dirname "${BASH_SOURCE[0]}")/fleet_dispatch_scratch.py"
# date_session <epoch> — prints the time of the last launch before, then writes.
# Nothing may come after the write that can fail and is not taken back.
date_session() { python3 "$helper" resumed --agent "$pane" --now "$1"; }
take_back() {
    date_session "$before" >/dev/null || echo "its session still counts as resumed at $now" >&2
}

# An exported function is no program to become, and always starts.
start=exec
[[ "$(type -t "$1")" != function ]] || start=""
shopt -s execfail

if ! before=$(date_session "$now"); then
    echo "resume not recorded: ${before#*$'\n'}" >&2
    before=${before%%$'\n'*}
    # With the time printed, it may have failed after the write.
    [[ ! "$before" =~ ^[0-9]+$ ]] || take_back
    : > "$note"
    exit 1
fi
# Nothing in between: a kill there would leave a resume dated that never started.
$start "$@"
rc=$?
[[ -n "$start" ]] || exit "$rc"
echo "$1 cannot be started" >&2
take_back
exit "$rc"
