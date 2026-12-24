#!/usr/bin/env bash
# Hermetic coverage for fleet-up's expired-Claude-login probe preflight.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$SCRIPT_DIR/tests/lib_assert.sh"
FLEET_UP="$SCRIPT_DIR/fleet-up"
STREAM="$SCRIPT_DIR/fleet-claude-stream"
[[ -x "$FLEET_UP" && -x "$STREAM" ]] \
    || { echo "SKIP: fleet-up or fleet-claude-stream missing" >&2; exit 3; }

extract_fn() {
    sed -n "/^$1() {/,/^}/p" "$FLEET_UP"
}
eval "$(extract_fn probe_model)"
[[ "$(type -t probe_model)" == function ]] \
    || { echo "test setup: probe_model not extracted" >&2; exit 1; }

TMPROOT=$(mktemp -d)
ROOT_BASHPID=$BASHPID
cleanup() {
    [[ "$BASHPID" == "$ROOT_BASHPID" ]] && rm -rf "$TMPROOT"
}
trap cleanup EXIT
export TMPDIR="$TMPROOT"
export FLEET_MODEL_PROBE_TIMEOUT=5
export FLEET_STREAM_AUTH_CHECK="$STREAM"
TMUX_LOG="$TMPROOT/tmux.log"

tmux() {
    printf '%s\n' "$*" >> "$TMUX_LOG"
}

boot_after_probe() {
    if probe_model opus; then
        tmux new-session -d -s fleet
        return 0
    fi
    if [[ "${PROBE_AUTH_FAILURE:-0}" == 1 ]]; then
        echo "fleet-up: Claude authentication expired; run claude auth login, then retry fleet-up" >&2
        return 1
    fi
    return 1
}

AUTH_FAILURE='Failed to authenticate: this login reached its time limit and cannot be renewed. Run `claude auth login` to sign in again, or use `claude setup-token` and set CLAUDE_CODE_OAUTH_TOKEN for unattended jobs'

echo "T1: expired-login probe refuses boot before tmux creation"
claude() {
    printf '%s\n' "$AUTH_FAILURE"
    return 1
}
out=$(boot_after_probe 2>&1 || true)
assert_contains "$out" "claude auth login" "failure prints the operator remedy"
[[ ! -e "$TMUX_LOG" ]] && ok "tmux session was not created" || bad "tmux was invoked"
probe_model opus >/dev/null 2>&1 || true
assert_eq "${PROBE_AUTH_FAILURE:-0}" "1" "probe identifies the auth failure"

echo "T2: a healthy probe proceeds through the existing boot edge"
claude() {
    printf '%s' '{"type":"result","is_error":false,"modelUsage":{"claude-opus":{"inputTokens":1}}}'
}
boot_after_probe >/dev/null
assert_contains "$(cat "$TMUX_LOG")" "new-session -d -s fleet" "healthy probe reaches tmux creation"
assert_eq "${PROBE_AUTH_FAILURE:-0}" "0" "healthy probe clears the auth classification"
assert_eq "$RESOLVED_MODEL_ID" "claude-opus" "healthy probe still resolves the billed model"

echo "T3: fleet-up's real auth aborts precede the real tmux creation"
first_abort=$(grep -n 'Claude authentication expired; run claude auth login' "$FLEET_UP" | head -n 1 | cut -d: -f1 || true)
first_tmux=$(grep -n '^tmux new-session ' "$FLEET_UP" | head -n 1 | cut -d: -f1)
[[ "$first_abort" =~ ^[0-9]+$ && "$first_tmux" =~ ^[0-9]+$ && first_abort -lt first_tmux ]] \
    && ok "production abort is before tmux new-session" \
    || bad "production auth abort is not before tmux new-session"

summarize "fleet-up auth preflight"
