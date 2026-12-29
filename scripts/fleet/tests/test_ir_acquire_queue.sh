#!/usr/bin/env bash
# ir-acquire liveness while queued: CPU slot walks serialize on the cpu/walk
# gate, a request short of slots holds none, two full-budget benchmarks both
# get their slots, and a signal ends a queued requester or a no-command hold
# instead of resuming it.
#
# Every case runs on its own lock root. SIGINT is not exercised: a background
# job of a non-interactive shell starts with it ignored, and bash cannot trap
# a signal that was ignored on entry.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
HELPERS="$REPO_ROOT/engine/tools/lib/concurrency_helpers.sh"
ACQUIRE="$REPO_ROOT/engine/tools/bin/ir-acquire"
QUIET_WINDOW="$REPO_ROOT/engine/tools/lib/quiet_window.py"

# shellcheck source=lib_assert.sh
source "$SCRIPT_DIR/lib_assert.sh"

for subject in "$ACQUIRE" "$QUIET_WINDOW"; do
    if [[ ! -f "$subject" ]]; then
        echo "SKIP: subject not found at $subject" >&2
        exit 3
    fi
done

TMP_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/ir-acquire-queue.XXXXXX")
PIDS=()
# A child forked for `cmd &` and signalled before it execs runs this inherited
# trap; only the suite's own shell may kill the cases and remove TMP_ROOT. The
# child leaves through a bare `exit`, which keeps its signal status. Bash 3.2
# has no BASHPID, and its BASH_SUBSHELL reads 0 in a `cmd &` child, so the
# fallback asks a fresh sh for its parent's pid.
cleanup() {
    [[ "${BASHPID:-$(exec sh -c 'echo "$PPID"')}" == "$$" ]] || exit
    local p
    for p in ${PIDS[@]+"${PIDS[@]}"}; do kill -KILL "$p" 2>/dev/null || true; done
    for p in ${PIDS[@]+"${PIDS[@]}"}; do wait "$p" 2>/dev/null || true; done
    rm -rf "$TMP_ROOT"
}
trap cleanup EXIT

unset IR_QUIET_OWNER IR_RUN_LOCK_TOKEN IR_ACQUIRE_HOLDER_PID IR_ACQUIRE_HELD_VERB IR_ACQUIRE_NEED_HOLDER
export FLEET_STATE_DIR="$TMP_ROOT/fleet-state"
export FLEET_CONF=/dev/null
export IR_QUIET_LINGER=0
export IR_QUIET_MAX=10
export IR_QUIET_DRAIN=1
export IR_QUIET_SETTLE_CPU=0.25
export IR_QUIET_SETTLE_SAMPLE=0.05

# case_root <name> — a fresh lock root, exported for the case.
case_root() {
    export CASE="$TMP_ROOT/$1"
    mkdir -p "$CASE"
    export IR_LOCK_ROOT="$CASE/locks"
}

# seed_gate <pid> — stamps cpu/walk for <pid> through the lock primitive.
seed_gate() {
    bash -c 'source "$1"; _ir_try_lock "$IR_LOCK_ROOT/cpu/walk" "$2" ""' _ "$HELPERS" "$1"
}

# wait_bounded <pid> <secs> — reaps <pid> into WAIT_RC, SIGKILLing it first if
# it outlives <secs>; a requester that ignored its signal reads 137.
wait_bounded() {
    local pid="$1" secs="$2" dog
    ( sleep "$secs"; kill -KILL "$pid" 2>/dev/null ) </dev/null >/dev/null 2>&1 &
    dog=$!
    WAIT_RC=0
    wait "$pid" || WAIT_RC=$?
    kill "$dog" 2>/dev/null
    wait "$dog" 2>/dev/null
}

# with_default_signal <SIG> <cmd...> & — execs <cmd> with <SIG> at its default
# disposition, so `$!` is <cmd> itself; background calls only. A suite started
# with a signal ignored (fleet-jobs ignores HUP) passes that to every child,
# and bash cannot trap a signal ignored on entry.
with_default_signal() {
    exec python3 -c 'import os, signal, sys
signal.signal(getattr(signal, "SIG" + sys.argv[1]), signal.SIG_DFL)
os.execvp(sys.argv[2], sys.argv[2:])' "$@"
}

slot_owners() {
    local f
    for f in "$IR_LOCK_ROOT"/cpu/slot-*/owner; do
        [[ -f "$f" ]] && head -n 1 "$f"
    done
}

# wait_for <secs> <cmd...> — polls <cmd> every 0.05 s until it succeeds.
wait_for() {
    local secs="$1" i
    shift
    for (( i = 0; i < secs * 20; i++ )); do
        "$@" 2>/dev/null && return 0
        sleep 0.05
    done
    return 1
}

