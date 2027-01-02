#!/usr/bin/env bash
# run_all.sh — run every fleet test suite in this directory once.
#
# These suites are not CMake tests, so `ctest` never sees them; this runner
# and the `fleet-tests.yml` workflow that calls it are the only things that
# execute them. Keep that workflow wired — an unexecuted suite goes red
# silently and stays that way.
#
# Discovery is by glob, so a new suite is picked up with no registration
# step. lib_assert.sh is deliberately named outside the test_* pattern and
# is therefore skipped (it is sourced, never executed).
#
# Each suite runs in its own process with the tests directory as cwd —
# matching how the suites are run by hand — and is timeout-guarded by this
# script, so one hung suite cannot wedge CI on a host with no `timeout`. A `RUN`
# line is printed immediately before each suite starts, so a hang is
# diagnosable from which suite's result line never follows. The result block of
# a suite killed at its deadline opens with the processes it was running then,
# read before the first signal went out. Suites are
# hermetic by the authoring rules (no live GitHub, no live ~/.fleet), so
# this is safe to run unattended.
#
# The pane's own FLEET_* exports are removed from every suite's environment.
# fleet-dispatch-wrap exports them into each dispatched pane, and a subject
# that reads one would otherwise verdict on the pane instead of the fixture:
# green in CI, red only for the agents who run the suites most. The name set
# is read from the wrapper, so a new export is scrubbed with no edit here.
# FLEET_ENGINE_ROOT and FLEET_GAME_ROOT are scrubbed too, wrapper or not: a
# subject that mutates the clone they name (fleet-rebase's scratch worktree)
# would otherwise reach a live clone from a suite that pinned only HOME.
# So is GitHub CLI accounting (fleet_github.py's FLEET_GH_* names and the
# exported `gh` function): with it live, a subject's gh call would write an
# event into the fleet's real event root. Accounting suites opt back in with a
# temp root.
#
# Every suite also starts with USERPROFILE on an empty directory. A
# native-Windows program takes `~` from it and ignores the HOME a suite pins,
# so the caller's value would let a subject read and write the host's real
# home while its suite passes. A suite that leaves a file in that directory
# fails as a profile write, whatever it exited with; directories alone do not
# count. A suite that sets its own USERPROFILE is unaffected.
#
# With `--jobs` above one, each worker runs its suites in its own clone of the
# commit under test, so a suite that changes its checkout is named exactly and
# cannot reach a suite beside it. The clones hold committed files only, so a
# dirty checkout is refused. The suites in serial_suites.txt run one at a time
# after the others. A suite that changes its checkout stops the run: no further
# suite starts, and the ones already running finish and report.
#
# Usage:
#   run_all.sh [--only <substring>] [--tier <name>] [--suites <file>] [--list]
#              [--jobs <count>] [--check-reads] [--timeout <seconds>]
#
# Options:
#   --only <substring>  Run only suites whose filename contains <substring>.
#   --tier <name>       Run the suites in tier_<name>.txt. The fast tier uses
#                       a 30s timeout (90s on native Windows).
#   --suites <file>     Run the suites <file> names, one filename per line. A
#                       name that is not a discovered suite is an error.
#   --jobs <count>      Run up to <count> suites at once (default 1). Above one,
#                       the log also gives the core and worker counts, each
#                       suite's wall time and the total, and every default
#                       timeout is doubled.
#   --check-reads       Fail a suite that opens a file fleet_test_selection.py
#                       would not have picked that suite for. Needs --jobs
#                       above one, and a filesystem that records access times.
#   --list              Print the discovered suite list; run nothing.
#   --timeout <secs>    Per-suite timeout (default 120; 360 on native
#                       Windows), at most 999999. 0 disables. An explicit
#                       value is literal on every host.
#   -h, --help          Show this help.
#
# A suite that cannot find its subject under test should print
# "SKIP: <reason>" to stderr and exit 3 — that is the shared skip status
# this runner recognizes. Do not `exit 0` from a guard that never actually
# exercised the subject; that counts as an unverified PASS.
#
# A passing suite's output is dropped, except lines it starts with
# "EVIDENCE: ", which are echoed under its PASS line so a measurement it must
# show (a race count, the runner's tool versions) reaches the CI log.
#
# A suite slot wait expires with status 75 before any suite runs.
# Exit status:
#   0  every selected suite passed or was skipped (or --list / --help)
#   1  at least one suite failed, timed out or could not be shown to have left
#      no process running, or none matched --only
#   2  usage error
#   129, 130, 143  stopped by HUP, INT or TERM, its running suites included
#
# Source of truth: scripts/fleet/tests/run_all.sh in the engine repo.
set -uo pipefail

PROG=$(basename "$0")
TESTS_DIR=$(cd "$(dirname "$0")" && pwd)

only=""
tier=""
suites_file=""
list_only=0
jobs=1
check_reads=0
per_timeout=""

# `env -u` arguments naming the clone roots and every FLEET_* variable the
# dispatch wrapper assigns.
scrub_args=(-u FLEET_ENGINE_ROOT -u FLEET_GAME_ROOT -u FLEET_GH_IDENTITY)
dispatch_wrap="$TESTS_DIR/../fleet-dispatch-wrap"
if [[ -f "$dispatch_wrap" ]]; then
    while IFS= read -r scrub_name; do
        [[ -n "$scrub_name" ]] && scrub_args+=(-u "$scrub_name")
    done < <(grep -oE '(^|[^A-Za-z0-9_])FLEET_[A-Z0-9_]+=' "$dispatch_wrap" \
                 | sed -E 's/^[^F]*//; s/=$//' | sort -u)
fi
scrub_args+=(-u 'BASH_FUNC_gh%%')
# A Python that starts in the C locale exports these to the program it becomes.
for scrub_name in LC_CTYPE __CF_USER_TEXT_ENCODING; do
    [[ -n "${!scrub_name+set}" ]] || scrub_args+=(-u "$scrub_name")
done
gh_accounting="$TESTS_DIR/../fleet_github.py"
if [[ -f "$gh_accounting" ]]; then
    while IFS= read -r scrub_name; do
        [[ -n "$scrub_name" ]] && scrub_args+=(-u "$scrub_name")
    done < <(grep -oE '^ENV_[A-Z_]+ = "FLEET_GH_[A-Z0-9_]+"' "$gh_accounting" \
                 | sed -E 's/^[^"]*"//; s/"$//' | sort -u)
fi

die_usage() {
    echo "$PROG: $1" >&2
    echo "usage: $PROG [--only <substring>] [--tier <name>] [--suites <file>] [--list] [--jobs <count>] [--check-reads] [--timeout <seconds>]" >&2
    exit 2
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --only)     [[ $# -ge 2 && -n "$2" ]] || die_usage "--only needs a value"; only="$2"; shift 2 ;;
        --only=*)   only="${1#--only=}"; [[ -n "$only" ]] || die_usage "--only needs a value"; shift ;;
        --tier)     [[ $# -ge 2 && -n "$2" ]] || die_usage "--tier needs a value"; tier="$2"; shift 2 ;;
        --tier=*)   tier="${1#--tier=}"; [[ -n "$tier" ]] || die_usage "--tier needs a value"; shift ;;
        --suites)   [[ $# -ge 2 && -n "$2" ]] || die_usage "--suites needs a value"; suites_file="$2"; shift 2 ;;
        --suites=*) suites_file="${1#--suites=}"; [[ -n "$suites_file" ]] || die_usage "--suites needs a value"; shift ;;
        --jobs)     [[ $# -ge 2 && -n "$2" ]] || die_usage "--jobs needs a value"; jobs="$2"; shift 2 ;;
        --jobs=*)   jobs="${1#--jobs=}"; [[ -n "$jobs" ]] || die_usage "--jobs needs a value"; shift ;;
        --check-reads) check_reads=1; shift ;;
        --timeout)  [[ $# -ge 2 && -n "$2" ]] || die_usage "--timeout needs a value"; per_timeout="$2"; shift 2 ;;
        --timeout=*) per_timeout="${1#--timeout=}"; [[ -n "$per_timeout" ]] || die_usage "--timeout needs a value"; shift ;;
        --list)     list_only=1; shift ;;
        # Print the header block by *shape* (every comment line after the
        # shebang, stopping at the first line of code) rather than a fixed
        # line range — a range silently slices the wrong text the moment the
        # header grows or shrinks.
        -h|--help)  awk 'NR>1 && !/^#/{exit} NR>1{sub(/^# ?/, ""); print}' "$0"; exit 0 ;;
        *)          die_usage "unknown argument '$1'" ;;
    esac
