#!/usr/bin/env bash
# A closed Codex gate launches the review of a Claude-authored PR on Claude,
# notes it on the launch line, and labels the PR on its own repository.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
export FLEET_LOAD_AVG=0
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
[[ "$*" == "api repos/"*"/comments?per_page=100 --paginate" ]] && { echo '[]'; exit 0; }
printf '%s\n' "$*" >> "$GH_LOG"
[[ "$*" == "api repos/"*"/labels --method POST -f labels[]="* ]] || exit 99
exit "${STUB_LABEL_RC:-0}"
GHEOF
printf '#!/usr/bin/env bash\nexit 1\n' > "$BIN/pgrep"
printf '#!/usr/bin/env bash\nexit 0\n' > "$BIN/fleet-claim"
printf '#!/usr/bin/env bash\nexit 0\n' > "$BIN/codex"
chmod +x "$BIN"/*
export PATH="$BIN:$PATH"
# The dispatcher's Codex lookup reads this override ahead of PATH: without the
# pin a value the host exported, or a desktop install, answers for the stub.
export FLEET_CODEX_BIN="$BIN/codex"

COOLDOWN="$FLEET_STATE_DIR/runtime-cooldown/codex.json"
close_codex() { printf '{"until":%s}\n' "$(( $(date +%s) + 900 ))" > "$COOLDOWN"; }
open_codex() { rm -f "$COOLDOWN"; }
# $1 = the model family whose weekly window is spent.
close_family() {
    rm -f "$FLEET_STATE_DIR/usage"/*.json
    printf '{"rateLimitType":"seven_day_%s","utilization":1,"resetsAt":%s,"observed_at":%s,"status":"rejected"}\n' \
        "$1" "$(( $(date +%s) + 86400 ))" "$(date +%s)" \
        > "$FLEET_STATE_DIR/usage/seven_day_$1.rejected.json"
}

# $1 = repo, $2 = number, $3 = JSON label list; the rest are env overrides.
tick() {
    local repo="$1" number="$2" labels="$3"
    shift 3
    rm -f "$FLEET_STATE_DIR/dispatch"/*.json
    rm -rf "$FLEET_STATE_DIR/target-dispatch-counts"
    : > "$SEND_LOG"
    : > "$GH_LOG"
    printf '{"candidate_prs":[{"number":%s,"repo":"%s","labels":%s,"review_class":"opus","headRefOid":"one","baseRefName":"master","review_since":1000}]}\n' \
        "$number" "$repo" "$labels" > "$FLEET_STATE_DIR/projections/sonnet-reviewer.json"
    if [[ "$number" == 503 ]]; then
        local projection="$FLEET_STATE_DIR/projections/sonnet-reviewer.json"
        jq '.candidate_prs[0].updatedAt = "2026-11-18T00:00:00Z"' "$projection" > "$projection.tmp"
        mv "$projection.tmp" "$projection"
    fi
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

echo "T6: a Claude-only host waits, whatever cooldown an earlier config left"
out=$(tick engine 501 "$CLAUDE" FLEET_RUNTIMES=claude)
assert_absent "$out" "dispatching " "the review does not launch"
assert_contains "$out" "codex unavailable on this host" "the hold names the missing runtime"
assert_eq "$(count "$LABEL" < "$GH_LOG")" "0" "no label write"

echo "T7: the fallback reads the gate of the model the review runs at"
close_family sonnet
out=$(tick engine 501 "$CLAUDE")
assert_contains "$out" "class=opus $NOTE target=review:engine:501] runtime=claude" \
    "an opus review launches while only the lane's sonnet window is spent"
assert_eq "$(count "$LABEL" < "$GH_LOG")" "1" "one label write"
close_family opus
out=$(tick engine 501 "$CLAUDE")
assert_absent "$out" "dispatching " "an opus review waits while the opus window is spent"
assert_contains "$out" "codex-cooldown" "the hold names the Codex gate"
assert_eq "$(count "$LABEL" < "$GH_LOG")" "0" "no label write"

echo "T7b: a device decline uses the review model's gate even with Codex open"
open_codex
mkdir -p "$FLEET_STATE_DIR/declined"
printf '2026-11-18T00:00:00Z\nNO-DISPLAY\nsonnet-reviewer\nruntime=codex\ndevice=unavailable\n' \
    > "$FLEET_STATE_DIR/declined/review-engine-503"
close_family sonnet
out=$(tick engine 503 "$CLAUDE")
assert_contains "$out" "review-fallback=codex-device-unavailable target=review:engine:503] runtime=claude" \
    "an available opus model reviews despite the lane's closed sonnet gate"
assert_eq "$(count "$LABEL" < "$GH_LOG")" "1" "the same-provider review is labeled"
close_family opus
out=$(tick engine 503 "$CLAUDE")
assert_absent "$out" "dispatching " "the review waits for opus without retrying Codex"
assert_eq "$(count "$LABEL" < "$GH_LOG")" "0" "no label before launch"

close_codex
echo "T8: a review outside the fallback keeps the lane's gate"
close_family sonnet
out=$(tick engine 501 '[]')
assert_absent "$out" "dispatching " "an unstamped review waits while the lane's window is spent"
assert_contains "$out" "codex-cooldown" "the unstamped hold names the Codex gate"
out=$(tick engine 501 "$CLAUDE" FLEET_CROSS_PROVIDER_REVIEW=0)
assert_absent "$out" "dispatching " "with the knob at 0 the review waits as well"
assert_contains "$out" "codex-cooldown" "the knob-off hold names the Codex gate"

echo "T9: final live admission reads the claimed head and its short checks"
export FLEET_TEST_HOST=mac FLEET_CLAIM_NO_SLEEP=1 FLEET_CHECKS_RED_NOW=1300
export FLEET_CLAIMS_DIR="$TMPROOT/claims" FLEET_HEARTBEATS_DIR="$TMPROOT/heartbeats"
mkdir -p "$FLEET_CLAIMS_DIR" "$FLEET_HEARTBEATS_DIR"
rm -f "$BIN/fleet-claim" "$FLEET_STATE_DIR/usage"/*.json
export PATH="$BIN:$SCRIPT_DIR:$PATH"
cat > "$BIN/gh" <<'GHEOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$GH_LOG"
label='{"name":"fleet:reviewing-mac-pool-1"}'
case "$*" in
    "issue view 501 "*) echo '{"state":"OPEN","labels":[],"body":""}' ;;
    "issue edit 501 "*) exit 0 ;;
    "api repos/jakildev/IrredenEngine/issues/501/labels --method POST "*) echo "[$label]" ;;
    "api repos/jakildev/IrredenEngine/issues/501/labels?per_page=100 --paginate --slurp")
        echo "[[$label]]" ;;
    "api repos/jakildev/IrredenEngine/issues/501/comments?per_page=100 --paginate") echo '[]' ;;
    "api repos/jakildev/IrredenEngine/pulls/501")
        [[ "$LIVE" != unread ]] || exit 1
        head=one
        [[ "$LIVE" != push ]] || head=two
        printf '{"state":"open","draft":false,"mergeable":true,"labels":[%s],"head":{"sha":"%s"},"base":{"ref":"master"}}\n' "$label" "$head" ;;
    "api repos/jakildev/IrredenEngine/commits/one/check-runs?per_page=100")
        case "$LIVE" in
            red) echo '{"check_runs":[{"id":1,"name":"whitespace","status":"completed","conclusion":"failure"}]}' ;;
            outage) exit 1 ;;
            *) echo '{"check_runs":[]}' ;;
        esac ;;
    *) exit 99 ;;
esac
GHEOF
open_codex
for live in push unread red waiting outage; do
    now=1300
    [[ "$live" != waiting ]] || now=1299
    out=$(tick engine 501 '[]' LIVE="$live" FLEET_CHECKS_RED_NOW="$now")
    if [[ "$live" == outage ]]; then
        assert_contains "$(<"$SEND_LOG")" "target=review:engine:501" "unread checks at expiry launch"
    else
        assert_absent "$out" "dispatching " "$live prevents a stale review launch"
        assert_contains "$(<"$GH_LOG")" "--remove-label fleet:reviewing-mac-pool-1" "$live releases"
    fi
done

summarize "review fallback dispatcher tests"