echo "== a held walk gate holds every CPU acquisition"
case_root gate
sleep 300 & gate_holder=$!
PIDS+=("$gate_holder")
seed_gate "$gate_holder"
assert_eq "$(head -n 1 "$IR_LOCK_ROOT/cpu/walk/owner" 2>/dev/null)" "$gate_holder" \
    "the gate is seeded for a live holder"
"$ACQUIRE" --timeout 10 cpu 1 -- touch "$CASE/M" 2>"$CASE/err" & requester=$!
PIDS+=("$requester")
sleep 1
assert_eq "$([[ -e "$CASE/M" ]] && echo ran || echo held)" "held" \
    "the command does not run while another process holds the gate"
assert_absent "$(slot_owners)" "$requester" "the requester owns no slot while the gate is held"
kill "$gate_holder" 2>/dev/null
wait "$gate_holder" 2>/dev/null
wait_bounded "$requester" 8
assert_eq "$WAIT_RC" "0" "the requester takes a dead holder's gate and runs"
assert_eq "$([[ -e "$CASE/M" ]] && echo ran || echo held)" "ran" "the command ran after the gate freed"
assert_eq "$([[ -e "$IR_LOCK_ROOT/cpu/walk/owner" ]] && echo held || echo free)" "free" \
    "the gate is released once the walk ends"

echo "== a request too large for the free slots holds none of them"
case_root short
export IR_CPU_BUDGET=14
"$ACQUIRE" cpu 8 -- sh -c 'echo $$ > "$1"; exec sleep 300' _ "$CASE/held-pid" & holder=$!
PIDS+=("$holder")
wait_for 5 test -f "$IR_LOCK_ROOT/cpu/slot-8/owner"
"$ACQUIRE" --timeout 30 cpu 10 -- touch "$CASE/M" 2>"$CASE/err" & waiter=$!
PIDS+=("$waiter")
wait_for 5 test -d "$IR_LOCK_ROOT/.held/$waiter"
samples=0 seen=0 sample_end=$(( SECONDS + 3 ))
until (( samples >= 50 && SECONDS >= sample_end )); do
    samples=$(( samples + 1 ))
    [[ $'\n'"$(slot_owners)"$'\n' != *$'\n'"$waiter"$'\n'* ]] || seen=$(( seen + 1 ))
done
assert_eq "$seen" "0" "no read shows a slot the waiter took"
small_rc=0
"$ACQUIRE" --timeout 5 cpu 2 -- true 2>/dev/null || small_rc=$?
assert_eq "$small_rc" "0" "a two-slot request is granted while it waits"
assert_eq "$([[ -e "$CASE/M" ]] && echo ran || echo waiting)" "waiting" "the large request is still waiting"
kill -KILL "$holder" "$(cat "$CASE/held-pid")" 2>/dev/null
wait "$holder" 2>/dev/null
wait_bounded "$waiter" 15
assert_eq "$WAIT_RC" "0" "a dead holder's slots count as free"
unset IR_CPU_BUDGET

echo "== two full-budget benchmarks both get their slots"
case_root livelock
IR_CPU_BUDGET=14 "$ACQUIRE" --timeout 20 benchmark -- true >"$CASE/a.out" 2>&1 & a_pid=$!
IR_CPU_BUDGET=14 "$ACQUIRE" --timeout 20 benchmark -- true >"$CASE/b.out" 2>&1 & b_pid=$!
PIDS+=("$a_pid" "$b_pid")
wait_bounded "$a_pid" 30; a_rc=$WAIT_RC
wait_bounded "$b_pid" 30; b_rc=$WAIT_RC
assert_eq "$a_rc" "0" "the first concurrent 13-slot benchmark runs"
assert_eq "$b_rc" "0" "the second concurrent 13-slot benchmark runs"
assert_absent "$(cat "$CASE/a.out" "$CASE/b.out")" "timeout waiting" "neither benchmark times out on slots"

# signal_case <TERM|HUP> <expected-rc>
signal_case() {
    local sig="$1" want="$2" slots holder queued
    echo "== $sig ends a queued requester"
    case_root "signal-$sig"
    IR_CPU_BUDGET=2 "$ACQUIRE" cpu 2 -- sh -c "until [ -f '$CASE/R' ]; do sleep .05; done" & holder=$!
    PIDS+=("$holder")
    wait_for 5 test -f "$IR_LOCK_ROOT/cpu/slot-2/owner"
    slots="$(slot_owners | sort -u)"
    assert_eq "$slots" "$holder" "the holder owns both slots"
    IR_CPU_BUDGET=2 with_default_signal "$sig" "$ACQUIRE" --timeout 30 cpu 1 -- touch "$CASE/M" \
        2>/dev/null & queued=$!
    PIDS+=("$queued")
    sleep 0.5
    kill -"$sig" "$queued"
    wait_bounded "$queued" 2
    assert_eq "$WAIT_RC" "$want" "$sig ends the queued requester within 2 s"
    : > "$CASE/R"
    wait "$holder" 2>/dev/null
    sleep 1
    assert_eq "$([[ -e "$CASE/M" ]] && echo ran || echo absent)" "absent" \
        "the signalled requester never runs its command"
}
signal_case TERM 143
signal_case HUP 129

