#!/usr/bin/env bash
# run_all.sh — run every render-harness test suite in this directory once.
#
# These suites are unittest, not CMake tests, so `ctest` never sees them; this
# runner and the `render-harness-tests.yml` workflow that calls it are the only
# things that execute them. Keep that workflow wired — an unexecuted suite goes
# red silently.
#
# One process per suite, and that is the point. These suites put scripts/ on
# sys.path themselves so they can import the dashed-name subjects. Run in a
# shared interpreter (`python3 -m unittest discover`), one suite's insert
# satisfies the next one's import, so a suite that forgot the line still reports
# green — the mask this runner exists to prevent.
#
# The fleet tooling tree has a same-shaped runner at
# scripts/fleet/tests/run_all.sh with a wider option surface (--only, --list,
# --timeout, bash+python dispatch). This one stays one self-contained file:
# every suite here is python and hermetic, though not every one is quick (the
# shader-contract suites compile many programs and take a minute or more).
#
# Usage:
#   run_all.sh [--jobs <N>] [<dir>]     # <dir> defaults to this script's directory
#
#   --jobs <N>   run up to <N> suites at once (default 1). Suites start in name
#                order and finish in any order.
#
# The directory argument exists so CI can point the runner at a fixture
# directory and prove it still reports failure — a green runner looks identical
# whether it ran everything or nothing.
#
# Output: `PASS  <suite> (<N> tests)`, with `, <K> skipped` when any skipped. A
# suite that exits 0 but reports no `Ran N tests` line, or N = 0, is a FAIL.
# A failed suite's output follows its line, and no other suite prints between
# them. Timing has lines of its own: the core and worker counts first, then
# `TIME  <suite> <seconds>s` after each result, then the total.
#
# A failing run also prints a GitHub Actions annotation listing the failed
# suites, in the form scripts/fleet/fleet_gate_reader.py reads: the fleet
# compares it with master's to tell a pull request's own red from an inherited
# one. Never redirect this runner's stdout away from the job log.
#
# Exit status:
#   0  every suite passed
#   1  at least one suite failed (including one that ran no tests, or whose
#      result was lost or could not be printed), or no suite was found
#   2  usage error
#   129, 130, 141, 143  stopped by HUP, INT, PIPE (nobody reads the output any
#      more) or TERM. The running suites get an interrupt and time to clean up,
#      then are killed with the processes they started
set -uo pipefail

PROG=$(basename "$0")
JOBS=1
TESTS_DIR=

usage_error() {
    echo "$PROG: $1" >&2
    echo "usage: $PROG [--jobs <N>] [<dir>]" >&2
    exit 2
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --jobs)
            [[ $# -ge 2 ]] || usage_error "--jobs needs a value"
            JOBS=$2
            shift 2
            ;;
        --jobs=*)
            JOBS=${1#--jobs=}
            shift
            ;;
        -*)
            usage_error "unknown option: $1"
            ;;
        *)
            [[ -z "$TESTS_DIR" ]] || usage_error "more than one directory: $1"
            TESTS_DIR=$1
            shift
            ;;
    esac
done
[[ "$JOBS" =~ ^[1-9][0-9]*$ ]] || usage_error "--jobs must be a whole number above zero: '$JOBS'"
TESTS_DIR=${TESTS_DIR:-$(cd "$(dirname "$0")" && pwd)}

if [[ ! -d "$TESTS_DIR" ]]; then
    echo "$PROG: not a directory: $TESTS_DIR" >&2
    exit 1
fi

suites=()
for f in "$TESTS_DIR"/test_*.py; do
    [[ -f "$f" ]] || continue                       # unmatched glob
    suites+=("$f")
done

