#!/usr/bin/env bash
# Tests how fleet-down stops the scout, by running the whole script against a
# stubbed tmux, fleet-claim and home. A scout inside a tick acts on neither
# the shutdown sentinel nor a signal until the tick ends, so what matters is
# the pair fleet-down leaves behind: no scout, or a scout.pid that names it.
#
# Hermetic: `tmux`, `fleet-claim`, `fleet-state-scout`, `powershell` and, for
# the Windows arm, `sleep` are PATH stubs; HOME is a temp dir.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
FLEET_DOWN="$SCRIPT_DIR/fleet-down"
[[ -f "$FLEET_DOWN" ]] || { echo "SKIP: fleet-down not found at $FLEET_DOWN" >&2; exit 3; }

# shellcheck source=/dev/null
source "$SCRIPT_DIR/tests/lib_assert.sh"
# shellcheck source=/dev/null
source "$SCRIPT_DIR/tests/lib_windows_scout_stub.sh"

SCOUT_PID=""
TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/scout-down.XXXXXX")
TMPROOT=$(cd "$TMPROOT" && pwd -P)
cleanup() {
    [[ -n "$SCOUT_PID" ]] && kill -KILL "$SCOUT_PID" 2>/dev/null
    rm -rf "$TMPROOT"
}
trap cleanup EXIT

BIN="$TMPROOT/bin"
WIN_BIN="$TMPROOT/win-bin"
mkdir -p "$BIN" "$TMPROOT/home/.fleet/state"
install_windows_scout_stub "$WIN_BIN"
printf '#!/bin/sh\nexit 0\n' > "$BIN/tmux"
printf '#!/bin/sh\nexit 0\n' > "$BIN/fleet-claim"
printf '#!/bin/sh\nexit 0\n' > "$BIN/fleet-state-scout"
chmod +x "$BIN"/*

export PS_LOG="$TMPROOT/powershell.log" PS_TABLE="$TMPROOT/table"
PID_FILE="$TMPROOT/home/.fleet/state/scout.pid"
FLAG="$TMPROOT/home/.fleet/shutdown-in-progress"
ROW="python3 $(windows_path "$BIN/fleet-state-scout")"

# down <ostype> [fleet-down args] — prints fleet-down's output, its exit code
# and what became of scout.pid.
down() {
    local ostype="$1" path="$BIN:$PATH"
    shift
    [[ "$ostype" != msys ]] || path="$WIN_BIN:$path"
    : > "$PS_LOG"
    PATH="$path" HOME="$TMPROOT/home" FLEET_SHUTDOWN_FLAG="$FLAG" \
        FLEET_SCOUT_REAP_OSTYPE="$ostype" "$BASH" "$FLEET_DOWN" "$@" 2>&1
    echo "rc=$?"
    if [[ -f "$PID_FILE" ]]; then echo "pid-file=$(cat "$PID_FILE")"; else echo "pid-file=removed"; fi
}
stops() { grep -c "^killed " "$PS_LOG"; }

echo "W1: a scout inside a tick is stopped natively"
printf '54792\n' > "$PID_FILE"
printf '54792 %s\n' "$ROW" > "$PS_TABLE"
out=$(down msys)
assert_contains "$(cat "$PS_LOG")" "killed 54792" "W1 stops it through PowerShell"
assert_eq "$(cat "$PS_TABLE")" "" "W1 leaves no scout"
assert_contains "$out" "pid-file=removed" "W1 drops the pid file"
assert_contains "$out" "rc=0" "W1 fleet-down completes"

echo "W2: a scout that reads the sentinel in time is not force-stopped"
printf '54792\n' > "$PID_FILE"
printf '54792 %s\n' "$ROW" > "$PS_TABLE"
out=$(PS_EXITS="54792 3" down msys)
assert_contains "$(cat "$PS_LOG")" "Get-CimInstance" "W2 watched the process table"
assert_eq "$(stops)" "0" "W2 leaves the exit to the scout"
assert_contains "$out" "pid-file=removed" "W2 drops the pid file"

echo "W3: a scout that cannot be stopped keeps its pid file"
printf '54792\n' > "$PID_FILE"
printf '54792 %s\n' "$ROW" > "$PS_TABLE"
out=$(PS_IMMORTAL=54792 FLEET_SCOUT_STOP_POLLS=2 down msys)
assert_contains "$out" "still running (windows pid 54792)" "W3 says so"
assert_contains "$out" "pid-file=54792" "W3 keeps the file"
assert_contains "$out" "rc=0" "W3 the rest of the shutdown still runs"

echo "W4: a scout the pid file does not name is stopped"
printf '1\n' > "$PID_FILE"
printf '54792 %s\n' "$ROW" > "$PS_TABLE"
out=$(down msys)
assert_eq "$(cat "$PS_TABLE")" "" "W4 leaves no scout"
assert_contains "$out" "pid-file=removed" "W4 drops the stale file"

echo "W5: --force stops the scout without the grace"
printf '54792\n' > "$PID_FILE"
printf '54792 %s\n' "$ROW" > "$PS_TABLE"
out=$(down msys --force)
assert_eq "$(sed -n 3p "$PS_LOG")" "killed 54792" "W5 stops it on the first look"
assert_contains "$out" "pid-file=removed" "W5 drops the pid file"

echo "W6: a pid file naming a live process that is no scout of ours is kept"
for row in "python3 C:/other/fleet-state-scout" "$ROW --print-surface" "python3 /tools/server.py"; do
    printf '54792\n' > "$PID_FILE"
    printf '54792 %s\n' "$row" > "$PS_TABLE"
    out=$(down msys)
    assert_eq "$(stops)" "0" "W6 leaves '${row##*/}' running"
    assert_contains "$out" "pid-file=54792" "W6 keeps the file for '${row##*/}'"
    assert_contains "$out" "windows pid 54792 is alive" "W6 says why for '${row##*/}'"
