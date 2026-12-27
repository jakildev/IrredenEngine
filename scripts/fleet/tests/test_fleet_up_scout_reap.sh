#!/usr/bin/env bash
# Tests fleet-up's scout reap (`reap_stale_scout`, lifted by name from the
# script as the other fleet-up suites lift their functions, so no tmux, git,
# or clone is touched) over the shared native stop in fleet-common.sh, and the
# launch step that must not start a scout when that stop fails. The Windows arm
# stops every daemon running this checkout's script, and nothing else, whatever
# the pid file names. The POSIX arm keeps bash's kill.
#
# scout.pid holds the scout's own os.getpid(), a Windows pid on native
# Windows that bash's kill (MSYS pids) cannot see. A reap that knows only
# `kill -0` leaves every previous scout polling, one more per launch.
#
# All but T19 are hermetic: `powershell` and `sleep` are PATH stubs. T19 runs on
# native Windows only and stops a decoy this suite starts, through the real
# PowerShell; the stop matches on the decoy's temp path, never the live scout.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
FLEET_UP="$SCRIPT_DIR/fleet-up"
COMMON_SH="$SCRIPT_DIR/fleet-common.sh"
[[ -f "$FLEET_UP" ]] || { echo "SKIP: fleet-up not found at $FLEET_UP" >&2; exit 3; }

# shellcheck source=/dev/null
source "$SCRIPT_DIR/tests/lib_assert.sh"
# shellcheck source=/dev/null
source "$SCRIPT_DIR/tests/lib_windows_scout_stub.sh"

