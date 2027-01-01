#!/usr/bin/env bash
# Tests for engine/tools/bin/ir-launcher — the IRLauncher supervisor: first
# use, the update loop, the installed/<id>/ + `current` commit, recovery of
# interrupted states, and pass-through of the launcher's exit code.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

# --- T0: usage ---------------------------------------------------------------
echo "T0: usage"
new_fixture usage
launch --bogus
assert_eq "$RC" "2" "an unknown option exits 2"
assert_contains "$OUT" "unknown option '--bogus'" "an unknown option names itself"
assert_eq "$(cmake_calls)" "0" "an unknown option builds nothing"

# --- T1: first run -------------------------------------------------------------
echo "T1: first run configures, builds, installs and runs supervised"
new_fixture first
set_codes 0
launch
assert_eq "$RC" "0" "first run exits with the launcher's code"
assert_contains "$(cat "$STUB_FIX/cmake.log")" "--preset " "first run configures with the host preset"
assert_contains "$(cat "$STUB_FIX/cmake.log")" "-B $R/build-launcher" "configure targets build-launcher/"
assert_contains "$(cat "$STUB_FIX/cmake.log")" "--build $R/build-launcher" "the build runs in build-launcher/"
ID1=$(current)
assert_eq "$(installed_dirs)" "$ID1 " "installed/ holds exactly the copy current names"
if [[ -f "$INST/$ID1/IRLauncher" && -f "$INST/$ID1/scripts/version" ]]; then
    ok "the installed copy holds the executable and its staged scripts"
else
    bad "the installed copy is incomplete"
fi
[[ ! -e "$INST/$ID1/CMakeFiles" ]] && ok "CMakeFiles is not installed" || bad "CMakeFiles was installed"
assert_contains "$(cat "$STUB_FIX/events.log")" \
    "ir-run --build-dir build-launcher/installed/$ID1 IRLauncher --window-mode normal --supervised" \
    "the launcher runs from the installed copy through ir-run, supervised"
assert_contains "$(nth_launch 1)" "dir=$ID1 ver=v1" "the installed v1 copy ran"

# --- T2: update ------------------------------------------------------------------
echo "T2: update requested by the launcher"
new_fixture update
set_codes 86 7
launch
assert_eq "$RC" "7" "the script exits with the second launch's code"
EV="$STUB_FIX/events.log"
exit_line=$(grep -n " exit n=1 code=86" "$EV" | head -n 1 | cut -d: -f1)
build2_line=$(grep -n " cmake --build" "$EV" | sed -n 2p | cut -d: -f1)
if [[ -n "$exit_line" && -n "$build2_line" ]] && (( exit_line < build2_line )); then
    ok "the launcher's exit is logged before the update build starts"
else
    bad "the update build did not follow the launcher's exit (exit=$exit_line build=$build2_line)"
fi
ID2=$(current)
assert_contains "$(nth_launch 2)" "dir=$ID2 ver=v2 irkv=written-by-v1" \
    "the second launch runs the new copy with launcher.irkv carried over"
assert_eq "$(installed_dirs)" "$ID2 " "installed/ holds exactly one directory, the one current names"
assert_contains "$(nth_launch 2)" "status=[state=current " "a successful update relaunches with nothing to report"

# --- T3: failed update -------------------------------------------------------------
echo "T3: failed update keeps the live copy byte-identical"
new_fixture failed
set_codes 0 86 0
launch
ID1=$(current)
BEFORE=$(tree_hash)
touch "$STUB_FIX/build-fail"
launch
assert_eq "$RC" "0" "the relaunched copy's exit code ends the loop"
assert_eq "$(tree_hash)" "$BEFORE" "current and the copy it names are byte-identical after the failed build"
assert_contains "$(nth_launch 3)" "dir=$ID1 ver=v1" "the previous copy is relaunched"
assert_contains "$(nth_launch 3)" "status=[state=failed " "the relaunch is told the update failed"
assert_contains "$(nth_launch 3)" "log=build-launcher/update.log" "with the root-relative build log"
assert_contains "$(nth_launch 3)" "--supervised --update-failed build-launcher/update.log" \
    "and in the argument a copy too old for the status file shows"