echo "== TERM ends a no-command hold"
case_root hold
"$ACQUIRE" gpu 2>"$CASE/err" & hold=$!
PIDS+=("$hold")
held=false
wait_for 5 grep -q 'held;' "$CASE/err" && held=true
assert_eq "$held" "true" "the hold prints its banner"
sleeper="$(pgrep -P "$hold" 2>/dev/null | head -n 1)"
kill -TERM "$hold"
wait_bounded "$hold" 2
assert_eq "$WAIT_RC" "143" "TERM ends the hold within 2 s"
assert_eq "$([[ -e "$IR_LOCK_ROOT/gpu/lock" ]] && echo held || echo free)" "free" \
    "the hold releases the gpu lock"
sleeper_left=false
[[ -z "$sleeper" ]] || wait_for 1 sh -c '! kill -0 "$1"' _ "$sleeper" || sleeper_left=true
assert_eq "$sleeper_left" "false" "the hold leaves no sleep child behind"

# bound_case <stamp> <wait...> — runs <wait> with a 1 s bound against a lock
# another process holds. The clock reads 100 once, then <stamp>; the first retry
# sleep frees the lock. Prints `granted` or `expired`.
bound_case() {
    local stamp="$1"; shift
    bash -c '
        source "$1"; stamp="$2"; shift 2
        export IR_CPU_BUDGET=1 IR_QUEUE_TIMEOUT=1
        clock="$IR_LOCK_ROOT/clock-read"
        contended="$IR_LOCK_ROOT/gpu/lock"
        [[ "$1" != ir_acquire_cpu ]] || contended="$IR_LOCK_ROOT/cpu/slot-1"
        mkdir -p "${contended%/*}"
        _ir_try_lock "$contended" "$PPID" "$(ir_owner_token_for_pid "$PPID")" || exit 9
        if [[ "$1" == _ir_lease_reacquire ]]; then
            lease="$(_ir_lease_dir "$(ir_gpu_lease_create)")"
            mkdir "$lease/released"
            set -- "$1" "$lease" 1
        fi
        date() { if [[ -e "$clock" ]]; then echo "$stamp"; else : > "$clock"; echo 100; fi; }
        sleep() { _ir_lock_detach "$contended"; }
        "$@" 2>/dev/null && echo granted || echo expired
    ' _ "$HELPERS" "$stamp" "$@"
}

echo "== a second boundary does not end a wait before its bound"
for wait_call in "ir_acquire_exclusive lock gpu" "ir_acquire_cpu 1" "_ir_lease_reacquire"; do
    name="${wait_call%% *}"
    case_root "bound-early-$name"
    # shellcheck disable=SC2086
    assert_eq "$(bound_case 101 $wait_call)" "granted" "$name: one boundary inside a 1 s bound keeps waiting"
    case_root "bound-late-$name"
    # shellcheck disable=SC2086
    assert_eq "$(bound_case 102 $wait_call)" "expired" "$name: a reading above the bound gives up"
done

export IR_QUIET_GUARD=off IR_CPU_BUDGET=4 IR_QUEUE_TIMEOUT=12
# place <queue> <pid>: whether <pid> has a published place there.
place() {
    local dir="$IR_LOCK_ROOT/$1/queue" name pid
    [[ -f "$dir/arrivals" ]] || return 1
    while read -r name; do
        [[ -f "$dir/$name" ]] || continue
        read -r pid < "$dir/$name"
        [[ "$pid" == "$2" ]] && return 0
    done < "$dir/arrivals"
    return 1
}
# seed_place <name> <kind> <state> [<stamp>]: a GPU place of this live shell,
# published on first use and refreshed after that.
seed_place() {
    local dir="$IR_LOCK_ROOT/gpu/queue"
    mkdir -p "$dir/live"
    printf '%s\n\n%s %s %s 0\n' "$$" "${4:-$(date +%s)}" "$2" "$3" > "$dir/.seed"
    mv -f "$dir/.seed" "$dir/$1"
    [[ ! -e "$dir/live/$1" ]] || return 0
    : > "$dir/live/$1"
    echo "$1" >> "$dir/arrivals"
}
unseed_place() { rm -f "$IR_LOCK_ROOT/gpu/queue/live/$1" "$IR_LOCK_ROOT/gpu/queue/$1"; }
no_reservation() { ! place cpu "$bench"; }
await_place() {
    if wait_for 2 place "$1" "$2"; then
        ok "$3 publishes its $1 place"
    else
        bad "$3 publishes its $1 place"
    fi
}
hold_resource() {
    local tag="$1"; shift
    "$ACQUIRE" "$@" -- sh -c 'touch "$1.ready"; until test -e "$1.go"; do sleep .05; done' \
        _ "$CASE/$tag" & HOLD=$!
    PIDS+=("$HOLD")
    wait_for 5 test -e "$CASE/$tag.ready" || bad "$tag acquired"
}
record_grant() {
    local tag="$1"; shift
    "$ACQUIRE" "$@" -- sh -c 'printf %s "$1" >> "$2"' _ "$tag" "$CASE/order" & REQUEST=$!
    PIDS+=("$REQUEST")
}

