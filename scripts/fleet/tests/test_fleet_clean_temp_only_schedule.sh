#!/usr/bin/env bash
# The dispatcher's schedule for fleet-clean --temp-only, and the temp dir it is
# bound to.
set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
CLEAN="$SCRIPT_DIR/fleet-clean"
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"
HELPER="$SCRIPT_DIR/fleet_dispatch_scratch.py"
for subject in "$CLEAN" "$DISPATCHER"; do
    [[ -f "$subject" ]] || { echo "SKIP: $subject absent" >&2; exit 3; }
done
source "$(dirname "$0")/lib_temp_only.sh"
source "$(dirname "$0")/lib_temp_only_sessions.sh"

echo "T7: the dispatcher's schedule"
passes() { grep -c 'auto clean: reclaimed' <<<"$log"; }
assert_contains "$("$DISPATCHER" --gate-status disk 2>/dev/null)" "closed:" "T7 the disk gate is closed throughout"
stale() { rm -rf "$TS/due"; mkdir "$TS/due"; }
stale
echo "$LATER" > "$root/now"
tick
exists "$TS/due" "T7 off by default: nothing is removed"
assert_eq "$log" "" "T7 off by default: nothing is logged"
echo FLEET_AUTO_CLEAN=1 > "$FLEET_CONF"
echo "$((NOW + 3600))" > "$root/now"
tick
exists "$TS/due" "T7 an entry younger than the default day stays"
assert_eq "$(passes)" 1 "T7 the first tick of a process runs a pass"
echo "$LATER" > "$root/now"
cat > "$root/tick-hook" <<HOOK
#!/usr/bin/env bash
case "\$1" in
    3) echo "$((LATER + 3599))" > "$root/now" ;;
    4) echo "$((LATER + 3600))" > "$root/now" ;;
esac
HOOK
chmod +x "$root/tick-hook"
FLEET_DISPATCHER_TEST_TICK_HOOK="$root/tick-hook" tick 3
gone "$TS/due" "T7 a due pass removes the stale entry under a closed disk gate"
assert_eq "$(passes)" 1 "T7 no second pass within the hour"
echo "$LATER" > "$root/now"
FLEET_DISPATCHER_TEST_TICK_HOOK="$root/tick-hook" tick 4
assert_eq "$(passes)" 2 "T7 the next pass is due at the hour"
stale
echo "$LATER" > "$root/now"
printf 'FLEET_AUTO_CLEAN=1\nFLEET_AUTO_CLEAN_DAYS=3\n' > "$FLEET_CONF"
tick
exists "$TS/due" "T7 the configured age moves the boundary"
echo FLEET_AUTO_CLEAN=1 > "$FLEET_CONF"
echo dry-run > "$FLEET_STATE_DIR/dispatch-mode"
tick
exists "$TS/due" "T7 a dry-run fleet never cleans"
rm -f "$FLEET_STATE_DIR/dispatch-mode"
sleep 300 &
holder=$!
(source "$SCRIPT_DIR/fleet-common.sh"; fleet_pid_lock_acquire "$FLEET_STATE_DIR/auto-clean/lock.d" "$holder")
tick
exists "$TS/due" "T7 a pass does not overlap a running one"
assert_contains "$log" "previous pass is still running" "T7 and says so"
kill "$holder" 2>/dev/null; wait "$holder" 2>/dev/null; holder=""
echo '{"role":"worker","pane":"%1","agent":"pool-5"}' > "$RECORDS/pool-5.json"
tick
exists "$TS/due" "T7 a dispatch with no inventory holds the pass"
assert_contains "$log" "auto clean: held; " "T7 and the log says so"
tick
gone "$FLEET_ALERTS_DIR/dispatcher-auto-clean" "T7 two held passes raise no alert"
tick
assert_contains "$(cat "$FLEET_ALERTS_DIR/dispatcher-auto-clean" 2>/dev/null)" "was held in 3 passes" "T7 the third one does"
assert_contains "$log" "WARNING: auto clean was held in 3 passes" "T7 and warns"
tick
assert_absent "$log" "WARNING" "T7 the fourth warns no more"
ended pool-5
printf 'FLEET_AUTO_CLEAN=1\nFLEET_AUTO_CLEAN_DAYS=soon\n' > "$FLEET_CONF"
tick
assert_contains "$log" "WARNING: auto clean failed (exit 2)" "T7 a refused age is a reported failure"
exists "$FLEET_ALERTS_DIR/dispatcher-auto-clean" "T7 with an alert"
echo FLEET_AUTO_CLEAN=1 > "$FLEET_CONF"
tick
gone "$TS/due" "T7 the pass runs again once the age is right"
gone "$FLEET_ALERTS_DIR/dispatcher-auto-clean" "T7 and clears the alert"
stale
sleep 1
began pool-5 "$(date +%s)"
mkdir "$TS/by-pool-5"
interrupted pool-5
tick
exists "$TS/by-pool-5" "T7 the scratch of an interrupted session stays"
assert_contains "$(cat "$FLEET_STATE_DIR/auto-clean/last.log")" \
    "by-pool-5  (appeared during the interrupted session on pool-5)" "T7 and the mark names it"
