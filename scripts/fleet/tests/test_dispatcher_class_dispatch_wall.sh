#!/usr/bin/env bash
# Tests for how fleet-dispatcher resumes a lane after a usage-wall death:
#   - usage-wall resume (T31b/c): the real wrap + stream on a stub claude that
#     dies at the wall re-arm the lane — from the wrap's exit, and from the
#     dispatcher's exit fold when the launching tick's own consume erased that
#     touch — the tick that finds the reserved pane in its cooldown keeps the
#     trigger, the first open tick resumes it
#   - a wall seen only in the result text (T31d) closes the gate before the
#     re-armed lane can launch the released item again

set -euo pipefail
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_class_dispatch.sh
source "$(dirname "$0")/lib_class_dispatch.sh"

# --- T31b: a usage-wall death mid-task resumes once the gate reopens ---------
# End to end, starting with NO trigger: the dispatcher consumed it at launch.
# The real fleet-dispatch-wrap runs from pool-2's worktree with a stub claude
# that dies at the wall the way the CLI does (a `rejected` rate_limit_event on
# stdout, exit 1), piped through the real fleet-claude-stream; the reservation
# is the kept mid-task claim. The wrap's exit must leave the edge the resume
# needs, the dispatcher must not consume it while pool-2 sits in its cooldown
# and nothing else is claimable, and the first tick after the cooldown must
# launch pool-2 — reserved panes go first — without any scout re-arm.
make_registered_wrap_fixture() {
    local wt="$1"
    mkdir -p "$wt"
    git -C "$wt" init -q
    git -C "$wt" config user.email test@example.invalid
    git -C "$wt" config user.name Test
    printf 'seed\n' > "$wt/seed"
    git -C "$wt" add seed
    git -C "$wt" commit -qm seed
}

