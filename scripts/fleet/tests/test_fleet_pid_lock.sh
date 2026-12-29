#!/usr/bin/env bash
# Tests for fleet_pid_lock_acquire (fleet-common.sh), the pid-stamped directory
# lock behind fleet-dispatcher's singleton, fleet-rebase's pass lock and
# fleet-gh-token's mint lock (test_fleet_mkdir_excl.sh A2 pins that routing).
#
#   H1  a contender paused after stamping but before publishing leaves nothing
#       at the lock path; a second contender takes the lock and the paused one
#       then loses.
#   H2  the same pause after breaking a dead holder's lock: the second
#       contender takes the lock, the paused one loses, the winner's lock
#       survives.
#   C1  control: the same pause in a create-then-stamp protocol admits two
#       owners, so H1/H2 would see the defect if the helper had it.
#   H3  a pid-less lock is held until FLEET_PID_LOCK_GRACE_SECS old, then
#       broken; an empty pid-less directory is replaced at once.
#   H4  a live holder is never broken; our own recorded pid is adopted; a dead
#       holder is broken and named in FLEET_PID_LOCK_BROKEN.
#   H5  a live breaker's ticket defers the break at any age, even one naming
#       the caller's own pid; a dead breaker's ticket is passed over; every
#       ticket of a broken publication is removed.
#   H6  a won lock records pid, started and token and leaves no sibling
#       debris; a missing path exits 2.
#   H7  a breaker paused under its ticket, just before it renames the stale
#       lock aside, past the grace period: no contender passes its ticket or
#       touches the lock; resumed, it takes the lock and a later contender
#       finds it held.
#   H8  the same breaker killed while paused: the next contender passes its
#       ticket, breaks the lock and takes it.
#   H9  the same breaker with only its caller killed while paused: the ticket
#       names the surviving breaking process, so no contender passes it; once
#       resumed the orphan breaks the lock, one contender takes it and a third
#       finds it held.
#   H10 the pause marker is never readable without its pid: a reader polling
#       without sleeping finds it whole at every one of 200 pauses.
#   S1  synchronized two-contender races on a fresh path: exactly one owner.
#   S2  the same races on a dead holder's lock: exactly one owner. A
#       create-then-stamp control through the same harness is logged only.
#
# Knobs: FLEET_PID_LOCK_RACES (default 200; 60 on native Windows),
# FLEET_PID_LOCK_BATCH (default 8).

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
HELPER="$SCRIPT_DIR/fleet-common.sh"

if [[ ! -f "$HELPER" ]]; then
    echo "SKIP: helper not found at $HELPER" >&2
    exit 3
fi
# shellcheck source=/dev/null
source "$HELPER"

case "${FLEET_TEST_HOST:-$(uname -s 2>/dev/null)}" in
    windows|MINGW*|MSYS*|CYGWIN*|Windows*) default_races=60 ;;
    *)                                     default_races=200 ;;
esac
RACES="${FLEET_PID_LOCK_RACES:-$default_races}"
BATCH="${FLEET_PID_LOCK_BATCH:-8}"

TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/pid-lock.XXXXXX")
LIVE_PIDS=()
cleanup() {
    local p
    for p in ${LIVE_PIDS[@]+"${LIVE_PIDS[@]}"}; do
        kill "$p" 2>/dev/null || true
    done
    exec 3>&- 4>&- 2>/dev/null || true
    rm -rf "$TMPROOT"
}
trap cleanup EXIT