done

[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || die_usage "--jobs takes a whole number above zero"
[[ "$check_reads" -eq 0 || "$jobs" -gt 1 ]] || die_usage "--check-reads needs --jobs above one"

if [[ -z "$per_timeout" ]]; then
    # Native Windows (MSYS2 / Git-for-Windows) spends over half of a suite's
    # wall time on process spawn, so its slowest suite needs ~165s there
    # against well under 120s elsewhere. The cost: a genuinely hung suite
    # there holds the run a full 360s before it is killed.
    # Host detection mirrors fleet-claim's derive_host / host_from_uname and
    # fleet_task_class.py's _current_host, FLEET_TEST_HOST override included.
    case "${FLEET_TEST_HOST:-$(uname -s 2>/dev/null)}:$tier" in
        windows:fast|MINGW*:fast|MSYS*:fast|CYGWIN*:fast|Windows*:fast)
            per_timeout=90; timeout_source="fast tier Windows default" ;;
        *:fast) per_timeout=30; timeout_source="fast tier default" ;;
        windows:*|MINGW*:*|MSYS*:*|CYGWIN*:*|Windows*:*)
            per_timeout=360; timeout_source="windows host default" ;;
        *) per_timeout=120; timeout_source="default" ;;
    esac
    # Suites running beside others get less of the host each.
    if [[ "$jobs" -gt 1 ]]; then
        per_timeout=$((per_timeout * 2)); timeout_source="$timeout_source, doubled for --jobs"
    fi
else
    timeout_source="--timeout"
fi
# Leading zeros go: bash arithmetic would read the value as octal.
[[ "$per_timeout" =~ ^0*([0-9]{1,6})$ ]] || die_usage "--timeout takes whole seconds, 0 to 999999"
per_timeout=${BASH_REMATCH[1]}

discovered_suites=()
for f in "$TESTS_DIR"/test_*.sh "$TESTS_DIR"/test_*.py; do
    [[ -f "$f" ]] || continue                       # unmatched glob
    discovered_suites+=("$f")
done

is_discovered() {  # $1 = suite filename
    local discovered
    for discovered in ${discovered_suites[@]+"${discovered_suites[@]}"}; do
        [[ "${discovered##*/}" != "$1" ]] || return 0
    done
    return 1
}

