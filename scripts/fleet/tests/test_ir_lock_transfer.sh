#!/usr/bin/env bash
# The ir-acquire lock primitive hands each lock to exactly one caller: a free
# lock, a dead holder's lock, and ir_sweep_stale's take of one. Contenders park
# on FIFO barriers inside the helper's own seams (_ir_holder_alive, mkdir,
# _ir_lock_owned_by), so each interleaving runs the same way every time.
#
# The mixed rows run the helper as it was before the `owner` record
# (fixtures/concurrency_helpers_pre_owner.sh, never edited) against the current
# one on one lock root, in a separate bash: _IR_HELPERS_LOADED makes a second
# `source` in this shell a no-op. A missing fixture fails those rows and the
# run goes on, so a positive control against an older tree still grades the
# rest.
#
# On a host whose /bin/bash is 3.x, every row runs again under it.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
REPO_ROOT=$(cd "$SCRIPT_DIR/../../.." && pwd)
HELPERS="$REPO_ROOT/engine/tools/lib/concurrency_helpers.sh"
ACQUIRE="$REPO_ROOT/engine/tools/bin/ir-acquire"
PRE_OWNER="$SCRIPT_DIR/fixtures/concurrency_helpers_pre_owner.sh"

# shellcheck source=lib_assert.sh
source "$SCRIPT_DIR/lib_assert.sh"
# shellcheck source=lib_signal.sh
source "$SCRIPT_DIR/lib_signal.sh"

if [[ ! -f "$HELPERS" ]]; then
    echo "SKIP: concurrency_helpers.sh not found at $HELPERS" >&2
    exit 3
fi

ROOT=$(mktemp -d "${TMPDIR:-/tmp}/ir-lock-transfer.XXXXXX")
cleanup() {
    local p
    if [[ -f "$ROOT/live.pids" ]]; then
        while read -r p; do kill "$p" 2>/dev/null || true; done < "$ROOT/live.pids"
    fi
    rm -rf "$ROOT"
}
trap cleanup EXIT

export IR_LOCK_ROOT="$ROOT/locks"
unset IR_QUIET_OWNER _IR_HELPERS_LOADED
mkdir -p "$IR_LOCK_ROOT"
# shellcheck source=../../../engine/tools/lib/concurrency_helpers.sh
source "$HELPERS"
set +e

LOCK="$IR_LOCK_ROOT/gpu/lock"
echo "bash $BASH_VERSION"

live() {
    sleep 300 >/dev/null 2>&1 &
    echo "$!" >> "$ROOT/live.pids"
    echo "$!"
}
dead_pid() {
    sh -c 'exit 0' &
    local p=$!
    wait "$p"
    echo "$p"
}
DEAD1=$(dead_pid)
DEAD2=$(dead_pid)
while [[ "$DEAD2" == "$DEAD1" ]]; do DEAD2=$(dead_pid); done

holder() { _ir_lock_holder "$LOCK" 2>/dev/null || echo none; }
lock_bytes() { cat "$LOCK/owner" 2>/dev/null; echo "|"; cat "$LOCK/pid" 2>/dev/null; }
lock_listing() { ls -A "$LOCK" 2>/dev/null | tr '\n' ' '; echo "|"; cat "$LOCK/pid" 2>/dev/null; }
reset_gpu() { rm -rf "$IR_LOCK_ROOT/gpu" "$IR_LOCK_ROOT/.held"; mkdir -p "$IR_LOCK_ROOT/gpu"; }
winners() { local n=0 rc; for rc in "$@"; do (( rc == 0 )) && n=$(( n + 1 )); done; echo "$n"; }

newbar() { rm -f "$ROOT/parked.$1" "$ROOT/bar.$1"; mkfifo "$ROOT/bar.$1"; }
# _park <name> — the first call parks until the suite opens the barrier.
_park() {
    [[ -e "$ROOT/parked.$1" ]] && return 0
    : > "$ROOT/parked.$1"
    read -r _ < "$ROOT/bar.$1"
}
wait_parked() {
    local i
    for (( i = 0; i < 200; i++ )); do
        [[ -e "$ROOT/parked.$1" ]] && return 0
        sleep 0.05
    done
    return 1
}
# open_bar <name> <pid> — releases the parked contender and returns its exit
# status. A contender that never reached the barrier fails the row instead of
# hanging the suite on a FIFO nobody reads.
open_bar() {
    local rc=0
    if [[ -e "$ROOT/parked.$1" ]]; then
        echo go > "$ROOT/bar.$1"
    else
        bad "barrier '$1' was never reached"
        kill "$2" 2>/dev/null
    fi
    wait "$2" || rc=$?
    return "$rc"
}
# Seams, armed inside a contender's subshell.
park_after_classify() {
    eval "$(declare -f _ir_holder_alive | sed '1s/_ir_holder_alive/_ir_orig_holder_alive/')"
    _ir_holder_alive() {
        local r=0
        _ir_orig_holder_alive "$@" || r=$?
        _park alive
        return "$r"
    }
}
park_after_owned_check() {
    eval "$(declare -f _ir_lock_owned_by | sed '1s/_ir_lock_owned_by/_ir_orig_owned_by/')"
    _ir_lock_owned_by() {
        _ir_orig_owned_by "$@" || return 1
        _park owned
        return 0
    }
}

