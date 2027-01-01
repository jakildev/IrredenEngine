#!/usr/bin/env bash
# Tests for what ir-launcher's Dock supervisor tells the window about a
# background build: its progress while it runs, and that a build matching the
# installed copy is no update, also for a session that ends while the two are
# compared.
# One function per row, each on its own fixture and lock root.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_ir_launcher.sh
source "$(dirname "$0")/lib_ir_launcher.sh"

progress_is() { [[ "$(status_field "$STATUS" percent)" == "$1" ]]; }

dock_build_progress() {
    echo "T14: the status file follows the build"
    dock_fixture progress-old-copy
    advance_remote "revision B"
    touch "$STUB_FIX/build-hold"
    echo "[ 42%] Building CXX object b.o" > "$STUB_FIX/build-says"
    set_codes hold
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the background build never started"
    wait_until 50 status_is updating || bad "the update never started"
    cp "$STATUS" "$STUB_FIX/status-at-start"
    sleep 2.5
    assert_eq "$(cat "$STATUS")" "$(cat "$STUB_FIX/status-at-start")" \
        "a copy that cannot show progress is told none"
    touch "$STUB_FIX/build-release"
    wait_until 200 status_is ready || bad "the old copy's update was never staged"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 200
    assert_eq "$RC" "0" "the old copy's session ends with the launcher's code"

    dock_fixture progress
    # The line live_shows_progress looks for in the live copy.
    echo 'percent = "", elapsed = ""' > "$INST/$(current)/scripts/update_status.lua"
    advance_remote "revision B"
    touch "$STUB_FIX/build-hold"
    set_codes hold
    start_supervisor
    wait_for "$STUB_FIX/build-up" 150 || bad "the background build never started"
    wait_until 50 status_is updating || bad "the update never started"
    assert_eq "$(status_field "$STATUS" percent)" "" "no percent before the build prints one"
    echo "[1/4] Building CXX object a.o" >> "$STUB_FIX/build-says"
    wait_until 100 progress_is 25 && ok "a ninja step count reads as a percent" \
        || bad "percent after [1/4]: '$(status_field "$STATUS" percent)'"
    echo "[ 42%] Building CXX object b.o" >> "$STUB_FIX/build-says"
    wait_until 100 progress_is 42 && ok "a make percent is read" \
        || bad "percent after [ 42%]: '$(status_field "$STATUS" percent)'"
    assert_eq "$(status_field "$STATUS" state) $(status_field "$STATUS" reason)" \
        "updating the installed copy is behind the source" "the progress keeps the state and the reason"
    [[ "$(status_field "$STATUS" elapsed)" =~ ^[0-9]+$ ]] && ok "the elapsed seconds are written" \
        || bad "elapsed: '$(status_field "$STATUS" elapsed)'"
    echo "[ 30%] Built target c" >> "$STUB_FIX/build-says"
    sleep 2.5
    assert_eq "$(status_field "$STATUS" percent)" "42" "the percent never falls"
    echo "[100%] Linking CXX executable IRLauncher" >> "$STUB_FIX/build-says"
    wait_until 100 progress_is 99 && ok "a build still running stops at 99" \
        || bad "percent after [100%]: '$(status_field "$STATUS" percent)'"
    touch "$STUB_FIX/build-release"
    wait_until 200 status_is ready || bad "the update was never staged"
    assert_eq "$(status_field "$STATUS" percent)|$(status_field "$STATUS" elapsed)" "|" \
        "a staged copy carries no progress"
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 200
    assert_eq "$RC" "0" "the session ends with the launcher's code"
}