# A contender process: its own $$ is the pid it locks under, so a test can
# hold it alive as a real owner. argv: helper prim lock result release
# [hold] [break-hold] [grace]. prim `helper` = fleet_pid_lock_acquire, <hold>
# its publish seam and <break-hold> its break seam; `legacy` =
# create-then-stamp with the dead/missing-pid break the helper replaced,
# pausing at <hold>. Writes "<rc> <pid>" to <result>, then stays alive until
# <release> exists (60 s at most).
CONTENDER="$TMPROOT/contender.sh"
cat > "$CONTENDER" <<'SH'
#!/usr/bin/env bash
helper=$1 prim=$2 lock=$3 result=$4 release=$5 hold=${6:-} brk=${7:-}
[[ -n "${8:-}" ]] && export FLEET_PID_LOCK_GRACE_SECS=$8
# shellcheck source=/dev/null
source "$helper"
pause() {
    [[ -n "$hold" ]] || return 0
    : > "$hold/paused"
    local n=0
    while [[ -e "$hold/paused" ]] && (( n < 3000 )); do sleep 0.01; n=$((n + 1)); done
}
legacy() {
    if fleet_mkdir_excl "$lock" 2>/dev/null; then
        pause; echo $$ > "$lock/pid"; return 0
    fi
    local h; h=$(cat "$lock/pid" 2>/dev/null || true)
    if [[ -z "$h" ]] || ! kill -0 "$h" 2>/dev/null; then
        rm -rf "$lock"
        if fleet_mkdir_excl "$lock" 2>/dev/null; then
            pause; echo $$ > "$lock/pid"; return 0
        fi
    fi
    return 1
}
if [[ -n "${FLEET_TEST_BARRIER:-}" ]]; then read -r -n 1 -u 3 _; fi
rc=0
if [[ "$prim" == helper ]]; then
    FLEET_PID_LOCK_PUBLISH_HOLD="$hold" FLEET_PID_LOCK_BREAK_HOLD="$brk" \
        fleet_pid_lock_acquire "$lock" "$$" || rc=$?
else
    legacy || rc=$?
fi
echo "$rc $$" > "$result.tmp" && mv "$result.tmp" "$result"
n=0
while [[ ! -e "$release" ]] && (( n < 600 )); do sleep 0.1; n=$((n + 1)); done
SH

# wait_for <path> [tenths] — poll until <path> exists; 1 on timeout.
wait_for() {
    local n=0 max="${2:-300}"
    while [[ ! -e "$1" ]]; do
        (( n >= max )) && return 1
        sleep 0.1; n=$((n + 1))
    done
}
# wait_gone <path> — poll until <path> is removed by its owner.
wait_gone() {
    local n=0
    while [[ -e "$1" ]]; do
        (( n >= 300 )) && return 1
        sleep 0.01; n=$((n + 1))
    done
}
dead_pid() { sh -c 'echo $$'; }
assert_path() { if [[ -e "$1" ]]; then ok "$2"; else bad "$2 (missing: $1)"; fi; }
assert_no_path() { if [[ ! -e "$1" ]]; then ok "$2"; else bad "$2 (present: $1)"; fi; }

# start <case-dir> <name> <prim> <lock> [hold] [break-hold] [grace] —
# background contender; its pid is left in STARTED.
start() {
    local d=$1 name=$2 prim=$3 lock=$4 hold=${5:-} brk=${6:-} grace=${7:-}
    bash "$CONTENDER" "$HELPER" "$prim" "$lock" "$d/$name.res" "$d/release" \
        "$hold" "$brk" "$grace" &
    STARTED=$!
    LIVE_PIDS+=("$STARTED")
}
res_rc() { cut -d' ' -f1 < "$1"; }
# assert_ticket_names_breaker <ticket> <caller-pid> <seam-pid> <case> — the
# ticket names the live breaking process, not the contender that called it.
# POSIX exec keeps the pid, so it is the rename seam's own; native Windows
# python reports a Windows pid the MSYS one cannot be compared with.
assert_ticket_names_breaker() {
    local tpid
    tpid=$(tr -d '\r' < "$1/pid" 2>/dev/null || true)
    if [[ -n "$tpid" && "$tpid" != "$2" ]] && kill -0 "$tpid" 2>/dev/null; then
        ok "$4: the paused breaker's ticket names a live process other than its caller"
    else
        bad "$4: the ticket names ${tpid:-nothing}, caller $2"
    fi
    if [[ "$default_races" != 60 ]]; then
        assert_eq "$tpid" "$3" "$4: the ticket names the process paused at the rename"
    fi
}
res_pid() { cut -d' ' -f2 < "$1"; }

echo "fleet_pid_lock_acquire tests"
if ! declare -F fleet_pid_lock_acquire >/dev/null; then
    bad "fleet_pid_lock_acquire is not defined by $HELPER"
    summarize "fleet_pid_lock_acquire tests"
    exit 1