case_root fifo
hold_resource blocker gpu
for n in 1 2 3 4 5; do
    record_grant "$n" gpu
    await_place gpu "$REQUEST" "waiter $n"
done
touch "$CASE/blocker.go"
wait
assert_eq "$(cat "$CASE/order")" 12345 "five GPU waiters run in arrival order"

case_root nonblock
seed_place 1 ordinary waiting
"$ACQUIRE" --nonblock gpu -- true
assert_eq "$?" 1 "a live waiter alone makes a free GPU contended"
seed_place 1 ordinary waiting 1
"$ACQUIRE" --nonblock gpu -- true
assert_eq "$?" 0 "an expired place with a reused live pid does not block"

case_root departed
hold_resource blocker gpu
for how in TERM KILL timeout; do
    "$ACQUIRE" --timeout 1 gpu -- false 2>"$CASE/$how.err" & queued=$!
    await_place gpu "$queued" "$how waiter"
    [[ "$how" == timeout ]] || kill -"$how" "$queued"
    wait "$queued" 2>/dev/null
    if [[ "$how" != KILL ]]; then
        place gpu "$queued" && bad "$how leaves a place" || ok "$how drops its place"
    fi
done
record_grant next gpu
touch "$CASE/blocker.go"
wait
assert_eq "$(cat "$CASE/order")" next "departed waiters do not block the next grant"

case_root mixed
"$ACQUIRE" gpu -- bash -c '
    "$IR_ACQUIRE_TOOL" --lease-release "$IR_RUN_LOCK_TOKEN" || exit 1
    echo "$IR_RUN_LOCK_TOKEN" > "$1/token"
    until test -e "$1/done"; do sleep .05; done' _ "$CASE" & lender=$!
PIDS+=("$lender")
wait_for 4 test -s "$CASE/token"
hold_resource blocker gpu
record_grant A gpu
await_place gpu "$REQUEST" capture
record_grant B benchmark
bench=$REQUEST
await_place gpu "$bench" benchmark
assert_absent "$(slot_owners)" "$bench" "a benchmark waiting for GPU owns no slots"
"$ACQUIRE" --timeout 1 cpu 2 -- true
assert_eq "$?" 0 "a two-slot build runs while GPU is held"
"$ACQUIRE" --lease-reacquire "$(cat "$CASE/token")" & borrower=$!
await_place gpu "$borrower" reacquire
record_grant D gpu
await_place gpu "$REQUEST" last
touch "$CASE/blocker.go"
wait "$borrower" && printf C >> "$CASE/order"
touch "$CASE/done"
wait
assert_eq "$(cat "$CASE/order")" ABCD "GPU, benchmark, reacquire and GPU share one queue"

case_root streams
export IR_CPU_BUDGET=14
for n in 1 2 3 4 5 6; do
    hold_resource "build$n" cpu 2
done
record_grant B benchmark
await_place cpu "$REQUEST" benchmark
for n in 1 2 3 4 5 6; do
    record_grant x cpu 2
    await_place cpu "$REQUEST" "later build $n"
done
touch "$CASE"/build{1,2,3,4,5,6}.go
wait
assert_eq "$(cat "$CASE/order")" Bxxxxxx "six build streams cannot pass a reserved benchmark"

case_root gap
export IR_CPU_BUDGET=3
hold_resource hog cpu 2
IR_RESERVATION_SECONDS=2 record_grant B benchmark
bench=$REQUEST
await_place cpu "$bench" benchmark
record_grant x cpu 1
wait "$REQUEST"
assert_eq "$(cat "$CASE/order")" x "a build runs during the reservation gap"
wait_for 2 no_reservation && ok "reservation lapsed" || bad "reservation lapsed"
touch "$CASE/hog.go"
wait

