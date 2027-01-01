#!/usr/bin/env bash
set -uo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
source "$SCRIPT_DIR/lib_preflight.sh"
source "$SCRIPT_DIR/lib_assert.sh"

root=$(cd "$SCRIPT_DIR/../../.." && pwd)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/suite-slots.XXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT
tmp=$(cd "$tmp" && pwd -P)
export HOME="$tmp/home" IR_LOCK_ROOT="$tmp/locks" EVENTS="$tmp/events"
unset IR_SUITE_HELD IR_SUITE_SLOTS IR_SUITE_WAIT IR_HOST_TOML
repo="$tmp/repo"
tests=scripts/fleet/tests
mkdir -p "$HOME" "$repo/$tests" "$repo/engine/tools/"{bin,lib}
cd "$repo" || exit 1
touch CMakePresets.json "$EVENTS"
for file in engine/tools/bin/ir-acquire engine/tools/lib/concurrency_helpers.sh engine/tools/concurrency.toml \
    scripts/fleet/fleet-positive-control scripts/fleet/fleet-common.sh scripts/fleet/fleet_control_compare.py scripts/fleet/suite_slots.sh \
    scripts/fleet/tests/lib_assert.sh scripts/fleet/tests/lib_preflight.sh scripts/fleet/tests/run_all.sh \
    scripts/fleet/tests/suite_anchor.py scripts/fleet/tests/lib_scrub_env.sh; do
    if [[ -f "$root/$file" ]]; then cp "$root/$file" "$file" || exit 1; fi
done
cat > "$tests/test_probe.sh" <<'PROBE'
source "$(dirname "$0")/lib_assert.sh"
echo "+ $TAG" >> "$EVENTS"
if [[ -n "${GATE:-}" ]]; then
    for ((j=0; j<400; j++)); do [[ ! -e "$GATE" ]] || break; sleep .05; done
fi
if [[ "$TAG" == nested ]]; then
    TAG=child bash "$(dirname "$0")/run_all.sh" --only leaf && ok nested || bad nested
fi
sleep "${DELAY:-0.05}"
echo "- $TAG" >> "$EVENTS"
ok fixture
summarize
PROBE
for f in leaf a b c d e; do cp "$tests/test_probe.sh" "$tests/test_batch_$f.sh"; done
git init -q
git add .
git -c user.name=test -c user.email=test@example.invalid commit -qm fixtures || exit 1
run=(bash "$tests/run_all.sh" --only probe)
direct=(bash "$tests/test_probe.sh")
control=(bash scripts/fleet/fleet-positive-control "$tests/test_probe.sh" HEAD)
batch=(bash "$tests/run_all.sh" --only batch)
await_line() {
    local j
    for ((j=0; j<100; j++)); do
        grep -qF "$2" "$1" 2>/dev/null && return 0
        sleep .05
    done
    return 1
}
export IR_SUITE_SLOTS=1 IR_SUITE_WAIT=10
for kind in run direct control off; do
    : > "$EVENTS"
    second=("${run[@]}")
    case "$kind" in
        direct) second=("${direct[@]}") ;;
        control) second=("${control[@]}") ;;
        off) export IR_SUITE_SLOTS=0 ;;
    esac
    TAG=first GATE="$tmp/$kind" "${run[@]}" > "$tmp/out" 2>&1 & first=$!
    await_line "$EVENTS" '+ first' || bad "holder started ($kind)"
    TAG=second "${second[@]}" > "$tmp/out2" 2>"$tmp/err" & second_pid=$!
    if [[ "$kind" == off ]]; then
        await_line "$EVENTS" '+ second' && ok 'disabled overlaps' || bad 'disabled overlaps'
        assert_eq "$(cat "$tmp/err")" "" 'disabled is silent'
    else
        await_line "$tmp/err" "pid=$first " && ok "$kind names holder" || bad "$kind names holder"
        assert_contains "$(cat "$tmp/err")" 'run_all.sh age=' "$kind reports command and age"
    fi
    touch "$tmp/$kind"
    wait "$first" || bad 'first finished'
    wait "$second_pid"; rc=$?
    if [[ "$kind" != off ]]; then
        assert_eq "$(head -2 "$EVENTS")" $'+ first\n- first' "$kind does not overlap"
        assert_contains "$(cat "$EVENTS")" '+ second' "$kind eventually starts"
        # Both stages have identical assertions, so this control is vacuous.
        if [[ "$kind" == control ]]; then assert_eq "$rc" 1 'control finished both stages'
        else assert_eq "$rc" 0 "$kind finished"; fi
    fi
done

