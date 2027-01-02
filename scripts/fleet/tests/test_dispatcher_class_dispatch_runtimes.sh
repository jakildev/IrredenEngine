#!/usr/bin/env bash
# Tests for fleet-dispatcher's provider routing and capture admission:
#   - a pinned or hashed target reaches the wrapper with its provider and class
#   - the launch-boundary gate retests the model the route picked
#   - a closed provider gate moves unpinned work over and holds pinned work
#   - a performance capture blocks or releases a claim without losing the edge

set -euo pipefail
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_class_dispatch.sh
source "$(dirname "$0")/lib_class_dispatch.sh"

stub_gh

echo "T36: a Codex pin launches only after claim, with its actual model"
cat > "$STUB_BIN/codex" <<'EOF'
#!/usr/bin/env bash
echo "test stub must never launch a model" >&2
exit 99
EOF
chmod +x "$STUB_BIN/codex"
# Native-Windows Python starts only a real executable by name, so the
# dispatcher's lookup is pointed at the stub.
export FLEET_CODEX_BIN="$STUB_BIN/codex"
export FLEET_RUNTIMES=claude,codex
write_slice worker '{"tasks_open":[{"issue":"#910","model":"fable","owner":"free","blocked":false,"labels":["fleet:runtime-codex"]}]}'
out=$(tick worker 1)
assert_contains "$(cat "$SEND_LOG")" "gpt-6.3-astra xhigh worker" "Astra receives design-class work"
assert_contains "$(cat "$SEND_LOG")" "target=task:engine:910 codex fable" "target, provider and class reach wrapper"
assert_contains "$(<"$FLEET_STATE_DIR/dispatch/pane-1.json")" '"launch_class":"fable"' \
    "record stamps the class the wrapper's argv asserts"
assert_contains "$(cat "$FLEET_CLAIM_LOG")" "claim 910" "concrete job claimed first"

echo "T36b: launch-boundary retest uses the routed Claude model"
RETEST_NOW=2000000000
mkdir -p "$FLEET_STATE_DIR/usage"
printf '{"rateLimitType":"seven_day_opus","utilization":1,"resetsAt":%s,"observed_at":%s,"status":"rejected"}\n' \
    "$((RETEST_NOW + 86400))" "$((RETEST_NOW - 21601))" \
    > "$FLEET_STATE_DIR/usage/seven_day_opus.rejected.json"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":3074,"repo":"engine","labels":["fleet:author-codex"],"review_class":"opus"}]}'
out=$(tick sonnet-reviewer 1 FLEET_USAGE_NOW="$RETEST_NOW")
assert_contains "$(cat "$SEND_LOG")" 'claude-opus-4-8\[1m\]' \
    "review class routing selects the Opus model"
assert_contains "$out" "stamp=opus class=opus target=review:engine:3074" \
    "review dispatch names the stamp it read and the class it runs"
assert_contains "$(<"$FLEET_STATE_DIR/dispatch/pane-1.json")" \
    '"usage_retest_record":"seven_day_opus.rejected.json"' \
    "the launch-boundary gate acquires the routed model's retest"
rm -f "$FLEET_STATE_DIR/usage/seven_day_opus.rejected.json"
rm -rf "$FLEET_STATE_DIR/usage/.retest"

echo "T36b.1: empty fleet-up overrides preserve the alias model for routing"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":3074,"repo":"engine","labels":["fleet:author-codex"],"review_class":"opus"}]}'
out=$(tick sonnet-reviewer 1 FLEET_ENV_OVERRIDES=)
assert_contains "$(cat "$SEND_LOG")" 'opus\[1m\]' \
    "empty fleet-up overrides route reviews with the Opus alias"
assert_contains "$out" "stamp=opus class=opus target=review:engine:3074" \
    "empty fleet-up overrides still dispatch the stamped review"

echo "T36c: account retest on a Claude-only host claims only the launched target"
unset FLEET_RUNTIMES
printf '{"rateLimitType":"seven_day","utilization":1,"resetsAt":%s,"observed_at":%s,"status":"rejected"}\n' \
    "$((RETEST_NOW + 86400))" "$((RETEST_NOW - 21601))" \
    > "$FLEET_STATE_DIR/usage/seven_day.rejected.json"
GITHUB_NOW=$(date +%s)
for pool in core graphql; do
    printf '{"identity":"user","rateLimitType":"github_%s","utilization":0.1,"observed_at":%s,"resetsAt":%s}\n' \
        "$pool" "$GITHUB_NOW" "$((GITHUB_NOW + 3600))" \
        > "$FLEET_STATE_DIR/usage/github-user-$pool.json"