pre_call() {  # pre_call <function> <args...> — runs it from the pre-owner helper
    "$BASH" -c 'source "$1" || exit 99; set +e; shift; "$@"' _ "$PRE_OWNER" "$@"
}
have_pre_owner() {
    [[ -f "$PRE_OWNER" ]] && return 0
    bad "$1: pre-owner fixture missing at $PRE_OWNER"
    return 1
}

echo "== two reclaimers"
reset_gpu
_ir_try_lock "$LOCK" "$DEAD1" ""
HA=$(live); HB=$(live)
newbar alive
( park_after_classify; _ir_try_lock "$LOCK" "$HB" "" ) & bp=$!
wait_parked alive
_ir_try_lock "$LOCK" "$HA" ""; a=$?
before=$(lock_bytes)
open_bar alive "$bp"; b=$?
after=$(lock_bytes)
assert_eq "$(winners "$a" "$b")" "1" "two reclaimers: exactly one acquires"
assert_eq "$b" "1" "two reclaimers: the parked loser returns 1"
assert_eq "$(holder)" "$HA" "two reclaimers: the winner holds the lock"
assert_eq "$after" "$before" "two reclaimers: the loser leaves the winner's owner and pid bytes unchanged"

echo "== unstamped creator"
reset_gpu
HC=$(live); HD=$(live)
newbar mkdir
(
    mkdir() {
        command mkdir "$@"
        local r=$?
        (( r == 0 )) && [[ "${!#}" == "$LOCK" ]] && _park mkdir
        return "$r"
    }
    _ir_try_lock "$LOCK" "$HC" ""
) & cp=$!
wait_parked mkdir
_ir_try_lock "$LOCK" "$HD" ""; d=$?
open_bar mkdir "$cp"; c=$?
assert_eq "$(winners "$c" "$d")" "1" "unstamped creator: exactly one acquires"
assert_eq "$d" "0" "unstamped creator: the live contender acquires"
assert_eq "$c" "1" "unstamped creator: the released creator returns 1"
assert_eq "$(holder)" "$HD" "unstamped creator: the contender holds the lock"

echo "== dead reaper holds the marker"
reset_gpu
_ir_try_lock "$LOCK" "$DEAD1" ""
# The reaper's record names a dead pid, and its process exits inside the mv
# that would replace `owner`: it dies holding the marker.
(
    mv() { [[ "${!#}" == "$LOCK/owner" ]] && exit 0; command mv "$@"; }
    _ir_try_lock "$LOCK" "$DEAD2" ""
)
markers=$(ls -A "$LOCK" 2>/dev/null | grep -c '^reap\.')
assert_eq "$markers" "1" "dead reaper: its marker is left in the lock"
assert_eq "$(holder)" "$DEAD1" "dead reaper: the lock still names the first dead holder"
HE=$(live)
_ir_try_lock "$LOCK" "$HE" ""; e=$?
assert_eq "$e" "0" "dead reaper: a third contender acquires"
assert_eq "$(holder)" "$HE" "dead reaper: the third contender holds the lock"

echo "== dead reaper already transferred"
reset_gpu
_ir_try_lock "$LOCK" "$DEAD1" ""
HF=$(live)
newbar alive
( park_after_classify; _ir_try_lock "$LOCK" "$HF" "" ) & fp=$!
wait_parked alive
_ir_try_lock "$LOCK" "$DEAD2" ""; m=$?
assert_eq "$m:$(holder)" "0:$DEAD2" "already transferred: a reclaim for a dead pid takes the lock"
open_bar alive "$fp"; f=$?
assert_eq "$f" "0" "already transferred: the contender that read the first record acquires in that call"
assert_eq "$(holder)" "$HF" "already transferred: the contender holds the lock"

echo "== sweep vs reclaim"
reset_gpu
_ir_try_lock "$LOCK" "$DEAD1" ""
mkdir -p "$IR_LOCK_ROOT/.held/$DEAD1"
: > "$IR_LOCK_ROOT/.held/$DEAD1/gpu__lock"
HG=$(live)
newbar owned
( park_after_owned_check; ir_sweep_stale ) & sp=$!
wait_parked owned
_ir_try_lock "$LOCK" "$HG" ""; g=$?
open_bar owned "$sp"
assert_eq "$g" "0" "sweep vs reclaim: the reclaimer acquires"
assert_eq "$([[ -d "$LOCK" ]] && echo present || echo removed)" "present" "sweep vs reclaim: the released sweep removes nothing"
assert_eq "$(holder)" "$HG" "sweep vs reclaim: the reclaimer stays the holder"

echo "== pre-owner helper vs a live lock"
if have_pre_owner "pre-owner vs live"; then
    reset_gpu
    HH=$(live)
    _ir_try_lock "$LOCK" "$HH" ""
    before=$(lock_listing)
    pre_call _ir_try_lock "$LOCK"; rc=$?
    assert_eq "$rc" "1" "pre-owner vs live: its _ir_try_lock returns 1"
    assert_eq "$(lock_listing)" "$before" "pre-owner vs live: the lock's listing and pid are unchanged"
    IR_ACQUIRE_HOLDER_PID="$HH" IR_ACQUIRE_HELD_VERB=gpu pre_call ir_inherited_lock_covers gpu; rc=$?
    assert_eq "$rc" "0" "pre-owner vs live: its ir_inherited_lock_covers covers the holder"
    pre_call _ir_lock_owned_by "$LOCK" 1 ""; rc=$?
    assert_eq "$rc" "1" "pre-owner vs live: its _ir_lock_owned_by for pid 1 is false"
