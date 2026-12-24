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
ENGINE_ROOT="$TMPROOT/engine"
git -c advice.detachedHead=false clone --quiet "$SCRIPT_DIR/../.." "$ENGINE_ROOT"
REAL_GIT=$(command -v git)
export REAL_GIT
CONF="$TMPROOT/fleet-up.conf"
cat > "$CONF" <<'CONF'
FLEET_FABLE_CANDIDATES_DEFAULT=("opus" "floor")
CONF
TMUX_LOG="$TMPROOT/tmux.log"
GIT_LOG="$TMPROOT/git.log"
export TMUX_LOG GIT_LOG
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"

cat > "$BIN/tmux" <<'SH'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$TMUX_LOG"
if [[ "${1:-}" == has-session ]]; then
    exit 1
fi
exit 1
SH
chmod +x "$BIN/tmux"

AUTH_FAILURE='Failed to authenticate: this login reached its time limit and cannot be renewed. Run `claude auth login` to sign in again, or use `claude setup-token` and set CLAUDE_CODE_OAUTH_TOKEN for unattended jobs'
export AUTH_FAILURE

cat > "$BIN/claude" <<'SH'
#!/usr/bin/env bash
if [[ "${CLAUDE_ANSWERS:-}" == 1 ]]; then
    printf '%s\n' '{"type":"result","subtype":"success","is_error":false,"result":"ok","modelUsage":{"opus":{"inputTokens":1}}}'
    exit 0
fi
printf '{"type":"result","subtype":"error_during_execution","is_error":true,"result":"%s"}\n' "$AUTH_FAILURE"
exit 1
SH
cat > "$BIN/git" <<'SH'
#!/usr/bin/env bash
if [[ "$*" == *"worktree add"* ]]; then
    printf '%s\n' "$*" >> "$GIT_LOG"
    exit 1
fi
exec "$REAL_GIT" "$@"
SH
chmod +x "$BIN/claude" "$BIN/git"

run_fleet_up() {
    HOME="$TMPROOT/home" PATH="$BIN:$PATH" FLEET_ENGINE_ROOT="$ENGINE_ROOT" \
        FLEET_CONF="$CONF" FLEET_MODEL_FABLE= FLEET_MODEL_PROBE_TIMEOUT=5 \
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
assert_absent "$(cat "$GIT_LOG" 2>/dev/null || true)" "worktree add" "refused boot stops before worktree setup"

echo "T2: an answering probe continues through normal boot admission"
: > "$TMUX_LOG"
set +e
out=$(CLAUDE_ANSWERS=1 run_fleet_up 2>&1)
rc=$?
set -e
[[ "$rc" -ne 0 ]] && ok "isolated root stops after the preflight" || bad "isolated root unexpectedly completed boot"
assert_contains "$out" "probing fable[1m] ... ok" "answering stub continues into normal boot setup"
assert_absent "$out" "claude auth login" "answering stub is not classified as expired authentication"
assert_contains "$(cat "$GIT_LOG" 2>/dev/null || true)" "worktree add" "answering stub reaches worktree setup"

echo "T3: bare text is not accepted as a print-mode result envelope"
printf '%s\n' "$AUTH_FAILURE" > "$TMPROOT/bare.txt"
if "$SCRIPT_DIR/fleet-claude-stream" --auth-failure-file "$TMPROOT/bare.txt"; then
    bad "bare text classified as the probe envelope"
else
    ok "bare text rejected by the probe checker"
fi

summarize "fleet-up auth preflight"