export IR_SUITE_SLOTS=1 IR_SUITE_WAIT=1
: > "$EVENTS"
TAG=owner GATE="$tmp/closed" "${direct[@]}" > "$tmp/out" 2>&1 & owner=$!
await_line "$EVENTS" '+ owner' || bad 'direct owner started'
info=$(bash engine/tools/bin/ir-acquire --info) || bad 'read live slot'
assert_contains "$info" "suite slot-0 lock: held by pid=$owner command=$tests/test_probe.sh age=" 'info identifies the live suite'
for kind in run direct control; do
    case "$kind" in
        run) cmd=("${run[@]}") ;;
        direct) cmd=("${direct[@]}") ;;
        control) cmd=("${control[@]}") ;;
    esac
    TAG=late "${cmd[@]}" > "$tmp/log" 2>&1
    assert_eq "$?" 75 "$kind bounded wait"
    assert_contains "$(cat "$tmp/log")" "no suite ran. Holders: pid=$owner " "$kind expiry names owner"
    assert_absent "$(cat "$tmp/log")" FAIL "$kind no failure"
    assert_absent "$(cat "$tmp/log")" ::error "$kind no annotation"
done
assert_eq "$(cat "$EVENTS")" '+ owner' 'no timed out fixture started'
export IR_SUITE_WAIT=10
TAG=cancel "${run[@]}" > "$tmp/cancel" 2>&1 & waiter=$!
await_line "$tmp/cancel" 'waiting for a suite slot'
kill -TERM "$waiter" 2>/dev/null
wait "$waiter" 2>/dev/null
assert_eq "$?" 143 'TERM interrupts waiter'
TAG=survivor "${run[@]}" > "$tmp/survive" 2>&1 & waiter=$!
await_line "$tmp/survive" 'waiting for a suite slot' && ok 'successor waits before kill' || bad 'successor waits before kill'
kill -KILL "$owner" 2>/dev/null
wait "$owner" 2>/dev/null
wait "$waiter"
assert_eq "$?" 0 'waiter reclaims killed holder'
info=$(bash engine/tools/bin/ir-acquire --info) || bad 'read stale slot'
assert_absent "$info" 'suite slot-' 'info ignores the exited successor'
assert_absent "$(cat "$EVENTS")" '+ cancel' 'cancelled waiter never launched a fixture'
# Use a private contender fixture so a stolen slot cannot block later cases.
if (
    source engine/tools/lib/concurrency_helpers.sh
    _ir_try_lock "$tmp/denied" "$$" || exit 1
    kill() { echo "kill: ($$) - Operation not permitted" >&2; return 1; }
    ! _ir_try_lock "$tmp/denied"
); then ok 'sandbox denial preserves live holder'
else bad 'sandbox denial preserves live holder'; fi

mkdir -p "$IR_LOCK_ROOT/suites"
chmod a-w "$IR_LOCK_ROOT/suites"
if [[ ! -w "$IR_LOCK_ROOT/suites" ]]; then
    TAG=readonly IR_SUITE_WAIT=1 "${run[@]}" > "$tmp/readonly" 2>&1
    assert_eq "$?" 0 'read-only pool with stale owner fails open'
    assert_contains "$(cat "$tmp/readonly")" 'warning: suite slot' 'read-only pool warns'
    assert_contains "$(cat "$EVENTS")" '+ readonly' 'read-only pool runs fixture'
fi
chmod u+w "$IR_LOCK_ROOT/suites"
TAG=nested IR_SUITE_WAIT=1 "${run[@]}" > "$tmp/nested" 2>&1
assert_eq "$?" 0 'nested run reuses slot'
assert_contains "$(cat "$EVENTS")" '+ child' 'nested fixture ran'
assert_absent "$(cat "$tmp/nested")" 'waiting for a suite slot' 'nested run never waits'
TAG=broken IR_LOCK_ROOT="$EVENTS" "${run[@]}" > "$tmp/broken" 2>&1
assert_eq "$?" 0 'broken lock root fails open'
assert_contains "$(cat "$tmp/broken")" 'warning: suite slot' 'broken lock root warns'

export IR_SUITE_SLOTS=2 DELAY=.6
: > "$EVENTS"
TAG=A "${batch[@]}" --jobs 3 > "$tmp/a" 2>&1 & a=$!
TAG=B "${batch[@]}" --jobs 3 > "$tmp/b" 2>&1 & b=$!
wait "$a" || bad 'first batch finished'
wait "$b" || bad 'second batch finished'
assert_eq "$(awk '/^\+/ {n++; total++; if(n>peak) peak=n} /^-/ {n--} END {print peak,total,n}' "$EVENTS")" '2 12 0' 'two three-worker runs respect two slots'

: > "$EVENTS"
TAG=batch DELAY=1.5 "${batch[@]}" --jobs 2 > "$tmp/batch" 2>&1 & a=$!
for ((j=0; j<100; j++)); do
    [[ $(grep -c '^+ batch' "$EVENTS") -ge 2 ]] && break
    sleep .05
done
TAG=new "${run[@]}" > "$tmp/new" 2>&1
assert_contains "$(cat "$tmp/new")" 'waiting for a suite slot' 'second run finds both slots taken'
wait "$a" || bad 'batch finished'
assert_eq "$(awk '/^\+ new/ {seen=1} /^\+ batch/ && seen {later=1} END {print later+0}' "$EVENTS")" 1 'waiting run enters before batch finishes'
summarize