fi

echo "== live pre-owner lock"
if have_pre_owner "live pre-owner lock"; then
    reset_gpu
    HL=$(live)
    pre_call _ir_try_lock "$LOCK" "$HL" ""
    before=$(lock_listing)
    _ir_try_lock "$LOCK"; rc=$?
    assert_eq "$rc" "1" "live pre-owner lock: _ir_try_lock returns 1"
    assert_eq "$(lock_listing)" "$before" "live pre-owner lock: the lock is unchanged"
    IR_ACQUIRE_HOLDER_PID="$HL" IR_ACQUIRE_HELD_VERB=gpu ir_inherited_lock_covers gpu; rc=$?
    assert_eq "$rc" "0" "live pre-owner lock: ir_inherited_lock_covers covers its holder"
fi

echo "== two reclaimers vs a dead pre-owner lock"
if have_pre_owner "dead pre-owner lock"; then
    reset_gpu
    pre_call _ir_try_lock "$LOCK" "$DEAD1" ""
    HA=$(live); HB=$(live)
    newbar alive
    ( park_after_classify; _ir_try_lock "$LOCK" "$HB" "" ) & bp=$!
    wait_parked alive
    _ir_try_lock "$LOCK" "$HA" ""; a=$?
    open_bar alive "$bp"; b=$?
    assert_eq "$(winners "$a" "$b")" "1" "dead pre-owner lock: exactly one adopts it"
    assert_eq "$(holder)" "$HA" "dead pre-owner lock: the adopter holds it"
fi

echo "== two Cygwin runtimes"
# The other runtime's holder can carry the ancestor's pid number; only the
# owner token tells them apart.
reset_gpu
HX=$(live)
_ir_try_lock "$LOCK" "$HX" ""
IR_ACQUIRE_HOLDER_PID="$HX" IR_ACQUIRE_HELD_VERB=gpu ir_inherited_lock_covers gpu; rc=$?
assert_eq "$rc" "0" "runtimes: same pid and token covers"
IR_ACQUIRE_HOLDER_PID="$HX" IR_ACQUIRE_HELD_VERB=gpu IR_ACQUIRE_HOLDER_WINPID="4242 C:/other-runtime" \
    ir_inherited_lock_covers gpu; rc=$?
assert_eq "$rc" "1" "runtimes: same pid, env token is not the lock's"
reset_gpu
_ir_try_lock "$LOCK" "$HX" "4242 C:/other-runtime"
IR_ACQUIRE_HOLDER_PID="$HX" IR_ACQUIRE_HELD_VERB=gpu ir_inherited_lock_covers gpu; rc=$?
assert_eq "$rc" "1" "runtimes: same pid, another runtime's token on the lock"

# One shell plays both runtimes: same pid, a different token each. Odd numbers
# are never real Windows pids, so neither reads as live from its token.
out=$(
    as_runtime() { _IR_SELF_WINPID="$1"; _IR_RUNTIME_ROOT="$2"; }
    ir_self_owner_token() { echo "$_IR_SELF_WINPID $_IR_RUNTIME_ROOT"; }
    gpu="$IR_LOCK_ROOT/gpu/lock"; perf="$IR_LOCK_ROOT/perf/lock"
    rm -rf "$IR_LOCK_ROOT/gpu" "$IR_LOCK_ROOT/perf"; mkdir -p "$IR_LOCK_ROOT/gpu" "$IR_LOCK_ROOT/perf"
    as_runtime 99999991 C:/rt-a; _ir_try_lock "$gpu";  _ir_record_held "$gpu"
    as_runtime 99999993 C:/rt-b; _ir_try_lock "$perf"; _ir_record_held "$perf"
    _ir_release_one "$gpu"; [[ -d "$gpu" ]] && printf "kept " || printf "stolen "
    ir_release_all
    [[ -d "$gpu" ]] && printf "kept " || printf "stolen "
    [[ -d "$perf" ]] && printf "held " || printf "released "
    as_runtime 99999991 C:/rt-a; ir_release_all
    [[ -d "$gpu" ]] && printf "held" || printf "released"
)
assert_eq "$out" "kept kept released released" "runtimes: rt-b's exit leaves rt-a's lock; each releases its own"

reset_gpu
ledger="$IR_LOCK_ROOT/.held/$DEAD1.99999991"
mkdir -p "$ledger"; echo "99999991 C:/rt-a" > "$ledger/.winpid"; : > "$ledger/gpu__lock"
_ir_try_lock "$LOCK" "$DEAD1" "99999993 C:/rt-b"
ir_sweep_stale
out="$([[ -d "$LOCK" ]] && printf "kept " || printf "stolen ")$([[ -d "$ledger" ]] && printf "ledger-left " || printf "ledger-swept ")"
rm -rf "$LOCK"
mkdir -p "$ledger"; echo "99999991 C:/rt-a" > "$ledger/.winpid"; : > "$ledger/gpu__lock"
_ir_try_lock "$LOCK" "$DEAD1" "99999991 C:/rt-a"
ir_sweep_stale
out+="$([[ -d "$LOCK" ]] && printf "kept" || printf "swept")"
assert_eq "$out" "kept ledger-swept swept" "runtimes: the sweep spares a same-pid lock of another runtime"

