#!/usr/bin/env bash

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$SCRIPT_DIR/tests/lib_assert.sh"
FLEET_UP="$SCRIPT_DIR/fleet-up"
[[ -x "$FLEET_UP" ]] || { echo "SKIP: fleet-up missing" >&2; exit 3; }

TMPROOT=$(mktemp -d)
trap 'rm -rf "$TMPROOT"' EXIT
BIN="$TMPROOT/bin"
mkdir -p "$BIN"
TMUX_LOG="$TMPROOT/tmux.log"
export TMUX_LOG

cat > "$BIN/tmux" <<'SH'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$TMUX_LOG"
[[ "${1:-}" != has-session ]]
SH
chmod +x "$BIN/tmux"

AUTH_FAILURE='Failed to authenticate: this login reached its time limit and cannot be renewed. Run `claude auth login` to sign in again, or use `claude setup-token` and set CLAUDE_CODE_OAUTH_TOKEN for unattended jobs'
export AUTH_FAILURE

cat > "$BIN/claude" <<'SH'
#!/usr/bin/env bash
printf '{"type":"result","subtype":"error_during_execution","is_error":true,"result":"%s"}\n' "$AUTH_FAILURE"
exit 1
SH
chmod +x "$BIN/claude"

run_fleet_up() {
    HOME="$TMPROOT/home" PATH="$BIN:$PATH" FLEET_ENGINE_ROOT="$SCRIPT_DIR/../.." \
        FLEET_MODEL_PROBE_TIMEOUT=5 FLEET_FABLE_CANDIDATES_DEFAULT='opus floor' \
        "$FLEET_UP" dry-run
}

echo "T1: JSON-wrapped expired-login probe refuses the real boot path"
set +e
out=$(run_fleet_up 2>&1)
rc=$?
set -e
[[ "$rc" -ne 0 ]] && ok "fleet-up exits non-zero" || bad "fleet-up accepted expired credentials"
assert_contains "$out" "claude auth login" "failure prints the operator remedy"
assert_absent "$(cat "$TMUX_LOG" 2>/dev/null || true)" "new-session" "no tmux session was created"

echo "T2: bare text is not accepted as a print-mode result envelope"
printf '%s\n' "$AUTH_FAILURE" > "$TMPROOT/bare.txt"
if "$SCRIPT_DIR/fleet-claude-stream" --auth-failure-file "$TMPROOT/bare.txt"; then
    bad "bare text classified as the probe envelope"
else
    ok "bare text rejected by the probe checker"
fi

summarize "fleet-up auth preflight"