fi

echo "== H1: paused before publishing, fresh path"
d="$TMPROOT/h1"; mkdir -p "$d/hold"; lock="$d/x.lock"
start "$d" a helper "$lock" "$d/hold"
if wait_for "$d/hold/paused"; then
    assert_no_path "$lock" "H1: nothing is at the lock path while the first contender is paused"
    start "$d" b helper "$lock"
    wait_for "$d/b.res" || true
    rm -f "$d/hold/paused"
    wait_for "$d/a.res" || true
    assert_eq "$(res_rc "$d/b.res")" "0" "H1: the second contender takes the lock"
    assert_eq "$(res_rc "$d/a.res")" "1" "H1: the paused contender loses once it resumes"
    assert_eq "$(cat "$lock/pid")" "$(res_pid "$d/b.res")" "H1: the lock records the second contender"
else
    bad "H1: the first contender never reached the publish pause"
fi
: > "$d/release"

echo "== H2: paused before publishing, after breaking a dead holder"
d="$TMPROOT/h2"; mkdir -p "$d/hold"; lock="$d/x.lock"
mkdir -p "$lock"; dead_pid > "$lock/pid"
start "$d" a helper "$lock" "$d/hold"
# First pause: A's opening publish, which fails on the dead holder's lock.
if wait_for "$d/hold/paused"; then
    rm -f "$d/hold/paused"
    # Second pause: A has broken the stale lock and stamped its own.
    if wait_for "$d/hold/paused"; then
        assert_no_path "$lock" "H2: the broken lock is not visible pid-less while A is paused"
        start "$d" b helper "$lock"
        wait_for "$d/b.res" || true
        assert_eq "$(res_rc "$d/b.res")" "0" "H2: the second contender takes the lock"
        rm -f "$d/hold/paused"
        wait_for "$d/a.res" || true
        assert_eq "$(res_rc "$d/a.res")" "1" "H2: the paused contender loses once it resumes"
        assert_eq "$(cat "$lock/pid" 2>/dev/null)" "$(res_pid "$d/b.res")" \
            "H2: the winner's lock survives the paused contender"
    else
        bad "H2: the first contender never paused after breaking the stale lock"
    fi
else
    bad "H2: the first contender never reached the publish pause"
fi
: > "$d/release"

echo "== C1: control — the same pause in create-then-stamp"
d="$TMPROOT/c1"; mkdir -p "$d/hold"; lock="$d/x.lock"
start "$d" a legacy "$lock" "$d/hold"
if wait_for "$d/hold/paused"; then
    start "$d" b legacy "$lock"
    wait_for "$d/b.res" || true
    rm -f "$d/hold/paused"
    wait_for "$d/a.res" || true
    owners=0
    [[ "$(res_rc "$d/a.res")" == 0 ]] && owners=$((owners + 1))
    [[ "$(res_rc "$d/b.res")" == 0 ]] && owners=$((owners + 1))
    assert_eq "$owners" "2" "C1: create-then-stamp admits two owners under the pause"
else
    bad "C1: the legacy contender never reached the stamp pause"
fi
: > "$d/release"

echo "== H3: pid-less locks"
lock="$TMPROOT/h3.lock"
mkdir -p "$lock"; : > "$lock/started"
rc=0; fleet_pid_lock_acquire "$lock" "$$" || rc=$?
assert_eq "$rc" "1" "H3: a fresh pid-less lock is held"
assert_path "$lock/started" "H3: the fresh pid-less lock is left intact"
rc=0; FLEET_PID_LOCK_GRACE_SECS=0 fleet_pid_lock_acquire "$lock" "$$" || rc=$?
assert_eq "$rc" "0" "H3: a grace-old pid-less lock is broken and taken"
assert_eq "$FLEET_PID_LOCK_BROKEN" "none" "H3: the break reports a pid-less holder"
assert_eq "$(cat "$lock/pid")" "$$" "H3: the taken lock records our pid"
rm -rf "$lock"; mkdir -p "$lock"
rc=0; fleet_pid_lock_acquire "$lock" "$$" || rc=$?
if [[ "$default_races" == 60 ]]; then
    # Windows rename never replaces a directory; the grace path reclaims it.
    assert_eq "$rc" "1" "H3: an empty pid-less directory is held (native Windows)"