gone "$TS/due" "T7 and an older entry goes"
rm -f "$FLEET_SESSIONS_DIR/pool-5.session.json"
tick
gone "$TS/by-pool-5" "T7 a due pass first retires what no session can come back to"
# A sidecar dir named in the conf alone, unexported, is the one the pass reads.
mkdir "$root/conf-sessions"
echo '{"session_id":"s","role":"worker"}' > "$root/conf-sessions/pool-5.session.json"
printf "FLEET_AUTO_CLEAN=1\nFLEET_SESSIONS_DIR='%s'\n" "$root/conf-sessions" > "$FLEET_CONF"
stale
export -n FLEET_SESSIONS_DIR
tick
export FLEET_SESSIONS_DIR
exists "$TS/due" "T7 a session whose scratch is unknown holds the pass"
assert_contains "$log" "the interrupted session on pool-5 has no scratch inventory" "T7 and the log names it"
echo FLEET_AUTO_CLEAN=1 > "$FLEET_CONF"
(unset FLEET_DISK_TEMP_ROOT; "$DISPATCHER" --auto-clean-tick >/dev/null 2>&1)
assert_eq "$?" 2 "T7 the test hook refuses the live temp dir"
# The switch is off in every refusal case, so a hook that does not refuse
# deletes nothing in the live dir.
: > "$FLEET_CONF"
ln -s /tmp "$root/tmp-alias"
for named in /tmp /tmp/ "$root/tmp-alias" "$root/absent/tmp"; do
    FLEET_DISK_TEMP_ROOT="$named" "$DISPATCHER" --auto-clean-tick >/dev/null 2>&1
    assert_eq "$?" 2 "T7 the test hook refuses $named"
done
mkdir -p "$root/conf-only/tmp"
for assign in "" "export "; do
    echo "${assign}FLEET_DISK_TEMP_ROOT='$root/conf-only/tmp'" > "$FLEET_CONF"
    (unset FLEET_DISK_TEMP_ROOT; "$DISPATCHER" --auto-clean-tick >/dev/null 2>&1)
    assert_eq "$?" 2 "T7 ${assign}FLEET_DISK_TEMP_ROOT in the conf alone does not satisfy the test hook"
done
# With both set, the directory that was checked is the one that is cleaned.
mkdir "$root/conf-only/tmp/due"
stale
printf "FLEET_AUTO_CLEAN=1\nFLEET_DISK_TEMP_ROOT='%s'\n" "$root/conf-only/tmp" > "$FLEET_CONF"
tick
gone "$TS/due" "T7 the environment's temp dir is cleaned"
exists "$root/conf-only/tmp/due" "T7 and the one in the conf is not"
echo FLEET_AUTO_CLEAN=1 > "$FLEET_CONF"
# Another directory takes the name of the checked one: before the pass, between
# its first look at the directory and its search for items ("snapshot"), before
# its first deletion, as the first move starts, or right after it. Both hold the
# same names, so only the directory itself tells them apart; for "bare" the
# other one, behind a link, has none of them.
cat > "$root/swap" <<SWAP
#!/usr/bin/env bash
[[ ! -e "$root/one/was" ]] || exit 0
mv "$root/one/tmp" "$root/one/was"
if [[ "\$SWAP_FOR" != dir ]]; then ln -s "$root/two/tmp" "$root/one/tmp"; else mv "$root/two/tmp" "$root/one/tmp"; fi
SWAP
cat > "$root/swap-tick" <<HOOK
#!/usr/bin/env bash
[[ "\$SWAP_AT" != pass ]] || "$root/swap"
HOOK
echo "[[ \"\$SWAP_AT\" != deletion ]] || '$root/swap'" > "$root/swap-apply"
chmod +x "$root/swap" "$root/swap-tick"
cat > "$root/swap.py" <<'PY'
import os, runpy, subprocess, sys
rename, swap = os.rename, sys.argv[1]
def moving(path, target):
    if os.environ["SWAP_AT"] == "move":
        subprocess.run([swap], check=True)
    rename(path, target)
    if os.environ["SWAP_AT"] == "moved":
        subprocess.run([swap], check=True)
