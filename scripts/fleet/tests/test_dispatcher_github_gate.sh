#!/usr/bin/env bash
# Tests for fleet-dispatcher's GitHub API quota gate.
#
# Mirrors test_dispatcher_usage_gate.sh's harness against the three
# github_{core,graphql,search} entries in BUILTIN_PER_TYPE_DEFAULTS.
# fleet-state-scout's sample_github_rate_limit() is the writer in
# production; this test drops the fixture files directly so it exercises
# only the dispatcher's evaluator, same as the Anthropic-side suite does.
# test_scout_github_gate.sh drives the real sampler into this evaluator.
#
# Covers:
#   - github_graphql at 92% (>= 90% default) => closed
#   - github_search at 100% => open (threshold 1.01, surface-only, never gates)
#   - github_core below its 90% default => open with util reported
#   - a github pool past resetsAt + grace => ignored (open)
#   - github and five_hour observations coexist without cross-perturbing
#     each other's evaluation (worst-of picks whichever actually breaches)
#   - a github-graphql.rejected.json refusal latch closes the gate beside a
#     healthy github-graphql.json, and stops gating past resetsAt + grace
#   - the line after a closure on github_core's measured use: both numbers, the
#     sample that closed the gate, when there is no line, a count that fails

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_assert.sh"
source "$(dirname "$0")/lib_hermetic.sh"
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"

if [[ ! -x "$DISPATCHER" ]]; then
    echo "test setup: fleet-dispatcher not found at $DISPATCHER" >&2
    exit 1
fi

TMPROOT=""

