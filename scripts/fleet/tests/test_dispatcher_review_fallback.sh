#!/usr/bin/env bash
# A closed Codex gate launches the review of a Claude-authored PR on Claude,
# notes it on the launch line, and labels the PR on its own repository.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"
[[ -x "$DISPATCHER" ]] || { echo "SKIP: fleet-dispatcher not found" >&2; exit 3; }
source "$(dirname "$0")/lib_assert.sh"

TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"

export HOME="$TMPROOT/home"
export FLEET_ENGINE_ROOT="$TMPROOT/engine"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
export FLEET_CONF=/dev/null
export FLEET_SESSION="fleet-test-$$"
export FLEET_DISPATCH_MIN_GAP_SECONDS=0
export BOOT_FANOUT_WINDOW_SECONDS=0
export FLEET_CONCURRENCY_SONNET_REVIEWER=1
mkdir -p "$HOME" "$FLEET_ENGINE_ROOT" "$FLEET_STATE_DIR"/{dispatch,triggers,projections,usage} \
  "$FLEET_STATE_DIR/runtime-cooldown" "$FLEET_SESSIONS_DIR" "$FLEET_RESERVATIONS_DIR"

for name in FLEET_DISPATCHER_USAGE_GATE FLEET_DISPATCHER_USAGE_GATE_FIVE_HOUR \
  FLEET_WORKER_RUNTIME FLEET_REVIEW_FIRST_PASS_CLASS FLEET_CODEX_MODEL_OPUS \
  FLEET_CODEX_MODEL_SONNET FLEET_CODEX_EFFORT_OPUS FLEET_CODEX_EFFORT_SONNET \
  FLEET_CODEX_EFFORT_REVIEW FLEET_EFFORT FLEET_EFFORT_SONNET_REVIEWER \
  FLEET_MODEL_SONNET_REVIEWER FLEET_MODEL_FABLE_PROBED; do
    unset "$name"
done
export FLEET_RUNTIMES=claude,codex
export FLEET_CROSS_PROVIDER_REVIEW=1
export FLEET_MODEL_SONNET=sonnet
export FLEET_MODEL_OPUS=opus

BIN="$TMPROOT/bin"
mkdir -p "$BIN"
export SEND_LOG="$TMPROOT/send-keys.log" GH_LOG="$TMPROOT/gh.log"
cat > "$BIN/tmux" <<'TMUXEOF'
#!/usr/bin/env bash
sub="$1"; shift
case "$sub" in
    list-panes) printf '%%1|pool|zsh\n' ;;
    display-message)
        if [[ "$*" == *pane_current_path* ]]; then
            printf '/fake/.claude/worktrees/pool-1\n'
        elif [[ "$*" == *pane_pid* ]]; then
            printf '1\n'
        fi
        ;;
    send-keys) printf '%s\n' "$*" >> "$SEND_LOG" ;;
esac
exit 0
TMUXEOF
cat > "$BIN/gh" <<'GHEOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$GH_LOG"
[[ "$*" == "api repos/"*"/labels --method POST -f labels[]="* ]] || exit 99
exit "${STUB_LABEL_RC:-0}"
GHEOF
printf '#!/usr/bin/env bash\nexit 1\n' > "$BIN/pgrep"
printf '#!/usr/bin/env bash\nexit 0\n' > "$BIN/fleet-claim"
printf '#!/usr/bin/env bash\nexit 0\n' > "$BIN/codex"
chmod +x "$BIN"/*
export PATH="$BIN:$PATH"

COOLDOWN="$FLEET_STATE_DIR/runtime-cooldown/codex.json"
close_codex() { printf '{"until":%s}\n' "$(( $(date +%s) + 900 ))" > "$COOLDOWN"; }
open_codex() { rm -f "$COOLDOWN"; }

# $1 = repo, $2 = number, $3 = JSON label list; the rest are env overrides.
tick() {
    local repo="$1" number="$2" labels="$3"
    shift 3
    rm -f "$FLEET_STATE_DIR/dispatch"/*.json
    rm -rf "$FLEET_STATE_DIR/target-dispatch-counts"
    : > "$SEND_LOG"
    : > "$GH_LOG"
    printf '{"candidate_prs":[{"number":%s,"repo":"%s","labels":%s,"review_class":"opus"}]}\n' \
        "$number" "$repo" "$labels" > "$FLEET_STATE_DIR/projections/sonnet-reviewer.json"
    : > "$FLEET_STATE_DIR/triggers/sonnet-reviewer"
    env "$@" "$DISPATCHER" --dispatch-role sonnet-reviewer 1 2>&1 >/dev/null
}
count() { grep -cF -- "$1" || true; }
NOTE="review-fallback=codex-gate-closed"
LABEL="fleet:same-provider-review"
CLAUDE='["fleet:author-claude"]'

for row in "engine 501 jakildev/IrredenEngine" "game 502 jakildev/irreden"; do
    read -r repo number slug <<< "$row"
    echo "T1 ($repo): a closed Codex gate launches the review on Claude"
    close_codex
    out=$(tick "$repo" "$number" "$CLAUDE")
    assert_contains "$out" \
        "stamp=opus class=opus $NOTE target=review:$repo:$number] runtime=claude" \
        "$repo: the launch line names the target, the fallback and Claude"
    assert_eq "$(count "dispatching " <<< "$out")" "1" "$repo: exactly one launch"
    assert_eq "$(count "$NOTE" <<< "$out")" "1" "$repo: the fallback is logged once"
    assert_contains "$(<"$SEND_LOG")" "target=review:$repo:$number" "$repo: the pane got the review"
    assert_eq "$(count "$LABEL" < "$GH_LOG")" "1" "$repo: one label write"
    assert_contains "$(<"$GH_LOG")" \
        "api repos/$slug/issues/$number/labels --method POST -f labels[]=$LABEL" \
        "$repo: the label lands on the pull request's own repository"

    echo "T2 ($repo): the reopened gate routes the same review to Codex"
    open_codex
    out=$(tick "$repo" "$number" "$CLAUDE")
    assert_contains "$out" "target=review:$repo:$number] runtime=codex" "$repo: Codex reviews again"
    assert_absent "$out" "review-fallback" "$repo: no fallback note"
    assert_eq "$(count "$LABEL" < "$GH_LOG")" "0" "$repo: no label write"
done

echo "T3: a failed label write leaves the review running"
close_codex
out=$(tick engine 501 "$CLAUDE" STUB_LABEL_RC=1)
assert_contains "$out" "target=review:engine:501] runtime=claude" "the review launches"
assert_contains "$out" "could not add $LABEL for review:engine:501" "the failure is logged"
[[ -s "$FLEET_STATE_DIR/dispatch/pane-1.json" ]] \
    && ok "the dispatch record stands" || bad "the dispatch record is gone"

echo "T4: a Codex pin waits for Codex"
out=$(tick engine 501 '["fleet:author-claude","fleet:runtime-codex"]')
assert_absent "$out" "dispatching " "the pinned review does not launch"
assert_contains "$out" "codex-cooldown" "the hold names the Codex gate"
assert_eq "$(count "$LABEL" < "$GH_LOG")" "0" "no label write"

echo "T5: a Codex-authored review on Claude is not a fallback"
out=$(tick engine 501 '["fleet:author-codex"]')
assert_contains "$out" "target=review:engine:501] runtime=claude" "Claude reviews Codex work"
assert_absent "$out" "review-fallback" "no fallback note"
assert_eq "$(count "$LABEL" < "$GH_LOG")" "0" "no label write"

summarize "review fallback dispatcher tests"
