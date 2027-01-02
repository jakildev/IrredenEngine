#!/usr/bin/env bash
# test_dispatcher_codex_usage_poll.sh — the daemon loop polls Codex usage.
#
# test_fleet_codex_usage.py covers what one probe does with a reply. This suite
# covers that the running daemon asks for one, by driving the real loop rather
# than `--dispatch-tick`, which calls the probe itself. No case may set a
# FLEET_DISPATCHER_TEST_* variable: the dispatcher's probe is a no-op under any
# of them.
#
# Every outbound edge appends one line to a shared event file, so the order of
# calls inside a tick reads straight off it: `tick` opens a tick, `codex` is a
# started probe, `tmux` is a session check, the last of which opens the
# dispatch pass.
#
# The daemons run in sandbox HOMEs with stubbed outbound edges
# (lib_daemon_reload.sh). No live GitHub, no live ~/.fleet, no Codex account.

set -uo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
source "$SCRIPT_DIR/lib_preflight.sh"
FLEET_DIR=$(cd "$SCRIPT_DIR/.." && pwd)
source "$SCRIPT_DIR/lib_assert.sh"

for subject in "$FLEET_DIR/fleet-dispatcher" "$FLEET_DIR/fleet_codex_usage.py"; do
    if [[ ! -f "$subject" ]]; then
        echo "SKIP: subject under test not found: $subject" >&2
        exit 3
    fi
done
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        echo "the codex stub is a script, and native Windows starts only a real executable"
        exit 0 ;;
esac

TMPROOT=""
DAEMON_PIDS=()
cleanup() {
    local p
    for p in ${DAEMON_PIDS[@]+"${DAEMON_PIDS[@]}"}; do
        kill -TERM "$p" 2>/dev/null
    done
    sleep 1
    for p in ${DAEMON_PIDS[@]+"${DAEMON_PIDS[@]}"}; do
        kill -9 "$p" 2>/dev/null
    done
    [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"
    return 0
}
trap cleanup EXIT
TMPROOT=$(mktemp -d)

source "$SCRIPT_DIR/lib_daemon_reload.sh"
stage_daemon_sandbox "$FLEET_DIR"

# The app-server reads three requests and answers the account read. The one
# reply carries a spent window, so a probe that lands closes the gate.
cat >"$TMPROOT/bin/codex" <<'STUB'
#!/usr/bin/env bash
echo codex >>"$FLEET_TICK_LOG"
if [[ "$*" != "app-server --stdio" ]]; then
    echo "error: unexpected arguments: $*" >&2
    exit 2
fi
while IFS= read -r request; do
    if [[ "$request" == *'"account/rateLimits/read"'* ]]; then
        printf '%s\n' '{"id":2,"result":{"ordinaryUsageAllowed":true,"rateLimits":{"primary":{"usedPercent":100,"windowDurationMins":10080,"resetsAt":2000000000},"secondary":null}}}'
    fi
done
STUB
cat >"$TMPROOT/bin/tmux" <<'STUB'
#!/usr/bin/env bash
echo tmux >>"$FLEET_TICK_LOG"
exit 1
STUB
chmod +x "$TMPROOT/bin/codex" "$TMPROOT/bin/tmux"

TICK_WAIT_LIMIT=25

# start_daemon <case> [VAR=VALUE]... — launch the daemon loop in its own HOME.
start_daemon() {
    local home="$TMPROOT/$1"
    shift
    mkdir -p "$home/.fleet/state" "$home/.fleet/logs"
    env -i FLEET_LOAD_AVG=0 FLEET_DISK_MIN_GIB=0 HOME="$home" PATH="$SANDBOX_PATH" \
        FLEET_ENGINE_ROOT="$TMPROOT/no-such-engine" FLEET_CODEX_BIN="$TMPROOT/bin/codex" \
        FLEET_DISPATCHER_INTERVAL=1 FLEET_TICK_LOG="$home/events" "$@" \
        "$BASH" "$STAGE/fleet-dispatcher" >"$home/log" 2>&1 &
    DAEMON_PIDS+=("$!")
}

# events <case> <name> — how many events of that name the case has recorded.
events() {
    local count
    count=$(grep -c "^$2" "$TMPROOT/$1/events" 2>/dev/null)
    echo "${count:-0}"
}

# wait_events <case> <name> <count> — wait for that many, then report it as an
# assertion, so a daemon that never ticked fails instead of reading as quiet.
wait_events() {
    local waited=0
    while (( waited < TICK_WAIT_LIMIT * 5 )); do
        if (( $(events "$1" "$2") >= $3 )); then
            ok "$4"
            return
        fi
        sleep 0.2
        waited=$((waited + 1))
    done
    bad "$4"
    echo "        log (tail):"; tail -15 "$TMPROOT/$1/log" | sed 's/^/          | /'
}

# usage_file <case> <name> — "present" or "absent" for one of the probe's files.
usage_file() {
    if [[ -f "$TMPROOT/$1/.fleet/state/$2" ]]; then echo present; else echo absent; fi
}

start_daemon codex-host FLEET_RUNTIMES=claude,codex
start_daemon claude-host FLEET_RUNTIMES=claude
start_daemon default-host

# ======================================================================
# A host that serves Codex
# ======================================================================
echo "T1-T3: the daemon loop polls on a Codex host"
# A second `tick` line is the proof that the first tick ran to its end.
wait_events codex-host tick 2 "T1a: the daemon finished a tick"
assert_eq "$(usage_file codex-host codex-rate-limit-probe.json)" "present" \
    "T1b: one tick leaves the attempt marker"
assert_eq "$(usage_file codex-host codex-rate-limits.json)" "present" \
    "T1c: ...and a reading for the gate"
if PYTHONPATH="$STAGE" python3 "$STAGE/fleet_codex_usage.py" ready \
    "$TMPROOT/codex-host/.fleet/state"; then
    bad "T1d: a spent window closes the Codex gate"
else
    ok "T1d: a spent window closes the Codex gate"
fi

order=$(awk '
    /^tick/       { if (++ticks == 2) exit }
    /^codex/      { probed = 1; after = 0 }
    /^tmux/       { after++ }
    END           { print (probed ? (after ? "before" : "after") : "never") }
' "$TMPROOT/codex-host/events")
assert_eq "$order" "before" "T2: the probe runs ahead of the tick's dispatch pass"

wait_events codex-host tick 4 "T3a: the daemon finished three ticks"
assert_eq "$(events codex-host codex)" "1" \
    "T3b: later ticks inside the interval start no second probe"

# An expired marker must draw another probe from the same process, which a call
# made once at boot would not.
marker="$TMPROOT/codex-host/.fleet/state/codex-rate-limit-probe.json"
printf '{"last_probe_at":0}\n' >"$marker.new"
mv "$marker.new" "$marker"
wait_events codex-host codex 2 "T3c: an expired interval draws the next probe"

# ======================================================================
# Hosts that do not
# ======================================================================
echo "T4-T5: a Claude-only host never starts Codex"
for host in claude-host default-host; do
    label="T4"
    [[ "$host" == default-host ]] && label="T5"
    wait_events "$host" tick 3 "${label}a: $host finished two ticks"
    assert_eq "$(events "$host" codex)" "0" "${label}b: $host starts no probe"
    assert_eq "$(usage_file "$host" codex-rate-limit-probe.json)" "absent" \
        "${label}c: $host leaves no attempt marker"
done

summarize "dispatcher codex usage poll"