cleanup() {
    [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"
}
trap cleanup EXIT

assert_starts_with() {
    local actual="$1" prefix="$2" msg="$3"
    if [[ "$actual" == "$prefix"* ]]; then
        PASS=$((PASS + 1))
        echo "  ok: $msg"
    else
        FAIL=$((FAIL + 1))
        echo "  FAIL: $msg"
        echo "        expected prefix: $prefix"
        echo "        actual:          $actual"
    fi
}

TMPROOT=$(mktemp -d)
export FLEET_STATE_DIR="$TMPROOT/state"
mkdir -p "$FLEET_STATE_DIR/usage"

# Isolate from the operator's ~/.fleet/fleet-up.conf, same rationale as
# test_dispatcher_usage_gate.sh's T-setup: a host-level per-type override
# would clobber this suite's baked-default assertions.
export FLEET_CONF=/dev/null
for _v in $(compgen -A variable | grep '^FLEET_DISPATCHER_USAGE_GATE' || true); do
    unset "$_v"
done
unset _v

NOW=$(date +%s)
FUTURE_RESET=$((NOW + 3600))

healthy_github() {
    for pool in core graphql; do
        printf '{"identity":"user","rateLimitType":"github_%s","utilization":0.1,"observed_at":%s,"resetsAt":%s}\n' \
            "$pool" "$NOW" "$FUTURE_RESET" > "$FLEET_STATE_DIR/usage/github-user-$pool.json"
    done
}
healthy_github

echo "T1: github_graphql at 92% (>= builtin 90%) => closed"
printf '{"identity":"user","rateLimitType":"github_graphql","utilization":0.92,"resetsAt":%s,"observed_at":%s,"limit":5000,"remaining":400}\n' \
    "$FUTURE_RESET" "$NOW" > "$FLEET_STATE_DIR/usage/github-graphql.json"
out=$("$DISPATCHER" --gate-status)
assert_starts_with "$out" "closed:github_graphql[user] util=92%" "github_graphql trips default 90% threshold"
rm -f "$FLEET_STATE_DIR/usage/github-graphql.json"

echo "T2: github_search at 100% (threshold 1.01, surface-only) => open"
printf '{"identity":"user","rateLimitType":"github_search","utilization":1.0,"resetsAt":%s,"observed_at":%s,"limit":30,"remaining":0}\n' \
    "$FUTURE_RESET" "$NOW" > "$FLEET_STATE_DIR/usage/github-search.json"
out=$("$DISPATCHER" --gate-status)
assert_starts_with "$out" "open" "github_search never gates even at 100%"
rm -f "$FLEET_STATE_DIR/usage/github-search.json"

echo "T3: github_core at 60% (< builtin 90%) => open with util reported"
printf '{"identity":"user","rateLimitType":"github_core","utilization":0.60,"resetsAt":%s,"observed_at":%s,"limit":5000,"remaining":2000}\n' \
    "$FUTURE_RESET" "$NOW" > "$FLEET_STATE_DIR/usage/github-core.json"
out=$("$DISPATCHER" --gate-status)
assert_starts_with "$out" "open" "below-threshold github_core reports util"
rm -f "$FLEET_STATE_DIR/usage/github-core.json"

echo "T4: github_graphql past resetsAt + grace => ignored (open)"
PAST_RESET=$((NOW - 7200))
printf '{"identity":"user","rateLimitType":"github_graphql","utilization":0.99,"resetsAt":%s,"observed_at":%s,"limit":5000,"remaining":10}\n' \
    "$PAST_RESET" "$NOW" > "$FLEET_STATE_DIR/usage/github-graphql.json"
out=$("$DISPATCHER" --gate-status)
assert_starts_with "$out" "open" "expired github window ignored"
rm -f "$FLEET_STATE_DIR/usage/github-graphql.json"

echo "T5: github_core override via per-type env var"
printf '{"identity":"user","rateLimitType":"github_core","utilization":0.60,"resetsAt":%s,"observed_at":%s,"limit":5000,"remaining":2000}\n' \
    "$FUTURE_RESET" "$NOW" > "$FLEET_STATE_DIR/usage/github-core.json"
out=$(FLEET_DISPATCHER_USAGE_GATE_GITHUB_CORE=0.50 "$DISPATCHER" --gate-status)
assert_starts_with "$out" "closed:github_core[user] util=60%" "per-type override applies to github pools"
rm -f "$FLEET_STATE_DIR/usage/github-core.json"

echo "T6: github and Anthropic observations coexist — worst-of wins"
printf '{"identity":"user","rateLimitType":"github_graphql","utilization":0.70,"resetsAt":%s,"observed_at":%s,"limit":5000,"remaining":1500}\n' \
    "$FUTURE_RESET" "$NOW" > "$FLEET_STATE_DIR/usage/github-graphql.json"
printf '{"rateLimitType":"five_hour","utilization":0.85,"resetsAt":%s,"observed_at":%s}\n' \
    "$FUTURE_RESET" "$NOW" > "$FLEET_STATE_DIR/usage/five_hour.json"
out=$("$DISPATCHER" --gate-status)
assert_starts_with "$out" "closed:five_hour util=85%" "five_hour breach wins when github pool is under its own threshold"
rm -f "$FLEET_STATE_DIR/usage/github-graphql.json" "$FLEET_STATE_DIR/usage/five_hour.json"

echo "T7: refusal latch beside a healthy self-report => closed, REJECTED"
# The GraphQL self-report can read 22% while the limiter refuses real calls;
# the refusal latch (fleet_gh_fallback.latch_refusal) is its own file, so the
# healthy reading cannot re-open the gate.
printf '{"identity":"user","rateLimitType":"github_graphql","utilization":0.22,"resetsAt":%s,"observed_at":%s,"limit":5000,"remaining":3900}\n' \
    "$FUTURE_RESET" "$NOW" > "$FLEET_STATE_DIR/usage/github-graphql.json"
printf '{"identity":"user","rateLimitType":"github_graphql","status":"rejected","utilization":1.0,"observed_at":%s,"resetsAt":%s,"reason":"gh pr list: GraphQL: API rate limit already exceeded for user ID 1."}\n' \
    "$NOW" "$FUTURE_RESET" > "$FLEET_STATE_DIR/usage/github-graphql.rejected.json"
out=$("$DISPATCHER" --gate-status)
if [[ "$out" == "closed:github_graphql[user] rejected" ]]; then
    PASS=$((PASS + 1)); echo "  ok: refusal latch closes the gate despite a 22% self-report"
else
    FAIL=$((FAIL + 1)); echo "  FAIL: refusal latch closes the gate despite a 22% self-report"
    echo "        actual: $out"
fi

echo "T8: refusal latch past resetsAt + grace => ignored (open)"
printf '{"identity":"user","rateLimitType":"github_graphql","status":"rejected","utilization":1.0,"observed_at":%s,"resetsAt":%s,"reason":"x"}\n' \
    "$((NOW - 7200))" "$((NOW - 3600))" > "$FLEET_STATE_DIR/usage/github-graphql.rejected.json"
out=$("$DISPATCHER" --gate-status)
assert_starts_with "$out" "open" "expired refusal latch no longer gates"
rm -f "$FLEET_STATE_DIR/usage/github-graphql.json" "$FLEET_STATE_DIR/usage/github-graphql.rejected.json"

# --- The line after a closure on the pane identity's core use ----------------
# These drive the dispatcher's own transition (usage_gate_open), not the
# evaluator alone; the line goes to the log on stderr.
hermetic_poison_gh_env "$TMPROOT"
REAL_PYTHON=$(command -v python3)
export REAL_PYTHON TMPROOT
STUB_BIN="$TMPROOT/bin"
mkdir -p "$STUB_BIN" "$TMPROOT/home"
for _stub in tmux pgrep fleet-claim gh; do
    printf '#!/usr/bin/env bash\nexit 1\n' > "$STUB_BIN/$_stub"
done
# The real interpreter, failing at the two seams FAULT names.
cat > "$STUB_BIN/python3" <<'EOF'
#!/usr/bin/env bash
if [[ "${1:-}" == */fleet_github.py && "${2:-}" == attempts ]]; then
    printf 'x\n' >> "$TMPROOT/counted"
    case "${FAULT:-}" in
        count-fails) exit 1 ;;
        count-hangs) exec sleep 30 ;;
    esac