done

printf '11\n' > "$PID_FILE"
printf '22 python3 C:/other/fleet-state-scout\n' > "$PS_TABLE"
out=$(PS_PUBLISH="22 $PID_FILE" down msys)
assert_eq "$(stops)" "0" "W6 leaves a scout that starts during the look running"
assert_contains "$out" "pid-file=22" "W6 keeps the file that scout writes during the look"

printf '547\n92\n' > "$PID_FILE"
printf '54792 python3 /tools/server.py\n' > "$PS_TABLE"
out=$(down msys)
assert_contains "$out" "pid-file=removed" "W6 does not join two lines into a live pid"
printf '547\00092\n' > "$PID_FILE"
out=$(down msys)
assert_contains "$out" "pid-file=removed" "W6 does not join digits across a NUL into a live pid"

echo "W7: the pid file stays when the process table cannot be read"
printf '54792\n' > "$PID_FILE"
printf '54792 %s\n' "$ROW" > "$PS_TABLE"
out=$(PS_BROKEN=1 down msys)
assert_contains "$out" "cannot read the Windows process table" "W7 says so"
assert_contains "$out" "pid-file=54792" "W7 keeps the file"
assert_contains "$out" "rc=0" "W7 the rest of the shutdown still runs"

echo "W8: a pid recycled between the look and the stop is not killed"
printf '54792\n' > "$PID_FILE"
printf '54792 %s\n' "$ROW" > "$PS_TABLE"
out=$(PS_RECYCLE="54792 python3 /tools/server.py" down msys --force)
assert_contains "$out" "stopping fleet-state-scout (windows pid 54792)" "W8 chose the scout"
assert_eq "$(stops)" "0" "W8 spares the process that took its pid"
assert_contains "$out" "pid-file=54792" "W8 keeps the file while that process is alive"

echo "W9: a scout started by a relative path is watched, not stopped"
printf '1\n' > "$PID_FILE"
printf '54792 python3 scripts/fleet/fleet-state-scout\n' > "$PS_TABLE"
out=$(down msys)
assert_eq "$(stops)" "0" "W9 leaves it running"
assert_contains "$out" "does not show its checkout (windows pid 54792)" "W9 says so"
assert_contains "$out" "pid-file=54792" "W9 the file names it"
assert_contains "$out" "rc=0" "W9 the rest of the shutdown still runs"
printf '54792\n' > "$PID_FILE"
out=$(PS_EXITS="54792 3" down msys)
assert_absent "$out" "does not show its checkout" "W9 waits for it to read the sentinel"
assert_contains "$out" "pid-file=removed" "W9 drops the file once it has exited"