dock_same_build() {
    echo "T14: a build that matches the installed copy is no update"
    local id old new again
    dock_fixture same-build
    id=$(current)
    old=$(git -C "$R" rev-parse HEAD)
    advance_remote "revision B"
    touch "$STUB_FIX/build-same"
    set_codes settle
    : > "$STUB_FIX/cmake.log"
    launch --app-supervise
    new=$(git -C "$R" rev-parse HEAD)
    assert_eq "$RC" "0" "the session ends with the launcher's code"
    [[ "$new" != "$old" ]] && ok "the source advanced under the open copy" || bad "the source did not advance"
    assert_eq "$(launcher_builds)" "1" "the new source is built once"
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "current" "the window is told the copy is current"
    assert_eq "$(status_field "$STUB_FIX/settled" installed) $(status_field "$STUB_FIX/settled" source)" \
        "$new $new" "and that it is at the new revision"
    assert_eq "$(current) $(installed_dirs)" "$id $id " "the open copy stays the only copy"
    [[ ! -e "$R/build-launcher/staged" ]] && ok "nothing is left staged" || bad "a staged copy is still named"
    assert_eq "$(cat "$INST/$id/irreden-source-revision")" "$new" "the copy records the source that was built"
    assert_contains "$(cat "$LAUNCH_LOG")" "outcome state=current installed=$new source=$new reason=the build matches the installed copy" \
        "the log says why no update followed the build"
    assert_eq "$(grep -c ' launch n=' "$STUB_FIX/events.log")" "1" "nothing reopens"
    set_codes settle
    launch --app-supervise
    assert_eq "$(launcher_builds)" "1" "the next launch builds nothing"
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "current" "and reads current"

    # An update the user asks for is installed whatever it holds.
    set_codes settle86 0
    launch --app-supervise
    assert_eq "$RC" "0" "a requested update of an unchanged copy ends cleanly"
    again=$(current)
    [[ "$again" != "$id" ]] && ok "a requested update installs its build" || bad "the requested build was dropped"
    assert_eq "$(installed_dirs)" "$again " "and replaces the old copy"

    advance_remote "revision C"
    touch "$STUB_FIX/mv-revision-fail"
    set_codes settle
    : > "$STUB_FIX/cmake.log"
    launch --app-supervise
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "current" "a revision that cannot be written still ends current"
    assert_eq "$(cat "$INST/$again/irreden-source-revision")" "$new" "the copy keeps its old revision"
    [[ ! -e "$INST/revision.tmp" ]] && ok "no half-written revision is left" || bad "revision.tmp was left behind"
    rm -f "$STUB_FIX/mv-revision-fail"
    set_codes settle
    launch --app-supervise
    assert_eq "$(launcher_builds)" "2" "the next launch builds that source again"
    assert_eq "$(cat "$INST/$again/irreden-source-revision")" "$(git -C "$R" rev-parse HEAD)" "and records it"

    rm -f "$STUB_FIX/build-same"
    advance_remote "revision D"
    set_codes settle
    launch --app-supervise
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "ready" "a build that differs is still an update"
    [[ "$(current)" != "$again" ]] && ok "which a normal quit installs" || bad "the differing build was not installed"

    # The first build puts the entry in the installed copy, the second meets it there.
    touch "$STUB_FIX/build-same" "$STUB_FIX/build-unreadable"
    advance_remote "revision E"
    set_codes settle
    launch --app-supervise
    again=$(current)
    [[ -L "$INST/$again/data/dangling" ]] && ok "the installed copy holds an entry that cannot be read" \
        || bad "the fixture's unreadable entry was not installed"
    advance_remote "revision F"
    set_codes settle
    launch --app-supervise
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "ready" \
        "a copy the comparison could not read through is not called the same"
}

# hold_comparison <fixture> — a session whose worker waits inside its diff of a
# build that matches the installed copy.
hold_comparison() {
    dock_fixture "$1"
    advance_remote "revision B"
    touch "$STUB_FIX/build-same" "$STUB_FIX/diff-hold"
    set_codes hold
    start_supervisor
    wait_for "$STUB_FIX/diff-up" 300 || bad "$1: the comparison never started"
}

# nothing_installed <label> <id> — the session that just ended left <id> in
# place, and so does the next launch, whose comparison runs to its end.
nothing_installed() {
    assert_eq "$(current)" "$2" "$1: current keeps the old copy"
    rm -f "$STUB_FIX/diff-hold"
    : > "$STUB_FIX/events.log"
    set_codes settle
    launch --app-supervise
    assert_contains "$(nth_launch 1)" "dir=$2 " "$1: the next launch opens the old copy"
    assert_eq "$(status_field "$STUB_FIX/settled" state)" "current" "$1: and finds it current"
    assert_eq "$(current) $(installed_dirs)" "$2 $2 " "$1: the copy that was compared is gone"
}

dock_held_comparison() {
    echo "T14: a build still being compared is not installed"
    local id before
    { printf '#!/usr/bin/env bash\nREAL_DIFF="%s"\n' "$(command -v diff)"; cat <<'EOS'; } > "$STUB/diff"
F="${STUB_FIX:-/nonexistent}"
if [[ -e "$F/diff-hold" ]]; then
    echo "$$" >> "$F/pids"
    touch "$F/diff-up"
    i=0
    while [[ -e "$F/diff-hold" ]] && (( i < 1200 )); do sleep 0.05; i=$(( i + 1 )); done
fi
exec "$REAL_DIFF" "$@"
EOS
    chmod +x "$STUB/diff"

    hold_comparison compare-quit
    id=$(current)
    [[ ! -e "$R/build-launcher/staged" ]] && ok "the copy is not offered while it is compared" \
        || bad "a copy still being compared is already staged"
    assert_eq "$(status_field "$STATUS" state)" "updating" "the window still reads updating"
    before=$(descendants "$S")
    touch "$STUB_FIX/launcher-release"
    supervisor_rc 100
    assert_eq "$RC" "0" "quit: the session ends with the launcher's code"
    assert_eq "$(still_alive $before)" "" "quit: the comparison is gone"
    assert_contains "$(cat "$LAUNCH_LOG")" "outcome state=cancelled" "quit: the update is logged as cancelled"
    nothing_installed quit "$id"

    hold_comparison compare-interrupted
    id=$(current)
    kill -TERM "$S"
    supervisor_rc 100
    nothing_installed interrupted "$id"
}

run_dock_rows dock_build_progress dock_same_build dock_held_comparison

assert_no_launcher_left

summarize "ir-launcher Dock build progress tests"