if [[ ${#suites[@]} -eq 0 ]]; then
    echo "$PROG: no test_*.py suites found in $TESTS_DIR" >&2
    exit 1
fi

[[ "$JOBS" -le ${#suites[@]} ]] || JOBS=${#suites[@]}

WORK=$(mktemp -d) || exit 1
trap 'rm -rf "$WORK"' EXIT

# Wait up to $1 tenths of a second for every process group in `pids` to end.
groups_ended() {
    local pid tries alive
    for ((tries = 0; tries <= $1; tries++)); do
        [[ $tries -eq 0 ]] || sleep 0.1
        alive=0
        for pid in $pids; do kill -0 -- "-$pid" 2>/dev/null && alive=1; done
        [[ $alive -eq 1 ]] || return 0
    done
    return 1
}

# Each worker leads its own process group, so a signal to the group also
# reaches the suite it is running and the compilers that suite started. INT goes
# first because a suite can have children in a session of their own, which only
# its own KeyboardInterrupt cleanup reaches: render-verify.py takes up to two
# five-second graces to stop a pass. The process that writes a block shares the
# runner's own group and holds nothing to clean up, so it is killed by its pid.
# The job table already lists it when a trap runs right after its launch, which a
# variable set from `$!` would not.
stop_workers() {
    trap '' HUP INT PIPE TERM
    exec > /dev/null 2>&1       # bash reports a killed job, which a full pipe would block
    local pids pid step
    for pid in $(jobs -rp); do
        kill -0 -- "-$pid" 2>/dev/null || kill -KILL "$pid" 2>/dev/null
    done
    pids=$(jobs -p)
    for step in INT:150 TERM:20 KILL:10; do
        for pid in $pids; do kill "-${step%:*}" -- "-$pid" 2>/dev/null; done
        groups_ended "${step#*:}" && break
    done
    exit "$1"
}
trap 'stop_workers 129' HUP
trap 'stop_workers 130' INT
trap 'stop_workers 141' PIPE
trap 'stop_workers 143' TERM

# Print suite $1's result line, with its output when it failed, and leave a
# `passed` marker when it passed. $2 is its exit status.
report_suite() {
    local name out ran skipped
    name=$(basename "${suites[$1]}")
    out=$(cat "$WORK/$1.out")
    if [[ "$2" -ne 0 ]]; then
        printf 'FAIL  %s (exit %s)\n' "$name" "$2"
        printf '%s\n' "$out" | sed 's/^/      | /'
        return
    fi
    # A suite that exits 0 has not necessarily run anything: an all-skipped
    # suite, or a file that never calls unittest.main(), reads green. Take
    # the count from unittest's own "Ran N test(s)" line, surface skips in
    # the PASS line, and fail a suite that ran nothing.
    ran=$(printf '%s\n' "$out" | sed -n 's/^Ran \([0-9][0-9]*\) tests\{0,1\} in .*/\1/p' | tail -n 1)
    if [[ -z "$ran" || "$ran" -eq 0 ]]; then
        printf 'FAIL  %s (no tests ran)\n' "$name"
        printf '%s\n' "$out" | sed 's/^/      | /'
        return
    fi
    skipped=$(printf '%s\n' "$out" | sed -n 's/^OK.*skipped=\([0-9][0-9]*\).*/\1/p' | tail -n 1)
    if [[ -n "$skipped" && "$skipped" -gt 0 ]]; then
        printf 'PASS  %s (%s tests, %s skipped)\n' "$name" "$ran" "$skipped"
    else
        printf 'PASS  %s (%s tests)\n' "$name" "$ran"
    fi
    : > "$WORK/$1.passed"
}

# Create file $1; exactly one caller succeeds. The shell's own exclusive create,
# because not every host's `mkdir` fails for the callers that lose a race.
take() {
    (set -o noclobber; : > "$1") 2>/dev/null
}

# Take the next unclaimed suite until none is left. A worker prints nothing: it
# renames a finished block into place, so a block that exists is complete.
run_worker() {
    local i rc
    # Without this, a suite that handles the interrupt and exits normally would
    # leave the worker to start the next one.
    trap 'exit 130' INT
    # bash 5.3 rounds a time just under a second to `0.:00` with a shorter form.
    local TIMEFORMAT=%6R
    for ((i = 0; i < ${#suites[@]}; i++)); do
        take "$WORK/$i.claim" || continue
        # Each suite in its own interpreter — see the header. cwd is
        # deliberately left alone: the suites resolve their subjects from
        # __file__, so a run that depends on cwd is itself a defect.
        { time python3 "${suites[$i]}" > "$WORK/$i.out" 2>&1 < /dev/null; } 2> "$WORK/$i.time"
        rc=$?
        {
            report_suite "$i" "$rc"
            printf 'TIME  %s %ss\n' "$(basename "${suites[$i]}")" "$(tail -n 1 "$WORK/$i.time")"
        } > "$WORK/$i.partial"
        mv "$WORK/$i.partial" "$WORK/$i.block"
    done
}

# Print each finished block once. A suite passes only when its block says so and
# the block reached stdout. The write is a background job because bash runs no
# trap while a foreground command does, and a reader that stalls would hold off a
# stop.
printed=()
delivered=()
print_finished() {
    local i
    for i in "${!suites[@]}"; do
        [[ -z "${printed[$i]:-}" && -e "$WORK/$i.block" ]] || continue
        printed[$i]=1
        cat "$WORK/$i.block" &
        if ! wait "$!"; then
            printf 'FAIL  %s (result not printed)\n' "$(basename "${suites[$i]}")"
        elif [[ -e "$WORK/$i.passed" ]]; then
            delivered[$i]=1
        fi
    done
}

cores=$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null)
echo "$PROG: ${cores:-unknown} core(s), $JOBS worker(s)"

SECONDS=0
set -m      # gives each worker its own process group
for ((w = 0; w < JOBS; w++)); do
    run_worker &
done
set +m
# Read which workers are alive before printing, so the pass that finds none also
# prints whatever the last one finished.
while :; do
    jobs -rp > "$WORK/alive"
    print_finished
    [[ -s "$WORK/alive" ]] || break
    sleep 0.1
done
wait
elapsed=$SECONDS

# Name order, whatever order the suites finished in.
passed=0
failed_names=()
for i in "${!suites[@]}"; do
    name=$(basename "${suites[$i]}")
    if [[ -n "${delivered[$i]:-}" ]]; then
        passed=$((passed + 1))
        continue
    fi
    failed_names+=("$name")
    # A worker that was killed never finished its suite's block.
    [[ -n "${printed[$i]:-}" ]] || printf 'FAIL  %s (no result)\n' "$name"
done

echo
echo "$PROG: ${#suites[@]} suite(s) — $passed passed, ${#failed_names[@]} failed"
echo "$PROG: total ${elapsed}s"
if [[ ${#failed_names[@]} -gt 0 ]]; then
    echo "$PROG: failed: ${failed_names[*]}" >&2
    # `@?`: no failure identity is computed here, so fleet-decisions never
    # reads two runs of one suite as the same failure.
    echo "::error title=fleet-tests failed suites::${failed_names[*]/%/@?}"
    exit 1
fi