for mode in normal guarded; do
    case_root "miss-$mode"
    hold_resource hog cpu 2
    record_grant U benchmark
    bench=$REQUEST
    await_place cpu "$bench" benchmark
    hold_resource capture gpu
    touch "$CASE/hog.go"
    wait_for 4 no_reservation || bad "GPU miss ends the reservation"
    if [[ "$mode" == guarded ]]; then
        record_grant D gpu
        await_place gpu "$REQUEST" "intervening capture"
        record_grant G --quiet-guard benchmark
        await_place gpu "$REQUEST" "guarded slot holder"
        expected=GUD
    else
        "$ACQUIRE" --timeout 2 cpu 2 -- true
        assert_eq "$?" 0 "builds resume after a GPU miss"
        record_grant D gpu
        await_place gpu "$REQUEST" "late capture"
        expected=UD
    fi
    touch "$CASE/capture.go"
    wait
    assert_eq "$(cat "$CASE/order")" "$expected" "GPU miss gives priority to $mode turn"
done

yielding() { grep -q " bundle yielding " "$IR_LOCK_ROOT/gpu/queue/"[0-9]* 2>/dev/null; }

# Later captures pass the first benchmark while running builds finish, so one
# queued behind it must not stop them. A miss still ends that for all of them.
case_root two-benchmarks
hold_resource hog cpu 2
record_grant U benchmark
await_place cpu "$REQUEST" "the first benchmark"
record_grant V benchmark
await_place gpu "$REQUEST" "the second benchmark"
wait_for 4 yielding || bad "the first benchmark lets captures pass"
"$ACQUIRE" --timeout 3 gpu -- true
assert_eq "$?" 0 "a capture runs while two benchmarks wait for a build"
touch "$CASE/hog.go"
wait
assert_eq "$(cat "$CASE/order")" UV "both benchmarks run in order after the build"

# A hold on what a queued benchmark needs (<hold...>) runs a capture inside it,
# at depth <depth>. With <miss>, no benchmark lets captures pass any more.
nested_case() {
    local name="$1" depth="$2" miss="$3" started; shift 3
    case_root "nested-$name"
    "$ACQUIRE" "$@" -- bash -c '
        [[ -z "${IR_RUN_LOCK_TOKEN:-}" ]] || "$IR_ACQUIRE_TOOL" --lease-release "$IR_RUN_LOCK_TOKEN"
        touch "$CASE/lent"
        until test -e "$CASE/go"; do sleep .05; done
        inner=(sh -c "printf C >> \"\$CASE/order\"")
        [[ "$2" == 1 ]] || inner=(bash -c '\''
            "$IR_ACQUIRE_TOOL" --lease-release "$IR_RUN_LOCK_TOKEN"
            "$1" --timeout 5 gpu -- sh -c "printf D >> \"\$CASE/order\"" || exit 1
            "$IR_ACQUIRE_TOOL" --timeout 5 --lease-reacquire "$IR_RUN_LOCK_TOKEN" || exit 1
            printf C >> "$CASE/order"'\'' _ "$1")
        "$1" --timeout 5 gpu -- "${inner[@]}" || exit 1
        [[ -z "${IR_RUN_LOCK_TOKEN:-}" ]] ||
            "$IR_ACQUIRE_TOOL" --timeout 5 --lease-reacquire "$IR_RUN_LOCK_TOKEN" || exit 1
        printf P >> "$CASE/order"' _ "$ACQUIRE" "$depth" & outer=$!
    PIDS+=("$outer")
    wait_for 5 test -e "$CASE/lent" || bad "$name: the outer hold starts"
    if $miss; then seed_place 1 bundle waiting; fi
    record_grant U benchmark
    await_place gpu "$REQUEST" "$name: the first benchmark"
    record_grant V benchmark
    await_place gpu "$REQUEST" "$name: the second benchmark"
    $miss || [[ "$1" == perf ]] || wait_for 4 yielding || bad "$name: a benchmark lets captures pass"
    touch "$CASE/go"
    wait "$outer"
    assert_eq "$?" 0 "$name: the nested capture runs and the outer hold finishes"
    unseed_place 1
    wait
    assert_eq "$(cat "$CASE/order")" "$( (( depth == 1 )) && echo CPUV || echo DCPUV)" \
        "$name: both queued benchmarks run after the hold"
}
nested_case benchmark 1 false benchmark
nested_case benchmark-miss 1 true benchmark
nested_case benchmark-deep 2 true benchmark
nested_case cpu-miss 1 true cpu 2
nested_case perf 1 false perf

# A claim to be nested counts only while the named process owns such a lock.
case_root nested-stale
seed_place 1 bundle waiting
IR_ACQUIRE_NEED_HOLDER="$$ " "$ACQUIRE" --timeout 1 gpu -- true 2>/dev/null
assert_eq "$?" 1 "a hold that is gone does not pass a queued benchmark"

