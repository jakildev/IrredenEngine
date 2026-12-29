#!/usr/bin/env bash
# Drive the real dispatcher through targetless launches to a stub pane.
set -uo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
source "$(dirname "$0")/lib_hermetic.sh"
dispatcher="$SCRIPT_DIR/fleet-dispatcher"
[[ -x "$dispatcher" ]] || { echo "SKIP: fleet-dispatcher absent" >&2; exit 3; }
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
hermetic_poison_gh_env "$root"
export HOME="$root" FLEET_ENGINE_ROOT="$root/engine" FLEET_STATE_DIR="$root/state"
export FLEET_CONF="$root/conf" FLEET_ALERTS_DIR="$root/alerts"
export FLEET_RESERVATIONS_DIR="$root/reservations" FLEET_SESSIONS_DIR="$root/sessions"
export FLEET_DISPATCHER_NOW_FILE="$root/now" FLEET_DISPATCH_MIN_GAP_SECONDS=0
export FLEET_LOAD_CORES=14 FLEET_LOAD_OFFERED=14 FLEET_CONCURRENCY_EPIC_STEWARD=3
export FLEET_RUNTIMES=claude BOOT_FANOUT_WINDOW_SECONDS=0
# A quiet window of the host would hold the launches.
export IR_LOCK_ROOT="$root/locks"
export FLEET_DISK_READINGS_FILE="$root/disk" FLEET_DISK_TEMP_ROOT="$root/agents/tmp"
unset FLEET_DISK_MIN_GIB
gib=$((1 << 30))
disk() { printf '{"clones": %s, "temp": %s}\n' "$1" "$2" > "$root/disk"; }
roomy="[$((40 * gib)), $((100 * gib))]"
at_floor="[$((32 * gib)), $((100 * gib))]"
below="[$((32 * gib - 1)), $((100 * gib))]"
disk "$roomy" "$roomy"
mkdir -p "$root/agents/tmp"
export PATH="$root/bin:$PATH"
mkdir -p "$root/bin" "$root/state/dispatch" "$root/state/triggers" "$root/state/projections"
touch "$root/conf"
cat > "$root/bin/tmux" <<'EOF'
#!/usr/bin/env bash
case "$1" in
  list-panes) printf '%%1|pool|zsh\n%%2|pool|zsh\n' ;;
  display-message)
    if [[ "$*" == *pane_current_path* ]]; then echo /fake/.claude/worktrees/pool-1
    elif [[ "$*" == *pane_pid* ]]; then echo 1; fi ;;
  send-keys) [[ "$*" == *fleet-dispatch-wrap* ]] && echo launched >> "$HOME/sent" ;;
esac
exit 0
EOF
for stub in gh fleet-claim pgrep; do
    printf '#!/usr/bin/env bash\nexit 1\n' > "$root/bin/$stub"