else
    assert_eq "$rc" "0" "H3: an empty pid-less directory is replaced at once"
fi

echo "== H4: live, own and dead holders"
lock="$TMPROOT/h4.lock"
sleep 600 & live=$!; LIVE_PIDS+=("$live")
mkdir -p "$lock"; echo "$live" > "$lock/pid"
rc=0; fleet_pid_lock_acquire "$lock" "$$" || rc=$?
assert_eq "$rc" "1" "H4: a live holder's lock is held"
assert_eq "$(cat "$lock/pid")" "$live" "H4: a live holder's lock is untouched"
echo "$$" > "$lock/pid"
rc=0; fleet_pid_lock_acquire "$lock" "$$" || rc=$?
assert_eq "$rc" "0" "H4: a lock recording our own pid is adopted"
dead=$(dead_pid); echo "$dead" > "$lock/pid"
rc=0; fleet_pid_lock_acquire "$lock" "$$" || rc=$?
assert_eq "$rc" "0" "H4: a dead holder's lock is broken and taken"
assert_eq "$FLEET_PID_LOCK_BROKEN" "$dead" "H4: the break names the dead holder"

echo "== H5: break tickets"
lock="$TMPROOT/h5.lock"; ticket="$lock.break-th5"
mkdir -p "$lock" "$ticket-1"; stale=$(dead_pid)
echo "$stale" > "$lock/pid"; echo h5 > "$lock/token"; echo "$live" > "$ticket-1/pid"
rc=0; FLEET_PID_LOCK_GRACE_SECS=0 fleet_pid_lock_acquire "$lock" "$$" || rc=$?
assert_eq "$rc" "1" "H5: a live breaker's ticket defers the break, whatever its age"
assert_eq "$(cat "$lock/token")" "h5" "H5: the stale lock waits for the live breaker"
assert_eq "$(cat "$ticket-1/pid")" "$live" "H5: the live breaker's ticket is left in place"
assert_no_path "$ticket-2" "H5: no ticket is taken past a live breaker"
rm -rf "$lock" "$ticket-"*; mkdir -p "$lock" "$ticket-1"
echo "$stale" > "$lock/pid"; echo h5 > "$lock/token"; dead_pid > "$ticket-1/pid"
rc=0; fleet_pid_lock_acquire "$lock" "$$" || rc=$?
assert_eq "$rc" "0" "H5: a dead breaker's ticket is passed over and the lock broken"
assert_eq "$FLEET_PID_LOCK_BROKEN" "$stale" "H5: the break names the lock's dead holder"
assert_no_path "$ticket-1" "H5: the dead breaker's ticket is removed with the publication"
assert_no_path "$ticket-2" "H5: the breaker's own ticket is removed with the publication"
rm -rf "$lock"; mkdir -p "$lock" "$ticket-1"
dead_pid > "$lock/pid"; echo h5 > "$lock/token"; echo "$$" > "$ticket-1/pid"
rc=0; fleet_pid_lock_acquire "$lock" "$$" || rc=$?
assert_eq "$rc" "1" "H5: a live ticket naming the caller's own pid still defers the break"
assert_no_path "$ticket-2" "H5: no ticket is taken past the caller-pid ticket"
rm -rf "$lock" "$ticket-"*

echo "== H6: lock contents, debris, argument contract"
d="$TMPROOT/h6"; mkdir -p "$d"; lock="$d/x.lock"
fleet_pid_lock_acquire "$lock" "$$"
assert_eq "$(cat "$lock/pid")" "$$" "H6: pid records the holder"
if [[ "$(cat "$lock/started")" =~ ^[0-9]+$ ]]; then
    ok "H6: started records an epoch"
else
    bad "H6: started is not an epoch: $(cat "$lock/started" 2>/dev/null)"
fi
echo "$(dead_pid)" > "$lock/pid"
fleet_pid_lock_acquire "$lock" "$$"
if [[ "$(cat "$lock/token")" =~ ^[A-Za-z0-9_]+$ ]]; then
    ok "H6: token records the publication"
else
    bad "H6: token is not a bare word: $(cat "$lock/token" 2>/dev/null)"