echo "W10: a survivor no pid file names is recorded where hard links cannot be made"
rm -f "$PID_FILE"
printf '54792 %s\n' "$ROW" > "$PS_TABLE"
printf '#!/bin/sh\nexit 1\n' > "$WIN_BIN/ln"
chmod +x "$WIN_BIN/ln"
out=$(PS_IMMORTAL=54792 FLEET_SCOUT_STOP_POLLS=2 down msys --force)
rm -f "$WIN_BIN/ln"
assert_contains "$out" "pid-file=54792" "W10 the file names it"
assert_absent "$out" "cannot write" "W10 and is the only record"
assert_eq "$(find "$TMPROOT/home/.fleet/state" -name 'scout.pid.*')" "" "W10 no taken file is left"
assert_contains "$out" "rc=0" "W10 the rest of the shutdown still runs"

echo "W11: a scout whose command line Windows stops giving is still stopped"
for as in null empty bare; do
    for named in 54792 ""; do
        case_name="W11 command line $as, pid file '${named:-none}'"
        rm -f "$PID_FILE"
        [[ -z "$named" ]] || printf '%s\n' "$named" > "$PID_FILE"
        printf '54792 %s\n' "$ROW" > "$PS_TABLE"
        out=$(PS_UNREADABLE="54792 2 $as" down msys)
        assert_eq "$(grep '^killed ' "$PS_LOG")" "killed 54792" "$case_name: the grace ends with a stop"
        assert_contains "$out" "pid-file=removed" "$case_name: and no pid file"
    done
done

# start_scout <shell body> — a process outside this shell's job table, so a
# dead one is reaped at once and never reads as alive. Sets SCOUT_PID once the
# body is running.
start_scout() {
    rm -f "$TMPROOT/ready"
    ( "$BASH" -c "$1; : > '$TMPROOT/ready'; for _ in {1..600}; do sleep 0.1; done" \
        >/dev/null 2>&1 & echo $! > "$PID_FILE" )
    SCOUT_PID=$(cat "$PID_FILE")
    for _ in {1..100}; do [[ -f "$TMPROOT/ready" ]] && break; sleep 0.1; done
}

echo "P1: the posix arm terminates the scout and drops the pid file"
start_scout ":"
out=$(down linux-gnu)
assert_contains "$out" "stopping fleet-state-scout (pid $SCOUT_PID)" "P1 announces the stop"
if kill -0 "$SCOUT_PID" 2>/dev/null; then bad "P1 the scout is gone"; else ok "P1 the scout is gone"; fi
assert_contains "$out" "pid-file=removed" "P1 drops the pid file"
assert_eq "$(cat "$PS_LOG")" "" "P1 never consults PowerShell"

echo "P2: a posix scout still inside its tick keeps its pid file"
start_scout "trap '' TERM"
out=$(down linux-gnu --force)
assert_contains "$out" "exits when its tick ends" "P2 says so"
assert_contains "$out" "pid-file=$SCOUT_PID" "P2 keeps the file"
kill -KILL "$SCOUT_PID" 2>/dev/null
SCOUT_PID=""