done
chmod +x "$root/bin"/*
trigger="$root/state/triggers/epic-steward"
record="$root/state/host-load.json"
alert="$root/alerts/dispatcher-load"
tick() {
    local at=$1 load=$2 live=${3:-2} count=${4:-1} awake=${5:-$1}
    rm -f "$root/state/dispatch/"*.json
    for (( i=0; i<live; i++ )); do
        echo '{"role":"worker","class":"sonnet"}' > "$root/state/dispatch/other-$i.json"
    done
    echo "$at" > "$root/now"
    : > "$trigger"
    : > "$root/sent"
    out=$(FLEET_LOAD_AVG="$load" FLEET_LOAD_AWAKE="$awake" "$dispatcher" --dispatch-role epic-steward "$count" 2>&1) ||
        bad "dispatcher failed: $out"
}
launches() { assert_contains "$(<"$root/sent")" launched "$1"; }
holds() {
    assert_eq "$(<"$root/sent")" "" "$1"
    [[ -f "$trigger" ]] && ok "trigger kept" || bad "trigger lost"
}

tick 1000 28
launches "first spike"
tick 1034 39
launches "34 second burst"
tick 1035 24
launches "open through hysteresis band"
tick 1040 28
tick 1099 28
launches "59 seconds"
tick 1100 28 2 3
holds "60 seconds at the bound"
assert_eq "$(grep -c 'host load gate closed:' <<<"$out")" 1 "logs once over three ticks"
before=$(cat "$record" 2>/dev/null)
assert_contains "$("$dispatcher" --gate-status load 2>&1)" 'closed:' "read-only load scope"
assert_eq "$(cat "$record" 2>/dev/null)" "$before" "status does not append"
tick 1110 21
holds "closed at lower threshold"
tick 2000 25 1
launches "refill during sustained pressure"
tick 2899 25
[[ ! -e "$alert" ]] && ok "no early alert" || bad "premature alert"
tick 2900 25 2 3
assert_eq "$(grep -c 'WARNING: host load gate' <<<"$out")" 1 "one warning at 30 minutes"
[[ -s "$alert" ]] && ok "standing alert" || bad "missing alert"
tick 2901 25 1
launches "refill after warning"
assert_contains "$(cat "$alert" 2>/dev/null)" "1801s" "standing alert ages through refill"
assert_contains "$out" "host load gate closed:1801" "refill logs the original pressure age"
assert_eq "$(grep -c 'WARNING: host load gate' <<<"$out")" 1 "refill warns once across both samples"
tick 2902 20.9
launches "below lower threshold"
[[ ! -e "$alert" ]] && ok "alert cleared" || bad "alert persists"
tick 3000 40
tick 3100 40
holds "late tick counts elapsed time"
tick 3101 40 1
assert_eq "$(grep -c launched "$root/sent")" 1 "fan-out stops exactly at the floor"
[[ -f "$trigger" ]] && ok "partial fan-out keeps trigger" || bad "partial fan-out consumed trigger"
tick 3200 40 2 1 3102
launches "sleep breaks the stretch"
tick 3300 40 2 1 3202
holds "pressure returns after wake"
tick 3301 unavailable 2 1 3203
launches "unavailable load"
tick 3400 40
echo FLEET_LOAD_RATIO=0 > "$root/conf"
tick 3460 40
launches "disabled through conf"
: > "$root/conf"
echo '[{"at":0}]' > "$record"
tick 3500 40
launches "malformed history fails open"
rm -f "$record"
mkdir "$record"
tick 3560 40
launches "record I/O failure fails open"
# --- The disk gate, with the load gate admitting ---------------------------------
rm -rf "$record"
: > "$root/conf"
disk_alert="$root/alerts/dispatcher-disk"
disk "$at_floor" "$at_floor"
tick 5000 0
launches "both volumes exactly at the floor"
disk "$roomy" "$below"
tick 5001 0
holds "the temp volume one byte below the floor"
assert_contains "$out" "disk gate closed:temp volume ($(cd "$root/agents/tmp" && pwd -P)) has" "the cause is named on the first tick"
[[ ! -e "$disk_alert" ]] && ok "no alert on the first tick" || bad "alert on the first tick"
assert_contains "$("$dispatcher" --gate-status disk 2>&1)" "closed:temp volume" "disk scope"
disk "$below" "$roomy"
tick 5002 0
holds "the clones' volume one byte below the floor"
assert_contains "$out" "disk gate closed:clones volume" "the clones' volume is named"
disk "$roomy" null
tick 5003 0
holds "an unreadable volume"
assert_contains "$out" "cannot read the volume" "an unreadable volume is named"
disk "$roomy" "$below"
tick 5004 40
tick 5104 40 1
holds "no refill of the load floor below the disk floor"
rm -f "$record"
echo FLEET_DISK_MIN_GIB=0 > "$root/conf"
tick 5200 0
launches "a floor of 0 disables the hold"
echo FLEET_DISK_MIN_GIB=lots > "$root/conf"
tick 5201 0
holds "a floor that is no number"
assert_contains "$out" "FLEET_DISK_MIN_GIB is not a number" "the bad setting is named"
echo FLEET_DISK_MIN_GIB=40 > "$root/conf"
disk "$roomy" "$roomy"
tick 5202 0
launches "the floor is the configured one (at)"
echo FLEET_DISK_MIN_GIB=41 > "$root/conf"
tick 5203 0
holds "the floor is the configured one (above)"
: > "$root/conf"

# Nine ticks of one process: closed for five, open for one, closed for three.
cat > "$root/disk-hook" <<HOOK
#!/usr/bin/env bash
low='{"clones": $roomy, "temp": $below}'
: > "$trigger"
[[ -e "$disk_alert" ]] && echo "\$1 alert" >> "$root/seen" || echo "\$1 none" >> "$root/seen"
case "\$1" in
    1) echo "\$low" > "$root/disk" ;;
    4) echo marker >> "$disk_alert" ;;
    6) cp "$disk_alert" "$root/alert-copy"
       cp "$root/sent" "$root/sent-closed"
       echo '{"clones": $roomy, "temp": $roomy}' > "$root/disk" ;;
    7) cp "$root/sent" "$root/sent-open"
       echo "\$low" > "$root/disk" ;;
esac
HOOK
chmod +x "$root/disk-hook"
rm -f "$root/seen"
FLEET_DISPATCHER_TEST_TICK_HOOK="$root/disk-hook" tick 6000 0 2 9
assert_eq "$(<"$root/sent-closed")" "" "nothing is launched over five closed ticks"
assert_eq "$(tr '\n' ' ' < "$root/seen")" \
    "1 none 2 none 3 none 4 alert 5 alert 6 alert 7 none 8 none 9 none " \
    "the alert appears at the third closed tick, and a pass clears it and the count"
assert_contains "$(<"$root/alert-copy")" marker "the alert is written once, not on every tick"
assert_contains "$(<"$root/sent-open")" launched "the first open tick launches"
assert_eq "$(grep -c 'WARNING: disk gate' <<<"$out")" 2 "one warning per closed stretch"
assert_eq "$(grep -c 'disk gate closed:.*holding every launch' <<<"$out")" 2 "one closing line per stretch"
assert_contains "$out" "disk gate re-opened" "the re-opening is logged"
[[ -s "$disk_alert" ]] && ok "a second stretch alerts again" || bad "no alert on the second stretch"
disk "$roomy" "$roomy"
assert_eq "$("$dispatcher" --gate-status disk 2>&1)" open "the disk scope reads the host now"
[[ -s "$disk_alert" ]] && ok "and leaves the daemon's alert alone" || bad "a status query cleared the alert"
[[ -f "$trigger" ]] && ok "the closed stretch keeps the trigger" || bad "trigger lost"

# --- The scratch inventory of a launch -------------------------------------------
disk "$roomy" "$roomy"
launch_record="$root/state/dispatch/pane-1.json"
inventory_id() { sed -n 's/.*"scratch_inventory":"\([^"]*\)".*/\1/p' "$launch_record"; }
mkdir "$root/agents/tmp/before"
tick 7000 0 0
id=$(inventory_id)
[[ -n "$id" ]] && ok "a launch's record names an inventory" || bad "no inventory in the record"
assert_contains "$(cat "$root/state/scratch-inventory/$id.json" 2>/dev/null)" '"before"' "the inventory lists the temp dir"
assert_contains "$(cat "$root/state/scratch-inventory/$id.json" 2>/dev/null)" '"taken": 7000' "and when it was taken"
mkdir -p "$root/sessions"
first="$id"
printf '{"session_id":"s1","role":"epic-steward","runtime":"claude","scratch_inventory":"%s"}\n' "$first" \
    > "$root/sessions/pool-1.session.json"