fi
assert_eq "$(cd "$d" && ls -A | tr '\n' ' ')" "x.lock " "H6: no init / stale / break siblings remain"
rc=0; fleet_pid_lock_acquire "" 2>/dev/null || rc=$?
assert_eq "$rc" "2" "H6: an empty path exits 2"

echo "== H7: a live breaker paused past the grace period"
d="$TMPROOT/h7"; mkdir -p "$d/hold"; lock="$d/x.lock"; ticket="$lock.break-th7"
mkdir -p "$lock"; dead_pid > "$lock/pid"; echo h7 > "$lock/token"
start "$d" a helper "$lock" "" "$d/hold" 0
apid=$STARTED
if wait_for "$d/hold/paused"; then
    assert_ticket_names_breaker "$ticket-1" "$apid" "$(tr -d '\r' < "$d/hold/paused")" "H7"
    start "$d" b helper "$lock" "" "" 0
    start "$d" c helper "$lock" "" "" 0
    wait_for "$d/b.res" || true
    wait_for "$d/c.res" || true
    assert_eq "$(res_rc "$d/b.res")" "1" "H7: a contender does not pass the live breaker's ticket"
    assert_eq "$(res_rc "$d/c.res")" "1" "H7: nor does a third contender"
    assert_eq "$(cat "$lock/token" 2>/dev/null)" "h7" "H7: the stale lock is untouched while its breaker is paused"
    assert_no_path "$ticket-2" "H7: no second ticket is taken"
    rm -f "$d/hold/paused"
    wait_for "$d/a.res" || true
    assert_eq "$(res_rc "$d/a.res")" "0" "H7: the resumed breaker breaks the lock and takes it"
    assert_eq "$(cat "$lock/pid" 2>/dev/null)" "$apid" "H7: the lock records the resumed breaker"
    assert_no_path "$ticket-1" "H7: the ticket is removed once the publication is gone"
    start "$d" e helper "$lock" "" "" 0
    wait_for "$d/e.res" || true
    assert_eq "$(res_rc "$d/e.res")" "1" "H7: a later contender finds the resumed breaker's lock held"
    assert_eq "$(cat "$lock/pid" 2>/dev/null)" "$apid" "H7: the resumed breaker's lock survives"
else
    bad "H7: the breaker never reached the break pause"
fi
: > "$d/release"

echo "== H8: a breaker killed while paused"
d="$TMPROOT/h8"; mkdir -p "$d/hold"; lock="$d/x.lock"; ticket="$lock.break-th8"
mkdir -p "$lock"; dead_pid > "$lock/pid"; echo h8 > "$lock/token"
start "$d" a helper "$lock" "" "$d/hold"
apid=$STARTED
if wait_for "$d/hold/paused"; then
    seam=$(tr -d '\r' < "$d/hold/paused")
    kill -9 "$apid" 2>/dev/null || true
    wait "$apid" 2>/dev/null || true
    [[ -n "$seam" ]] && kill -9 "$seam" 2>/dev/null || true
    rm -f "$d/hold/paused"
    start "$d" b helper "$lock"
    wait_for "$d/b.res" || true
    assert_eq "$(res_rc "$d/b.res")" "0" "H8: the next contender passes the dead breaker's ticket and takes the lock"
    assert_eq "$(cat "$lock/pid" 2>/dev/null)" "$(res_pid "$d/b.res")" "H8: the lock records the next contender"
    assert_no_path "$ticket-1" "H8: the dead breaker's ticket is removed"
    assert_no_path "$ticket-2" "H8: the next contender's ticket is removed"
else
    bad "H8: the breaker never reached the break pause"
fi
: > "$d/release"