# join_request <tag> [<step>]: queues for the GPU in the background and records
# <tag> when granted. It stops once until <tag>.go exists: with `before`, just
# before the append that publishes its place, and with `after`, just after it.
join_request() {
    bash -c '
        source "$1"; tag="$2" step="${3:-}"
        stop() {
            [[ "$step" == "$1" ]] || return 0
            touch "$CASE/$tag.at"
            until [[ -e "$CASE/$tag.go" ]]; do command sleep 0.02; done
        }
        printf() {
            if [[ "$1" == "%s\n" && "${2:-}" == "${_IR_PLACE_gpu##*/}" ]]; then
                stop before
                step="${step#before}"
            fi
            builtin printf "$@"
        }
        awk() { stop after; command awk "$@"; }
        ir_acquire_exclusive lock gpu && printf %s "$tag" >> "$CASE/order"
    ' _ "$HELPERS" "$@" & REQUEST=$!
    PIDS+=("$REQUEST")
}

# A request that takes no place refuses a lock from the append on, as one that
# waits does, and not before it: a request stopped there can still be passed.
for step in before after; do
    case_root "nonblock-$step"
    join_request A "$step"
    wait_for 5 test -e "$CASE/A.at" || bad "nonblock $step: the join stops at its append"
    for verb in gpu benchmark; do
        "$ACQUIRE" --nonblock "$verb" -- true
        assert_eq "$?" "$([[ "$step" == after ]] && echo 1 || echo 0)" \
            "--nonblock $verb while a join is stopped just $step its append"
    done
    touch "$CASE/A.go"
    wait "$REQUEST"
    assert_eq "$(cat "$CASE/order")" A "the join stopped $step its append is granted"
done

# The last place leaves while two requests are joining.
case_root join-drained
hold_resource blocker gpu
seed_place 5 ordinary waiting
join_request A before
first=$REQUEST
wait_for 5 test -e "$CASE/A.at" || bad "the first join stops before its append"
unseed_place 5
join_request B before
wait_for 5 test -e "$CASE/B.at" || bad "the second join stops before its append"
touch "$CASE/A.go"
await_place gpu "$first" "the first join"
touch "$CASE/B.go"
await_place gpu "$REQUEST" "the second join"
touch "$CASE/blocker.go"
wait
assert_eq "$(cat "$CASE/order")" AB "two joins across a drained queue run in the order they were published"

# Requests come and go while one join stands still. Stopped before its append
# it has no place yet; stopped after it, its place is ahead of all of them.
for step in before after; do
    case_root "join-$step"
    hold_resource blocker gpu
    join_request A "$step"
    slow=$REQUEST
    wait_for 5 test -e "$CASE/A.at" || bad "$step: the slow join stops at its append"
    join_request B
    await_place gpu "$REQUEST" "$step: the second join"
    passing=()
    for n in 1 2 3 4 5 6; do
        join_request x
        await_place gpu "$REQUEST" "$step: passing waiter $n"
        passing+=("$REQUEST")
    done
    kill -KILL "${passing[@]}"
    wait "${passing[@]}" 2>/dev/null
    join_request C
    await_place gpu "$REQUEST" "$step: the last join"
    if [[ "$step" == after ]]; then
        touch "$CASE/blocker.go"
        wait "$HOLD"
        sleep 0.5
        assert_eq "$(cat "$CASE/order" 2>/dev/null)" "" "a free lock waits for a published request that is stopped"
    fi
    touch "$CASE/A.go"
    await_place gpu "$slow" "$step: the slow join"
    touch "$CASE/blocker.go"
    wait
    assert_eq "$(cat "$CASE/order")" "$([[ "$step" == after ]] && echo ABC || echo BCA)" \
        "a join stopped $step its append runs in the order of the appends"
done

case_root returning
seed_place 1 ordinary parked
hold_resource hog cpu 2
record_grant B benchmark
bench=$REQUEST
wait_for 4 yielding && ok "a benchmark passes a parked waiter" || bad "a benchmark passes a parked waiter"
seed_place 1 ordinary waiting
wait_for 4 no_reservation && ok "an earlier waiter that returns ends the reservation" ||
    bad "an earlier waiter that returns ends the reservation"
touch "$CASE/hog.go"
wait "$HOLD"
"$ACQUIRE" --timeout 2 cpu 2 -- true
assert_eq "$?" 0 "builds run while the returned waiter has its turn"
sleep 1
printf E >> "$CASE/order"
unseed_place 1
wait
assert_eq "$(cat "$CASE/order")" EB "an earlier waiter that returns goes before a yielding benchmark"

# The waiter returns after the benchmark has checked its turn and counted slots.
case_root returning-late
seed_place 1 ordinary parked
late="$(bash -c '
    source "$1"
    _ir_cpu_slots_free() {
        printf "%s\n\n%s ordinary waiting 0\n" "$PPID" "$(date +%s)" > "$IR_LOCK_ROOT/gpu/queue/1"
    }
    nonblock=false
    ir_acquire_bundle 2 3 1 2>/dev/null && echo granted || echo waited
' _ "$HELPERS")"
assert_eq "$late" waited "a waiter that returns during the slot count keeps its turn"