if [[ -r /proc/$$/winpid ]]; then
    # A pid this runtime cannot see, stamped with a live Windows pid (ours).
    reset_gpu
    _ir_try_lock "$LOCK" "$DEAD1" "$_IR_SELF_WINPID C:/other-runtime"
    _ir_try_lock "$LOCK"; held=$?
    rm -rf "$LOCK"
    _ir_try_lock "$LOCK" "$DEAD1" "$_IR_SELF_WINPID $_IR_RUNTIME_ROOT"
    _ir_try_lock "$LOCK"; taken=$?
    assert_eq "$held:$taken" "1:0" "runtimes: a foreign-runtime live holder is kept; a same-runtime dead one is taken"
else
    echo "  note: no /proc/\$\$/winpid (not a Cygwin runtime); skipping the Windows-pid liveness case"
fi

echo "== bash 3.2 release"
if (( BASH_VERSINFO[0] == 3 )); then
    if [[ -x "$ACQUIRE" ]]; then
        rel_root="$ROOT/release32"
        IR_LOCK_ROOT="$rel_root" "$BASH" "$ACQUIRE" gpu -- /usr/bin/true >/dev/null 2>&1
        assert_eq "$([[ -d "$rel_root/gpu/lock" ]] && echo left || echo released)" "released" \
            "bash 3.2: ir-acquire gpu -- true leaves no gpu lock behind"
    else
        bad "bash 3.2: ir-acquire not found at $ACQUIRE"
    fi
else
    echo "  note: runs in the /bin/bash 3.x pass"
fi

# ir-acquire releases from its EXIT trap, where bash 5.2 hands a bare `return`
# the status from before the trap: a failed command would keep the lock, and
# a clean exit would release a lock someone else holds.
echo "== release from the exit trap"
if [[ -x "$ACQUIRE" ]]; then
    trap_root="$ROOT/trap-release"
    IR_LOCK_ROOT="$trap_root" "$BASH" "$ACQUIRE" gpu -- sh -c 'exit 3' >/dev/null 2>&1
    assert_eq "$([[ -d "$trap_root/gpu/lock" ]] && echo left || echo released)" "released" \
        "exit trap: a command that exits 3 leaves no gpu lock behind"
else
    bad "exit trap: ir-acquire not found at $ACQUIRE"
fi
reset_gpu
other=$(live)
env -u _IR_HELPERS_LOADED "$BASH" -c '
    source "$1"
    _ir_try_lock "$2" "$3" || exit 9
    _ir_record_held "$2"
    trap ir_release_all EXIT
    exit 0' trap-release "$HELPERS" "$LOCK" "$other"
assert_eq "$(holder)" "$other" \
    "exit trap: a clean exit leaves a lock its ledger lists but another process holds"

# A lying mkdir reports success for a path that already exists: what uutils'
# mkdir returns to the loser of two concurrent creates.
echo "== lying mkdir"
lease_lie="$ROOT/lease-lie"
mkdir -p "$lease_lie"
lie_caller() {
    env -u _IR_HELPERS_LOADED "$BASH" -c '
        source "$1"
        set +e
        mkdir() { command mkdir "$@" 2>/dev/null; return 0; }
        _ir_lease_lock_transition "$2"
        echo "$$:$?"' lie "$HELPERS" "$lease_lie"
}
first=$(lie_caller); second=$(lie_caller)
assert_eq "${first#*:}:${second#*:}" "0:1" \
    "lying mkdir: a second lease transition lock is refused while the first holds it"
assert_eq "$(cat "$lease_lie/transition/pid" 2>/dev/null)" "${first%%:*}" \
    "lying mkdir: the transition lock still names its first holder"

reset_gpu
HE=$(live); HF=$(live)
lie_lock=$(
    mkdir() { command mkdir "$@" 2>/dev/null; return 0; }
    _ir_try_lock "$LOCK" "$HE" ""; e=$?
    _ir_try_lock "$LOCK" "$HF" ""; f=$?
    echo "$e:$f"
)
assert_eq "$lie_lock" "0:1" "lying mkdir: _ir_try_lock gives a fresh lock to exactly one caller"
assert_eq "$(holder)" "$HE" "lying mkdir: the lock's owner record names that caller"

# The owner's EXIT trap takes the transition mutex before it drops the record;
# a mutex that cannot be created at all must end the trap, not spin it.
lease_token=0123456789abcdef0123456789abcdef
mkdir -p "$IR_LOCK_ROOT/leases/$lease_token"
(
    python3() { return 127; }
    ir_gpu_lease_drop "$lease_token" 2> "$ROOT/drop.err"
) & dp=$!
for (( i = 0; i < 100; i++ )); do kill -0 "$dp" 2>/dev/null || break; sleep 0.1; done
if kill -0 "$dp" 2>/dev/null; then
    kill -KILL "$dp" 2>/dev/null
    bad "lease drop: an uncreatable transition mutex still spins after 10s"