TMPROOT=""
SLEEPER_PID=""
cleanup() {
    [[ -n "$SLEEPER_PID" ]] && kill "$SLEEPER_PID" 2>/dev/null
    [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"
}
trap cleanup EXIT
TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/scout-reap.XXXXXX")
TMPROOT=$(cd "$TMPROOT" && pwd -P)

BLOCK="$TMPROOT/scout-reap-block.sh"
sed -n '/^reap_stale_scout() {/,/^}/p' "$FLEET_UP" > "$BLOCK"
if grep -q '^reap_stale_scout()' "$BLOCK" && grep -q '^}' "$BLOCK"; then
    ok "T0: reap_stale_scout is a top-level function the suite can lift"
else
    bad "T0: reap_stale_scout is a top-level function the suite can lift"
    summarize "fleet-up scout reap"
    exit 1
fi

STUB_BIN="$TMPROOT/bin"
install_windows_scout_stub "$STUB_BIN"
export PS_LOG="$TMPROOT/powershell.log" PS_TABLE="$TMPROOT/table"
PID_FILE="$TMPROOT/scout.pid"
OURS='C:/x/scripts/fleet/fleet-state-scout'
PY='C:\msys64\mingw64\bin\python3.exe'

# reap <ostype> — runs the lifted reap on $PID_FILE for the scout script $OURS
# under the given platform; prints the reap's own output, its status and what
# became of the pid file.
reap() {
    : > "$PS_LOG"
    PATH="$STUB_BIN:$PATH" FLEET_SCOUT_REAP_OSTYPE="$1" "$BASH" -c '
        set -euo pipefail
        source "$1"; source "$2"
        rc=0
        reap_stale_scout "$3" "$4" || rc=$?
        echo "reap-rc=$rc"
        if [[ -f "$3" ]]; then echo "pid-file=$(cat "$3")"; else echo "pid-file=removed"; fi
    ' _ "$COMMON_SH" "$BLOCK" "$PID_FILE" "$OURS" 2>&1
}

# launch — runs fleet-up's own scout launch step under the Windows arm, with a
# scout that exits at once; prints what the step says.
LAUNCH="$TMPROOT/scout-launch-block.sh"
sed -n '/^if \[\[ -z "\$scout_cmd" \]\]; then$/,/^fi$/p' "$FLEET_UP" > "$LAUNCH"
LAUNCH_HOME="$TMPROOT/launch-home"
LAUNCH_PID_FILE="$LAUNCH_HOME/.fleet/state/scout.pid"
mkdir -p "$LAUNCH_HOME/.fleet/state"
: > "$LAUNCH_HOME/.fleet/state/state.json"
printf '#!/bin/sh\nexit 0\n' > "$STUB_BIN/fleet-state-scout"
chmod +x "$STUB_BIN/fleet-state-scout"
LAUNCH_SCRIPT=$(windows_path "$STUB_BIN/fleet-state-scout")
LAUNCH_ROW="$PY $LAUNCH_SCRIPT"
launch() {
    : > "$PS_LOG"
    PATH="$STUB_BIN:$PATH" HOME="$LAUNCH_HOME" FLEET_SCOUT_REAP_OSTYPE=msys "$BASH" -c '
        set -euo pipefail
        source "$1"; source "$2"
        scout_cmd=fleet-state-scout SCOUT_STARTUP_TIMEOUT_SECONDS=1
        _gh_daemon_env=()
        source "$3"
        echo "launch-step=done"
    ' _ "$COMMON_SH" "$BLOCK" "$LAUNCH" 2>&1
}
table() { printf '%s\n' "$@" > "$PS_TABLE"; }
stops() { grep -c "^killed " "$PS_LOG"; }

echo "T1: the windows arm stops the scout the pid file names"
printf '4242\n' > "$PID_FILE"
table "4242 $PY $OURS"
out=$(reap msys)
assert_contains "$out" "(windows pid 4242)" "T1 announces the stop"
assert_contains "$(cat "$PS_LOG")" "killed 4242" "T1 stops it through PowerShell"
assert_contains "$out" "pid-file=removed" "T1 drops the pid file"

echo "T2: the windows arm leaves a recycled pid alone"
printf '4242\n' > "$PID_FILE"
table '4242 C:\Python\python.exe C:\tools\server.py --profile default'
out=$(reap cygwin)
assert_eq "$(stops)" "0" "T2 never stops a stranger"
assert_contains "$out" "pid-file=4242" "T2 keeps the file while that process is alive"
assert_contains "$out" "reap-rc=0" "T2 does not hold up the launch"

echo "T3: the windows arm with no process behind the pid"
printf '4242\n' > "$PID_FILE"
: > "$PS_TABLE"
out=$(reap msys)
assert_eq "$(stops)" "0" "T3 has nothing to stop"
assert_contains "$out" "pid-file=removed" "T3 drops the stale file"

echo "T4: the posix arm terminates a live pid with bash's kill"
sleep 300 &
SLEEPER_PID=$!
printf '%s\n' "$SLEEPER_PID" > "$PID_FILE"
out=$(reap linux-gnu)
wait "$SLEEPER_PID" 2>/dev/null
if kill -0 "$SLEEPER_PID" 2>/dev/null; then
    bad "T4 the previous scout is gone"
else
    ok "T4 the previous scout is gone"
fi
SLEEPER_PID=""
assert_eq "$(cat "$PS_LOG")" "" "T4 never consults PowerShell"
assert_contains "$out" "pid-file=removed" "T4 drops the pid file"

echo "T5: a pid file that is not a number is dropped"
printf 'garbage\n' > "$PID_FILE"
: > "$PS_TABLE"
out=$(reap msys)
assert_eq "$(stops)" "0" "T5 stops nothing"
assert_contains "$out" "pid-file=removed" "T5 drops the file"

for record in '46\n495\n' '46\000495\n' '0\n'; do
    printf "$record" > "$PID_FILE"
    printf 'kill() { echo "$*" >> "%s"; }\n' "$TMPROOT/kill.log" > "$TMPROOT/kill-env"
    : > "$TMPROOT/kill.log"
    out=$(BASH_ENV="$TMPROOT/kill-env" reap linux-gnu)
    assert_eq "$(cat "$TMPROOT/kill.log")" "" "T5 the posix arm signals nothing for '$record'"
    assert_contains "$out" "pid-file=removed" "T5 the posix arm drops '$record'"
done

echo "T6: the posix arm with no pid file is a no-op"
rm -f "$PID_FILE"
out=$(reap linux-gnu)
assert_eq "$out" $'reap-rc=0\npid-file=removed' "T6 does nothing and says nothing"

echo "T7: a scout no pid file names is stopped"
rm -f "$PID_FILE"
table "54792 $PY C:\\x\\scripts\\fleet\\fleet-state-scout"
out=$(reap msys)
assert_contains "$(cat "$PS_LOG")" "killed 54792" "T7 finds it in the process table"
assert_contains "$out" "pid-file=removed" "T7 leaves no pid file"

echo "T8: a second scout beside the one the pid file names is stopped too"
printf '6400\n' > "$PID_FILE"
table "54792 $PY $OURS" "6400 $PY $OURS"
out=$(reap msys)
assert_contains "$(cat "$PS_LOG")" "killed 54792" "T8 stops the unnamed one"
assert_contains "$(cat "$PS_LOG")" "killed 6400" "T8 stops the named one"

echo "T9: another checkout's scout, a probe run and the env wrapper are left alone"
rm -f "$PID_FILE"
table "11 $PY C:/other/scripts/fleet/fleet-state-scout" \
      "12 $PY $OURS --print-surface" \
      "13 C:\\msys64\\usr\\bin\\env.exe python3 /c/x/scripts/fleet/fleet-state-scout"
out=$(reap msys)
assert_contains "$(cat "$PS_LOG")" "Get-CimInstance" "T9 read the table"
assert_eq "$(stops)" "0" "T9 stops none of them"
printf '11\n' > "$PID_FILE"
out=$(reap msys)
assert_eq "$(stops)" "0" "T9 a pid file naming the other checkout's scout does not select it"
assert_contains "$out" "pid-file=11" "T9 keeps the file of a live scout"
printf '12\n' > "$PID_FILE"
out=$(reap msys)
assert_eq "$(stops)" "0" "T9 a pid file naming a probe does not select it"
assert_contains "$out" "pid-file=12" "T9 keeps the file while the probe is alive"

for mode in "-" "-u -" "-c pass" "-uc pass" "-m platform"; do
    rm -f "$LAUNCH_PID_FILE"
    table "4242 $PY $mode $LAUNCH_SCRIPT"
    out=$(launch)
    assert_eq "$(stops)" "0" "T9 python running '$mode' with the script's path as an argument is not stopped"
    assert_contains "$out" "launched fleet-state-scout" "T9 and '$mode' does not hold up the launch"
done

echo "T10: a self-reload that changes the pid under the stop is followed"
printf '4242\n' > "$PID_FILE"
table "4242 $PY $OURS"
out=$(PS_RELOAD="4242 4343" reap msys)
assert_contains "$(cat "$PS_LOG")" "killed 4343" "T10 stops the replacement"
assert_eq "$(cat "$PS_TABLE")" "" "T10 leaves no scout"

echo "T11: a scout that cannot be stopped keeps a pid file naming it"
rm -f "$PID_FILE"
table "4242 $PY $OURS"
out=$(PS_IMMORTAL=4242 FLEET_SCOUT_STOP_POLLS=2 reap msys)
assert_contains "$out" "still running (windows pid 4242)" "T11 says so"
assert_contains "$out" "pid-file=4242" "T11 records the survivor"
assert_contains "$out" "reap-rc=1" "T11 reports the failed stop"
printf '4242\n' > "$LAUNCH_PID_FILE"
table "4242 $LAUNCH_ROW"
out=$(PS_IMMORTAL=4242 FLEET_SCOUT_STOP_POLLS=2 launch)
assert_absent "$out" "launched fleet-state-scout" "T11 starts no second scout"
assert_contains "$out" "not launching fleet-state-scout" "T11 says it did not"
assert_contains "$out" "launch-step=done" "T11 the rest of fleet-up still runs"
assert_eq "$(cat "$LAUNCH_PID_FILE")" "4242" "T11 the file still names the survivor"

echo "T23: a scout whose command line Windows stops giving is still that scout"
STRANGER="$PY C:/tools/server.py"
RELATIVE="$PY scripts/fleet/fleet-state-scout"
# name_scout <pid or nothing> — make that the launch step's pid file.
name_scout() {
    rm -f "$LAUNCH_PID_FILE"
    [[ -z "$1" ]] || printf '%s\n' "$1" > "$LAUNCH_PID_FILE"
}
for as in null empty bare; do
    for named in 4242 ""; do
        case_name="T23 command line $as, pid file '${named:-none}'"
        name_scout "$named"
        table "4242 $LAUNCH_ROW"
        out=$(PS_UNREADABLE="4242 2 $as" PS_IMMORTAL=4242 FLEET_SCOUT_STOP_POLLS=2 launch)
        assert_absent "$out" "launched fleet-state-scout" "$case_name: none starts beside the survivor"
        assert_contains "$out" "still running (windows pid 4242)" "$case_name: and it is named"
        assert_eq "$(cat "$LAUNCH_PID_FILE" 2>/dev/null)" "4242" "$case_name: and the file names it"

        name_scout "$named"
        out=$(PS_UNREADABLE="4242 2 $as" PS_EXITS="4242 3" PS_IMMORTAL=4242 launch)
        assert_contains "$out" "launched fleet-state-scout" "$case_name: one starts once it is gone"

        [[ "$as" != bare ]] || continue
        name_scout "$named"
        table "4242 $LAUNCH_ROW"
        out=$(PS_UNREADABLE="4242 2 $as" PS_RECYCLE="4242 $STRANGER" launch)
        assert_eq "$(stops)" "0" "$case_name: a process that took its pid is not stopped"
        if [[ "$as$named" == null4242 ]]; then
            assert_absent "$out" "launched fleet-state-scout" "$case_name: and holds up the launch, as it may be a scout"
        else
            assert_contains "$out" "launched fleet-state-scout" "$case_name: and does not hold up the launch"
        fi
    done
    table "4242 $LAUNCH_ROW" "11 $RELATIVE"
    name_scout ""
    out=$(PS_UNREADABLE="11 2 $as" PS_IMMORTAL=4242 FLEET_SCOUT_STOP_POLLS=2 launch)
    assert_contains "$out" "does not show its checkout (windows pid 11)" "T23 one that cannot be placed stays so ($as)"
done
name_scout 4242
table "4242 $LAUNCH_ROW"
out=$(PS_UNREADABLE="4242 1 null" launch)
assert_eq "$(stops)" "0" "T23 a python process that never showed its command line is not stopped"
assert_absent "$out" "launched fleet-state-scout" "T23 and holds up the launch when the pid file names it"
assert_eq "$(cat "$LAUNCH_PID_FILE")" "4242" "T23 and keeps its pid file"
name_scout ""
out=$(PS_UNREADABLE="4242 1 null" launch)
assert_contains "$out" "launched fleet-state-scout" "T23 and does not when no pid file names it"
for named in 4242 ""; do
    name_scout "$named"
    table "4242 $STRANGER" "4141 $LAUNCH_ROW"
    out=$(PS_RECYCLE="4242 $LAUNCH_ROW" PS_UNREADABLE="4242 2 null" launch)
    assert_eq "$(grep '^killed ' "$PS_LOG")" "killed 4141" \
        "T23 a hidden process under a stranger's old pid is not stopped, pid file '${named:-none}'"
    if [[ -n "$named" ]]; then
        assert_absent "$out" "launched fleet-state-scout" "T23 and holds up the launch when the pid file names it"
        assert_eq "$(cat "$LAUNCH_PID_FILE")" "4242" "T23 and keeps its pid file"
    else
        assert_contains "$out" "launched fleet-state-scout" "T23 and does not when no pid file names it"
    fi
done
name_scout 22
table "4242 $LAUNCH_ROW" "22 $PY C:/other/scripts/fleet/fleet-state-scout"
out=$(PS_UNREADABLE="22 2 null" launch)
assert_eq "$(grep '^killed ' "$PS_LOG")" "killed 4242" "T23 another checkout's scout stays another checkout's"
assert_contains "$out" "launched fleet-state-scout" "T23 and does not hold up the launch"

# A scout with a hidden command line replaces the pid file while the table is
# being read; before that the file names a live server, another checkout's live
# scout, a dead process or nothing.
for named in 11 22 99 ""; do
    case_name="T23 a hidden scout publishes during the query, pid file '${named:-none}'"
    name_scout "$named"
    table "11 $STRANGER" "22 $PY C:/other/scripts/fleet/fleet-state-scout" "4242 $LAUNCH_ROW"
    out=$(PS_UNREADABLE="4242 1 null" PS_PUBLISH="4242 $LAUNCH_PID_FILE" launch)
    assert_absent "$out" "launched fleet-state-scout" "$case_name: none starts beside it"
    assert_eq "$(stops)" "0" "$case_name: and nothing is stopped"
    assert_eq "$(cat "$LAUNCH_PID_FILE")" "4242" "$case_name: and the file names it"
done
name_scout 11
table "11 $STRANGER" "4242 $LAUNCH_ROW"
out=$(PS_PUBLISH="4242 $LAUNCH_PID_FILE" launch)
assert_eq "$(grep '^killed ' "$PS_LOG")" "killed 4242" "T23 one with a visible command line is stopped"
assert_contains "$out" "launched fleet-state-scout" "T23 and one starts once it is gone"

echo "T24: every history of one pid over two polls"
# 4141 is this checkout's scout and goes after the first poll, which brings the
# second. 4242 is any process at the first and any process, the same or another,
# at the second; nothing can stop it. The functions that ask Windows are replaced
# in place, so the table and the kills are exact. A process is
# `<kind> <shown|hidden> <creation time>`, hidden when Windows gives no command
# line and 0 when it gives no creation time.
histories=()
cat > "$TMPROOT/histories.sh" <<'HISTORIES'
set -uo pipefail
source "$1"
pid_file="$2" ours="$3" py="$4" part="$5"
row() {  # <kind> <shown|hidden> <creation time>
    local line='?'
    case "$1 $2" in
        absent*) return 0 ;;
        native*) line="" ;;
        "ours shown") line="$py $ours" ;;
        "relative shown") line="$py scripts/fleet/fleet-state-scout" ;;
        "foreign shown") line="$py C:/other/scripts/fleet/fleet-state-scout" ;;
    esac
    printf '4242 %s %s\n' "$3" "$line"
}
_fleet_windows_processes() {
    if (( polls == 0 )); then
        printf '4141 41 %s\n' "$py $ours"
        row $first
    else
        row $second
    fi
}
_fleet_path_identity() { printf '%s' "${1,,}"; }  # these paths have one spelling
_fleet_stop_windows_process() { [[ "$1" != 4242 ]] || kills+=" $2"; }
_fleet_publish_pid_file() { mv -f "$1" "$2"; }
sleep() { polls=$((polls + 1)); }  # between two polls
# check <same|new> — runs the stop on $first then $second. `same` says that both
# are one process.
check() {
    local named rc hold born kills polls kind shown since kind1 shown1 since1
    read -r kind1 shown1 since1 <<<"$first"
    read -r kind shown since <<<"$second"
    for named in 4242 4141; do
        printf '%s\n' "$named" > "$pid_file"
        kills="" polls=0 rc=0
        FLEET_SCOUT_STOP_POLLS=2 fleet_stop_windows_scouts t "$pid_file" "$ours" >/dev/null 2>&1 || rc=$?
        hold=0
        case "$kind" in
            ours|relative)
                [[ "$shown" == hidden && "$1$shown1" != sameshown && "$named" != 4242 ]] || hold=1 ;;
            foreign)
                [[ "$shown" == shown || "$1$shown1" == sameshown || "$named" != 4242 ]] || hold=1 ;;
        esac
        # Without a creation time the two may be one process, so either is right
        # where the truth is that no scout of this checkout is left.
        if (( hold == 0 && rc == 1 )) && [[ "$since" == 0 || "$since1" == 0 ]]; then hold=1; fi
        [[ "$rc" == "$hold" ]] || echo "rc=$rc want=$hold: $1 [$first] [$second] file=$named"
        for born in $kills; do
            case "$born/$kind1/$kind" in
                0/*|1/ours/*|2/*/ours) ;;
                *) echo "stopped $born: $1 [$first] [$second] file=$named" ;;
            esac
        done
        runs=$((runs + 1))
    done
}
runs=0 at=0
processes=("absent hidden 0" "native hidden 1")
for kind in ours relative foreign; do processes+=("$kind shown 1" "$kind hidden 1"); done
for one in "${processes[@]}"; do
    (( at++ % 4 == part )) || continue
    for since1 in 1 0; do
        first="${one% *} $since1"
        for two in "${processes[@]}"; do
            for since2 in 2 0; do
                second="${two% *} $since2"
                check new
                [[ "${one%% *}" == "${two%% *}" && "$one" != absent* ]] || continue
                (( since2 == 0 )) || second="${two% *} 1"
                check same
            done
        done
    done