fi
if [[ "${FLEET_USAGE_HANDOVER:-}" == 1 && "${1:-}" == - ]]; then
    case "${FAULT:-}" in
        new-window) "$REAL_PYTHON" "$@"; rc=$?
            cp "$TMPROOT/next-sample" "$FLEET_STATE_DIR/usage/github-user-core.json"; exit "$rc" ;;
        no-handover) "$REAL_PYTHON" "$@" | sed -n 1p; exit 0 ;;
        torn-handover) "$REAL_PYTHON" "$@" | cut -c 1-60; exit 0 ;;
    esac
fi
exec "$REAL_PYTHON" "$@"
EOF
chmod +x "$STUB_BIN"/*

case_number=0
fresh_case() {  # an empty event root and a healthy state directory of its own
    case_number=$((case_number + 1))
    NOW=$(date +%s)
    FUTURE_RESET=$((NOW + 1200))
    EVENTS="$TMPROOT/events-$case_number"
    export FLEET_STATE_DIR="$TMPROOT/state-$case_number"
    mkdir -p "$EVENTS" "$FLEET_STATE_DIR/usage"
    healthy_github
}
core_sample() {  # core_sample <path> <remaining> <observed> <reset>
    printf '{"identity":"user","rateLimitType":"github_core","utilization":0.%02d,"limit":5000,"remaining":%s,"observed_at":%s,"resetsAt":%s}\n' \
        "$(( (5000 - $2) / 50 ))" "$2" "$3" "$4" > "$1"
}
attempts() {  # attempts <count> <worktree> <seconds ago>: events as the launcher records them
    "$REAL_PYTHON" - "$SCRIPT_DIR" "$EVENTS" "$@" <<'PY'
import sys
import time
sys.path.insert(0, sys.argv[1])
import fleet_github
env = {"FLEET_GH_EVENT_ROOT": sys.argv[2], "FLEET_ROLE": "worker", "FLEET_GH_IDENTITY": "user",
       "FLEET_ASSIGNED_WORKTREE": "/clone/" + sys.argv[4]}
for _ in range(int(sys.argv[3])):
    fleet_github.record(["api", "repos/o/r"], env, now=time.time() - int(sys.argv[5]))
PY
}
transition() {  # transition <ticks> [NAME=value...]: the dispatcher log of that many ticks
    local ticks="$1"; shift
    : > "$TMPROOT/counted"
    env HOME="$TMPROOT/home" PATH="$STUB_BIN:$PATH" FLEET_GH_EVENT_ROOT="$EVENTS" \
        FLEET_RUNTIMES=claude,codex FLEET_LOAD_AVG=0 FLEET_ALERTS_DIR="$TMPROOT/alerts" \
        FLEET_DISPATCHER_TEST_USAGE_GATE_OPEN=1 "$@" \
        "$DISPATCHER" --dispatch-role worker "$ticks" 2>&1 >/dev/null | tr -d '\r'
}
budget_lines() { grep -F "] github_core[user] budget: " <<< "$1" || true; }
# "<closures logged>:<budget lines logged>"
tally() {
    printf '%s:%s' "$(grep -cF "] usage gate closed:" <<< "$1" || true)" \
        "$(grep -cF "] github_core[user] budget: " <<< "$1" || true)"
}
counted() { grep -c x "$TMPROOT/counted" || true; }
utc() {
    "$REAL_PYTHON" -c 'import sys, time
print(time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(int(sys.argv[1]))))' "$1" | tr -d '\r'
}

echo "T9: the spend is on this host => both numbers and the worktree"
fresh_case
LIVE="$FLEET_STATE_DIR/usage/github-user-core.json"
core_sample "$LIVE" 400 "$NOW" "$FUTURE_RESET"
attempts 30 pool-3 600; attempts 4 pool-1 600; attempts 7 pool-9 3000
out=$(transition 1)
line=$(budget_lines "$out")
assert_contains "$out" "usage gate closed:github_core[user] util=92%; deferring all dispatches" \
    "the closure line is unchanged"
assert_contains "$line" "$(utc $((FUTURE_RESET - 3600))) to $(utc "$NOW"): " "the sample's own window"
assert_contains "$line" "the limiter counted 4600 of 5000 requests" "the limiter's number, in requests"
assert_contains "$line" "this host recorded 34 gh command attempts" \
    "this host's number, in attempts, inside the window only"
assert_contains "$line" "most from worktree pool-3 (30)" "the worktree with the most"

echo "T10: the spend is elsewhere, and the one attempt here never launched"
fresh_case
core_sample "$FLEET_STATE_DIR/usage/github-user-core.json" 400 "$((NOW + 2))" "$FUTURE_RESET"
"$REAL_PYTHON" - "$SCRIPT_DIR" "$EVENTS" <<'PY'
import sys
sys.path.insert(0, sys.argv[1])
import fleet_github


def stop():
    raise KeyError("stop")


env = {"FLEET_GH_IDENTITY": "user", "FLEET_GH_EVENT_ROOT": sys.argv[2]}
fleet_github.resolve = lambda *_: fleet_github.Resolution(["gh"], True, True)
try:
    fleet_github.run(["api", "repos/o/r"], env=env, before_launch=stop)
except KeyError:
    pass
PY
sleep 2
line=$(budget_lines "$(transition 1)")
assert_contains "$line" "counted 4600 of 5000 requests; this host recorded 1 gh command attempts" \
    "4600 requests beside one attempt"
assert_contains "$line" "one attempt can be zero, one or many requests" \
    "the line never calls an attempt a request"

echo "T11: a window written before the line never explains the old closure"
fresh_case
LIVE="$FLEET_STATE_DIR/usage/github-user-core.json"
core_sample "$LIVE" 400 "$NOW" "$FUTURE_RESET"
core_sample "$TMPROOT/next-sample" 4990 "$NOW" "$((NOW + 3590))"
attempts 5 pool-3 600
line=$(budget_lines "$(transition 1 FAULT=new-window)")
assert_contains "$(<"$LIVE")" '"remaining":4990' "the sample was replaced"
assert_contains "$line" \
    "$(utc $((FUTURE_RESET - 3600))) to $(utc "$NOW"): the limiter counted 4600 of 5000 requests" \
    "the old window and its use"
assert_contains "$line" "recorded 5 gh command attempts" "the old window's attempts"

echo "T12: the sample that breached is described, whichever file holds it"
fresh_case
core_sample "$FLEET_STATE_DIR/usage/github-core.json" 250 "$((NOW - 120))" "$FUTURE_RESET"
assert_contains "$(budget_lines "$(transition 1)")" "counted 4750 of 5000 requests" \
    "a legacy file beside a fresh qualified one"
core_sample "$FLEET_STATE_DIR/usage/github-user-core.json" 400 "$NOW" "$FUTURE_RESET"
assert_contains "$(budget_lines "$(transition 1)")" "counted 4600 of 5000 requests" \
    "both breach: the one observed last"

echo "T13: a closure on anything else gets no line"
fresh_case
rm -f "$FLEET_STATE_DIR/usage/github-user-core.json"
assert_eq "$(tally "$(transition 1)")" "1:0" "missing or stale"
fresh_case
printf '{"identity":"user","status":"rejected","utilization":1.0,"observed_at":%s,"resetsAt":%s}\n' \
    "$NOW" "$FUTURE_RESET" > "$FLEET_STATE_DIR/usage/github-user-core.rejected.json"
assert_eq "$(tally "$(transition 1)")" "1:0" "rejected"
fresh_case
printf '{"identity":"user","utilization":0.95,"observed_at":%s,"resetsAt":%s}\n' \
    "$NOW" "$FUTURE_RESET" > "$FLEET_STATE_DIR/usage/github-user-graphql.json"
assert_eq "$(tally "$(transition 1)")" "1:0" "GraphQL alone"

echo "T14: one line for each logged closure"
fresh_case
core_sample "$FLEET_STATE_DIR/usage/github-user-core.json" 400 "$NOW" "$FUTURE_RESET"
assert_eq "$(tally "$(transition 4)"):$(counted)" "1:1:1" "closed over four ticks: one line, one read"
core_sample "$TMPROOT/closed-sample" 400 "$NOW" "$FUTURE_RESET"
core_sample "$TMPROOT/open-sample" 4900 "$NOW" "$FUTURE_RESET"
cat > "$TMPROOT/hook" <<'EOF'
#!/usr/bin/env bash
case "$1" in 2) from=open-sample ;; *) from=closed-sample ;; esac
cp "$TMPROOT/$from" "$FLEET_STATE_DIR/usage/github-user-core.json"
EOF
chmod +x "$TMPROOT/hook"
out=$(transition 3 FLEET_DISPATCHER_TEST_TICK_HOOK="$TMPROOT/hook")
assert_contains "$out" "usage gate re-opened" "the gate re-opened between two closures"
assert_eq "$(tally "$out")" "2:2" "closed, re-opened, closed again"

echo "T15: the gate and the tick do not depend on the count"
fresh_case
core_sample "$FLEET_STATE_DIR/usage/github-user-core.json" 400 "$NOW" "$FUTURE_RESET"
for fault in count-fails count-hangs; do
    rc=0
    out=$(transition 2 FAULT="$fault" FLEET_DISPATCHER_CORE_ATTEMPTS_TIMEOUT=1) || rc=$?
    assert_eq "$rc:$(tally "$out")" "0:1:1" "$fault: the closure is logged and the ticks finish"
    assert_contains "$(budget_lines "$out")" "the count of gh command attempts is unavailable" \
        "$fault: the line says so"
done
for fault in no-handover torn-handover; do
    out=$(transition 1 FAULT="$fault")
    assert_eq "$(tally "$out")" "1:1" "$fault: the gate still closes"
    assert_contains "$(budget_lines "$out")" "the reading that closed the gate is unavailable" \
        "$fault: the line says so"
done
out=$(transition 1 FLEET_TIMEOUT_CMD=)
assert_eq "$(tally "$out"):$(counted)" "1:1:0" "no timeout binary: the gate closes, nothing is counted"
assert_contains "$(budget_lines "$out")" "the count of gh command attempts is unavailable" \
    "no timeout binary: the line says so"

attempts 3 pool-3 600
chmod 000 "$EVENTS"
if ls "$EVENTS" >/dev/null 2>&1; then
    echo "  (this user reads a mode-000 directory; test_fleet_github.py covers the case)"
else
    rc=0
    out=$(transition 2) || rc=$?
    assert_eq "$rc:$(tally "$out")" "0:1:1" "unreadable root: the closure is logged and the ticks finish"
    assert_contains "$(budget_lines "$out")" \
        "counted 4600 of 5000 requests; the gh command attempts are unavailable" \
        "unreadable root: the line says so, not zero"
fi
chmod 700 "$EVENTS"

echo "T16: the sample stays inside the dispatcher"
assert_eq "$("$DISPATCHER" --gate-status shared | tr -d '\r')" "closed:github_core[user] util=92%" \
    "--gate-status shared prints one line"
lanes=$(HOME="$TMPROOT/home" PATH="$STUB_BIN:$PATH" "$SCRIPT_DIR/fleet-gate-status" --json \
    | "$REAL_PYTHON" -c 'import json, sys
for lane, gate in sorted(json.load(sys.stdin)["github_lane_gates"].items()):
    print(lane, gate["state"], *sorted(gate), end=";")')
assert_eq "$lanes" "daemon closed identity reasons state;pane closed identity reasons state;" \
    "fleet-gate-status --json keeps each lane's fields"

summarize "dispatcher github gate tests"