else
    ok "lease drop: an uncreatable transition mutex ends the exit trap"
fi
wait "$dp" 2>/dev/null
assert_contains "$(cat "$ROOT/drop.err")" "leaving lease $lease_token in place" \
    "lease drop: the give-up is logged"
assert_eq "$([[ -d "$IR_LOCK_ROOT/leases/$lease_token" ]] && echo kept || echo dropped)" "kept" \
    "lease drop: the record is kept when the mutex was never held"

echo "== transition race"
race_root="$ROOT/race"
mkdir -p "$race_root"
mkdir_path=$(command -v mkdir)
mkdir_version=$("$mkdir_path" --version 2>/dev/null | head -1)
# Unindented: run_all.sh keeps only lines starting "EVIDENCE: " in a passing
# suite's CI log.
echo "EVIDENCE: lease transition race: mkdir on PATH: $mkdir_path; version: ${mkdir_version:-none (no --version)}"
doubles=0 singles=0
for (( r = 0; r < 500; r++ )); do
    mkdir "$race_root/$r"
    ( _ir_lease_lock_transition "$race_root/$r" ) & p1=$!
    ( _ir_lease_lock_transition "$race_root/$r" ) & p2=$!
    wait "$p1"; r1=$?
    wait "$p2"; r2=$?
    case "$r1:$r2" in
        0:0) doubles=$(( doubles + 1 )) ;;
        0:1|1:0) singles=$(( singles + 1 )) ;;
    esac
done
echo "EVIDENCE: lease transition race: 2 contenders x 500 lease dirs: $singles single winners, $doubles doubles"
assert_eq "$doubles" "0" "transition race: no lease transition lock is taken twice"
assert_eq "$singles" "500" "transition race: every lease transition lock is taken exactly once"

echo "== stress"
cat > "$ROOT/contend.sh" <<'EOF'
# contend.sh <helpers> <lock-root> <rounds> <log>
source "$1"
set +e
lock="$2/gpu/lock"
for (( n = 0; n < $3; n++ )); do
    if _ir_try_lock "$lock"; then
        mkdir "$2/critical" 2>/dev/null || echo double >> "$4"
        echo win >> "$4"
        rmdir "$2/critical" 2>/dev/null
        _ir_release_one "$lock"
    fi
done
EOF
cat > "$ROOT/reclaim.sh" <<'EOF'
# reclaim.sh <helpers> <lock-root> <result-file> <other-result-file>
source "$1"
set +e
lock="$2/gpu/lock"
if _ir_try_lock "$lock"; then
    echo taken > "$3"
    for (( i = 0; i < 200; i++ )); do [[ -e "$4" ]] && break; sleep 0.05; done
    _ir_release_one "$lock"
else
    echo refused > "$3"
fi
EOF
stress_root="$ROOT/stress"
mkdir -p "$stress_root/gpu"
: > "$stress_root/log"
for _ in 1 2 3 4 5 6 7 8; do
    IR_LOCK_ROOT="$stress_root" "$BASH" "$ROOT/contend.sh" "$HELPERS" "$stress_root" 100 "$stress_root/log" &
done
wait
wins=$(grep -c '^win$' "$stress_root/log")
doubles=$(grep -c '^double$' "$stress_root/log")
echo "  8 contenders x 100 rounds: $wins wins, $doubles doubles"
assert_eq "$doubles" "0" "stress: no two contenders inside the lock at once"
assert_eq "$([[ "$wins" -gt 0 ]] && echo yes || echo no)" "yes" "stress: contenders do acquire"

good_rounds=0
for (( r = 0; r < 20; r++ )); do
    rm -f "$stress_root/acquired" "$stress_root/res."*
    IR_LOCK_ROOT="$stress_root" "$BASH" -c 'source "$1"; set +e; _ir_try_lock "$2" && { : > "$3"; exec sleep 30; }' \
        _ "$HELPERS" "$stress_root/gpu/lock" "$stress_root/acquired" &
    victim=$!
    for (( i = 0; i < 200; i++ )); do [[ -e "$stress_root/acquired" ]] && break; sleep 0.05; done
    kill -KILL "$victim" 2>/dev/null
    wait "$victim" 2>/dev/null
    IR_LOCK_ROOT="$stress_root" "$BASH" "$ROOT/reclaim.sh" "$HELPERS" "$stress_root" "$stress_root/res.1" "$stress_root/res.2" &
    IR_LOCK_ROOT="$stress_root" "$BASH" "$ROOT/reclaim.sh" "$HELPERS" "$stress_root" "$stress_root/res.2" "$stress_root/res.1" &
    wait
    [[ "$(cat "$stress_root/res.1" "$stress_root/res.2" 2>/dev/null | grep -c '^taken$')" == 1 ]] \
        && good_rounds=$(( good_rounds + 1 ))
done
assert_eq "$good_rounds" "20" "stress: each of 20 SIGKILLed holders is reclaimed exactly once"
assert_eq "$(ls -A "$stress_root/gpu")" "" "stress: no lock, record or released dir is left in gpu/"