done
echo "runs=$runs"
HISTORIES
for part in 0 1 2 3; do
    PATH="$STUB_BIN:$PATH" FLEET_SCOUT_REAP_OSTYPE=msys \
        "$BASH" "$TMPROOT/histories.sh" "$COMMON_SH" "$TMPROOT/history.$part" "$OURS" "$PY" "$part" \
        > "$TMPROOT/history.$part.out" 2>&1 &
    histories[part]=$!
done

echo "T25: every moment at which the pid file can change"
# 4242 is a scout whose command line Windows never gives, so only the pid file
# tells it from a stranger. 11 is a live server, 22 another checkout's live scout,
# 99 is dead. The clock ticks before each read of a pid file, while the table is
# read and between two polls; 4242 publishes at one tick, and another pid may
# replace it at a later one. With `stuck`, a file taken away cannot be put back.
moments=()
cat > "$TMPROOT/moments.sh" <<'MOMENTS'
set -uo pipefail
source "$1"
pid_file="$2" ours="$3" py="$4" first="$5"
eval "read_record() $(declare -f fleet_pid_record | tail -n +2)"
# Callers read the record in a subshell, so the clock is a file.
tick() {
    local now
    read -r now < "$pid_file.clock"
    echo $((now + 1)) > "$pid_file.clock"
    (( now != at1 )) || { echo 4242 > "$pid_file"; echo 4242 > "$pid_file.last"; }
    [[ "$now" != "$at2" ]] || { echo "$second" > "$pid_file"; echo "$second" > "$pid_file.last"; }
}
fleet_pid_record() { tick; read_record "$1"; }
_fleet_windows_processes() {
    tick
    (( ! mine )) || printf '4141 41 %s\n' "$py $ours"
    printf '%s\n' "11 1 $py C:/tools/server.py" "22 2 $py C:/other/scripts/fleet/fleet-state-scout" "4242 3 ?"
}
_fleet_path_identity() { printf '%s' "${1,,}"; }  # these paths have one spelling
_fleet_stop_windows_process() { [[ "$1" == 4141 ]] || echo "stopped $1"; mine=0; }
_fleet_publish_pid_file() {
    if [[ -e "$2" ]]; then rm -f "$1"; elif (( stuck )); then return 1; else mv "$1" "$2"; fi
}
sleep() { tick; }
check() {
    local mine="$1" rc=0 named last taken case_name="own=$1 stuck=$stuck first='$first' 4242@$at1 $second@$at2"
    rm -f "$pid_file" "$pid_file.drop.$$"
    [[ -z "$first" ]] || echo "$first" > "$pid_file"
    echo "$first" > "$pid_file.last"
    echo 0 > "$pid_file.clock"
    FLEET_SCOUT_STOP_POLLS=5 fleet_stop_windows_scouts t "$pid_file" "$ours" > "$pid_file.out" 2>/dev/null || rc=$?
    ! grep '^stopped ' "$pid_file.out" || echo "  $case_name"
    named=$(read_record "$pid_file") last=$(read_record "$pid_file.last")
    taken=$(read_record "$pid_file.drop.$$")
    read -r ended < "$pid_file.clock"
    case "$rc/$named$taken" in
        0/|0/11|0/22) ;;
        1/*) (( at1 < ended )) || echo "held up by nothing: $case_name" ;;
        *) echo "rc=$rc file='$named' taken='$taken': $case_name" ;;
    esac
    case "$last" in 11|22|4242) [[ "$named" == "$last" || "$taken" == "$last" ]] || echo "lost $last, file='$named': $case_name" ;; esac
    runs=$((runs + 1))
}
runs=0 stuck=0
for own in 0 1; do
    for (( at1 = 0; ; at1++ )); do
        at2=never second=none
        check "$own"
        # A tick the run never reached is no publication, and later ones repeat it.
        (( at1 < ended )) || break
        for (( at2 = at1 + 1; ; at2++ )); do
            for second in 99 11; do check "$own"; done
            (( at2 < ended )) || break
        done
        [[ "$first" == 99 ]] || continue
        stuck=1
        for (( at2 = at1 + 1; ; at2++ )); do
            check "$own"
            (( at2 < ended )) || break
        done
        stuck=0
    done
done
echo "first='$first' runs=$runs"
MOMENTS
for first in "" 99 11 22; do
    PATH="$STUB_BIN:$PATH" FLEET_SCOUT_REAP_OSTYPE=msys \
        "$BASH" "$TMPROOT/moments.sh" "$COMMON_SH" "$TMPROOT/moment.$first" "$OURS" "$PY" "$first" \
        > "$TMPROOT/moment-report.$first" 2>&1 &
    moments+=($!)
done
# T24 runs beside it.
wait "${histories[@]}"
assert_eq "$(cat "$TMPROOT"/history.?.out)" $'runs=144\nruns=152\nruns=160\nruns=160' "T24 a possible scout always holds up the launch, and nothing else is stopped"
wait "${moments[@]}"
assert_eq "$(cat "$TMPROOT"/moment-report.*)" $'first=\'\' runs=75\nfirst=\'11\' runs=97\nfirst=\'22\' runs=97\nfirst=\'99\' runs=161' "T25 one starts only beside a pid file that is gone or names a live process that is no scout"

echo "T20: a scout started with options is replaced like any other"
for row in "$LAUNCH_ROW --interval 5" "$LAUNCH_ROW --interval=5" \
           "$PY -uX utf8 $LAUNCH_SCRIPT --interval 5" "$PY -W \"ignore:a b\" -- $LAUNCH_SCRIPT" \
           "$PY -X \"custom=C:/Cache Folder\\\\\" \"$LAUNCH_SCRIPT\""; do
    for named in 4242 ""; do
        case_name="T20 '${row//"$STUB_BIN"/...}', pid file '${named:-none}'"
        rm -f "$LAUNCH_PID_FILE"
        [[ -z "$named" ]] || printf '%s\n' "$named" > "$LAUNCH_PID_FILE"
        table "4242 $row"
        out=$(PS_IMMORTAL=4242 FLEET_SCOUT_STOP_POLLS=2 launch)
        assert_absent "$out" "launched fleet-state-scout" "$case_name: none starts beside a survivor"
        assert_eq "$(cat "$LAUNCH_PID_FILE" 2>/dev/null)" "4242" "$case_name: the file names the survivor"
        [[ -n "$named" ]] || rm -f "$LAUNCH_PID_FILE"
        out=$(launch)
        assert_eq "$(grep '^killed ' "$PS_LOG")" "killed 4242" "$case_name: the old one is stopped"
        assert_contains "$out" "launched fleet-state-scout" "$case_name: and then one starts"
    done
done

SPACED="$TMPROOT/my clone two"
mkdir -p "$SPACED"
cp "$STUB_BIN/fleet-state-scout" "$SPACED/fleet-state-scout"
for named in 4242 ""; do
    case_name="T20 a checkout with spaces in its path, pid file '${named:-none}'"
    rm -f "$LAUNCH_PID_FILE"
    [[ -z "$named" ]] || printf '%s\n' "$named" > "$LAUNCH_PID_FILE"
    table "4242 $PY -X \"custom=C:/Cache Folder\\\\\" \"$(windows_path "$SPACED/fleet-state-scout")\""
    out=$(STUB_BIN="$SPACED:$STUB_BIN" PS_IMMORTAL=4242 FLEET_SCOUT_STOP_POLLS=2 launch)
    assert_absent "$out" "launched fleet-state-scout" "$case_name: none starts beside a survivor"
    out=$(STUB_BIN="$SPACED:$STUB_BIN" launch)
    assert_eq "$(grep '^killed ' "$PS_LOG")" "killed 4242" "$case_name: the old one is stopped"
    assert_contains "$out" "launched fleet-state-scout" "$case_name: and then one starts"
done

echo "T12: an unreadable process table is not an empty one"
printf '4242\n' > "$PID_FILE"
table "4242 $PY $OURS"
out=$(PS_BROKEN=1 reap msys)
assert_contains "$out" "cannot read the Windows process table" "T12 says so"
assert_contains "$out" "pid-file=4242" "T12 keeps the pid file"
assert_contains "$out" "reap-rc=1" "T12 reports the failed stop"
table "4242 $LAUNCH_ROW"
out=$(PS_BROKEN=1 launch)
assert_absent "$out" "launched fleet-state-scout" "T12 starts no scout beside an unseen one"
assert_contains "$out" "launch-step=done" "T12 the rest of fleet-up still runs"
out=$(launch)
assert_contains "$(cat "$PS_LOG")" "killed 4242" "T12 a readable table stops the old scout"
assert_contains "$out" "launched fleet-state-scout" "T12 and then starts the new one"

echo "T13: a scout started through a symlink is this checkout's"
mkdir -p "$TMPROOT/clone" "$TMPROOT/home-bin"
: > "$TMPROOT/clone/fleet-state-scout"
if MSYS=winsymlinks:nativestrict ln -s "$TMPROOT/clone/fleet-state-scout" \
    "$TMPROOT/home-bin/fleet-state-scout" 2>/dev/null; then
    rm -f "$PID_FILE"
    table "77 python3 $(windows_path "$TMPROOT/clone/fleet-state-scout")"
    out=$(OURS="$TMPROOT/home-bin/fleet-state-scout" reap msys)
    assert_contains "$(cat "$PS_LOG")" "killed 77" "T13 resolves the link"
    identity() { "$BASH" -c 'source "$1"; _fleet_path_identity "$2"' _ "$COMMON_SH" "$1"; }
    assert_eq "$(identity "$TMPROOT/home-bin/fleet-state-scout")" \
        "$(identity "$TMPROOT/clone/fleet-state-scout")" "T13 the link and its target are one script"
else
    echo "  SKIP: T13 needs symlink rights on this host"
fi

echo "T14: the bash predicate agrees with fleet-health's is_scout_daemon_argv"
ARGVS="$TMPROOT/argvs"
cat > "$ARGVS" <<'ARGV'
C:\msys64\mingw64\bin\python3.exe C:/x/scripts/fleet/fleet-state-scout
/usr/bin/python3 /x/scripts/fleet/fleet-state-scout
python3 fleet-state-scout
"C:\Program Files\Python\python.exe" "C:\x y\fleet-state-scout"
/x/Python.app/Contents/MacOS/Python /x/scripts/fleet/fleet-state-scout
/usr/bin/python3 /x/fleet-state-scout --interval 5
"C:\Program Files\Python\python.exe" "C:\x y\fleet-state-scout" --interval=5
/usr/bin/python3 -u -X utf8 /x/fleet-state-scout --interval 5
python.exe -uX utf8 C:/x/scripts/fleet/fleet-state-scout --interval 5
python.exe --option-of-a-later-python 5 C:/x/fleet-state-scout
python.exe -u "C:/x/fleet-state-scout
python.exe -X "a=C:/b c\\" "C:/x y/fleet-state-scout"
python.exe -X "a""b" C:/x/fleet-state-scout
python.exe C:/x/fleet-state-scout --interval "5
python.exe C:/x/fleet-state"-scout"
python.exe C:/x/Fleet-State-Scout
C:\msys64\usr\bin\env.exe python3 /c/x/scripts/fleet/fleet-state-scout
/usr/bin/python3 /x/fleet-state-scout --print-surface
/usr/bin/python3 /x/fleet-state-scout --once
/usr/bin/python3 /x/fleet-state-scout --interval 5 --once
/usr/bin/python3 /x/fleet-state-scout --interval 1 --exit-with-parent
/usr/bin/python3 /x/fleet-state-scout --help
/usr/bin/python3 /x/server.py /x/fleet-state-scout
python.exe - C:/x/scripts/fleet/fleet-state-scout
python.exe -uc "import x" C:/x/scripts/fleet/fleet-state-scout
python.exe -m runner C:/x/scripts/fleet/fleet-state-scout
python.exe -c "a""b" C:/x/scripts/fleet/fleet-state-scout
python.exe C:/x/fleet-state-scout --print-surface "a""b"
/usr/bin/python3 -u
bash /x/scripts/fleet/fleet-state-scout
/usr/bin/python3 /x/tests/test_fleet-state-scout_probe.py
python3
ARGV
# bash_verdicts <argv file> — per line, what fleet_scout_daemon_script prints,
# or `no` when it fails.
bash_verdicts() {
    "$BASH" -c '
        source "$1"
        while IFS= read -r line; do
            fleet_scout_daemon_script "$line" || printf no
            echo
        done < "$2"' _ "$COMMON_SH" "$1" 2>/dev/null
}
bash_says=$(bash_verdicts "$ARGVS" | sed -e '/^no$/!s/.*/1/' -e 's/^no$/0/' | tr -d '\n')
{
    echo "import re, sys"
    sed -n -e '/^_ARGV_[A-Z_]* = /p' -e '/^def [a-z_]*_argv(/,/^$/p' "$SCRIPT_DIR/fleet-health"
} > "$TMPROOT/health_argv.py"
{
    cat "$TMPROOT/health_argv.py"
    echo 'rows = open(sys.argv[1], encoding="utf-8").read().splitlines()'
    echo 'print("".join("1" if is_scout_daemon_argv(row) else "0" for row in rows))'
} > "$TMPROOT/health_predicate.py"
health_says=$(python3 "$TMPROOT/health_predicate.py" "$ARGVS" | tr -d '\r')
assert_eq "$health_says" "11111111111111110000000000000000" "T14 fleet-health's verdicts are the expected ones"
assert_eq "$bash_says" "$health_says" "T14 fleet-common.sh gives the same verdicts"
assert_eq "$(sed -n 's/^    parser\.add_argument("\(--[a-z-]*\)".*/\1/p' "$SCRIPT_DIR/fleet-state-scout" | tr -d '\r' | tr '\n' ' ')" \
    "--once --interval --print-surface --exit-with-parent " \
    "T14 every scout option has a row above; class a new one in both predicates"