# return_at <refusals> <queue> <lock> <request...>: an earlier waiter in <queue>
# returns just before the request takes <lock>, after its turn was checked. The
# first <refusals> renames that give a lock back fail. The waiter leaves at the
# first retry sleep, or after refusals at the first one that finds no lock held.
# Prints the locks held at that sleep, then the outcome. With <lock> `released`, the lease starts on a lock its release
# could not rename, with the waiter already back.
return_at() {
    bash -c '
        source "$1"; refusals="$2" refused="$2" queue="$3" step="$4"; shift 4
        export IR_CPU_BUDGET=3
        first="$IR_LOCK_ROOT/$queue/queue/1" back=false
        mkdir -p "${first%/*}/live"
        : > "${first%/*}/live/1"
        echo 1 > "${first%/*}/arrivals"
        printf "%s\n\n%s bundle parked 0\n" "$PPID" "$(date +%s)" > "$first"
        eval "real$(declare -f _ir_try_lock)"
        eval "real$(declare -f _ir_retry_mv)"
        come_back() {
            back=true
            printf "%s\n\n%s bundle waiting %s\n" "$PPID" "$(date +%s)" \
                "$(( $(date +%s) + 60 ))" > "$first"
        }
        _ir_try_lock() {
            $back || [[ "$1" != "$IR_LOCK_ROOT/$step" ]] || come_back
            real_ir_try_lock "$@"
        }
        _ir_retry_mv() {
            if [[ -d "$1" ]] && (( refusals > 0 )); then
                refusals=$(( refusals - 1 ))
                return 1
            fi
            real_ir_retry_mv "$@"
        }
        held() {
            local held="" owner
            for owner in "$IR_LOCK_ROOT"/{gpu,perf,cpu}/*/owner; do
                [[ ! -f "$owner" ]] || held+=" ${owner#"$IR_LOCK_ROOT/"}"
            done
            printf "holding%s" "${held:- nothing}"
        }
        sleep() {
            local now_held
            now_held="$(held)"
            (( refused == 0 )) || [[ "$now_held" == "holding nothing" ]] || return 0
            printf "waited %s, " "$now_held"
            rm -f "$first"
        }
        if [[ "$1" == _ir_lease_reacquire ]]; then
            lease="$(_ir_lease_dir "$(ir_gpu_lease_create)")"
            mkdir "$lease/released"
            if [[ "$step" == released ]]; then
                real_ir_try_lock "$IR_LOCK_ROOT/gpu/lock"
                come_back
            fi
            set -- "$1" "$lease" "${2:-5}"
        fi
        nonblock=false
        if ! "$@" 2>/dev/null; then
            echo "refused $(held)"
        elif [[ -e "$first" ]]; then
            echo "granted over the waiter"
        else
            echo granted
        fi
    ' _ "$HELPERS" "$@"
}
steps=()
while read -r row; do steps+=("$row"); done <<'STEPS'
gpu gpu/lock ir_acquire_exclusive lock gpu
perf perf/lock ir_acquire_exclusive lock perf
gpu gpu/lock _ir_lease_reacquire
gpu released _ir_lease_reacquire
cpu cpu/walk ir_acquire_cpu 2
cpu cpu/slot-2 ir_acquire_cpu 2
gpu gpu/lock ir_acquire_bundle 2 3 5
gpu perf/lock ir_acquire_bundle 2 3 5
gpu cpu/slot-2 ir_acquire_bundle 2 3 5
perf perf/lock ir_acquire_bundle 2 3 5
cpu cpu/walk ir_acquire_bundle 2 3 5
cpu cpu/slot-2 ir_acquire_bundle 2 3 5
STEPS
for refusals in 0 1 4; do
    pids=()
    for i in "${!steps[@]}"; do
        read -r queue step request <<< "${steps[i]}"
        case_root "return-$refusals-$i"
        # shellcheck disable=SC2086
        return_at "$refusals" "$queue" "$step" $request > "$CASE/out" &
        pids+=("$!")
    done
    wait "${pids[@]}"
    for i in "${!steps[@]}"; do
        read -r queue step request <<< "${steps[i]}"
        assert_eq "$(cat "$TMP_ROOT/return-$refusals-$i/out")" "waited holding nothing, granted" \
            "${request%% *}: a $queue waiter back at $step goes first ($refusals refused renames)"
    done
done
case_root return-expired
assert_eq "$(return_at 1 gpu gpu/lock _ir_lease_reacquire -1)" "refused holding nothing" \
    "a reacquire that times out still gives the lock back"

# owner_dies_during <release|reacquire>: the verb's first rename of the lock is
# refused; before the second one the lease owner is killed and the next holder
# gets up to 1 s to enter. The reacquire gives the lock back because an earlier
# waiter returned as it took it, so the next holder does not queue behind it. Prints whether a third request is granted while
# the next holder is inside, and whether the lock is free after that. The hooks'
# variables need their own names: the helpers' locals shadow them.
owner_dies_during() {
    bash -c 'source "$1"
        _ir_try_lock "$IR_LOCK_ROOT/gpu/lock"
        _ir_record_held "$IR_LOCK_ROOT/gpu/lock"
        ir_gpu_lease_create > "$CASE/token.new"
        mv "$CASE/token.new" "$CASE/token"
        while [[ ! -e "$CASE/end" ]]; do sleep 0.1; done' _ "$HELPERS" &
    local owner=$! next
    wait_for 10 test -s "$CASE/token"
    cat > "$CASE/next.sh" <<'EOS'
source "$1"
until _ir_try_lock "$IR_LOCK_ROOT/gpu/lock"; do sleep 0.05; done
touch "$CASE/in"
while [[ ! -e "$CASE/end" ]]; do sleep 0.1; done
_ir_lock_detach "$IR_LOCK_ROOT/gpu/lock"
EOS
    bash -c '
        source "$1"; set +e; case_verb="$2" case_owner="$3" case_helpers="$1"
        token="$(cat "$CASE/token")"
        if [[ "$case_verb" == reacquire ]]; then
            _ir_lease_transition release "$token"
            case_first="$IR_LOCK_ROOT/gpu/queue/1"
            mkdir -p "${case_first%/*}/live"
            : > "${case_first%/*}/live/1"
            echo 1 > "${case_first%/*}/arrivals"
            eval "real$(declare -f _ir_try_lock)"
            _ir_try_lock() {
                [[ -e "$CASE/refused" ]] ||
                    printf "%s\n\n%s ordinary waiting 0\n" "$PPID" "$(date +%s)" > "$case_first"
                real_ir_try_lock "$@"
            }
        fi
        mv() {
            if [[ "$2" == "$IR_LOCK_ROOT/gpu/lock" && ! -e "$CASE/refused" ]]; then
                : > "$CASE/refused"
                kill -KILL "$case_owner"
                while kill -0 "$case_owner" 2>/dev/null; do sleep 0.05; done
                rm -f "$IR_LOCK_ROOT/gpu/queue/1"
                bash "$CASE/next.sh" "$case_helpers" &
                echo "$!" > "$CASE/next"
                for (( case_try = 0; case_try < 20; case_try++ )); do
                    [[ ! -e "$CASE/in" ]] || break
                    sleep 0.05
                done
                return 1
            fi
            command mv "$@"
        }
        _ir_lease_transition "$case_verb" "$token"
        echo "$?" > "$CASE/rc"
    ' _ "$HELPERS" "$1" "$owner"
    next="$(cat "$CASE/next")"
    wait_for 10 test -e "$CASE/in" || printf 'the next request never entered, '
    printf 'exit %s, ' "$(cat "$CASE/rc")"
    if "$ACQUIRE" --nonblock gpu -- true; then printf 'third granted, '; else printf 'third refused, '; fi
    touch "$CASE/end"
    wait_for 10 sh -c '! kill -0 "$1"' _ "$next"
    if "$ACQUIRE" --nonblock gpu -- true; then echo "then granted"; else echo "then refused"; fi
}
verb_pids=()
for verb in release reacquire; do
    case_root "owner-dies-$verb"
    owner_dies_during "$verb" > "$CASE/out" 2>/dev/null &
    verb_pids+=("$!")
done
wait "${verb_pids[@]}"
for row in "release 0" "reacquire 1"; do
    verb="${row% *}"
    assert_eq "$(cat "$TMP_ROOT/owner-dies-$verb/out")" "exit ${row#* }, third refused, then granted" \
        "a $verb whose lease owner is killed between two renames leaves the next holder its lock"
done

# holder_turn <benchmark-state>: whether a slot holder in place 3 may run with
# a benchmark in place 1 and a capture in place 2.
holder_turn() {
    seed_place 1 bundle "$1"
    seed_place 2 ordinary waiting
    bash -c 'source "$1"
        _IR_QUEUE_KIND=holder
        _ir_queue_join gpu "$(date +%s)"
        _ir_queue_turn gpu "$(date +%s)" && echo runs || echo waits' _ "$HELPERS"
}
case_root holder-order
assert_eq "$(holder_turn yielding)" waits "a slot holder waits for a capture that can pass the benchmark"
assert_eq "$(holder_turn waiting)" runs "a slot holder passes a capture stuck behind the benchmark"

case_root perf
hold_resource profiler perf
record_grant B benchmark
await_place perf "$REQUEST" benchmark
"$ACQUIRE" --timeout 2 cpu 2 -- true
assert_eq "$?" 0 "a perf miss releases the CPU reservation and slots"
touch "$CASE/profiler.go"
wait
assert_eq "$(cat "$CASE/order")" B "benchmark runs after the perf holder"

summarize "ir-acquire queue tests"
