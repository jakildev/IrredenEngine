# Shared fixture of the dispatcher class-dispatch suites. Sourced, never
# executed; the name keeps it out of the test_*.sh glob. The suite sets
# SCRIPT_DIR (scripts/fleet) and sources lib_preflight.sh first:
#
#     source "$(dirname "$0")/lib_class_dispatch.sh"
#
# Provides DISPATCHER, TMPROOT with every fleet state directory under it, a
# pinned class table, stubs for fleet-claim, tmux and pgrep ($STUB_BIN, first
# on PATH), and the hooks a case drives: resolve, plan_assign, assign and tick.

export FLEET_LOAD_AVG=0
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"

if [[ ! -x "$DISPATCHER" ]]; then
    echo "test setup: fleet-dispatcher not found at $DISPATCHER" >&2
    exit 1
fi

# PASS/FAIL, ok/bad, assert_eq and `summarize` come from the shared helper:
# its "passed: N  failed: M" line is what fleet-positive-control scores; a
# hand-rolled "PASS: n FAIL: m" tally reads as an aborted run.
# shellcheck source=scripts/fleet/tests/lib_assert.sh
source "$(dirname "${BASH_SOURCE[0]}")/lib_assert.sh"
TMPROOT=""

cleanup() {
    [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"
}
trap cleanup EXIT

TMPROOT=$(mktemp -d)
source "$(dirname "${BASH_SOURCE[0]}")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
mkdir -p "$FLEET_ALERTS_DIR"
export FLEET_CONF="$TMPROOT/fleet-up.conf"
# Sandbox the session sidecars too: the reservation-resume path reads
# <sessions>/<pane>.session.json; without this override it reads the LIVE
# ~/.fleet/sessions, mutating production state.
export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
mkdir -p "$FLEET_SESSIONS_DIR"
mkdir -p "$FLEET_STATE_DIR/projections" "$FLEET_STATE_DIR/dispatch"
touch "$FLEET_CONF"

# Pin the class table so assertions don't depend on host env.
export FLEET_MODEL_FABLE='claude-fable-5[1m]'
export FLEET_MODEL_OPUS='claude-opus-4-8[1m]'
export FLEET_MODEL_SONNET='sonnet'
export FLEET_CONCURRENCY_MODEL_FABLE=1

write_slice() {
    # $1 = role, $2 = JSON body
    printf '%s\n' "$2" > "$FLEET_STATE_DIR/projections/$1.json"
}

resolve() {
    "$DISPATCHER" --resolve-class "$1"
}

# --- planning pre-claim -------------------------------------------------------
# The dispatcher takes the planning-claim label lock itself (under the target
# pane's worktree basename) BEFORE dispatching, and hands the assignment to the
# dispatch. Exercised via the --assign hook, which runs the same
# resolve + assign_for_pane path a live tick does. fleet-claim is stubbed
# (hermetic — scripts/fleet/CLAUDE.md): grant/held/planned sets come from env,
# every invocation is logged for argv assertions.
export FLEET_CLAIM_LOG="$TMPROOT/fleet-claim.log"
# Second log, keyed <sub>\t<FLEET_DISPATCH_ID>: the pre-claim's dispatch
# identity is passed in the ENVIRONMENT, not argv, so the argv log above cannot
# see it. Separate file rather than a richer format in the first — the argv
# assertions are anchored full-line (`^claim 10 pool-1$`).
export FLEET_CLAIM_ENV_LOG="$TMPROOT/fleet-claim-env.log"
STUB_BIN="$TMPROOT/bin"; mkdir -p "$STUB_BIN"
cat > "$STUB_BIN/fleet-claim" <<'EOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$FLEET_CLAIM_LOG"
printf '%s\t%s\n' "$*" "${FLEET_DISPATCH_ID-<unset>}" >> "$FLEET_CLAIM_ENV_LOG"
repo="engine"
if [[ "${1:-}" == "--repo" ]]; then repo="$2"; shift 2; fi
sub="${1:-}"; num="${2:-}"
replan=""
[[ "${4:-}" == "--replan" ]] && replan=1
key="$repo:$num"
if [[ -n "${STUB_CAPTURE_ON_CLAIM:-}" && "$sub" != *-release && "$sub" != release ]]; then
    printf '{"pid":%s}\n' "$$" > "$FLEET_STATE_DIR/perf-capture-active.json"
fi
case "$sub" in
    *-release|release) exit 0 ;;
    reservation-role)
        printf '%s\n' "${STUB_RESERVATION_ROLE:-}"
        exit 0
        ;;
    planning-claim) ;;
    *)
        # Every other lane claim (claim / amending-claim / resolving-claim /
        # review-claim) is granted unless STUB_REFUSE names its key — the
        # assignment tests below drive refusal explicitly, and the fairness
        # ticks need every pane's task claim to succeed.
        if [[ " ${STUB_REFUSE:-} " == *" $key "* ]]; then
            count=1
            if [[ -n "${STUB_REFUSE_COUNT_DIR:-}" ]]; then
                mkdir -p "$STUB_REFUSE_COUNT_DIR"
                count_file="$STUB_REFUSE_COUNT_DIR/${repo}-${num}"
                [[ -f "$count_file" ]] && count=$(( $(cat "$count_file") + 1 ))
                printf '%s\n' "$count" > "$count_file"
            fi
            reason="${STUB_REFUSE_REASON:-held by existing claim label}"
            if [[ -n "${STUB_REFUSE_REASON_CHANGED:-}" \
                    && $count -gt ${STUB_REFUSE_REASON_CHANGE_AFTER:-1} ]]; then
                reason="$STUB_REFUSE_REASON_CHANGED"
            fi
            printf '%s\n' "$reason" >&2
            if [[ -n "${STUB_REFUSE_UNTIL_COUNT:-}" && $count -gt $STUB_REFUSE_UNTIL_COUNT ]]; then
                exit 0
            fi
            exit 1
        fi
        exit 0
        ;;
