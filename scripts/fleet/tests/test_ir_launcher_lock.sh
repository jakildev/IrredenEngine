#!/usr/bin/env bash
# Tests for ir-launcher's one-writer lock: overlapping updates, an update while
# a launcher runs, and a dead holder's lock, which one of two reclaimers takes.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

# --- T6: overlapping writers --------------------------------------------------------
echo "T6: overlapping writers"
new_fixture overlap
launch --update
OLD=$(current)
touch "$STUB_FIX/mv-barrier"
"$LAUNCHER" --update > "$TMP/overlap.a.out" 2>&1 &
A=$!
if wait_for "$STUB_FIX/mv-ready" 300; then
    ok "updater A parks on the step-4 barrier"
else
    bad "updater A never reached the step-4 barrier"
fi
assert_eq "$(current)" "$OLD" "while A is parked, current still names the old copy"
HASH0=$(tree_hash)
C0=$(cmake_calls)
"$LAUNCHER" --update > "$TMP/overlap.b.out" 2>&1 &
B=$!
if exited_within "$B" 10; then
    rc=0; wait "$B" || rc=$?
    [[ "$rc" != "0" ]] && ok "a second --update exits non-zero within one second" \
        || bad "a second --update exited 0"
else
    bad "a second --update did not exit within one second"
fi
assert_contains "$(cat "$TMP/overlap.b.out")" "pid $A" "the second --update prints A's pid"
"$LAUNCHER" > "$TMP/overlap.c.out" 2>&1 &
C=$!
if exited_within "$C" 10; then
    rc=0; wait "$C" || rc=$?
    [[ "$rc" != "0" ]] && ok "a plain ir-launcher exits non-zero within one second" \
        || bad "a plain ir-launcher exited 0"
else
    bad "a plain ir-launcher did not exit within one second"
fi
assert_contains "$(cat "$TMP/overlap.c.out")" "pid $A" "the plain ir-launcher prints A's pid"
assert_eq "$(cmake_calls)" "$C0" "neither contender called cmake"
assert_eq "$(tree_hash)" "$HASH0" "installed/ is unchanged by the contenders"
touch "$STUB_FIX/mv-release"
rc=0; wait "$A" || rc=$?
assert_eq "$rc" "0" "updater A completes after the release"
NEWA=$(current)
if [[ "$NEWA" != "$OLD" && -f "$INST/$NEWA/IRLauncher" ]]; then
    ok "current names A's copy, which holds the executable"
else
    bad "current after A: $NEWA"
fi
assert_eq "$(installed_dirs)" "$NEWA " "no other directory remains"
rm -f "$STUB_FIX/mv-barrier" "$STUB_FIX/mv-ready" "$STUB_FIX/mv-release"

# --- T7: running launcher -----------------------------------------------------------
echo "T7: --update while a supervisor's launcher runs"
new_fixture running
launch --update
set_codes hold
"$LAUNCHER" > "$TMP/running.s.out" 2>&1 &
S=$!
wait_for "$STUB_FIX/launcher-up" 300 && ok "the supervised launcher is running" \
    || bad "the supervised launcher never started"
HASH0=$(tree_hash)
"$LAUNCHER" --update > "$TMP/running.u.out" 2>&1 &
U=$!
if exited_within "$U" 10; then
    rc=0; wait "$U" || rc=$?
    [[ "$rc" != "0" ]] && ok "--update refuses while a launcher runs" || bad "--update exited 0 while a launcher ran"
else
    bad "--update did not exit within one second"
fi
assert_contains "$(cat "$TMP/running.u.out")" "pid $S" "--update prints the supervisor's pid"
assert_eq "$(tree_hash)" "$HASH0" "installed/ is unchanged"
touch "$STUB_FIX/launcher-release"
rc=0; wait "$S" || rc=$?
assert_eq "$rc" "0" "the supervisor exits with its launcher's code"
assert_eq "$(lock_holder)" "none" "the supervisor releases the lock on exit"

# --- T8: stale lock -----------------------------------------------------------------
echo "T8: a dead holder's lock is taken over"
new_fixture stale
launch --update
OLD=$(current)
DEAD=$(dead_pid)
helper_call _ir_try_lock "$R/build-launcher/lock" "$DEAD" ""
assert_eq "$(lock_holder)" "$DEAD" "the lock is seeded through the helper with a dead pid"
launch --update
assert_eq "$RC" "0" "--update takes the stale lock over and completes"
[[ "$(current)" != "$OLD" ]] && ok "the update installed a new copy" || bad "current did not move"
assert_eq "$(lock_holder)" "none" "the lock is released after the update"

# --- T9: two stale reclaimers ---------------------------------------------------------
echo "T9: two stale reclaimers, 20 rounds"
new_fixture reclaim
launch --update
touch "$STUB_FIX/mv-barrier"
DEAD=$(dead_pid)
parked=0 loser_refused=0 loser_no_cmake=0 holder_ok=0 winner_ok=0 one_new=0
for (( round = 1; round <= 20; round++ )); do
    rm -f "$STUB_FIX/mv-ready" "$STUB_FIX/mv-release"
    PREV=$(current)
    helper_call _ir_try_lock "$R/build-launcher/lock" "$DEAD" ""
    C0=$(cmake_calls)
    "$LAUNCHER" --update > "$TMP/reclaim.1.out" 2>&1 &
    P1=$!
    "$LAUNCHER" --update > "$TMP/reclaim.2.out" 2>&1 &
    P2=$!
    wait_for "$STUB_FIX/mv-ready" 300 && parked=$(( parked + 1 ))
    winner="" loser=""
    for (( i = 0; i < 200; i++ )); do
        if ! kill -0 "$P1" 2>/dev/null; then loser=$P1; winner=$P2; break; fi
        if ! kill -0 "$P2" 2>/dev/null; then loser=$P2; winner=$P1; break; fi
        sleep 0.05
    done
    if [[ -n "$loser" ]]; then
        rc=0; wait "$loser" || rc=$?
        [[ "$rc" != "0" ]] && loser_refused=$(( loser_refused + 1 ))
        [[ "$(( $(cmake_calls) - C0 ))" == "1" ]] && loser_no_cmake=$(( loser_no_cmake + 1 ))
        [[ "$(lock_holder)" == "$winner" ]] && holder_ok=$(( holder_ok + 1 ))
    fi
    touch "$STUB_FIX/mv-release"
    if [[ -n "$winner" ]]; then
        rc=0; wait "$winner" || rc=$?
        [[ "$rc" == "0" ]] && winner_ok=$(( winner_ok + 1 ))
    else
        wait "$P1" 2>/dev/null; wait "$P2" 2>/dev/null
    fi
    NOW=$(current)
    [[ "$NOW" != "$PREV" && "$(installed_dirs)" == "$NOW " ]] && one_new=$(( one_new + 1 ))
done
rm -f "$STUB_FIX/mv-barrier"
assert_eq "$parked" "20" "every round's winner parks on the step-4 barrier"
assert_eq "$loser_refused" "20" "every round's other run exits non-zero while the winner is parked"
assert_eq "$loser_no_cmake" "20" "the refused run makes zero cmake calls (the winner's build is the only one)"
assert_eq "$holder_ok" "20" "_ir_lock_holder names the parked winner"
assert_eq "$winner_ok" "20" "the winner completes after the release"
assert_eq "$one_new" "20" "exactly one new <id> exists after each round"

assert_no_launcher_left

summarize "ir-launcher lock tests"