tick 7001 0 0
assert_eq "$(inventory_id)" "$first" "a resume keeps the inventory of its first launch"
inventory="$root/state/scratch-inventory/$first.json"
assert_contains "$(cat "$inventory")" '"taken": 7000' "which still says when it was taken"
assert_contains "$(cat "$inventory")" '"launched": 7001' "and when its session was last launched"
echo dry-run > "$root/state/dispatch-mode"
tick 7002 0 0
rm -f "$root/state/dispatch-mode"
assert_eq "$(inventory_id)" "$first" "a dry-run launch names that inventory too"
assert_contains "$(cat "$inventory")" '"launched": 7001' "but is no launch of the session"
mv "$inventory" "$root/inventory"
tick 7002 0 0
assert_eq "$(inventory_id)" "" "a resume whose first inventory is lost names none"
[[ ! -e "$inventory" ]] && ok "and takes no other in its place" || bad "a lost inventory was taken again"
mv "$root/inventory" "$inventory"
echo '{"session_id":"s1","role":"epic-steward","runtime":"claude"}' > "$root/sessions/pool-1.session.json"
tick 7003 0 0
assert_eq "$(inventory_id)" "" "a resume whose first inventory is unknown names none"
printf '{"session_id":"s1","role":"worker","runtime":"claude","scratch_inventory":"%s"}\n' "$first" \
    > "$root/sessions/pool-1.session.json"
tick 7004 0 0
[[ -n "$(inventory_id)" && "$(inventory_id)" != "$first" ]] \
    && ok "another role's sidecar is not resumed: a new inventory" || bad "took another role's inventory"
# What no other record dates is as old as its sidecar.
sidecar="$root/sessions/pool-1.session.json"
for days in 8 9; do
    echo '{"session_id":"s1","role":"epic-steward","runtime":"claude"}' > "$sidecar"
    python3 -c 'import os, sys; os.utime(sys.argv[1], (int(sys.argv[2]),) * 2)' "$sidecar" 7005
    tick "$((7005 + days * 86400))" 0 0
    [[ -e "$sidecar" ]] && stays=yes || stays=no
    assert_eq "$stays" "$([[ "$days" == 8 ]] && echo yes || echo no)" "an undated session after $days days: is it there"
done
# An inventory nobody can read is no reason to keep its session.
echo '{' > "$root/state/scratch-inventory/$first.json"
printf '{"session_id":"s1","role":"epic-steward","runtime":"claude","scratch_inventory":"%s","created_epoch":7005}\n' "$first" > "$sidecar"
tick "$((7005 + 9 * 86400))" 0 0
[[ ! -e "$sidecar" ]] && ok "a session with an unreadable inventory is given up too" || bad "it was resumed after 9 days"
[[ -n "$(inventory_id)" && "$(inventory_id)" != "$first" ]] && ok "and the launch has its own" || bad "no new inventory"
summarize "dispatcher load and disk gates"