esac
if [[ -n "$replan" ]]; then
    [[ " ${STUB_REPLAN_GRANT:-} " == *" $key "* ]] && exit 0
    exit 2
fi
[[ " ${STUB_GRANT:-} " == *" $key "* ]] && exit 0
[[ " ${STUB_PLANNED:-} " == *" $key "* ]] && exit 3
exit 1
EOF
chmod +x "$STUB_BIN/fleet-claim"
cat > "$STUB_BIN/gh" <<'WAITGH'
#!/usr/bin/env bash
[[ "$*" == "api repos/"*"/comments?per_page=100 --paginate" ]] && { echo '[]'; exit 0; }
exit 99
WAITGH
chmod +x "$STUB_BIN/gh"
export PATH="$STUB_BIN:$PATH"

plan_assign() {
    : > "$FLEET_CLAIM_LOG"; : > "$FLEET_CLAIM_ENV_LOG"
    "$DISPATCHER" --assign worker worker-9
}

# --- assignment before launch — whole dispatch_role ticks ---------------
# The dispatcher binds each launched pane to ONE pre-claimed item
# (assign_for_pane): a pane launches only behind a granted lane claim, two
# panes never share an item, an elected class whose candidates are all refused
# yields to the next class in the SAME tick (caught at the claim instead of
# bounded by a turn count), and a lane with nothing claimable
# consumes its trigger instead of fanning out. These run whole ticks via
# --dispatch-role against a stubbed tmux (five idle pool panes) and the
# fleet-claim stub above, which grants every lane claim unless STUB_REFUSE
# names the key.
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"; mkdir -p "$FLEET_RESERVATIONS_DIR"
export FLEET_DISPATCH_MIN_GAP_SECONDS=0     # no stagger between panes/ticks
export FLEET_DISPATCHER_CLAIM_SETTLE_SECONDS=0
export FLEET_CONCURRENCY_WORKER=5           # > the pane count, so the role cap never gates
export FLEET_SESSION="fleet-test-$$"