mkdir -p "$TMPROOT/abbrev-home"
HOME="$TMPROOT/abbrev-home" python3 "$SCRIPT_DIR/fleet-state-scout" --print-surf >/dev/null 2>&1
assert_eq "$?" "2" "T14 the scout refuses an abbreviated option neither predicate would know"

unreadable='python.exe C:/x/fleet-state-scout --interval "5'
assert_eq "$(printf '%s\n' "$unreadable" > "$TMPROOT/unreadable"; bash_verdicts "$TMPROOT/unreadable")" "?" \
    "T14 a line that cannot be decoded to its end selects no process to stop"

echo "T22: both decoders undo the Windows quoting of every argument"
# Every string of up to five characters over the ones the rules treat apart,
# between two plain arguments, quoted as Windows quotes it.
cat > "$TMPROOT/quoting.py" <<'QUOTING_PY'
import itertools, subprocess, sys
sys.path.insert(0, sys.argv[1])
from health_argv import split_windows_argv

bad = []
with open(sys.argv[2], "w", encoding="utf-8", newline="\n") as lines, \
        open(sys.argv[3], "w", encoding="utf-8", newline="\n") as expected:
    for size in range(6):
        for text in map("".join, itertools.product('a \t\\"', repeat=size)):
            argv = ["C:\\Program Files\\python.exe", "-X", text, "end"]
            line = subprocess.list2cmdline(argv)
            lines.write(line + "\n")
            expected.write("".join(f"<{arg}>" for arg in argv) + "\n")
            if split_windows_argv(line) != (argv, True):
                bad.append(line)