if have_pre_owner "mixed benchmarks"; then
    mixed="$ROOT/mixed"
    mkdir -p "$mixed"
    critical='mkdir "$1/inside" || exit 7; echo "$2" >> "$1/order"; sleep .3; rmdir "$1/inside"'
    IR_LOCK_ROOT="$mixed" IR_CPU_BUDGET=4 "$BASH" -c '
        source "$1"
        trap ir_release_all EXIT
        export IR_QUIET_ACQUIRE_VERB=benchmark
        ir_acquire_cpu 3 --timeout 10
        ir_acquire_exclusive lock gpu --timeout 10
        ir_acquire_exclusive lock perf --timeout 10
        bash -c "$2" _ "$IR_LOCK_ROOT" old' _ "$PRE_OWNER" "$critical" & old=$!
    IR_LOCK_ROOT="$mixed" IR_CPU_BUDGET=4 IR_QUIET_GUARD=off "$ACQUIRE" --timeout 10 benchmark -- \
        bash -c "$critical" _ "$mixed" current & current=$!
    wait "$old"; old_rc=$?
    wait "$current"; new_rc=$?
    assert_eq "$old_rc:$new_rc" 0:0 "both mixed-version benchmarks finish"
    assert_eq "$(sort "$mixed/order")" $'current\nold' "mixed-version commands both enter alone"
fi

# lease_vs_older <release|reacquire|adopt> <file>: the lease owner is killed just
# before the verb first renames a file onto the lock's <file>, or links its
# `.swap`, and a waiting older copy gets up to 1 s to enter before the verb goes
# on. `adopt` is a reacquire that finds the lock still stamped for the owner.
# Prints whether the older copy was in by then, whether a third request is
# granted while it is inside, and whether the lock is free after it.
lease_vs_older() {
    export CASE="$ROOT/lease-$1-$2"
    export IR_LOCK_ROOT="$CASE/locks" IR_QUIET_GUARD=off
    mkdir -p "$IR_LOCK_ROOT/gpu"
    cat > "$CASE/older.sh" <<'EOS'
source "$1"; set +e
until _ir_try_lock "$IR_LOCK_ROOT/gpu/lock"; do sleep 0.05; done
: > "$CASE/in"
while [[ ! -e "$CASE/end" ]]; do sleep 0.05; done
_ir_release_one "$IR_LOCK_ROOT/gpu/lock"
: > "$CASE/left"
EOS
    "$BASH" -c '
        source "$1"
        _ir_try_lock "$IR_LOCK_ROOT/gpu/lock"
        _ir_record_held "$IR_LOCK_ROOT/gpu/lock"
        ir_gpu_lease_create > "$CASE/token.new"
        mv "$CASE/token.new" "$CASE/token"
        while [[ ! -e "$CASE/end" ]]; do sleep 0.05; done' _ "$HELPERS" &
    local owner=$! i
    for (( i = 0; i < 200; i++ )); do [[ -s "$CASE/token" ]] && break; sleep 0.05; done
    "$BASH" -c '
        source "$1"; set +e
        case_verb="$2" case_file="$3" case_owner="$4" case_older="$5"
        case_token="$(cat "$CASE/token")"
        case "$case_verb" in
            reacquire) _ir_lease_transition release "$case_token" ;;
            adopt) mkdir "$IR_LOCK_ROOT/leases/$case_token/released"; case_verb=reacquire ;;
        esac
        case_step() {
            if [[ "$1" == "$IR_LOCK_ROOT/gpu/lock/$case_file"* && ! -e "$CASE/killed" ]]; then
                : > "$CASE/killed"
                kill -KILL "$case_owner"
                while kill -0 "$case_owner" 2>/dev/null; do sleep 0.05; done
                "$BASH" "$CASE/older.sh" "$case_older" &
                for (( case_try = 0; case_try < 20; case_try++ )); do
                    [[ ! -e "$CASE/in" ]] || break
                    sleep 0.05
                done
                [[ ! -e "$CASE/in" ]] || : > "$CASE/in-early"
            fi
        }
        mv() { case_step "${!#}"; command mv "$@"; }
        ln() { [[ "$case_file" != .swap ]] || case_step "${!#}"; command ln "$@"; }
        _ir_lease_transition "$case_verb" "$case_token" --timeout 5
    ' _ "$HELPERS" "$1" "$2" "$owner" "$PRE_OWNER"
    for (( i = 0; i < 200; i++ )); do [[ -e "$CASE/in" ]] && break; sleep 0.05; done
    [[ -e "$CASE/in-early" ]] && printf 'older in, ' || printf 'older not in, '
    "$ACQUIRE" --nonblock gpu -- true && printf 'third granted, ' || printf 'third refused, '
    : > "$CASE/end"
    for (( i = 0; i < 200; i++ )); do [[ -e "$CASE/left" ]] && break; sleep 0.05; done
    "$ACQUIRE" --nonblock gpu -- true && echo 'then granted' || echo 'then refused'
}
if have_pre_owner "lease verbs vs an older copy"; then
    echo "== lease verbs vs an older copy"
    rows=("release .swap" "release owner" "release pid" "adopt .swap" "adopt owner" "adopt pid"
        "reacquire owner")
    pids=()
    for row in "${rows[@]}"; do
        mkdir -p "$ROOT/lease-${row/ /-}"
        ( lease_vs_older ${row} ) > "$ROOT/lease-${row/ /-}/out" 2>/dev/null &
        pids+=("$!")
    done
    wait "${pids[@]}"
    for row in "${rows[@]}"; do
        assert_eq "$(cat "$ROOT/lease-${row/ /-}/out")" "older in, third refused, then granted" \
            "lease ${row% *}: an older copy that enters just before the step on ${row#* } keeps the lock"
    done