assert_contains "$(cat "$R/build-launcher/update.log")" "stub compile failure" "the build output lands in update.log"
if ls -d "$INST"/*.staging >/dev/null 2>&1; then bad "a .staging directory remains"; else ok "no .staging directory remains"; fi

# --- T4: commit failure ------------------------------------------------------------
echo "T4: step-4 replace failure"
new_fixture commit
set_codes 0 86 0
launch
ID1=$(current)
BEFORE=$(tree_hash)
touch "$STUB_FIX/mv-fail"
launch
assert_eq "$RC" "0" "a failed commit relaunches and ends with its code"
assert_eq "$(builds)" "2" "the update build ran"
assert_contains "$(nth_launch 3)" "dir=$ID1" "the old <id> runs"
assert_contains "$(nth_launch 3)" "status=[state=failed " "the old <id> is told the update failed"
assert_eq "$(installed_dirs)" "$ID1 " "the new directory is gone after the pass"
assert_eq "$(tree_hash)" "$BEFORE" "installed/ is unchanged by the failed commit"

# --- T5: interrupted swap ----------------------------------------------------------
echo "T5: recovery of interrupted states"
new_fixture interrupted
launch --update
Z=$(current)
assert_eq "$RC" "0" "seed: --update installs a first copy"
mkdir -p "$INST/20200101T000000Z-1.staging/scripts"
echo partial > "$INST/20200101T000000Z-1.staging/scripts/x"
set_codes 0
launch
assert_eq "$(installed_dirs)" "$Z " "(a) a .staging directory is removed; only <z> remains"
assert_contains "$(nth_launch 1)" "dir=$Z" "(a) <z> ran"
cp -R "$INST/$Z" "$INST/20200101T000000Z-2"
set_codes 0
launch
assert_eq "$(installed_dirs)" "$Z " "(b) a complete orphan is removed; only <z> remains"
assert_contains "$(nth_launch 1)" "dir=$Z" "(b) <z> ran"
cp -R "$INST/$Z" "$INST/20200101T000000Z-3"
rm -f "$INST/current"
B0=$(builds)
set_codes 0
launch
NEWC=$(current)
assert_eq "$(builds)" "$(( B0 + 1 ))" "(c) a missing current runs first use"
if [[ "$NEWC" != "<none>" && "$NEWC" != "$Z" && "$NEWC" != "20200101T000000Z-3" && -f "$INST/$NEWC/IRLauncher" ]]; then
    ok "(c) first use writes current naming a complete new copy"
else
    bad "(c) current after first use: $NEWC"
fi
assert_contains "$(nth_launch 1)" "dir=$NEWC" "(c) the new copy ran"
[[ -d "$INST/20200101T000000Z-3" ]] && ok "(c) first use deletes nothing but .staging directories" \
    || bad "(c) first use removed an orphan"

# --- T10: unique ids -----------------------------------------------------------------
echo "T10: a fixed stamp still yields unique ids"
new_fixture ids
touch "$STUB_FIX/date-fixed"
launch --update
I1=$(current)
launch --update
I2=$(current)
assert_contains "$I1" "20261018T071500Z-" "the <id> carries the UTC stamp"
[[ "$I1" != "$I2" && "$I2" == 20261018T071500Z-* ]] && ok "two sequential updates produce two different <id>s" \
    || bad "ids collided: $I1 $I2"

# --- T11: pass-through -----------------------------------------------------------------
echo "T11: pass-through"
new_fixture passthrough
launch --update
B0=$(builds)
set_codes 5
launch
assert_eq "$RC" "5" "any other exit code ends the loop with that code"
assert_eq "$(builds)" "$B0" "a pass-through exit builds nothing"
assert_eq "$(grep -c ' launch n=' "$STUB_FIX/events.log")" "1" "a pass-through exit launches once"
touch "$STUB_FIX/build-fail"
launch --update
[[ "$RC" != "0" ]] && ok "--update alone exits non-zero on a failed build" || bad "--update exited 0 on a failed build"
new_fixture firstfail
touch "$STUB_FIX/build-fail"
launch
[[ "$RC" != "0" ]] && ok "a failed first-use build exits non-zero" || bad "a failed first-use build exited 0"
[[ ! -e "$INST/current" ]] && ok "a failed first use writes no current" || bad "a failed first use wrote current"

assert_no_launcher_left

summarize "ir-launcher supervisor tests"