echo "== H9: a breaker whose caller is killed while it is paused"
d="$TMPROOT/h9"; mkdir -p "$d/hold"; lock="$d/x.lock"; ticket="$lock.break-th9"
mkdir -p "$lock"; dead_pid > "$lock/pid"; echo h9 > "$lock/token"
start "$d" a helper "$lock" "" "$d/hold" 0
apid=$STARTED
if wait_for "$d/hold/paused"; then
    tpid=$(tr -d '\r' < "$ticket-1/pid" 2>/dev/null || true)
    [[ -n "$tpid" ]] && LIVE_PIDS+=("$tpid")
    assert_ticket_names_breaker "$ticket-1" "$apid" "$(tr -d '\r' < "$d/hold/paused")" "H9"
    kill -9 "$apid" 2>/dev/null || true
    wait "$apid" 2>/dev/null || true
    if [[ -n "$tpid" ]] && kill -0 "$tpid" 2>/dev/null; then
        ok "H9: the ticket's holder outlives its killed caller"
    else
        bad "H9: the ticket's holder died with its caller (pid ${tpid:-none})"
    fi
    start "$d" b helper "$lock" "" "" 0
    wait_for "$d/b.res" || true
    assert_eq "$(res_rc "$d/b.res")" "1" "H9: a contender does not pass the orphaned breaker's ticket"
    assert_eq "$(cat "$lock/token" 2>/dev/null)" "h9" "H9: the stale lock is untouched while the orphan is paused"
    assert_no_path "$ticket-2" "H9: no second ticket is taken"
    rm -f "$d/hold/paused"
    if wait_gone "$lock"; then
        ok "H9: the resumed orphan breaks the stale lock"
    else
        bad "H9: the resumed orphan never broke the stale lock"
    fi
    start "$d" c helper "$lock" "" "" 0
    wait_for "$d/c.res" || true
    start "$d" e helper "$lock" "" "" 0
    wait_for "$d/e.res" || true
    assert_eq "$(res_rc "$d/c.res")" "0" "H9: a contender takes the lock the orphan broke"
    assert_eq "$(res_rc "$d/e.res")" "1" "H9: a third contender finds it held"
    assert_eq "$(cat "$lock/pid" 2>/dev/null)" "$(res_pid "$d/c.res")" "H9: the lock records its sole owner"
else
    bad "H9: the breaker never reached the break pause"
fi
: > "$d/release"

echo "== H10: the pause marker appears with its pid"
d="$TMPROOT/h10"; mkdir -p "$d/hold"; pauses=200
python3 -c "$_FLEET_PID_LOCK_PY"'
for _ in range(int(sys.argv[2])):
    hold_at(sys.argv[1])
' "$d/hold" "$pauses" &
writer=$!
LIVE_PIDS+=("$writer")
# Prints "<pauses read> <first reads without a whole line>". A short first read
# is reread until whole, so the marker is never removed under its writer.
python3 - "$d/hold/paused" "$pauses" > "$d/reads" <<'PY' || true
import os, sys, time
paused, pauses = sys.argv[1], int(sys.argv[2])
seen = short = 0
while seen < pauses:
    deadline = time.time() + 10
    first = None
    while time.time() < deadline:
        try:
            with open(paused, "rb") as f:
                data = f.read()
        except OSError:
            continue
        if first is None:
            first = data
        if data.endswith(b"\n"):
            break
    else:
        break
    seen += 1
    short += not first.endswith(b"\n")
    os.remove(paused)
print(seen, short)
PY
kill "$writer" 2>/dev/null || true
wait "$writer" 2>/dev/null || true
seen="" short=""
read -r seen short < <(tr -d '\r' < "$d/reads") || true
assert_eq "$seen" "$pauses" "H10: every pause is read"
assert_eq "$short" "0" "H10: no read finds the marker without its pid"