echo "T31b: wall death mid-task -> trigger re-armed, held through the cooldown, pool-2 resumed"
WRAP="$SCRIPT_DIR/fleet-dispatch-wrap"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json "$FLEET_STATE_DIR/triggers/worker" \
    "$FLEET_STATE_DIR/rate-limit"/* "$FLEET_STATE_DIR/usage"/*.json
write_slice worker "$OWNED_SLICE"
printf '{"task":"#10","role":"worker"}\n' > "$FLEET_RESERVATIONS_DIR/pool-2.json"
# Control: with no trigger the lane does not fire at all.
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker"*) FAIL=$((FAIL+1)); echo "  FAIL: control: dispatched with no trigger: $out" ;;
    *) PASS=$((PASS+1)); echo "  ok: control: no trigger, no dispatch" ;;
esac
cat > "$STUB_BIN/claude" <<'EOF'
#!/usr/bin/env bash
printf '{"type":"rate_limit_event","rate_limit_info":{"status":"rejected","resetsAt":%s,"rateLimitType":"seven_day"}}\n' "$STUB_RESETS_AT"
printf '{"type":"result","subtype":"success","is_error":true,"api_error_status":429,"result":"You'"'"'ve hit your weekly limit"}\n'
exit 1
EOF
chmod +x "$STUB_BIN/claude"
WT2="$TMPROOT/pool-2"; make_registered_wrap_fixture "$WT2"
( cd "$WT2" && STUB_RESETS_AT=$(( $(date +%s) + 3600 )) PATH="$STUB_BIN:$SCRIPT_DIR:$PATH" \
    "$WRAP" pane-2 sonnet high worker "" live 2>"$TMPROOT/wrap-stderr.log" >/dev/null ) || true
grep -q "usage limit on worker (pane-2, rc=1)" "$TMPROOT/wrap-stderr.log" \
    && { PASS=$((PASS+1)); echo "  ok: the wrap classified the exit as the wall"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: wall not classified: $(cat "$TMPROOT/wrap-stderr.log")"; }
[[ -f "$FLEET_STATE_DIR/rate-limit/pane-2.ts" ]] \
    && { PASS=$((PASS+1)); echo "  ok: pane-2 cooldown marker written"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no pane-2 cooldown marker"; }
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the wall exit re-armed the worker trigger"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no worker trigger after the wall exit"; }
assert_eq "$("$DISPATCHER" --gate-status claude | cut -d' ' -f1)" "closed:seven_day" \
    "the real stream latched the rejection (gate closed)"
# Gate closed + pane cooling down: one tick must neither launch nor consume.
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker"*) FAIL=$((FAIL+1)); echo "  FAIL: launched into the cooldown: $out" ;;
    *) PASS=$((PASS+1)); echo "  ok: nothing launched while pool-2 cools down" ;;
esac
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: trigger kept through the cooldown tick"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: trigger consumed while the reserved pane was held: $out"; }
case "$out" in
    *"reserved pane is held"*) PASS=$((PASS+1)); echo "  ok: the hold is logged" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: hold log line missing: $out" ;;
esac
# The window resets and the cooldown elapses: the next tick resumes pool-2.
rm -f "$FLEET_STATE_DIR/rate-limit/pane-2.ts" "$FLEET_STATE_DIR/usage"/*.json
: > "$SEND_LOG"
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker -> %2"*) PASS=$((PASS+1)); echo "  ok: pool-2 resumed on the first open tick" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: pool-2 not dispatched after the gate opened: $out" ;;
esac
grep -q -- "-t %2 " "$SEND_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: the launch went to pool-2's pane"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no send-keys to %2: $(cat "$SEND_LOG")"; }
rm -f "$FLEET_RESERVATIONS_DIR/pool-2.json" "$FLEET_STATE_DIR/dispatch"/*.json \
    "$FLEET_STATE_DIR/triggers/worker" "$STUB_BIN/claude"

# --- T31c: the launching tick itself erases the wrap's re-arm ----------------
# T31b started the wrap by hand after the dispatch tick had returned. Live, a
# wall death answers within the tick: the tmux stub now runs the real wrap to
# completion inside dispatch_role's send-keys, so the wrap's trigger touch
# lands before that call's own trigger consume and is erased by it. The
# dispatcher's exit fold (cleanup_stale_dispatches, the tick top) is the
# producer that necessarily runs after the launching call returned: it must
# classify the wall from the cooldown marker and re-arm the lane, the
# cooldown tick must hold the trigger, and the first open tick resumes pool-2.
echo "T31c: wall death inside the launching tick -> exit fold re-arms, cooldown holds, pool-2 resumed"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json "$FLEET_STATE_DIR/rate-limit"/* \
    "$FLEET_STATE_DIR/usage"/*.json
write_slice worker "$OWNED_SLICE"
printf '{"task":"#10","role":"worker"}\n' > "$FLEET_RESERVATIONS_DIR/pool-2.json"
cat > "$STUB_BIN/claude" <<'EOF'
#!/usr/bin/env bash
printf '{"type":"rate_limit_event","rate_limit_info":{"status":"rejected","resetsAt":%s,"rateLimitType":"seven_day"}}\n' "$STUB_RESETS_AT"
printf '{"type":"result","subtype":"success","is_error":true,"api_error_status":429,"result":"You'"'"'ve hit your weekly limit"}\n'
exit 1
EOF
chmod +x "$STUB_BIN/claude"
export STUB_WALL_WRAP="$WRAP" STUB_WALL_WT="$WT2" STUB_WALL_PATH="$STUB_BIN:$SCRIPT_DIR:$PATH" \
    STUB_WALL_LOG="$TMPROOT/wrap-stderr-31c.log"
: > "$STUB_WALL_LOG"
: > "$FLEET_STATE_DIR/triggers/worker"
: > "$SEND_LOG"
out=$(STUB_RESERVATION_ROLE=worker STUB_WALL_WRAP_ON_PANE='%2' \
    STUB_RESETS_AT=$(( $(date +%s) + 3600 )) \
    "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker -> %2"*) PASS=$((PASS+1)); echo "  ok: the reserved pane launched" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: pool-2 not dispatched: $out" ;;
esac
grep -q "usage limit on worker (pane-2, rc=1)" "$STUB_WALL_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: the wrap died at the wall inside send-keys"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: wall not classified inside send-keys: $(cat "$STUB_WALL_LOG")"; }
[[ -f "$FLEET_STATE_DIR/rate-limit/pane-2.ts" ]] \
    && { PASS=$((PASS+1)); echo "  ok: pane-2 cooldown marker written"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no pane-2 cooldown marker"; }
# Precondition, not the contract: the launching tick's consume erased the
# wrap's touch, so what follows is exercised on a lane with no edge left.
[[ ! -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the launching tick consumed the wrap's re-arm (the race is live)"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: trigger survived the launching tick; the exit-fold re-arm is untested here: $out"; }
[[ -f "$FLEET_STATE_DIR/dispatch/pane-2.json" ]] \
    && { PASS=$((PASS+1)); echo "  ok: pane-2's dispatch record awaits the exit fold"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no pane-2 dispatch record"; }
# The exit fold: the pane is back at a shell, the marker postdates the launch.
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --complete-dispatches 2>&1 >/dev/null)
case "$out" in
    *"on %2 completed"*"verdict=quota"*) PASS=$((PASS+1)); echo "  ok: the exit fold classified the wall" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: no quota verdict for pane %2: $out" ;;
esac
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the exit fold re-armed the worker trigger"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no worker trigger after the quota exit fold: $out"; }
[[ -f "$FLEET_RESERVATIONS_DIR/pool-2.json" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the mid-task reservation is kept"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: reservation dropped by the exit fold"; }
# Gate closed + pane cooling down: the tick must neither launch nor consume.
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker"*) FAIL=$((FAIL+1)); echo "  FAIL: launched into the cooldown: $out" ;;
    *) PASS=$((PASS+1)); echo "  ok: nothing launched while pool-2 cools down" ;;
esac
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: trigger kept through the cooldown tick"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: trigger consumed while the reserved pane was held: $out"; }
# The window resets and the cooldown elapses: the next tick resumes pool-2.
rm -f "$FLEET_STATE_DIR/rate-limit/pane-2.ts" "$FLEET_STATE_DIR/usage"/*.json
: > "$SEND_LOG"
out=$(STUB_RESERVATION_ROLE=worker "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker -> %2"*) PASS=$((PASS+1)); echo "  ok: pool-2 resumed on the first open tick" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: pool-2 not dispatched after the gate opened: $out" ;;
esac
unset STUB_WALL_WRAP STUB_WALL_WT STUB_WALL_PATH STUB_WALL_LOG
rm -f "$FLEET_RESERVATIONS_DIR/pool-2.json" "$FLEET_STATE_DIR/dispatch"/*.json \
    "$FLEET_STATE_DIR/triggers/worker" "$STUB_BIN/claude" "$FLEET_STATE_DIR/rate-limit"/*

# --- T31d: a result-only wall must close the gate before the re-armed lane fires
# The stub claude prints the wall's result text and exits 1 with NO rejected
# rate_limit_event. The exit still classifies as the wall, and on an idle
# pre-claim the exit fold releases the claim and re-arms the role — so the
# stream's result-text fallback must have latched a gate record, or the next
# tick hands the same item to a free pane and launches it into the same wall.
# Routing is on (FLEET_RUNTIMES=claude) because the per-assignment Claude gate
# check is what stops the launch; the engine root is sandboxed so the idle
# verdict reads no live worktree.
echo "T31d: wall result text with no rate_limit_event -> gate closed, released claim not re-launched"
export FLEET_RUNTIMES=claude
rm -f "$FLEET_STATE_DIR/dispatch"/*.json "$FLEET_STATE_DIR/rate-limit"/* \
    "$FLEET_STATE_DIR/usage"/*.json
write_slice worker '{"tasks_open":[{"issue":"#13","model":"sonnet","effort":null,"owner":"free","blocked":false,"repo":"engine"}],"feedback_prs":[],"needs_plan":[]}'
cat > "$STUB_BIN/claude" <<'EOF'
#!/usr/bin/env bash
printf '{"type":"result","subtype":"success","is_error":true,"api_error_status":429,"result":"You'"'"'ve hit your limit · resets 4:40pm"}\n'
exit 1
EOF
chmod +x "$STUB_BIN/claude"
WT1="$TMPROOT/pool-1"; make_registered_wrap_fixture "$WT1"
export STUB_WALL_WRAP="$WRAP" STUB_WALL_WT="$WT1" STUB_WALL_PATH="$STUB_BIN:$SCRIPT_DIR:$PATH" \
    STUB_WALL_LOG="$TMPROOT/wrap-stderr-31d.log"
: > "$STUB_WALL_LOG"
: > "$FLEET_STATE_DIR/triggers/worker"
: > "$SEND_LOG"; : > "$FLEET_CLAIM_LOG"
out=$(STUB_WALL_WRAP_ON_PANE='%1' FLEET_ENGINE_ROOT="$TMPROOT/no-engine" \
    "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker -> %1 [class=sonnet effort=high target=task:engine:13]"*)
        PASS=$((PASS+1)); echo "  ok: the task launched on pool-1 with the gate open" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: no target-bound launch: $out" ;;
esac
grep -q "usage limit on worker (pane-1, rc=1)" "$STUB_WALL_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: the wrap classified the result-only exit as the wall"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: wall not classified: $(cat "$STUB_WALL_LOG")"; }
# Precondition: no rejected event reached the stream, so the event-path
# record is absent and only the fallback can hold the gate.
[[ ! -f "$FLEET_STATE_DIR/usage/five_hour.rejected.json" && -f "$FLEET_STATE_DIR/usage/wall.rejected.json" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the stream latched the fallback record from the result text alone"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: usage dir: $(ls "$FLEET_STATE_DIR/usage" 2>/dev/null)"; }
assert_eq "$("$DISPATCHER" --gate-status claude | cut -d' ' -f1,2)" "closed:five_hour rejected" \
    "the claude gate is closed on the fallback"
# The exit fold: idle pre-claim -> claim released, role re-armed.
: > "$FLEET_CLAIM_LOG"
out=$(FLEET_ENGINE_ROOT="$TMPROOT/no-engine" "$DISPATCHER" --complete-dispatches 2>&1 >/dev/null)
case "$out" in
    *"task:engine:13: usage limit hit by pool-1 before any work — claim released"*)
        PASS=$((PASS+1)); echo "  ok: the exit fold released the idle claim" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: idle quota fold missing: $out" ;;
esac
grep -q '^release 13$' "$FLEET_CLAIM_LOG" \
    && { PASS=$((PASS+1)); echo "  ok: task 13 released for another pane"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no release in the claim log: $(cat "$FLEET_CLAIM_LOG")"; }
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: the exit fold re-armed the worker trigger"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: no worker trigger after the quota exit fold: $out"; }
# The re-armed tick: pool-1 cools down, four panes are free and the item is
# claimable again — the closed gate must stop the launch and keep the trigger.
: > "$SEND_LOG"; : > "$FLEET_CLAIM_LOG"
out=$(FLEET_ENGINE_ROOT="$TMPROOT/no-engine" "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker"*) FAIL=$((FAIL+1)); echo "  FAIL: a free pane launched into the wall: $out" ;;
    *) PASS=$((PASS+1)); echo "  ok: no free pane launched while the fallback holds the gate" ;;
esac
[[ ! -s "$SEND_LOG" ]] \
    && { PASS=$((PASS+1)); echo "  ok: nothing sent to any pane"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: send-keys fired: $(cat "$SEND_LOG")"; }
grep -q '^claim 13 ' "$FLEET_CLAIM_LOG" \
    && { FAIL=$((FAIL+1)); echo "  FAIL: task 13 re-claimed behind the closed gate: $(cat "$FLEET_CLAIM_LOG")"; } \
    || { PASS=$((PASS+1)); echo "  ok: the item was not re-claimed"; }
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] \
    && { PASS=$((PASS+1)); echo "  ok: trigger kept behind the closed gate"; } \
    || { FAIL=$((FAIL+1)); echo "  FAIL: trigger consumed while the gate was closed: $out"; }
# The fallback ages out (observed_at cutoff) and the cooldown elapses: the
# item is dispatched again.
rm -f "$FLEET_STATE_DIR/rate-limit/pane-1.ts" "$FLEET_STATE_DIR/usage"/*.json
: > "$SEND_LOG"
out=$(FLEET_ENGINE_ROOT="$TMPROOT/no-engine" "$DISPATCHER" --dispatch-role worker 1 2>&1 >/dev/null)
case "$out" in
    *"dispatching worker -> %1 [class=sonnet effort=high target=task:engine:13]"*)
        PASS=$((PASS+1)); echo "  ok: the item re-launched on the first open tick" ;;
    *) FAIL=$((FAIL+1)); echo "  FAIL: not re-dispatched after the fallback expired: $out" ;;
esac
unset FLEET_RUNTIMES STUB_WALL_WRAP STUB_WALL_WT STUB_WALL_PATH STUB_WALL_LOG
rm -f "$FLEET_STATE_DIR/dispatch"/*.json "$FLEET_STATE_DIR/triggers/worker" \
    "$STUB_BIN/claude" "$FLEET_STATE_DIR/rate-limit"/* "$FLEET_STATE_DIR/usage"/*.json

summarize "fleet-dispatcher usage-wall tests"