# Reads the suite names in file $2 into manifest_entries. $1 names the file in
# errors. `#` starts a comment.
manifest_entries=()
read_manifest() {
    local entry seen_entry
    manifest_entries=()
    while IFS= read -r entry || [[ -n "$entry" ]]; do
        entry="${entry%%#*}"
        entry=$(printf '%s' "$entry" | sed -E 's/^[[:space:]]+//; s/[[:space:]]+$//')
        [[ -n "$entry" ]] || continue
        for seen_entry in ${manifest_entries[@]+"${manifest_entries[@]}"}; do
            [[ "$seen_entry" != "$entry" ]] || die_usage "$1 contains duplicate suite '$entry'"
        done
        is_discovered "$entry" || die_usage "$1 names undiscovered suite '$entry'"
        manifest_entries+=("$entry")
    done < "$2"
    [[ ${#manifest_entries[@]} -gt 0 ]] || die_usage "$1 manifest is empty"
}

tier_entries=()
if [[ -n "$tier" ]]; then
    tier_manifest="$TESTS_DIR/tier_${tier}.txt"
    [[ -f "$tier_manifest" ]] || die_usage "unknown tier '$tier': $tier_manifest is missing"
    read_manifest "tier '$tier'" "$tier_manifest"
    tier_entries=(${manifest_entries[@]+"${manifest_entries[@]}"})
fi

named_entries=()
if [[ -n "$suites_file" ]]; then
    [[ -f "$suites_file" ]] || die_usage "--suites file '$suites_file' is missing"
    read_manifest "--suites file '$suites_file'" "$suites_file"
    named_entries=(${manifest_entries[@]+"${manifest_entries[@]}"})
fi

# serial_suites.txt: a suite filename, then the reason it cannot run beside
# others, one per line.
serial_entries=()
serial_manifest="$TESTS_DIR/serial_suites.txt"
if [[ "$jobs" -gt 1 && -f "$serial_manifest" ]]; then
    while read -r serial_entry serial_reason || [[ -n "$serial_entry" ]]; do
        [[ -n "$serial_entry" && "$serial_entry" != \#* ]] || continue
        is_discovered "$serial_entry" || die_usage \
            "serial_suites.txt names undiscovered suite '$serial_entry'"
        [[ -n "$serial_reason" ]] || die_usage \
            "serial_suites.txt gives no reason for '$serial_entry'"
        serial_entries+=("$serial_entry")
    done < "$serial_manifest"
fi

is_listed() {  # $1 = suite filename, rest = list
    local wanted="$1" entry
    shift
    for entry in "$@"; do
        [[ "$entry" != "$wanted" ]] || return 0
    done
    return 1
}

suites=()
for f in ${discovered_suites[@]+"${discovered_suites[@]}"}; do
    name=$(basename "$f")
    [[ -n "$only" && "$name" != *"$only"* ]] && continue
    [[ -z "$tier" ]] || is_listed "$name" "${tier_entries[@]}" || continue
    [[ -z "$suites_file" ]] || is_listed "$name" "${named_entries[@]}" || continue
    suites+=("$f")
done

if [[ ${#suites[@]} -eq 0 ]]; then
    echo "$PROG: no suites matched${only:+ --only '$only'}" >&2
    exit 1
fi

if [[ "$list_only" -eq 1 ]]; then
    for f in "${suites[@]}"; do basename "$f"; done
    exit 0
fi

# --- Owning a suite's processes ---------------------------------------------
#
# A suite runs under a leader: a subshell of this runner that heads a process
# group of its own and stays in it until the suite has ended. While the leader
# lives, the group's number cannot pass to another group, so the leader ends
# whatever the suite left in it with `kill -KILL 0` and names no number. A
# leader that did not get its own group would hit the runner's with that call,
# so signal_group looks for the group first.
#
# Every other shell here signals a group by number only while the group's head
# is its own running child: see signal_jobs. So a stop goes down from the runner
# to its workers, from a worker to its leader or to the shell that holds a suite
# slot for it, and from that shell to its leader.
#
# A suite can also start processes in other groups (`set -m`, `setsid`). The
# runner finds them in the process table. A process is the suite's when it is
# linked to the suite's leader in at least one of these ways:
#   - its parent is the leader, or a process already linked;
#   - its group is headed by the leader, or by a process already linked, which
#     may have ended since: a group keeps its number while it has a member;
#   - an earlier reading listed it, by its pid together with its start time, so
#     a number that has passed to another process is not taken for the suite's;
#   - the host's anchor names it: see find_anchor.
# The runner ends every linked process at the deadline, at a stop and when the
# suite ends by itself, and signals nothing else.
#
# With an anchor, every process a suite started is linked. With none (a macOS
# sandbox that allows no second one inside it, or a host where the look for one
# failed), a process that left the suite's group and lost its parent before a
# reading listed it is not linked: it is not signalled, and can outlive the
# suite. The run says so before its first suite.
#
# On native Windows a suite can also start processes that MSYS does not know: a
# native program started by a native program. Only the suite's job object names
# those. Their rows start with `w` and the Windows pid, which bash's `kill` is
# never given. They cannot receive a TERM, and are ended at the KILL, or as soon
# as nothing that can receive one is left.
#
# A leader ends what its suite left running before it ends itself: once it is
# gone, nothing ties those processes to this run. A suite whose leader could not
# show that no linked process was left has failed, whatever its own exit status.

# Reads the process table once and writes one row per process the caller owns
# to file $2: pid, tab, pid/start time, tab, the line shown to a reader. $1 is
# `shell` for everything below the calling shell, or `parent` for everything
# below the calling shell's parent, leaving the caller out. $3 is the mark of
# the suite, or of the run for `shell`.
# File $2.seen keeps every process a call has shown, by pid/start time, and
# $2.groups the groups that owned processes headed and that still have a member.
# What they name stays owned when its parent or its group's head has ended. For
# `shell` so does what the files of any suite name, whose leader may have ended
# that parent.
# For `shell`, the runner's own shells get no row: a pid in $work/held that is a
# child of the runner, or of another such shell. Any other process with such a
# number got it after a leader or a worker ended, and is shown.
# With job objects, $2.late gets rows for the processes that joined one while the
# table was read: the caller owns more than $2 says.
# Fails when the table cannot be read within five seconds (ten with job objects,
# which take at least two starts of Python), or when it leaves out a process or a
# group of those files that still exists.
owned_processes() (
    tries=0 most=100
    rm -f "$2.done" "$2.late"
    [[ "$anchor" != job ]] || { most=200; suite_jobs "$1" "$3"; }
    # The body is a subshell, and leaves itself and all it starts out: a process
    # the caller started to wait for the reading would be in every reading.
    sh -c 'echo "$PPID"' > "$2.reader"
    # A pipe nothing is written to, for the wait below. Not $work/hold: two shells
    # that open one pipe at the same time can block each other for good on MSYS.
    [[ "$anchor" != job ]] || { rm -f "$2.pause"; mkfifo "$2.pause"; }
    (
        # No other command of this reading runs beside the two looks at the jobs,
        # where it would be taken for the suite's.
        if [[ "$anchor" == job ]] && ! python3 -B "$ANCHOR_TOOL" holds \
            ${job_names[@]+"${job_names[@]}"} > "$2.before"; then
            echo unread > "$2.done"
            exit
        fi
        # MSYS ps has no -o. Its `-e` rows lead with the pid, the parent pid and
        # the group, after a state letter on some, and give no elapsed time.
        # A macOS sandbox can refuse ps, which is set-uid, and still let a
        # process read the table itself.
        if [[ "${independent:-0}" == 1 && ( "$OSTYPE" == msys* || "$OSTYPE" == cygwin* ) ]]; then
            # MSYS ps accepts one pid per query. The full list supplies
            # parentage and includes the reader itself.
            LC_ALL=C ps -e > "$2.table" || { echo unread > "$2.done"; exit; }
            while IFS=/ read -r pid _; do
                LC_ALL=C ps -p "$pid" >> "$2.table"
            done < "$2.seen"
            form=msys
        elif [[ "${independent:-0}" == 1 ]]; then
            # Bypass the enumeration that omitted a live identity. A fresh
            # table still goes through the same pid/start and group checks.
            if ! LC_ALL=C python3 -B "$ANCHOR_TOOL" resample < "$2.seen" > "$2.table"; then
                echo unread > "$2.done"
                exit
            fi
            form=posix
        elif LC_ALL=C ps -axww -o pid=,ppid=,pgid=,stat=,etime=,lstart=,command= > "$2.table"; then
            form=posix
        elif LC_ALL=C ps -e > "$2.table"; then
            form=msys
        elif LC_ALL=C python3 -B "$ANCHOR_TOOL" table > "$2.table"; then
            form=posix
        else
            echo unread > "$2.done"
            exit
        fi
        : > "$2.marked"
        if [[ "$anchor" == mark ]] && ! awk '{ print $1 }' "$2.table" \
            | python3 -B "$ANCHOR_TOOL" marked "$3" > "$2.marked"; then
            echo unread > "$2.done"
            exit
        fi
        if [[ "$anchor" == job ]] && ! mark_members "$2" > "$2.marked"; then
            echo unread > "$2.done"
            exit
        fi
        touch "$2.seen" "$2.groups"
        # Read after the table: a leader publishes both before it signals, so a
        # parent this table no longer shows had its children listed by now.
        seen=("$2.seen") groups=("$2.groups")
        [[ "$1" != shell ]] || seen+=("$work"/owned/*/rows.seen) groups+=("$work"/owned/*/rows.groups)
        cat "${seen[@]}" > "$2.known"
        cat "${groups[@]}" > "$2.headed"
        # A group number alone proves nothing once its head has gone. A
        # previously unseen member can still be tied to the live leader by
        # its private session. No process can join another session.
        if [[ -s "$2.headed" && "$anchor" == none && "$form" == posix ]]; then
            if ! LC_ALL=C python3 -B "$ANCHOR_TOOL" members "$2.headed" < "$2.table" >> "$2.marked"; then
                echo unread > "$2.done"
                exit
            fi
        fi
        if ! LC_ALL=C awk -v form="$form" -v scope="$1" -v runner="$$" -v held_pids="$([[ "$1" != shell ]] || ls "$work/held" | tr '\n' ' ')" \
            -v seen_file="$2.seen.new" -v groups_file="$2.groups.new" -v absent_file="$2.absent" '
            BEGIN { split(held_pids, list); for (i in list) held[list[i]] = 1 }
            FILENAME == ARGV[1] { reader = $1; next }
            FILENAME == ARGV[2] {
                if (NF == 1) marked[$1] = 1
                else session[$1] = $2
                next
            }
            FILENAME == ARGV[3] { known[$1] = 1; next }
            FILENAME == ARGV[4] { headed[$1] = 1; next }
            {
                sub(/^[^0-9]*/, "")
                if ($1 !~ /^[0-9]+$/ || $2 !~ /^[0-9]+$/) next
                pid = $1
                if (!(pid in parent)) order[++count] = pid
                parent[pid] = $2; group[pid] = $3
                if (form == "posix") {
                    ended[pid] = ($4 ~ /^Z/); elapsed[pid] = $5
                    started = $6 "_" $7 "_" $8 "_" $9 "_" $10; lead = 10
                } else {
                    lead = ($7 ~ /:/) ? 7 : 8
                    started = (lead == 7) ? $7 : $7 "_" $8
                    elapsed[pid] = "since " started
                }
                key[pid] = pid "/" started
                for (i = 0; i < lead; i++) sub(/^[ \t]*[^ \t]+/, "")
                sub(/^[ \t]+/, "")
                gsub(/[^ -~]/, "?")
                command[pid] = substr($0, 1, 300)
            }
            function leave_out(p,   i) {
                left_out[p] = 1
                for (i = 1; i <= count; i++)
                    if (parent[order[i]] == p && !(order[i] in left_out)) leave_out(order[i])
            }
            function is_held(p) {
                return (p in held) && (parent[p] == runner || is_held(parent[p]))
            }
            # MSYS ps shows the program alone.
            function arguments_of(p,   file, word, line, separator) {
                file = "/proc/" p "/cmdline"; separator = RS; RS = "\0"
                while ((getline word < file) > 0) line = line (line == "" ? "" : " ") word
                close(file); RS = separator
                gsub(/[^ -~]/, "?", line)
                return (line == "") ? command[p] : substr(line, 1, 300)
            }
            function show(p, depth,   i) {
                shown[p] = 1
                if (form == "msys" && !is_held(p)) command[p] = arguments_of(p)
                if (!ended[p] && !is_held(p))
                    printf "%s\t%s\t%7s %7s %11s  %*s%s\n", p, key[p], p, parent[p], elapsed[p], depth * 2, "", command[p]
                for (i = 1; i <= count; i++)
                    if (parent[order[i]] == p && (order[i] in owned) && !(order[i] in shown)) show(order[i], depth + 1)
            }
            END {
                caller = parent[reader]
                root = (scope == "parent") ? parent[caller] : caller
                if (root == "" || root + 0 <= 1) exit 1
                leave_out(scope == "parent" ? caller : reader)
                # A leader heads a group of its own. The runner does only when it
                # was started that way, and the group then holds processes it
                # did not start.
                if (scope == "parent") heads[root] = 1
                for (p in session)
                    if (scope == "parent" ? session[p] == root : is_held(session[p])) marked[p] = 1
                for (g in headed) if (g in parent) delete headed[g]
                # A surviving member witnesses continuity across the loss of
                # the head. A replacement head invalidates that history.
                for (p in parent)
                    if ((group[p] in headed) && ((key[p] in known) || (p in marked))) heads[group[p]] = 1
                do {
                    grew = 0
                    for (i = 1; i <= count; i++) {
                        p = order[i]
                        if ((p in owned) || (p in left_out) || p == root || p == runner) continue
                        if (parent[p] == root || (parent[p] in owned) || (group[p] in heads) || (p in marked) || (key[p] in known)) {
                            owned[p] = heads[p] = 1; grew = 1
                        }
                    }
                } while (grew)
                for (i = 1; i <= count; i++)
                    if ((order[i] in owned) && !(parent[order[i]] in owned)) show(order[i], 0)
                for (i = 1; i <= count; i++)
                    if ((order[i] in owned) && !(order[i] in shown)) show(order[i], 0)
                for (i = 1; i <= count; i++) {
                    p = order[i]; has_member[group[p]] = 1
                    if (!(p in owned)) continue
                    if (!is_held(p)) known[key[p]] = 1
                    if (group[p] in heads) headed[group[p]] = 1
                }
                printf "" > seen_file; printf "" > groups_file; printf "" > absent_file
                for (k in known) {
                    print k > seen_file
                    split(k, identity, "/")
                    if (!(identity[1] in parent)) print identity[1] > absent_file
                }
                for (g in headed) {
                    if (!(g in has_member)) print "-" g > absent_file
                    else if (g in heads) print g > groups_file
                }
            }' "$2.reader" "$2.marked" "$2.known" "$2.headed" "$2.table" > "$2.new"; then
            echo unread > "$2.done"
            exit
        fi
        [[ "$anchor" != job ]] || cat "$2.native" >> "$2.new"
        # What exists and is not in the table was left out of it.
        complete=1
        while read -r id; do
            kill -0 -- "$id" || continue
            complete=0
            [[ "$id" != -* ]] || echo "${id#-}" >> "$2.groups.new"
        done < "$2.absent"
        mv -f "$2.seen.new" "$2.seen" && mv -f "$2.groups.new" "$2.groups" \
            && [[ "$complete" -eq 1 ]] && mv -f "$2.new" "$2" && echo read > "$2.done" || echo unread > "$2.done"
    ) </dev/null >/dev/null 2>&1 &
    reader=$!
    # A `sleep` would be in the job, and late in every reading.
    pause=(sleep 0.05)
    [[ "$anchor" != job ]] || { exec 3<> "$2.pause" && pause=(read -r -t 0.05 -u 3 _); } 2>/dev/null
    while [[ ! -s "$2.done" && $tries -lt $most ]]; do
        tries=$((tries + 1))
        "${pause[@]}"
    done
    if [[ ! -s "$2.done" ]]; then
        kill -KILL "$reader" 2>/dev/null
        exit 1
    fi
    [[ "$(cat "$2.done")" == read ]]
)

# Prints the pids in $1.table whose process is in one of job_names, and writes
# $1.native and $1.late. It looks again at a pid that the jobs cannot place, for
# as long as the reading is given.
mark_members() {
    local pid winpid
    python3 -B "$ANCHOR_TOOL" rows "$1" ${job_names[@]+"${job_names[@]}"} || return 1
    while [[ -s "$1.unsettled" ]]; do
        # Moved before the pids are read. A lister that outlived its own reading
        # can write this file too, and its list is then still the earlier one.
        mv -f "$1.now" "$1.before" || return 1
        # A process that has ended has no such file. The jobs are still looked at
        # once more, for what it may have started.
        while read -r pid; do
            read -r winpid < "/proc/$pid/winpid" && echo "$pid $winpid"
        done < "$1.unsettled" > "$1.again"
        python3 -B "$ANCHOR_TOOL" settle "$1" ${job_names[@]+"${job_names[@]}"} || return 1
    done
}

# Sets job_names to the job objects that hold what scope $1 owns: the one named
# by mark $2, or for `shell` those of every suite whose leader joined one.
suite_jobs() {
    local joined
    job_names=("$2")
    [[ "$1" == shell ]] || return 0
    job_names=()
    for joined in "$work"/owned/*/joined; do
        [[ -e "$joined" ]] || continue
        joined=${joined%/joined}
        job_names+=("$2.${joined##*/}")
    done
}

# Ends the processes in rows file $2 that MSYS does not know, for scope $1 and
# mark $3.
end_native() {
    local pids
    local -a job_names
    pids=$(sed -n 's/^w\([0-9]*\).*/\1/p' "$2" | tr '\n' ',')
    [[ -n "$pids" ]] || return 0
    suite_jobs "$1" "$3"
    python3 -B "$ANCHOR_TOOL" end "${pids%,}" ${job_names[@]+"${job_names[@]}"} 2>/dev/null
}

# Ends the processes in rows file $2, which owned_processes has just read for
# scope $1 and mark $3: TERM, then KILL for what still runs after $4 seconds.
# Returns 1 when a process is left, and 2 when the table can no longer be read.
end_owned() {
    local signal=TERM deadline=$((SECONDS + $4)) kills=0 late=0 empty=0 pids now
    while :; do
        if [[ -s "$2" ]]; then
            empty=0
            pids=$(cut -f1 "$2" | grep -v '^w')
            # No time is given when no process is left that can receive a TERM.
            now=$signal
            [[ -n "$pids" ]] || now=KILL
            if [[ "$now" == KILL ]]; then
                [[ $kills -lt 20 ]] || return 1
                kills=$((kills + 1))
                [[ "${anchor:-}" != job ]] || end_native "$1" "$2" "$3"
            fi
            [[ "$now" == sent || -z "$pids" ]] || kill "-$now" $pids 2>/dev/null
            [[ "$now" != TERM ]] || signal=sent
        elif [[ -s "$2.late" ]]; then
            # What is there now has a row in the next reading, unless it starts
            # another process and ends by then. That can go on without end.
            empty=0
            [[ $late -lt 20 ]] || return 1
            late=$((late + 1))
        else
            # A process that starts another and ends while the table is being
            # read can leave both out of that reading, so one empty reading
            # proves nothing.
            empty=$((empty + 1))
            [[ $empty -lt 2 ]] || return 0
        fi
        sleep 0.1
        [[ $SECONDS -lt $deadline ]] || signal=KILL
        owned_processes "$1" "$2" "$3" || return 2
    done
}

# Reads what the caller owns and ends it, with the arguments and the status of
# end_owned. File $5, when given, gets the lines of the first reading. A reading
# that fails is made again, up to three in all: on a loaded host one can take
# longer than it is given, and once the anchors are gone nothing can be found.
end_linked() {
    local tries rc independent=0
    for tries in 1 2 3; do
        owned_processes "$1" "$2" "$3" || continue
        [[ -z "${5:-}" || -e "$5" ]] || cut -f3 "$2" > "$5"
        end_owned "$1" "$2" "$3" "$4"
        rc=$?
        [[ "$rc" -eq 2 ]] || return "$rc"
    done
    # A partial table cannot certify cleanup. Still end independently
    # verified survivors before giving up the leader.
    if [[ -s "$2.seen" ]]; then
        independent=1
        if owned_processes "$1" "$2" "$3"; then
            end_owned "$1" "$2" "$3" 0
        fi
    fi
    return 2
}

# Sends signal $1 to the whole group of the leader that runs this, the caller
# included.
signal_group() {
    kill -0 -- "-$$" 2>/dev/null && kill "-$1" 0
}

# Runs inside the leader's group. After $1 seconds it records what the suite in
# directory $2 is running, then ends it. It ignores TERM, so a group-wide signal
# leaves it there to escalate. USR1, from a leader whose suite has ended, ends it
# and its sleep.
watch_deadline() {
    local tries=0 left="$1" ends=$((SECONDS + $1))
    trap '' TERM
    trap 'kill -KILL $(jobs -p); exit' USR1
    # Unlike this shell the sleep can be ended, which stop_run does. When the
    # suite does it, by a signal to its group, the deadline still stands. In the
    # background, for bash holds a trap back while a foreground child runs.
    until (trap - TERM; exec sleep "$left") & wait "$!"; do
        left=$((ends - SECONDS))
        [[ $left -gt 0 && ! -e "$work/stopping" ]] || break
    done
    [[ ! -e "$work/stopping" ]] || return 0
    # `due` comes before the look at `status`, and the leader writes `status`
    # before it looks at `due`: either the leader waits for this watcher, or
    # this watcher sees that the suite has ended.
    : > "$2/due"
    [[ ! -e "$2/status" ]] || return 0
    : > "$2/timed-out"
    if end_linked parent "$2/rows" "$mark.${2##*/}" 5 "$2/tree"; then
        : > "$2/drained"
        return 0
    fi
    signal_group TERM
    while [[ ! -e "$2/status" && $tries -lt 50 ]]; do
        tries=$((tries + 1))
        sleep 0.1
    done
    signal_group KILL
}

# In a stopped run, keeps the calling leader or worker until the stop's TERM
# reaches it, or the runner's directory is gone. Nothing is ever written to the
# pipe, and a read that is a builtin leaves no process for stop_run to wait on.
await_stop() {
    local tries=0
    while [[ -p "$work/hold" && -e "$work/stopping" && $tries -lt 60 ]]; do
        tries=$((tries + 1))
        read -r -t 1 _ <> "$work/hold"
    done
}

# Ends what the suite in directory $1 left running, and creates $1/drained once
# the process table has shown that nothing is left. The caller is its leader.
drain_suite() {
    # No signal before the first reading: with no anchor, a process whose parent
    # that signal ended would have no link left.
    ( end_linked parent "$1/rows" "$mark.${1##*/}" 2 ) && : > "$1/drained"
}

# Puts the calling leader in the job object of the suite in directory $1, before
# it has started anything of the suite. A leader that cannot join starts no suite.
enter_job() {
    local winpid
    read -r winpid < "/proc/$$/winpid"
    if python3 -B "$ANCHOR_TOOL" join "$mark.${1##*/}" "$winpid" "$runner_winpid" > "$1/output" 2>&1; then
        : > "$1/joined"
        return 0
    fi
    echo "not started: nothing would hold the processes of this suite" >> "$1/output"
    echo 1 > "$1/status"
    : > "$1/drained"
    return 1
}

# The leader's body: runs the command after $2 with a deadline of $1 seconds (0
# for none), its output in $2/output and its exit status in $2/status.
lead_suite() {
    local secs="$1" dir="$2" watcher=""
    shift 2
    # Caught, not ignored: a suite could not trap a signal ignored at its start.
    # Bash holds the trap back while the suite runs, so the suite gets the same
    # signal and the time to act on it.
    trap '[[ ! -e "$work/release" ]] || signal_group KILL' TERM
    # Looked at again after the join: a stop reads the jobs joined by then.
    if [[ ! -e "$work/stopping" ]] && { [[ "$anchor" != job ]] || enter_job "$dir"; } \
        && [[ ! -e "$work/stopping" ]]; then
        if [[ "$secs" -gt 0 ]]; then
            watch_deadline "$secs" "$dir" &
            watcher=$!
        fi
        "$@" > "$dir/output" 2>&1 </dev/null
        echo "$?" > "$dir/status"
        if [[ -e "$dir/due" ]]; then
            wait "$watcher"
        elif [[ -n "$watcher" ]]; then
            # A watcher that wakes from here on sees `status` and does nothing.
            # Not waited for: bash can miss a signal just before a `wait`. The
            # drain then finds the watcher and its sleep, and ends them.
            kill -USR1 "$watcher" 2>/dev/null
        fi
        [[ -e "$dir/timed-out" || -e "$work/stopping" ]] || drain_suite "$dir"
    fi
    # The anchor has to outlive what it anchors.
    await_stop
    signal_group KILL
}

# Sets `anchor` to the way this host ties a suite's processes to its leader:
#   subreaper  Linux: a process whose parent has ended becomes the leader's
#              child, so parentage finds it.
#   mark       macOS: the leader runs in a sandbox that refuses one made-up
#              service name. Every process below it keeps that refusal, but for
#              the programs mark_profile lets out.
#   job        native Windows: the leader joins a job object, which whatever it
#              starts is then in. It allows no breakaway: MSYS starts programs
#              outside a job that does. This runner holds a handle to each job,
#              so that one can be opened by name after its leader has ended.
#   none       none of them works here.
find_anchor() {
    anchor=none runner_winpid=""
    case "$(uname -s 2>/dev/null)" in
        Linux)
            ! python3 -B "$ANCHOR_TOOL" lead true || anchor=subreaper ;;
        Darwin)
            [[ -z "$(sandbox-exec -p "$(mark_profile "$mark")" sh -c \
                'echo "$$" | python3 -B "$1" marked "$2"' sh "$ANCHOR_TOOL" "$mark")" ]] \
                || anchor=mark ;;
        MINGW*|MSYS*|CYGWIN*)
            read -r runner_winpid < "/proc/$$/winpid"
            ! "$BASH" -c 'read -r winpid < "/proc/$$/winpid"
                python3 -B "$1" join "$2" "$winpid" "$3" \
                    && python3 -B "$1" holds "$2" | grep -q "^$winpid "' \
                "$PROG" "$ANCHOR_TOOL" "$mark" "$runner_winpid" || anchor=job ;;
    esac
} 2>/dev/null

# The sandbox profile that refuses the names given and nothing else. A sandboxed
# process may start neither a set-uid program such as ps nor a second sandbox,
# so both leave this one.
mark_profile() {
    printf '(version 1)(allow default)'
    printf '(deny mach-lookup (global-name "%s"))' "$@"
    printf '(allow process-exec (with no-sandbox) (file-mode #o4000) (literal "/usr/bin/sandbox-exec"))'
}

# Runs the command after $1 as a suite owned by this shell, with its files in
# directory $1. Returns its exit status, or 124 when it was killed at the
# deadline. The wait is here and not in a `$(...)`, where a stop signal would
# not be handled until the suite ended.
run_owned() {
    local dir="$1" leader rc=0
    local -a anchored=() finished
    shift
    mkdir -p "$dir" || exit 1
    case "$anchor" in
        subreaper) anchored=(python3 -B "$ANCHOR_TOOL" lead) ;;
        mark) anchored=(sandbox-exec -p "$(mark_profile "$mark" "$mark.${dir##*/}")") ;;
    esac
    # setsid creates the leader group too. Job control would make the
    # child a group leader before setsid, which would then fail.
    if [[ "$anchor" == none && -f "$ANCHOR_TOOL" && ( "$OSTYPE" == darwin* || "$OSTYPE" == linux* ) ]]; then
        anchored=(python3 -B "$ANCHOR_TOOL" session)
        set +m
    else
        set -m
    fi
    # Under job control macOS can report a redundant group move on stderr.
    { ${anchored[@]+"${anchored[@]}"} "$BASH" -c "$leader_script" "$PROG" "$per_timeout" "$dir" "$@" \
        </dev/null >/dev/null 2>&1 & } 2>/dev/null
    leader=$!
    set +m
    : > "$work/held/$leader"
    wait "$leader" 2>/dev/null || rc=$?
    # With the leader its group's number is free, and a suite shown to have left
    # nothing has nothing to find again.
    finished=("$work/held/$leader" "$dir/rows.groups")
    [[ ! -e "$dir/drained" ]] || finished+=("$dir/rows.seen")
    rm -f "${finished[@]}"
    if [[ -e "$dir/timed-out" ]]; then
        return 124
    fi
    [[ ! -s "$dir/status" ]] || read -r rc < "$dir/status"
    return "$rc"
}

TREE_ROWS=40

# What a timed-out suite's result block opens with. $1 = the suite's directory.
deadline_tree() {
    if [[ ! -s "$1/tree" ]]; then
        echo "running at the deadline: the process table could not be read"
        return
    fi
    echo "running at the deadline (pid, parent pid, elapsed, command):"
    awk -v most="$TREE_ROWS" 'NR <= most; END { if (NR > most) printf "... %d more\n", NR - most }' "$1/tree"
}

# What the result block of a suite without a `drained` file ends with. $1 = the
# suite's directory.
undrained_note() {
    echo "cleanup incomplete: processes this suite started may still run"
    if [[ -s "$1/rows" || -s "$1/rows.late" ]]; then
        echo "last seen (pid, parent pid, elapsed, command):"
        cat "$1/rows" "$1/rows.late" 2>/dev/null | cut -f3 | head -n "$TREE_ROWS"
    else
        echo "the process table could not be read"
    fi
}

# Sends signal $1 to the calling shell's running children, each with its group
# when it heads one. Bash knows which of its children still run, so a number that
# has passed to another process is not signalled. Leaders and workers wait in
# await_stop, so none of them ends between the look and the TERM.
signal_jobs() {
    local pid
    for pid in $(jobs -pr; jobs -ps); do
        kill "-$1" -- "-$pid" || kill "-$1" "$pid"
    done
}

# Ends the calling shell's children: TERM, then KILL for what still runs after
# $1 seconds.
end_jobs() {
    local ends=$((SECONDS + $1))
    signal_jobs TERM
    while [[ -n "$(jobs -pr; jobs -ps)" && $SECONDS -lt $ends ]]; do sleep 0.05; done
    signal_jobs KILL
}

# How long a stopped run gives a leader, the shell that holds a leader's suite
# slot, and a worker. Each has to outlast the one below it.
LEADER_GRACE=2
SLOT_GRACE=5
WORKER_GRACE=10

# Ends every process this runner started, then exits with status $1. The leaders
# and workers go last, for a leader is the anchor of its suite.
stop_run() {
    local grace=$LEADER_GRACE
    trap '' HUP INT TERM
    # No worker takes another suite, and no leader starts the one it was given.
    : > "$work/stopping"
    if ! end_linked shell "$work/stop" "$mark" 2 2>/dev/null; then
        # In the background, for a full pipe would block the write.
        echo "$PROG: stopped without a full process table; a process outside the suites' groups may still run" >&2 &
        disown
    fi
    # Bash reports each killed job on stderr, and a full pipe there would block.
    exec 2>/dev/null
    : > "$work/release"
    [[ "$jobs" -eq 1 ]] || grace=$WORKER_GRACE
    end_jobs "$grace"
    exit "$1"
}

# The default differs by host, so the effective value is printed before the
# first RUN line rather than left for the reader to derive.
if [[ "$per_timeout" -eq 0 ]]; then
    echo "$PROG: per-suite timeout disabled (--timeout 0)"
else
    echo "$PROG: per-suite timeout ${per_timeout}s ($timeout_source)"
fi

if [[ "$jobs" -gt 1 ]]; then
    checkout_dirt=$(git -C "$TESTS_DIR" status --porcelain 2>/dev/null) || die_usage \
        "--jobs above one needs a git checkout to clone"
    [[ -z "$checkout_dirt" ]] || die_usage \
        "--jobs above one tests the commit, and this checkout has uncommitted changes"
fi
suite_pool=off
if [[ -f "$TESTS_DIR/../suite_slots.sh" ]]; then
    source "$TESTS_DIR/../suite_slots.sh"
    fleet_suite_enter
fi
SELECTION_TOOL="$TESTS_DIR/../fleet_test_selection.py"
UNDECLARED_STATUS=4

cd "$TESTS_DIR" || exit 1

passed=0
failed_names=()
failed_ids=()
skipped_names=()
run_started=$SECONDS
show_wall=0
[[ -z "$tier" && "$jobs" -eq 1 ]] || show_wall=1

# What a suite must leave as it found it: the commit, the branch and the status.
checkout_state() {  # $1 = checkout
    git -C "$1" rev-parse HEAD || return 1
    printf 'ref %s\n' "$(git -C "$1" symbolic-ref -q HEAD)"
    git -C "$1" status --porcelain
}

host_repo=$(git -C "$TESTS_DIR" rev-parse --show-toplevel 2>/dev/null || true)
host_state=""
if [[ -n "$host_repo" ]]; then
    host_state=$(checkout_state "$host_repo") || exit 1
fi

checkout_changed() {  # $1 = checkout, or empty for none; $2 = its state at start
    [[ -n "$1" ]] || return 1
    [[ "$(checkout_state "$1" 2>/dev/null)" != "$2" ]]
}

# The run's scratch directory. Each suite's profile directory is a child of
# profile/, named for the suite: one per suite, not one per run, so a write
# belongs to its suite however many run at once.
work=$(mktemp -d "${TMPDIR:-/tmp}/run-all.XXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT
work=$(cd "$work" && pwd -P)
mkdir "$work/profile" "$work/owned" "$work/held" || exit 1
mkfifo "$work/hold" 2>/dev/null
ANCHOR_TOOL="$TESTS_DIR/suite_anchor.py"
mark="fleet-run-all.${work##*/}"
find_anchor
[[ "$anchor" != none ]] || echo "$PROG: no process anchor on this host: a process that leaves its suite's group and loses its parent can outlive the suite"
# A leader is a new shell, so it is handed the functions and values it uses.
leader_script="set -uo pipefail
$(declare -p work anchor ANCHOR_TOOL mark runner_winpid)
$(declare -f owned_processes mark_members suite_jobs end_native end_owned end_linked signal_group watch_deadline await_stop drain_suite enter_job lead_suite)
lead_suite \"\$@\""
trap 'stop_run 129' HUP
trap 'stop_run 130' INT
trap 'stop_run 143' TERM

# True when the suite left a file under its profile directory. Directories
# alone are not a write: a native-Windows program can create AppData under a
# profile directory it has not seen before. Shell globs come first, so a suite
# that left nothing costs no extra process, and a spawn is the expensive thing
# on native Windows.
profile_dir_dirty() {  # $1 = a suite's profile directory
    local entry
    for entry in "$1"/* "$1"/.[!.]* "$1"/..?*; do
        [[ -e "$entry" || -L "$entry" ]] || continue
        [[ -n "$(find "$1" ! -type d | sed -n '1p')" ]]
        return
    done
    return 1
}

# Skip status: a suite whose subject under test is missing exits with this
# code instead of 0, so a vacuous run is never folded into "passed".
SKIP_STATUS=3

# A failed suite's failure identity: a checksum of its exit status and its
# distinct failure blocks, so two runs of one suite read alike only when they
# failed the same assertions for the same reason. A block is a failure header
# (lib_assert's `FAIL:`, unittest's `FAIL:`/`ERROR:`) plus the detail under it:
# a unittest block runs to its closing dash/equals separator and carries the
# traceback and the AssertionError text; a lib_assert block runs to the next
# blank or `ok:` line and carries the expected/actual lines the assert_*
# helpers print. The header alone is not enough — `assertEqual(1, 2)` and
# `assertEqual(1, 3)` in one test share it. Random mktemp/tempfile names are
# masked; any other run-to-run noise in a block only makes an inherited red
# read as the head's own, the closed direction. `?` when the output names no
# failure or the suite timed out: nothing then proves two runs failed alike,
# and fleet-decisions reads `?` as never matching.
failure_identity() {  # $1 = exit status, $2 = suite output
    local lines
    lines=$(printf '%s\n' "$2" | awk '
        function flush() { if (blk != "") print blk; blk = ""; mode = "" }
        /^[ \t]*(FAIL|ERROR): / {
            flush(); sub(/^[ \t]+/, ""); blk = $0; mode = "head"; next
        }
        mode == "" { next }
        (/^-+$/ || /^=+$/) && length($0) >= 20 {
            if (mode == "head") { mode = "unittest"; next }
            flush(); next
        }
        mode == "head" { mode = "assert" }
        mode == "assert" && (/^[ \t]*$/ || /^[ \t]*ok: /) { flush(); next }
        /^[ \t]*$/ { next }
        { sub(/^[ \t]+/, ""); blk = blk " | " $0 }
        END { flush() }' \
        | sed -E 's#/tmp\.[A-Za-z0-9]{10}#/tmp.XXXXXXXXXX#g; s#/tmp[a-z0-9_]{8}#/tmpXXXXXXXX#g' \
        | LC_ALL=C sort -u)
    if [[ -z "$lines" || "$1" -eq 124 ]]; then
        echo "?"
        return
    fi
    printf '%s\n%s\n' "$1" "$lines" | cksum | awk '{print $1}'
}

# Runs suite $1 (an index into suites) from tests directory $2, inside checkout
# $3 whose state at start is $4 (both empty outside a checkout). Prints its
# result block. Sets suite_result to pass, skip, fail or mutated, and suite_id
# to a failure's identity.
run_suite() {
    local name f out rc owned drained=1 wall="" started=$SECONDS undeclared="" reads_rc=0 profile_dir
    local -a interp suite_env
    name=$(basename "${suites[$1]}")
    f="$2/$name"
    suite_id=""
    case "$name" in
        *.py) interp=(python3) ;;
        *)    interp=(bash) ;;
    esac
    profile_dir="$work/profile/$name"
    mkdir "$profile_dir" || exit 1
    suite_env=(env ${scrub_args[@]+"${scrub_args[@]}"} "USERPROFILE=$profile_dir")
    # Cached bytecode would let a second suite import a module without opening
    # its source.
    [[ "$check_reads" -eq 0 ]] || suite_env+=(PYTHONDONTWRITEBYTECODE=1)

    owned="$work/owned/$name"
    run_owned "$owned" "${suite_env[@]}" "${interp[@]}" "$f"
    rc=$?
    out=$(cat "$owned/output" 2>/dev/null)
    [[ ! -e "$owned/timed-out" ]] || out="$(deadline_tree "$owned")"$'\n'"$out"
    if [[ ! -e "$owned/drained" ]]; then
        drained=0
        out="$out"$'\n'"$(undrained_note "$owned")"
    fi
    [[ "$show_wall" -eq 0 ]] || wall=" (wall $((SECONDS - started))s)"
    # A clone's path differs by worker and by run; reported as the checkout's
    # own, a failure reads the same wherever its suite ran.
    if [[ -n "$3" && "$3" != "$host_repo" ]]; then
        out=$(printf '%s\n' "$out" | sed -e "s|$(sed_literal "$2")|$(sed_literal "$TESTS_DIR")|g" \
                                        -e "s|$(sed_literal "$3")|$(sed_literal "$host_repo")|g")
    fi

    if checkout_changed "$3" "$4"; then
        suite_result=mutated
        suite_id="host-worktree-mutation"
        printf 'FAIL  %s (mutated host worktree)%s\n' "$name" "$wall"
        printf '      | host HEAD, symbolic ref, or status changed while this suite ran\n'
        printf '%s\n' "$out" | sed 's/^/      | /'
        return
    fi
    if [[ "$check_reads" -eq 1 ]]; then
        undeclared=$(python3 -B "$SELECTION_TOOL" reads --root "$3" --state "$3.reads" --suite "$name" 2>&1)
        reads_rc=$?
    fi

    if profile_dir_dirty "$profile_dir"; then
        suite_result=fail
        suite_id="profile-write"
        printf 'FAIL  %s (wrote into the profile directory)%s\n' "$name" "$wall"
        (cd "$profile_dir" && find . ! -type d | LC_ALL=C sort) \
            | sed -n '1,20s#^\./#      | profile directory: #p'
        printf '%s\n' "$out" | sed 's/^/      | /'
    elif [[ "$rc" -ne 0 && "$rc" -ne "$SKIP_STATUS" ]]; then
        suite_result=fail
        suite_id=$(failure_identity "$rc" "$out")
        # run_owned's "killed at the deadline" status.
        if [[ "$rc" -eq 124 ]]; then
            printf 'FAIL  %s (timed out after %ss)%s\n' "$name" "$per_timeout" "$wall"
        else
            printf 'FAIL  %s (exit %s)%s\n' "$name" "$rc" "$wall"
        fi
        printf '%s\n' "$out" | sed 's/^/      | /'
    elif [[ "$drained" -eq 0 ]]; then
        suite_result=fail
        suite_id="?"
        printf 'FAIL  %s (cleanup incomplete)%s\n' "$name" "$wall"
        printf '%s\n' "$out" | sed 's/^/      | /'
    elif [[ "$reads_rc" -eq "$UNDECLARED_STATUS" ]]; then
        suite_result=fail
        suite_id="undeclared-read-$(printf '%s\n' "$undeclared" | cksum | awk '{print $1}')"
        printf 'FAIL  %s (undeclared read)%s\n' "$name" "$wall"
    elif [[ "$reads_rc" -ne 0 ]]; then
        suite_result=fail
        suite_id="?"
        printf 'FAIL  %s (read check could not run)%s\n' "$name" "$wall"
    elif [[ "$rc" -eq 0 ]]; then
        suite_result=pass
        printf 'PASS  %s%s\n' "$name" "$wall"
        grep '^EVIDENCE: ' <<<"$out" | sed 's/^/      | /' || true
    else
        suite_result=skip
        printf 'SKIP  %s%s\n' "$name" "$wall"
        printf '%s\n' "$out" | sed 's/^/      | /'
    fi
    if [[ "$reads_rc" -eq "$UNDECLARED_STATUS" ]]; then
        printf '      | opened files it is not declared to read; add to scripts/fleet/tests/suite_reads.txt:\n'
        printf '%s\n' "$undeclared" | sed "s/\$/  $name/; s/^/      |   /"
    elif [[ "$reads_rc" -ne 0 ]]; then
        printf '%s\n' "$undeclared" | sed 's/^/      | /'
    fi
}

sed_literal() {  # escapes $1 for either side of a `|`-delimited sed s command
    printf '%s' "$1" | sed 's/[][\.*^$&|]/\\&/g'
}

record_result() {  # $1 = suite filename, $2 = result, $3 = identity
    case "$2" in
        pass) passed=$((passed + 1)) ;;
        skip) skipped_names+=("$1") ;;
        *)    failed_names+=("$1"); failed_ids+=("$1@$3") ;;
    esac
}

run_one_at_a_time() {
    local i name
    for i in "${!suites[@]}"; do
        name=$(basename "${suites[$i]}")
        printf 'RUN   %s\n' "$name"
        run_suite "$i" "$TESTS_DIR" "$host_repo" "$host_state"
        record_result "$name" "$suite_result" "$suite_id"
        [[ "$suite_result" != mutated ]] || break
    done
}

# Creates file $1, and succeeds for one caller only. `mkdir` is no substitute:
# some hosts' coreutils report success to two callers racing for one path.
take() { (set -C; : > "$1") 2>/dev/null; }

# Prints stdin whole, with no other worker's lines inside it.
print_block() {
    until take "$work/printing"; do sleep 0.05; done
    cat
    rm -f "$work/printing"
}

make_clone() {  # $1 = destination
    git clone --quiet "$host_repo" "$1" || return 1
    if [[ "$(git -C "$1" rev-parse HEAD)" != "$host_head" ]]; then
        echo "$PROG: clone $1 is not at $host_head" >&2
        return 1
    fi
    [[ "$check_reads" -eq 0 ]] || python3 -B "$SELECTION_TOOL" arm --root "$1" --state "$1.reads"
}

# Runs the suites whose indices follow clone $1, skipping any another worker
# has claimed, until none is left or a suite has changed its checkout.
run_worker() {
    local clone="$1" state slot_shell
    shift
    cd "$clone$tests_rel" || return 1
    state=$(checkout_state "$clone") || return 1
    if [[ "$suite_pool" != held || "$clone" == "$work/clone0" ]]; then
        run_available "$clone" "$state" all "$@"
        return
    fi
    # Each shell owns a slot for one suite. Leave a poll interval
    # before competing with other runs for the released slot.
    while [[ $# -gt 0 && ! -e "$work/stopped" && ! -e "$work/stopping" ]]; do
        if [[ ! -e "$work/$1.claim" ]]; then
            start_shell "$LEADER_GRACE" run_in_slot "$clone" "$state" "$@"
            slot_shell=$!
            # Waited for in the background: bash holds a trap back while a
            # foreground child runs.
            wait "$slot_shell" && sleep 1
            rm -f "$work/held/$slot_shell"
        fi
        shift
    done
}

# Waits for a suite slot, which this shell then holds until it ends, and runs
# the first suite of clone $1 that is still unclaimed.
run_in_slot() {
    local clone="$1" state="$2"
    shift 2
    fleet_suite_wait "$work/$1.claim" || return 1
    run_available "$clone" "$state" one "$@"
}

run_available() {
    local clone="$1" state="$2" limit="$3" i name
    shift 3
    for i in "$@"; do
        [[ ! -e "$work/stopped" && ! -e "$work/stopping" ]] || return 0
        [[ ! -e "$work/$i.claim" ]] && take "$work/$i.claim" || continue
        name=$(basename "${suites[$i]}")
        printf 'RUN   %s\n' "$name" | print_block
        run_suite "$i" "$clone$tests_rel" "$clone" "$state" > "$work/$i.block"
        [[ "$suite_result" != mutated ]] || : > "$work/stopped"
        print_block < "$work/$i.block"
        printf '%s %s\n' "$suite_result" "$suite_id" > "$work/$i.result"
        [[ "$limit" != one ]] || return 0
    done
}

# Runs the function after $1 in a background shell that heads a group of its own
# and exits with the function's status. On TERM, which a stop sends, that shell
# ends its own children first and gives them $1 seconds.
#
# Without job control bash starts a background job with SIGINT ignored, and a
# suite cannot trap a signal that was ignored when it started.
start_shell() {
    local grace="$1" rc
    shift
    set -m
    {
        trap 'exec >/dev/null 2>&1; end_jobs "$grace"; exit 143' TERM
        "$@"
        rc=$?
        await_stop
        exit "$rc"
    } </dev/null &
    set +m
    : > "$work/held/$!"
}

# Fails the run when the checkout the clones came from has changed. No one
# suite can be blamed, so the runner names itself.
check_host_checkout() {
    [[ ! -e "$work/host-changed" ]] || return 0
    checkout_changed "$host_repo" "$host_state" || return 0
    : > "$work/stopped"
    : > "$work/host-changed"
    printf 'FAIL  %s (mutated host worktree)\n' "$PROG"
    printf '      | %s changed while suites ran in clones of it\n' "$host_repo"
}

run_in_clones() {
    local i name result id cores workers w setup_failed=0
    local -a setup_pids=() parallel=() serial=()
    for i in "${!suites[@]}"; do
        if is_listed "$(basename "${suites[$i]}")" ${serial_entries[@]+"${serial_entries[@]}"}; then
            serial+=("$i")
        else
            parallel+=("$i")
        fi
    done
    workers=$jobs
    [[ "$workers" -le "${#parallel[@]}" ]] || workers=${#parallel[@]}
    [[ "$workers" -ge 1 ]] || workers=1
    cores=$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null)
    echo "$PROG: nproc ${cores:-unknown}, $workers worker(s), ${#serial[@]} serial suite(s) after them"

    host_head=$(git -C "$host_repo" rev-parse HEAD)
    tests_rel=/$(git -C "$TESTS_DIR" rev-parse --show-prefix)
    tests_rel=${tests_rel%/}
    for ((w = 0; w < workers; w++)); do
        make_clone "$work/clone$w" &
        setup_pids+=($!)
    done
    for w in "${setup_pids[@]}"; do
        wait "$w" || setup_failed=1
    done
    if [[ "$setup_failed" -eq 1 ]]; then
        echo "$PROG: could not prepare a clone of $host_repo" >&2
        exit 1
    fi
    echo "$PROG: clones ready (wall $((SECONDS - run_started))s)"

    for ((w = 0; w < workers; w++)); do
        start_shell "$SLOT_GRACE" run_worker "$work/clone$w" ${parallel[@]+"${parallel[@]}"}
    done
    wait
    rm -f "$work/held"/*
    check_host_checkout
    if [[ ${#serial[@]} -gt 0 && ! -e "$work/stopped" ]]; then
        start_shell "$SLOT_GRACE" run_worker "$work/clone0" "${serial[@]}"
        wait
        check_host_checkout
    fi

    for i in "${!suites[@]}"; do
        name=$(basename "${suites[$i]}")
        if [[ -s "$work/$i.result" ]]; then
            read -r result id < "$work/$i.result"
            record_result "$name" "$result" "$id"
        elif [[ -e "$work/$i.claim" || ! -e "$work/stopped" ]]; then
            printf 'FAIL  %s (no result)\n' "$name"
            record_result "$name" fail "?"
        fi
    done
    [[ ! -e "$work/host-changed" ]] || record_result "$PROG" mutated host-worktree-mutation
}

if [[ "$jobs" -eq 1 ]]; then
    run_one_at_a_time
else
    run_in_clones
fi

echo
summary_suffix=""
if [[ "$show_wall" -eq 1 ]]; then
    summary_suffix=" — wall $((SECONDS - run_started))s"
fi
echo "$PROG: ${#suites[@]} suite(s) — $passed passed, ${#failed_names[@]} failed, ${#skipped_names[@]} skipped$summary_suffix"
if [[ ${#skipped_names[@]} -gt 0 ]]; then
    echo "$PROG: skipped: ${skipped_names[*]}"
fi
if [[ ${#failed_names[@]} -gt 0 ]]; then
    echo "$PROG: failed: ${failed_names[*]}" >&2
    # A GitHub Actions annotation: each failed suite as `<name>@<identity>`
    # becomes a check-run annotation that fleet-decisions reads to tell a
    # head's own red from one master already carries. Inert outside Actions.
    echo "::error title=fleet-tests failed suites::${failed_ids[*]}"
    exit 1
fi