print(bad[:5])
QUOTING_PY
assert_eq "$(python3 "$TMPROOT/quoting.py" "$TMPROOT" "$TMPROOT/quoted" "$TMPROOT/quoted-argv" | tr -d '\r')" "[]" \
    "T22 fleet-health decodes all of them"
"$BASH" -c '
    source "$1"
    while IFS= read -r line; do
        _fleet_split_windows_argv "$line" || printf "undecoded "
        printf "<%s>" "${tokens[@]}"
        echo
    done < "$2"' _ "$COMMON_SH" "$TMPROOT/quoted" > "$TMPROOT/quoted-bash" 2>&1
assert_eq "$(wc -l < "$TMPROOT/quoted" | tr -d ' ')" "3906" "T22 there are 3,906 of them"
assert_eq "$(diff "$TMPROOT/quoted-argv" "$TMPROOT/quoted-bash" | head -5)" "" "T22 fleet-common.sh decodes all of them"

echo "T21: both predicates agree with a real interpreter on what it runs"
# Every option form below, alone and in pairs, is run for real with a stand-in
# scout that says when it is the script. The line each predicate reads is quoted
# as Windows quotes it.
ORACLE="$TMPROOT/an oracle"
mkdir -p "$ORACLE"
printf '# first line, which -x skips\nprint("SCOUT RAN")\n' > "$ORACLE/fleet-state-scout"
: > "$ORACLE/other.py"
cat > "$TMPROOT/oracle.py" <<'ORACLE_PY'
import itertools, pathlib, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