# run_races <prim> <label> <seed> — two-contender races, BATCH at a time.
# <seed> `fresh` races on an absent path, `dead` on a dead holder's lock.
# Contenders block on one read of a FIFO held open read-write; owners stay
# alive until every contender in the batch has reported, so a second win is a
# concurrent owner, never a successor to an exited one.
# Sets RACE_SINGLE / RACE_DOUBLE / RACE_NONE / RACE_MISMATCH.
run_races() {
    local prim="$1" label="$2" seed="$3"
    local done_n=0 b=0 dead
    dead=$(dead_pid)
    RACE_SINGLE=0 RACE_DOUBLE=0 RACE_NONE=0 RACE_MISMATCH=0
    while (( done_n < RACES )); do
        local n=$(( RACES - done_n < BATCH ? RACES - done_n : BATCH ))
        local d="$TMPROOT/$label/b$b" go="$TMPROOT/$label/go$b" i
        local pids=()
        mkdir -p "$d"
        mkfifo "$go"
        exec 3<>"$go"
        for (( i = 0; i < n; i++ )); do
            if [[ "$seed" == dead ]]; then
                mkdir -p "$d/r$i"; echo "$dead" > "$d/r$i/pid"
            fi
            FLEET_TEST_BARRIER=1 bash "$CONTENDER" "$HELPER" "$prim" "$d/r$i" "$d/r$i.a" "$d/release" &
            pids+=($!)
            FLEET_TEST_BARRIER=1 bash "$CONTENDER" "$HELPER" "$prim" "$d/r$i" "$d/r$i.b" "$d/release" &
            pids+=($!)
        done
        sleep 0.2
        printf '%*s' $(( 2 * n )) '' | tr ' ' x >&3
        for (( i = 0; i < n; i++ )); do
            wait_for "$d/r$i.a" 600 || true
            wait_for "$d/r$i.b" 600 || true
            local wins=0 winner=""
            if [[ "$(res_rc "$d/r$i.a" 2>/dev/null)" == 0 ]]; then wins=$((wins + 1)); winner=$(res_pid "$d/r$i.a"); fi
            if [[ "$(res_rc "$d/r$i.b" 2>/dev/null)" == 0 ]]; then wins=$((wins + 1)); winner=$(res_pid "$d/r$i.b"); fi
            case "$wins" in
                1) RACE_SINGLE=$((RACE_SINGLE + 1))
                   [[ "$(cat "$d/r$i/pid" 2>/dev/null)" == "$winner" ]] || RACE_MISMATCH=$((RACE_MISMATCH + 1)) ;;
                2) RACE_DOUBLE=$((RACE_DOUBLE + 1)) ;;
                *) RACE_NONE=$((RACE_NONE + 1)) ;;
            esac
        done
        : > "$d/release"
        for i in "${pids[@]}"; do wait "$i" 2>/dev/null || true; done
        exec 3>&-
        rm -rf "$d" "$go"
        done_n=$((done_n + n))
        b=$((b + 1))
    done
    echo "EVIDENCE: $label: races=$RACES single=$RACE_SINGLE double=$RACE_DOUBLE none=$RACE_NONE mismatch=$RACE_MISMATCH (batch $BATCH)"
}

fifo_barrier_ok() {
    local probe="$TMPROOT/fifo-probe"
    mkfifo "$probe" 2>/dev/null || return 1
    ( exec 3<>"$probe" ) 2>/dev/null || return 1
    rm -f "$probe"
}

echo "== D1: a holder this process may not signal is alive"
denied=$(LC_ALL=C bash -c 'kill -0 1' 2>&1) || true
if [[ "$denied" == *"o such process"* ]]; then
    echo "  (no pid 1 on this host; not run)"
else
    d="$TMPROOT/denied"
    mkdir -p "$d/lock"
    printf '1\n' > "$d/lock/pid"
    printf 'pid1\n' > "$d/lock/token"
    rc=0
    ( source "$HELPER"; fleet_pid_lock_acquire "$d/lock" ) || rc=$?
    assert_eq "$rc" 1 "D1: its lock is held"
    assert_eq "$(cat "$d/lock/token")" pid1 "D1: and is not replaced"
fi

if ! fifo_barrier_ok; then
    echo "  (no read-write FIFO on this host; race arms S1-S2 not run)"
else
    echo "== S1: $RACES fresh-path races"
    run_races helper fresh fresh
    assert_eq "$RACE_SINGLE" "$RACES" "S1: every fresh race has exactly one owner"
    assert_eq "$RACE_MISMATCH" "0" "S1: every lock records its owner"

    echo "== S2: $RACES dead-holder races"
    run_races helper stale dead
    assert_eq "$RACE_SINGLE" "$RACES" "S2: every dead-holder race has exactly one owner"
    assert_eq "$RACE_MISMATCH" "0" "S2: every broken lock records its new owner"

    echo "== S2 control: create-then-stamp through the same harness (logged)"
    run_races legacy stale-legacy dead
fi

summarize "fleet_pid_lock_acquire tests"