fi

# lease_rename_refused <case> <release|adopt> <files> <first> <last> [<token>]:
# of the verb's renames onto the lock's <files>, those numbered <first> to <last>
# are refused while the lease owner lives. With <token>, the owner and the verb
# carry Windows owner tokens. Prints the verb's status, the command name on the
# lock and the lease state, then whether an older and a current copy can take the
# lock, before and after the owner dies.
lease_rename_refused() {
    export CASE="$ROOT/refused-$1" CASE_FILES="$3" CASE_FIRST="$4" CASE_LAST="$5" CASE_TOKEN="${6:-}"
    shift
    export IR_LOCK_ROOT="$CASE/locks"
    mkdir -p "$IR_LOCK_ROOT/gpu"
    # One Cygwin root, two Windows pids; empty in both without <token>.
    cat > "$CASE/token.sh" <<'EOS'
case_as() {
    [[ -n "$CASE_TOKEN" ]] || return 0
    _IR_SELF_WINPID="$1" _IR_RUNTIME_ROOT=C:/rt-a
    ir_self_owner_token() { echo "$_IR_SELF_WINPID $_IR_RUNTIME_ROOT"; }
}
EOS
    "$BASH" -c '
        source "$1"; source "$CASE/token.sh"; case_as 99999991
        _IR_COMMAND=lender
        _ir_try_lock "$IR_LOCK_ROOT/gpu/lock"
        _ir_record_held "$IR_LOCK_ROOT/gpu/lock"
        ir_gpu_lease_create > "$CASE/token.new"
        mv "$CASE/token.new" "$CASE/token"
        exec sleep 60' _ "$HELPERS" &
    local owner=$! i token
    echo "$owner" >> "$ROOT/live.pids"
    for (( i = 0; i < 200; i++ )); do [[ -s "$CASE/token" ]] && break; sleep 0.05; done
    token="$(cat "$CASE/token")"
    "$BASH" -c '
        source "$1"; set +e; source "$CASE/token.sh"; case_as 99999993
        case_verb="$2" case_n=0
        if [[ "$case_verb" == adopt ]]; then
            mkdir "$IR_LOCK_ROOT/leases/$3/released"
            case_verb=reacquire
        fi
        mv() {
            local to="${!#}"
            if [[ "$to" == "$IR_LOCK_ROOT/gpu/lock/"* && " $CASE_FILES " == *" ${to##*/} "* ]]; then
                case_n=$(( case_n + 1 ))
                (( case_n < CASE_FIRST || case_n > CASE_LAST )) || return 1
            fi
            command mv "$@"
        }
        sleep() { command sleep 0.01; }
        _ir_lease_transition "$case_verb" "$3" --timeout 5' _ "$HELPERS" "$1" "$token" &
    local verb=$!
    for (( i = 0; i < 600; i++ )); do kill -0 "$verb" 2>/dev/null || break; sleep 0.05; done
    kill -KILL "$verb" 2>/dev/null && printf 'still running, '
    wait "$verb" 2>/dev/null
    printf 'rc=%s ' "$?"
    printf 'by %s ' "$(sed -n 4p "$IR_LOCK_ROOT/gpu/lock/owner" 2>/dev/null)"
    [[ -d "$IR_LOCK_ROOT/leases/$token/released" ]] && printf 'released:' || printf 'held:'
    lease_probe
    kill -KILL "$owner"
    wait "$owner" 2>/dev/null
    printf ', owner gone:'
    lease_probe
}
# lease_probe — one attempt by each copy, each on its own copy of the lock root.
lease_probe() {
    local copy root
    for copy in "$PRE_OWNER" "$HELPERS"; do
        root="$(mktemp -d "$CASE/probe.XXXXXX")"
        cp -R "$IR_LOCK_ROOT/gpu" "$root/gpu"
        IR_LOCK_ROOT="$root" "$BASH" -c 'source "$1"; set +e; _ir_try_lock "$IR_LOCK_ROOT/gpu/lock"' _ "$copy" \
            && printf ' free' || printf ' busy'
    done
}
if have_pre_owner "lease verbs with refused renames"; then
    echo "== lease verbs with refused renames"
    ( lease_rename_refused release-pid release pid 1 9999 ) > "$ROOT/refused-release-pid.out" 2>/dev/null &
    ( lease_rename_refused adopt-pid adopt pid 1 9999 ) > "$ROOT/refused-adopt-pid.out" 2>/dev/null &
    ( lease_rename_refused release-winpid release winpid 1 9999 token ) > "$ROOT/refused-release-winpid.out" 2>/dev/null &
    ( lease_rename_refused adopt-winpid adopt winpid 1 9999 token ) > "$ROOT/refused-adopt-winpid.out" 2>/dev/null &
    # `winpid` moves, then 50 tries on `pid` and 50 on moving `winpid` back fail.
    ( lease_rename_refused release-both release "winpid pid" 2 120 token ) > "$ROOT/refused-release-both.out" 2>/dev/null &
    ( lease_rename_refused release-stuck release "winpid pid" 2 9999 token ) > "$ROOT/refused-release-stuck.out" 2>/dev/null &
    ( lease_rename_refused adopt-stuck adopt "winpid pid" 2 9999 token ) > "$ROOT/refused-adopt-stuck.out" 2>/dev/null &
    wait
    for file in pid winpid; do
        assert_eq "$(cat "$ROOT/refused-release-$file.out")" \
            "rc=78 by lender held: busy busy, owner gone: free free" \
            "refused $file rename: a release fails and the live owner keeps the lock and its lease"
        assert_eq "$(cat "$ROOT/refused-adopt-$file.out")" \
            "rc=0 by lender held: busy busy, owner gone: free free" \
            "refused $file rename: a reacquire of a lock still stamped for the owner is granted"
    done
    assert_eq "$(cat "$ROOT/refused-release-both.out")" \
        "rc=0 by  released: free free, owner gone: free free" \
        "refused renames both ways: a release goes on until the lock is free for both copies"
    # The owner of a lost lease stops using the GPU, so a current copy may enter.
    assert_eq "$(cat "$ROOT/refused-release-stuck.out")" \
        "rc=1 by lender released: busy free, owner gone: free free" \
        "renames refused for good both ways: a release ends with the lease lost while its owner lives"
    assert_eq "$(cat "$ROOT/refused-adopt-stuck.out")" \
        "rc=1 by lender released: busy free, owner gone: free free" \
        "renames refused for good both ways: a reacquire ends at its timeout while the owner lives"