root = pathlib.Path(sys.argv[1])
script = (root / "fleet-state-scout").as_posix()
forms = [[f"-{c}"] for c in "bBdEiIOqRsSuvxVh?"] + [
    ["-OO"], ["-uB"], ["-X", "utf8"], ["-Xutf8"], ["-uX", "utf8"], ["-uXutf8"],
    ["-W", "ignore"], ["-Wignore"], ["-BW", 'ignore:a "b" c'], ["-W", "ignore:a b"],
    ["-X", "a=C:/b c\\"], ["-X", "a=b\\"], ["-X", 'a=b c\\"'], ["-X", ""], ["-WC:/b c\\"],
    ["--check-hash-based-pycs", "never"], ["-"], ["--"], ["-c", "pass"], ["-cpass"],
    ["-uc", "pass"], ["-m", "platform"], ["-mplatform"], ["-Bm", "platform"],
    ["--version"], ["--help"], ["other.py"]]
cases = [[]] + forms + [a + b for a, b in itertools.product(forms, repeat=2)]


def ran(options):
    run = subprocess.run([sys.executable, *options, script], cwd=root, timeout=60,
                         stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL)
    return b"SCOUT RAN" in run.stdout


with ThreadPoolExecutor(8) as pool:
    truths = list(pool.map(ran, cases))
with open(sys.argv[2], "w", encoding="utf-8", newline="\n") as lines, \
        open(sys.argv[3], "w", encoding="utf-8", newline="\n") as verdicts:
    for options, truth in zip(cases, truths):
        lines.write(subprocess.list2cmdline(["python.exe", *options, script]) + "\n")
        verdicts.write((script if truth else "no") + "\n")
ORACLE_PY
python3 "$TMPROOT/oracle.py" "$ORACLE" "$TMPROOT/oracle-argvs" "$TMPROOT/oracle-says"
daemons=$(grep -vc '^no$' "$TMPROOT/oracle-says")
others=$(grep -c '^no$' "$TMPROOT/oracle-says")
(( daemons > 300 && others > 300 )) && ok "T21 the interpreter ran the script in $daemons forms and not in $others" \
    || bad "T21 the interpreter ran the script in $daemons forms and not in $others"