# Five idle pool panes, each on its own worktree. pgrep exits 1 so no pane
# reads as running a wrapper. send-keys records what each pane was sent, so
# the target= arg of every launch is assertable.
export SEND_LOG="$TMPROOT/send-keys.log"
cat > "$STUB_BIN/tmux" <<'TMUXEOF'
#!/usr/bin/env bash
sub="$1"; shift
case "$sub" in
    has-session) exit 0 ;;
    list-panes)
        if [[ -n "${STUB_TICK_SLICE_DIR:-}" ]]; then
            count_file="$STUB_TICK_SLICE_DIR/count"
            tick=1
            [[ -f "$count_file" ]] && tick=$(( $(cat "$count_file") + 1 ))
            printf '%s\n' "$tick" > "$count_file"
            cp "$STUB_TICK_SLICE_DIR/tick-$tick.json" \
                "$FLEET_STATE_DIR/projections/sonnet-reviewer.json"
        fi
        for i in 1 2 3 4 5; do printf '%%%s|pool|zsh\n' "$i"; done
        exit 0
        ;;
    display-message)
        pane=""; fmt=""
        while [[ $# -gt 0 ]]; do
            case "$1" in
                -t) pane="$2"; shift 2 ;;
                -p) fmt="$2"; shift 2 ;;
                *)  shift ;;
            esac
        done
        if [[ "$fmt" == *pane_current_path* ]]; then
            echo "/fake/worktrees/pool-${pane#%}"
        elif [[ "$fmt" == *pane_pid* ]]; then
            echo "1"
        fi
        exit 0
        ;;
    send-keys)
        printf '%s\n' "$*" >> "$SEND_LOG"
        # Run the real wrap to completion inside the launching tick's
        # send-keys, the way a pane whose claude dies at the wall in under a
        # tick exits before dispatch_role reaches its trigger consume. The
        # wrap gets the exact argv the dispatcher sent: it authenticates
        # against the pane record, which carries what that argv asserts.
        if [[ -n "${STUB_WALL_WRAP_ON_PANE:-}" && "$*" == *"-t $STUB_WALL_WRAP_ON_PANE "* ]]; then
            for arg in "$@"; do
                [[ "$arg" == *fleet-dispatch-wrap* ]] || continue
                eval "wrap_argv=($arg)"
                ( cd "$STUB_WALL_WT" && PATH="$STUB_WALL_PATH" \
                    "$STUB_WALL_WRAP" "${wrap_argv[@]:1}" \
                    2>>"$STUB_WALL_LOG" >/dev/null ) || true
            done
        fi
        exit 0
        ;;
    *) exit 0 ;;
esac
TMUXEOF
chmod +x "$STUB_BIN/tmux"
cat > "$STUB_BIN/pgrep" <<'PGREPEOF'
#!/usr/bin/env bash
exit 1
PGREPEOF
chmod +x "$STUB_BIN/pgrep"

TWO_CLASS_SLICE='{"tasks_open":[
  {"issue":"#10","model":"opus","effort":null,"owner":"free","blocked":false,"repo":"engine"},
  {"issue":"#13","model":"sonnet","effort":null,"owner":"free","blocked":false,"repo":"engine"}],
 "feedback_prs":[],"needs_plan":[]}'

# Run <count> consecutive <role> ticks from a clean dispatch dir + fresh
# trigger, and print the dispatcher log (stderr) for assertion.
tick() { # $1 = role, $2 = tick count, rest = env assignments
    local role="$1" n="$2"; shift 2
    rm -f "$FLEET_STATE_DIR/dispatch"/*.json
    : > "$FLEET_CLAIM_LOG"; : > "$FLEET_CLAIM_ENV_LOG"; : > "$SEND_LOG"
    mkdir -p "$FLEET_STATE_DIR/triggers"
    : > "$FLEET_STATE_DIR/triggers/$role"
    env "$@" "$DISPATCHER" --dispatch-role "$role" "$n" 2>&1 >/dev/null
}
count_dispatches() { printf '%s\n' "$1" | grep -c 'dispatching '; }

assign() { : > "$FLEET_CLAIM_LOG"; : > "$FLEET_CLAIM_ENV_LOG"; "$DISPATCHER" --assign "$1" pool-3; }

# A worker slice whose only task another worker owns: it exists, routes '' and
# offers nothing to claim.
OWNED_SLICE='{"tasks_open":[{"issue":"#10","model":"opus","effort":null,"owner":"pool-9","blocked":false}],"feedback_prs":[],"needs_plan":[]}'

# stub_gh — `gh` succeeds, says nothing and logs its argv to $GH_LOG.
stub_gh() {
    export GH_LOG="$TMPROOT/gh.log"
    cat > "$STUB_BIN/gh" <<'GHEOF'
#!/usr/bin/env bash
[[ "$*" == "api repos/"*"/comments?per_page=100 --paginate" ]] && { echo '[]'; exit 0; }
printf '%s\n' "$*" >> "$GH_LOG"
exit 0
GHEOF
    chmod +x "$STUB_BIN/gh"
}
