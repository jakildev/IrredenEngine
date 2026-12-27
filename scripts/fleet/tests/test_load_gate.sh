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
summarize "dispatcher load gate"