bash_verdicts "$TMPROOT/oracle-argvs" > "$TMPROOT/oracle-bash"
# oracle_misses <verdicts> <truth> — the lines the two files disagree on.
oracle_misses() { paste "$1" "$2" "$TMPROOT/oracle-argvs" | awk -F '\t' '$1 != $2' | head -5; }
assert_eq "$(oracle_misses "$TMPROOT/oracle-bash" "$TMPROOT/oracle-says")" "" \
    "T21 fleet-common.sh prints the script's path exactly when it runs"
python3 "$TMPROOT/health_predicate.py" "$TMPROOT/oracle-argvs" | tr -d '\r\n' | fold -w 1 > "$TMPROOT/oracle-health"
sed -e '/^no$/!s/.*/1/' -e 's/^no$/0/' "$TMPROOT/oracle-says" > "$TMPROOT/oracle-bits"
assert_eq "$(oracle_misses "$TMPROOT/oracle-health" "$TMPROOT/oracle-bits")" "" \
    "T21 fleet-health counts exactly those"

echo "T15: a pid recycled between the look and the stop is not killed"
rm -f "$PID_FILE"
table "4242 $PY $OURS"
out=$(PS_RECYCLE="4242 $PY C:/tools/server.py" reap msys)
assert_contains "$out" "stopping fleet-state-scout (windows pid 4242)" "T15 chose the scout"
assert_eq "$(stops)" "0" "T15 spares the process that took its pid"
assert_eq "$(cat "$PS_TABLE")" "4242 $PY C:/tools/server.py" "T15 the replacement is still running"
assert_contains "$out" "reap-rc=0" "T15 no scout is left"

echo "T16: checkouts whose paths differ only in spacing are told apart"
ONE_SPACE='C:/Fleet Clone/scripts/fleet/fleet-state-scout'
TWO_SPACES='C:/Fleet  Clone/scripts/fleet/fleet-state-scout'
for ours in "$ONE_SPACE" "$TWO_SPACES"; do
    rm -f "$PID_FILE"
    table "11 $PY \"$ONE_SPACE\"" "22 $PY \"$TWO_SPACES\""
    out=$(OURS="$ours" reap msys)
    own=11
    [[ "$ours" == "$ONE_SPACE" ]] || own=22
    assert_eq "$(grep '^killed ' "$PS_LOG")" "killed $own" "T16 stops only the scout of '$ours'"
    assert_contains "$out" "reap-rc=0" "T16 leaves none of '$ours'"
done

echo "T17: a scout started by a relative path is spared, and holds up the launch"
printf '9\n' > "$LAUNCH_PID_FILE"
table "11 $PY scripts/fleet/fleet-state-scout" "22 $LAUNCH_ROW"
mkdir -p "$TMPROOT/checkout-a/scripts/fleet"
ln -s "$STUB_BIN/fleet-state-scout" "$TMPROOT/checkout-a/scripts/fleet/fleet-state-scout" 2>/dev/null \
    || cp "$STUB_BIN/fleet-state-scout" "$TMPROOT/checkout-a/scripts/fleet/fleet-state-scout"
out=$(cd "$TMPROOT/checkout-a" && launch)
assert_eq "$(grep '^killed ' "$PS_LOG")" "killed 22" "T17 stops only the scout whose path is absolute"
assert_absent "$out" "launched fleet-state-scout" "T17 starts no scout beside one it cannot place"
assert_contains "$out" "does not show its checkout (windows pid 11)" "T17 says which one"
assert_eq "$(cat "$LAUNCH_PID_FILE")" "11" "T17 the file names the scout left running"
printf '33\n' > "$LAUNCH_PID_FILE"
table "11 $PY fleet-state-scout" "33 $PY C:/other/scripts/fleet/fleet-state-scout"
out=$(launch)
assert_eq "$(stops)" "0" "T17 a bare script name is a relative path too"
assert_eq "$(cat "$LAUNCH_PID_FILE")" "33" "T17 a file naming another live scout is kept"
table "33 $PY C:/other/scripts/fleet/fleet-state-scout"
out=$(launch)
assert_contains "$out" "launched fleet-state-scout" "T17 launches once it is gone"

printf '11\n' > "$LAUNCH_PID_FILE"
table "11 $PY --option-of-a-later-python 5 $LAUNCH_SCRIPT"
out=$(launch)
assert_eq "$(stops)" "0" "T17 a command line that cannot be read with certainty is not stopped"
assert_absent "$out" "launched fleet-state-scout" "T17 and holds up the launch"
assert_eq "$(cat "$LAUNCH_PID_FILE")" "11" "T17 and keeps its pid file"