if sys.argv[3] == "aside":
    os.rename = moving
del sys.argv[:2]
sys.path.insert(0, os.path.dirname(sys.argv[0]))
runpy.run_path(sys.argv[0], run_name="__main__")
PY
mkdir -p "$root/swap-bin"
cat > "$root/swap-bin/python3" <<PY
#!/usr/bin/env bash
if [[ "\${2:-}" == protected && "\$SWAP_AT" == snapshot ]]; then
    "$(command -v python3)" "\$@"
    rc=\$?
    "$root/swap"
    exit "\$rc"
fi
[[ "\${2:-}" == aside ]] || exec "$(command -v python3)" "\$@"
exec "$(command -v python3)" "$root/swap.py" "$root/swap" "\$@"
PY
chmod +x "$root/swap-bin/python3"
swap_roots() {
    local d
    rm -rf "$root/one" "$root/two" "$FLEET_STATE_DIR/auto-clean"
    for d in one two; do
        mkdir -p "$root/$d/tmp/due-1" "$root/$d/tmp/due-2"
        echo "$d" > "$root/$d/tmp/due-1/f"
        echo "$d" > "$root/$d/tmp/due-2/f"
    done
    [[ "$1" != bare ]] || mv "$root/two/tmp"/due-* "$root/two/"
}
for at in none pass snapshot deletion move moved; do
    for for_ in link dir bare; do
        label="T7 a $for_ takes the temp dir's name, at: $at"
        swap_roots "$for_"
        FLEET_DISK_TEMP_ROOT="$root/one/tmp" SWAP_AT="$at" SWAP_FOR="$for_" PATH="$root/swap-bin:$PATH" \
            FLEET_DISPATCHER_TEST_TICK_HOOK="$root/swap-tick" FLEET_CLEAN_APPLY_HOOK="$root/swap-apply" tick
        two=$(find "$root/one" "$root/two" -type f -name f -exec grep -lx two {} + | wc -l | tr -d ' ')
        one=$(find "$root/one" -type f -name f -exec grep -lx one {} + | wc -l | tr -d ' ')
        assert_eq "$two" 2 "$label: the other directory keeps everything"
        if [[ "$at" == none ]]; then
            assert_eq "$one" 0 "$label: nothing did, so the checked one is cleaned"
            continue
        fi
        assert_eq "$one" 2 "$label: so does the checked one"
        assert_contains "$(cat "$FLEET_STATE_DIR/auto-clean/last.log")" \
            "$root/one/tmp is not the directory this pass was started on" "$label: the pass says why it stopped"
        assert_absent "$log" "auto clean: reclaimed" "$label: and is no success"
    done
done
for for_ in link bare; do
    swap_roots "$for_"
    SWAP_AT=snapshot SWAP_FOR="$for_" PATH="$root/swap-bin:$PATH" TS="$root/one/tmp" clean
    assert_eq "$rc" 3 "T7 a dry run whose temp dir became another ($for_): exit 3"
    assert_absent "$out" "total: " "T7 and it reports no total ($for_)"
done
# A temp dir that cannot be listed looks empty to a glob. Root can list any.
swap_roots link
chmod 300 "$root/one/tmp"
if ! ls "$root/one/tmp" >/dev/null 2>&1; then
    FLEET_DISK_TEMP_ROOT="$root/one/tmp" tick
    assert_contains "$log" "auto clean: held; " "T7 a temp dir that cannot be listed holds the pass"
    chmod 700 "$root/one/tmp"
    # An alert is up; the directory becomes unlistable after the first look.
    mkdir -p "$FLEET_ALERTS_DIR"
    echo held > "$FLEET_ALERTS_DIR/dispatcher-auto-clean"
    printf '#!/usr/bin/env bash\nchmod 300 "%s"\n' "$root/one/tmp" > "$root/swap"
    FLEET_DISK_TEMP_ROOT="$root/one/tmp" SWAP_AT=snapshot PATH="$root/swap-bin:$PATH" tick
    assert_contains "$log" "auto clean: held; reclaimed: 0K in 0 item(s)" "T7 so does one that stops being listable"
    exists "$FLEET_ALERTS_DIR/dispatcher-auto-clean" "T7 and an earlier alert stays up"
fi
chmod 700 "$root/one/tmp"
rm -rf "$root/one" "$root/two" "$root/swap-bin" "$FLEET_ALERTS_DIR/dispatcher-auto-clean"

summarize "fleet-clean temp-only schedule tests"