# down_racing [fleet-down args] — the posix arm with $RACE ahead on PATH, over a
# clean slate of taken files.
RACE="$TMPROOT/race-bin"
REPLACEMENT=$$
down_racing() {
    rm -f "$PID_FILE".drop.*
    chmod +x "$RACE"/*
    PATH="$RACE:$PATH" down linux-gnu "$@"
}
taken() { find "$TMPROOT/home/.fleet/state" -name 'scout.pid.drop.*'; }

echo "P3: a pid another scout publishes during the wait keeps its file"
# The first poll's sleep: the replacement publishes, then the old scout exits.
# The script's later sleeps do nothing.
mkdir -p "$RACE"
cat > "$RACE/sleep" <<STUB
#!/usr/bin/env bash
old=\$(cat "$TMPROOT/old-pid" 2>/dev/null) || exit 0
rm "$TMPROOT/old-pid"
echo $REPLACEMENT > "$PID_FILE"
kill -KILL "\$old" 2>/dev/null
while kill -0 "\$old" 2>/dev/null; do "$(command -v sleep)" 0.05; done
STUB
printf '#!/bin/sh\nexit 1\n' > "$RACE/ln"
start_scout "trap '' TERM"
echo "$SCOUT_PID" > "$TMPROOT/old-pid"
out=$(down_racing)
SCOUT_PID=""
assert_contains "$out" "pid-file=$REPLACEMENT" "P3 keeps the replacement's file, hard links or not"
assert_contains "$out" "now names pid $REPLACEMENT" "P3 says so"
assert_contains "$out" "rc=0" "P3 the rest of the shutdown still runs"
assert_eq "$(taken)" "" "P3 takes nothing"

echo "P4: a pid published just before the file is taken is put back"
rm -f "$RACE"/*
cat > "$RACE/mv" <<STUB
#!/usr/bin/env bash
[[ "\$*" != *".drop."* ]] || echo $REPLACEMENT > "$PID_FILE"
exec "$(command -v mv)" "\$@"
STUB
echo garbage > "$PID_FILE"
out=$(down_racing)
assert_contains "$out" "pid-file=$REPLACEMENT" "P4 the replacement's file is back"
assert_eq "$(taken)" "" "P4 no taken file is left"
cat > "$RACE/ln" <<STUB
#!/usr/bin/env bash
echo 33 > "$PID_FILE"
exec "$(command -v ln)" "\$@"
STUB
echo garbage > "$PID_FILE"
out=$(down_racing)
assert_contains "$out" "pid-file=33" "P4 and never over a newer one"
assert_eq "$(taken)" "" "P4 no taken file is left then either"
printf '#!/bin/sh\nexit 1\n' > "$RACE/ln"
echo garbage > "$PID_FILE"
out=$(down_racing)
assert_contains "$out" "names pid $REPLACEMENT" "P4 a file that cannot be put back is named"
assert_eq "$(cat "$(taken)")" "$REPLACEMENT" "P4 and kept"
rm -f "$PID_FILE".drop.*

echo "P5: a pid file whose process is gone is dropped"
echo garbage > "$PID_FILE"
out=$(down linux-gnu)
assert_contains "$out" "pid-file=removed" "P5 drops it"

# down_logged <record> <kill status> — the posix arm over a pid file holding
# <record>, with every signal logged to $KILL_LOG instead of sent.
KILL_LOG="$TMPROOT/kill.log"
down_logged() {
    printf 'kill() { echo "$*" >> "%s"; return %s; }\n' "$KILL_LOG" "$2" > "$TMPROOT/kill-env"
    : > "$KILL_LOG"
    printf -- "$1" > "$PID_FILE"
    BASH_ENV="$TMPROOT/kill-env" down_racing --force --keep-claims
}

echo "P5: only a single positive pid is signalled"
rm -f "$RACE"/*
printf '#!/bin/sh\nexit 0\n' > "$RACE/sleep"
for record in '46\n495\n' '46 495\n' '46\000495\n' '46495\000' '0\n' '-1\n'; do
    out=$(down_logged "$record" 0)
    assert_eq "$(cat "$KILL_LOG")" "" "P5 '$record' signals nothing"
    assert_contains "$out" "pid-file=removed" "P5 '$record' is dropped"
done
out=$(down_logged ' \t46495 \r\n' 0)
assert_contains "$(cat "$KILL_LOG")" "-TERM 46495" "P5 whitespace around a pid is allowed"
for record in '46\n495\n' '46\000495\n'; do
    cat > "$RACE/mv" <<STUB
#!/usr/bin/env bash
[[ "\$*" != *".drop."* ]] || printf '$record' > "$PID_FILE"
exec "$(command -v mv)" "\$@"
STUB
    out=$(down_logged '46495\n' 1)
    if printf "$record" | cmp -s - "$PID_FILE"; then
        ok "P5 '$record', with the same digits as the pid, is put back"
    else
        bad "P5 '$record', with the same digits as the pid, is put back"
    fi
    assert_eq "$(taken)" "" "P5 '$record' leaves no taken file"
done
rm -f "$RACE"/*

echo "P6: a pid file a scout has opened and not yet written is kept"
rm -f "$PID_FILE"
exec 7> "$PID_FILE"
out=$(down linux-gnu --force --keep-claims)
echo "$REPLACEMENT" >&7
exec 7>&-
assert_contains "$out" "a fleet-state-scout may be starting" "P6 says why"
assert_contains "$out" "rc=0" "P6 the rest of the shutdown still runs"
assert_eq "$(cat "$PID_FILE" 2>/dev/null)" "$REPLACEMENT" "P6 the finished write is readable at the pid file"
assert_eq "$(taken)" "" "P6 takes nothing"
rm -f "$PID_FILE"

echo "S1: the shutdown sentinel is gone once fleet-down returns"
[[ -e "$FLAG" ]] && bad "S1 no sentinel is left behind" || ok "S1 no sentinel is left behind"

summarize "fleet-down scout stop"