BACKSLASHED=${STUB_BIN//\//\\}
for spelling in "\\c$BACKSLASHED\\fleet-state-scout" "$BACKSLASHED\\fleet-state-scout" \
                "/c$STUB_BIN/fleet-state-scout" "\\\\?\\C:$BACKSLASHED\\fleet-state-scout"; do
    printf '11\n' > "$LAUNCH_PID_FILE"
    table "11 $PY $spelling"
    out=$(launch)
    shown=${spelling//"$BACKSLASHED"/...}
    shown=${shown//"$STUB_BIN"/...}
    assert_eq "$(stops)" "0" "T17 a script on an unknown drive is not stopped: $shown"
    assert_absent "$out" "launched fleet-state-scout" "T17 and holds up the launch: $shown"
    assert_contains "$out" "does not show its checkout (windows pid 11)" "T17 and is named: $shown"
    assert_eq "$(cat "$LAUNCH_PID_FILE")" "11" "T17 and keeps its pid file: $shown"
done
table "11 $PY \\\\server\\share\\scripts\\fleet\\fleet-state-scout"
out=$(launch)
assert_eq "$(stops)" "0" "T17 a scout on a network share is another checkout's"
assert_contains "$out" "launched fleet-state-scout" "T17 and does not hold up the launch"

echo "T18: a pid file is dropped only while it records the pid that was checked"
drop() {
    PATH="$STUB_BIN:$PATH" FLEET_SCOUT_REAP_OSTYPE=msys "$BASH" -c 'source "$1"; _fleet_drop_pid_file "$2" "$3"; echo "rc=$?"' _ \
        "$COMMON_SH" "$PID_FILE" "$1"
}
printf '22\n' > "$PID_FILE"
assert_eq "$(drop 11)" "rc=1" "T18 refuses a file that records another pid"
assert_eq "$(cat "$PID_FILE")" "22" "T18 leaves that file as it was"
assert_eq "$(drop 22)" "rc=0" "T18 drops the file that records the pid"
assert_eq "$(ls "$TMPROOT" | grep -c '^scout\.pid')" "0" "T18 leaves nothing behind"
printf '11\n' > "$PID_FILE"
table "22 $PY $OURS"
out=$(PS_PUBLISH="22 $PID_FILE" PS_IMMORTAL=22 FLEET_SCOUT_STOP_POLLS=0 reap msys)
assert_contains "$out" "pid-file=22" "T18 a survivor that publishes its own pid keeps its file"

printf '11\n' > "$PID_FILE"
: > "$PS_TABLE"
mkdir -p "$TMPROOT/held-bin"
printf '#!/bin/sh\nexit 1\n' > "$TMPROOT/held-bin/mv"
chmod +x "$TMPROOT/held-bin/mv"
out=$(STUB_BIN="$TMPROOT/held-bin:$STUB_BIN" FLEET_SCOUT_STOP_POLLS=2 reap msys)
assert_contains "$out" "is still being written" "T18 a file a writer holds open is not taken"
assert_contains "$out" "reap-rc=1" "T18 and that holds up the launch"
assert_contains "$out" "pid-file=11" "T18 and the file stays"

# A scout publishes MV_PUBLISH just before a taken file is moved back by `mv`.
RACE_BIN="$TMPROOT/race-bin"
mkdir -p "$RACE_BIN"
cat > "$RACE_BIN/mv" <<STUB
#!/usr/bin/env bash
[[ -z "\${MV_PUBLISH:-}" || "\$*" != *".drop."*" $PID_FILE" ]] || printf '%s\n' "\$MV_PUBLISH" > "$PID_FILE"
exec "$(command -v mv)" "\$@"
STUB
chmod +x "$RACE_BIN/mv"
# race <function> <arg...> — that function behind the race stub, from a clean
# slate of taken files.
race() {
    rm -f "$PID_FILE".drop.*
    STUB_BIN="$RACE_BIN:$STUB_BIN" "$@"
}
held() { cat "$PID_FILE".drop.* 2>/dev/null; }

printf '22\n' > "$PID_FILE"
out=$(PS_MOVE_BROKEN=1 MV_PUBLISH=33 race drop 11)
assert_eq "$out" "rc=1" "T18 a restore that cannot move fails"
assert_eq "$(cat "$PID_FILE" 2>/dev/null)" "" "T18 and moves nothing over a newer pid"
assert_eq "$(held)" "22" "T18 and keeps the file it took"
printf '22\n' > "$PID_FILE"
out=$(PS_MOVE_BROKEN=1 PS_MOVE_PUBLISH=33 race drop 11)
assert_eq "$out/$(cat "$PID_FILE")/$(held)" "rc=1/33/" "T18 a pid published before the failed move stays"

FOREIGN="22 $PY C:/other/scripts/fleet/fleet-state-scout"
printf '11\n' > "$PID_FILE"
table "$FOREIGN"
out=$(PS_PUBLISH="22 $PID_FILE" PS_MOVE_BROKEN=1 FLEET_SCOUT_STOP_POLLS=0 race reap msys)
assert_contains "$out" "reap-rc=1" "T18 a file that cannot be put back holds up the launch"
assert_contains "$out" "names windows pid 22" "T18 and the message says where its pid is"
assert_absent "$out" "is still being written" "T18 and gives no other reason"

rm -f "$PID_FILE"
table "22 $PY $OURS"
out=$(PS_IMMORTAL=22 FLEET_SCOUT_STOP_POLLS=0 PS_MOVE_PUBLISH=33 race reap msys)
assert_contains "$out" "pid-file=33" "T18 naming a survivor does not replace a newer pid"

echo "T19: a real decoy daemon on native Windows"
case "$OSTYPE" in
    msys*|cygwin*)
        MINE='a  clone' THEIRS='a clone'
        mkdir -p "$TMPROOT/$MINE" "$TMPROOT/$THEIRS"
        for who in "$MINE" "$THEIRS"; do
            cat > "$TMPROOT/$who/fleet-state-scout" <<'DECOY'
#!/usr/bin/env python3
import os, pathlib, time
here = pathlib.Path(__file__).parent
(here / "pid").write_text(str(os.getpid()))
for n in range(600):
    (here / "beat").write_text(str(n))
    time.sleep(0.1)
DECOY
            chmod +x "$TMPROOT/$who/fleet-state-scout"
            "$TMPROOT/$who/fleet-state-scout" >/dev/null 2>&1 &
        done
        for _ in $(seq 1 100); do
            [[ -s "$TMPROOT/$MINE/beat" && -s "$TMPROOT/$THEIRS/beat" ]] && break
            sleep 0.1
        done
        beating() {
            local before
            before=$(cat "$TMPROOT/$1/beat")
            sleep 1
            [[ "$(cat "$TMPROOT/$1/beat")" != "$before" ]]
        }
        real_stop() {
            "$BASH" -c 'source "$1"; fleet_stop_windows_scouts suite "$2" "$3"' _ \
                "$COMMON_SH" "$PID_FILE" "$TMPROOT/$1/fleet-state-scout" 2>&1
        }
        "$BASH" -c 'source "$1"; _fleet_stop_windows_process "$2" 1' _ \
            "$COMMON_SH" "$(cat "$TMPROOT/$MINE/pid")"
        beating "$MINE" && ok "T19 a pid with another creation time is not killed" \
            || bad "T19 a pid with another creation time is not killed"
        publish() {
            "$BASH" -c 'source "$1"; _fleet_publish_pid_file "$2" "$3"' _ \
                "$COMMON_SH" "$TMPROOT/it's new" "$PID_FILE"
        }
        rm -f "$PID_FILE"
        printf '22\n' > "$TMPROOT/it's new"
        publish
        assert_eq "$(cat "$PID_FILE")" "22" "T19 a pid file is published where there is none"
        printf '33\n' > "$TMPROOT/it's new"
        publish
        assert_eq "$(cat "$PID_FILE")" "22" "T19 and never over one that is there"
        cp "$TMPROOT/$THEIRS/pid" "$PID_FILE"
        beating "$MINE" && ok "T19 the decoy runs" || bad "T19 the decoy runs"
        out=$(real_stop "$MINE")
        assert_contains "$out" "(windows pid $(cat "$TMPROOT/$MINE/pid"))" "T19 names the decoy's own pid"
        beating "$MINE" && bad "T19 the decoy is gone" || ok "T19 the decoy is gone"
        beating "$THEIRS" && ok "T19 another checkout's decoy still runs" \
            || bad "T19 another checkout's decoy still runs"
        [[ -f "$PID_FILE" ]] && ok "T19 the file naming that live decoy is kept" \
            || bad "T19 the file naming that live decoy is kept"
        real_stop "$THEIRS" >/dev/null
        [[ -f "$PID_FILE" ]] && bad "T19 the file goes once that decoy is gone" \
            || ok "T19 the file goes once that decoy is gone"
        wait
        ;;
    *) echo "  SKIP: T19 needs native Windows" ;;
esac

summarize "fleet-up scout reap"