done
write_slice worker '{"tasks_open":[
  {"issue":"#10","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"},
  {"issue":"#11","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
: > "$FLEET_CLAIM_LOG"; : > "$FLEET_CLAIM_ENV_LOG"; : > "$SEND_LOG"
: > "$FLEET_STATE_DIR/triggers/worker"
out=$(FLEET_USAGE_NOW="$RETEST_NOW" FLEET_DISPATCHER_TEST_USAGE_GATE_OPEN=1 \
    "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
assert_eq "$(grep -c '^claim ' "$FLEET_CLAIM_LOG")" "1" \
    "account retest takes one target claim"
assert_eq "$(count_dispatches "$out")" "1" \
    "account retest launches exactly one pane"
assert_contains "$(<"$FLEET_STATE_DIR/dispatch/pane-1.json")" \
    '"usage_retest_record":"seven_day.rejected.json"' \
    "the launched pane owns the account retest lease"
rm -f "$FLEET_STATE_DIR/usage/seven_day.rejected.json"
rm -f "$FLEET_STATE_DIR/usage/github-user-core.json" \
    "$FLEET_STATE_DIR/usage/github-user-graphql.json"
rm -rf "$FLEET_STATE_DIR/usage/.retest"
export FLEET_RUNTIMES=claude,codex
write_slice worker '{"tasks_open":[{"issue":"#910","model":"fable","owner":"free","blocked":false,"labels":["fleet:runtime-codex"]}]}'

echo "T37: Codex cooldown preserves the trigger without taking a claim"
mkdir -p "$FLEET_STATE_DIR/runtime-cooldown"
printf '{"until":9999999999}' > "$FLEET_STATE_DIR/runtime-cooldown/codex.json"
out=$(tick worker 1)
[[ ! -s "$SEND_LOG" && ! -s "$FLEET_CLAIM_LOG" && -f "$FLEET_STATE_DIR/triggers/worker" ]]     && ok "unavailable provider neither claims nor consumes the edge"     || bad "cooldown lost the trigger or claimed work"

echo "T37b: a quota-blocked class yields to available work on the other provider"
write_slice worker '{"tasks_open":[{"issue":"#910","model":"fable","owner":"free","blocked":false,"labels":["fleet:runtime-codex"]},{"issue":"#911","model":"sonnet","owner":"free","blocked":false,"labels":["fleet:runtime-claude"]}]}'
out=$(tick worker 1)
assert_contains "$(cat "$SEND_LOG")" "target=task:engine:911 claude sonnet" "Codex quota does not starve Claude work"
write_slice worker '{"tasks_open":[{"issue":"#910","model":"fable","owner":"free","blocked":false,"labels":["fleet:runtime-codex"]}]}'
rm -f "$FLEET_STATE_DIR/runtime-cooldown/codex.json"

echo "T38: Claude-only mixed-fleet host honors a Codex pin"
export FLEET_RUNTIMES=claude
out=$(tick worker 1)
[[ ! -s "$SEND_LOG" && ! -s "$FLEET_CLAIM_LOG" ]]     && ok "pin is not silently replaced by Claude" || bad "pin bypassed"
unset FLEET_RUNTIMES

echo "T39: a closed Claude gate moves an unfixed Claude-hashed target to Codex"
# task:engine:5858 and review:engine:5860 hash to Claude; the open-gate
# control below proves it. The account window is fresh (no retest), and the
# GitHub pools are healthy, so only the Claude gate is closed.
export FLEET_RUNTIMES=claude,codex
GATE_NOW=$(date +%s)
mkdir -p "$FLEET_STATE_DIR/usage"
printf '{"rateLimitType":"seven_day","utilization":1,"resetsAt":%s,"observed_at":%s,"status":"rejected"}\n' \
    "$((GATE_NOW + 3 * 86400))" "$GATE_NOW" > "$FLEET_STATE_DIR/usage/seven_day.rejected.json"
for pool in core graphql; do
    printf '{"identity":"user","rateLimitType":"github_%s","utilization":0.1,"observed_at":%s,"resetsAt":%s}\n' \
        "$pool" "$GATE_NOW" "$((GATE_NOW + 3600))" \
        > "$FLEET_STATE_DIR/usage/github-user-$pool.json"
done
CLAUDE_HASHED_TASK='{"tasks_open":[{"issue":"#5858","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"}],"feedback_prs":[],"needs_plan":[]}'
write_slice worker "$CLAUDE_HASHED_TASK"
out=$(tick worker 1 FLEET_DISPATCHER_TEST_USAGE_GATE_OPEN=1)
assert_contains "$out" "target=task:engine:5858] runtime=codex" \
    "the Claude-hashed task launches on Codex while the Claude gate is closed"
assert_contains "$(cat "$FLEET_CLAIM_LOG")" "claim 5858 pool-1" "the task is claimed before launch"
assert_contains "$(cat "$SEND_LOG")" "target=task:engine:5858 codex opus" \
    "target, provider and class reach the wrapper"
assert_absent "$out" "claude-quota-closed" "the fall-over is not recorded as a quota wait"

echo "T39b: a fleet:runtime-claude pin still waits at the closed gate"
write_slice worker '{"tasks_open":[{"issue":"#5858","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine","labels":["fleet:runtime-claude"]}],"feedback_prs":[],"needs_plan":[]}'
out=$(tick worker 1 FLEET_DISPATCHER_TEST_USAGE_GATE_OPEN=1)
assert_eq "$(count_dispatches "$out")" "0" "the pinned task does not launch"
[[ ! -s "$SEND_LOG" && ! -s "$FLEET_CLAIM_LOG" ]] \
    && ok "the pinned task is neither claimed nor sent" || bad "the pin was claimed or sent"
assert_contains "$out" "claude-quota-closed" "the pinned wait is recorded as a quota wait"

echo "T39c: a non-worker lane falls over too"
write_slice sonnet-reviewer '{"candidate_prs":[{"number":5860,"repo":"engine","labels":[]}]}'
out=$(tick sonnet-reviewer 1 FLEET_DISPATCHER_TEST_USAGE_GATE_OPEN=1)
assert_contains "$out" "target=review:engine:5860] runtime=codex" \
    "an unstamped review hashed to Claude launches on Codex"

echo "T39d: with the gate open the same task routes to Claude again"
rm -f "$FLEET_STATE_DIR/usage/seven_day.rejected.json"
write_slice worker "$CLAUDE_HASHED_TASK"
out=$(tick worker 1 FLEET_DISPATCHER_TEST_USAGE_GATE_OPEN=1)
assert_contains "$out" "target=task:engine:5858] runtime=claude" \
    "the open gate restores the hashed provider"
rm -f "$FLEET_STATE_DIR/usage/github-user-core.json" \
    "$FLEET_STATE_DIR/usage/github-user-graphql.json"
unset FLEET_RUNTIMES

echo "T40: capture admission preserves the trigger and releases a raced pre-claim"
write_slice worker '{"tasks_open":[{"issue":"#920","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"}],"feedback_prs":[],"needs_plan":[]}'
rm -f "$FLEET_STATE_DIR/perf-capture-active.json"
: > "$FLEET_CLAIM_LOG"; : > "$SEND_LOG"; : > "$FLEET_STATE_DIR/triggers/worker"
out=$(STUB_CAPTURE_ON_CLAIM=1 tick worker 1)
assert_contains "$(cat "$FLEET_CLAIM_LOG")" "claim 920 pool-1" \
    "the forced interleaving lets assignment win before capture publication"
assert_contains "$(cat "$FLEET_CLAIM_LOG")" "release 920" \
    "the capture recheck releases the assignment it cannot launch"
[[ ! -s "$SEND_LOG" && -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && ok "capture winner sends no model and keeps the trigger" \
    || bad "capture winner consumed the trigger or launched a model"
rm -f "$FLEET_STATE_DIR/perf-capture-active.json"

echo "T40b: a published capture gate prevents assignment"
: > "$FLEET_CLAIM_LOG"; : > "$SEND_LOG"; : > "$FLEET_STATE_DIR/triggers/worker"
printf '{"pid":%s}\n' "$$" > "$FLEET_STATE_DIR/perf-capture-active.json"
out=$(tick worker 1)
[[ ! -s "$FLEET_CLAIM_LOG" && ! -s "$SEND_LOG" && -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && ok "capture gate blocks before claim and preserves the edge" \
    || bad "published capture gate claimed, launched, or consumed the edge"
rm -f "$FLEET_STATE_DIR/perf-capture-active.json"

echo "T40c: a capture lock race preserves a pinned resume"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json
: > "$FLEET_CLAIM_LOG"; : > "$SEND_LOG"; : > "$FLEET_STATE_DIR/triggers/worker"
write_slice worker "$OWNED_SLICE"
printf '{"task":"#10","role":"worker"}\n' > "$FLEET_RESERVATIONS_DIR/pool-2.json"
ADMISSION_LOCK="$FLEET_STATE_DIR/dispatch-admission.lock.d"
bash -c 'source "$1"; fleet_pid_lock_acquire "$2" "$3"' \
    capture-lock "$SCRIPT_DIR/fleet-common.sh" "$ADMISSION_LOCK" "$$"
ADMISSION_TOKEN=$(cat "$ADMISSION_LOCK/token")
out=$(STUB_RESERVATION_ROLE=worker tick worker 1)
[[ -f "$FLEET_RESERVATIONS_DIR/pool-2.json" && ! -s "$SEND_LOG" ]] \
    && ok "capture lock contention keeps the pinned session and sends no model" \
    || bad "capture lock contention abandoned the pin or launched a model"
assert_absent "$(cat "$FLEET_CLAIM_LOG")" "abandon" \
    "a transient capture race does not abandon pinned work"
bash -c 'source "$1"; fleet_pid_lock_release "$2" "$3"' \
    capture-unlock "$SCRIPT_DIR/fleet-common.sh" "$ADMISSION_LOCK" "$ADMISSION_TOKEN"
rm -f "$FLEET_RESERVATIONS_DIR/pool-2.json"

summarize "fleet-dispatcher provider-routing tests"