fi

# lease_release_ends <how>: a release through ir-acquire while the lease owner
# lives. A signal name, or `exit-1` for a process killed on Windows, stops it just
# before it renames a file onto the lock's `pid`, with `owner` already its own;
# `refused` refuses every link, so it never gets the lock. Prints the verb's
# status, then whether an older and a current copy can take the lock.
lease_release_ends() {
    export CASE="$ROOT/ends-$1" CASE_HOW="$1"
    export IR_LOCK_ROOT="$CASE/locks"
    mkdir -p "$IR_LOCK_ROOT/gpu"
    # Functions shadow mv and ln in the verb itself, so `exit` ends the verb.
    cat > "$CASE/shadow.sh" <<'EOS'
mv() {
    if [[ "$CASE_HOW" != refused && "${!#}" == "$IR_LOCK_ROOT/gpu/lock/pid" ]]; then
        [[ "$CASE_HOW" == exit-1 ]] || kill -s "$CASE_HOW" "$$"
        trap - EXIT
        exit 1
    fi
    command mv "$@"
}
ln() { [[ "$CASE_HOW" != refused ]] && command ln "$@"; }
EOS
    "$BASH" -c '
        source "$1"
        _ir_try_lock "$IR_LOCK_ROOT/gpu/lock"
        _ir_record_held "$IR_LOCK_ROOT/gpu/lock"
        ir_gpu_lease_create > "$CASE/token.new"
        mv "$CASE/token.new" "$CASE/token"
        exec sleep 60' _ "$HELPERS" &
    local owner=$! i
    echo "$owner" >> "$ROOT/live.pids"
    for (( i = 0; i < 200; i++ )); do [[ -s "$CASE/token" ]] && break; sleep 0.05; done
    ( BASH_ENV="$CASE/shadow.sh" with_default_signal HUP \
        "$BASH" "$ACQUIRE" --lease-release "$(cat "$CASE/token")" )
    printf 'rc=%s' "$?"
    lease_probe
    kill -KILL "$owner"
}
# The engine renders on after a failed release only when it reads 78.
if have_pre_owner "how a lease release ends"; then
    echo "== how a lease release ends"
    for how in refused exit-1 TERM HUP KILL; do
        ( lease_release_ends "$how" ) > "$ROOT/ends-$how.out" 2>/dev/null &
    done
    wait
    assert_eq "$(cat "$ROOT/ends-refused.out")" "rc=78 busy busy" \
        "a refused release: the status says that the live owner still has the lock"
    for how in exit-1:1 TERM:143 HUP:129 KILL:137; do
        assert_eq "$(cat "$ROOT/ends-${how%:*}.out")" "rc=${how#*:} busy free" \
            "${how%:*} during a release: the status does not say that the owner has the lock"
    done
fi

if (( BASH_VERSINFO[0] > 3 )) && [[ -z "${IR_LOCK_TRANSFER_INNER:-}" ]]; then
    sys_major=""
    [[ -x /bin/bash ]] && sys_major=$(/bin/bash -c 'echo "${BASH_VERSINFO[0]}"' 2>/dev/null || true)
    if [[ "$sys_major" == "3" ]]; then
        echo "== every row again under /bin/bash 3.x"
        inner_rc=0
        IR_LOCK_TRANSFER_INNER=1 /bin/bash "$0" 2>&1 | sed 's/^/    /' || inner_rc=$?
        assert_eq "$inner_rc" "0" "the /bin/bash 3.x pass is green"
    else
        echo "  note: /bin/bash is not bash 3.x (major='${sys_major:-none}'); skipping the 3.x pass"
    fi
fi

summarize "ir lock transfer tests"
