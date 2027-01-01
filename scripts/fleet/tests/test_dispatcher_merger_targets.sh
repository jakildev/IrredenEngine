#!/usr/bin/env bash
# Tests for the merger lane's target binding in fleet-dispatcher.
#
# A merger LLM launch is bound to one PR that tier-0 (fleet-rebase) named
# as a `merge:<repo>:<N>` line in the merger trigger; a trigger with no
# such line is tier-0's cue, never an untargeted LLM launch. Measured
# before this contract (2026-09-17): 39 merger iterations in a day, none
# targeted, none productive — every one launched off a bare re-arm and
# walked both repos to report nothing to do.
#
#   T1: a bare scout touch spawns tier-0 and consumes the trigger; no launch
#   T2: the legacy "llm" content is no target either — tier-0, no launch
#   T3: two target lines, cap 1 -> one launch carrying the first line as its
#       target; the second line survives in the trigger; the next tick (after
#       the first iteration ends) launches it and consumes the trigger
#   T4: a line whose PR is already in flight is not re-launched; with nothing
#       else claimable the trigger is consumed
#   T5: no fleet-rebase on PATH and no line -> stand down, nothing spawned
#   T6: under provider routing a line whose record left the merger slice is
#       dropped rather than blocking the lane; the next line launches
#   T7: the per-target dispatch cap parks a target that keeps being launched
#   T7b: the next tick after the park does not re-launch it
#   T7c: at the cap, a target whose live labels already bar the merger, or
#       that a live claim holds, is dropped without a park, and an unreadable
#       one is kept without a park
#   T8: the tier-0 chain tightens ratchets, then runs fleet-automerge once per
#       repo key, then fleet-master-red, before fleet-rebase, passing no class
#       or environment override
#   T9: a failing or absent fleet-automerge still hands the tick to
#       fleet-rebase (the chain is `;`, never `&&`)
#   T10: a line whose live labels bar the merger is dropped at launch without a
#       charge, and the next eligible line launches; every label that bars the
#       scout's merge candidate bars the launch
#   T10b: a target that only a live claim bars leaves the trigger but sets the
#       tier-0 deadline, one that is settled does not; the deadline waits for
#       the named lines, then wakes tier-0
#   T10c: a label change that clears a decline wait is judged before the launch:
#       one that bars the merger refuses it as T10/T10b do, any other launches
#   T11: a line GitHub will not describe keeps its place and launches once it
#       can be read
#
# tmux, pgrep, gh, fleet-claim and fleet-rebase are PATH stubs (hermetic, per
# scripts/fleet/CLAUDE.md); the fleet-rebase stub only records that it was
# spawned.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
export FLEET_LOAD_AVG=0
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"
[[ -x "$DISPATCHER" ]] || { echo "SKIP: fleet-dispatcher not found at $DISPATCHER" >&2; exit 3; }

# shellcheck source=/dev/null
source "$SCRIPT_DIR/tests/lib_assert.sh"

TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"

export HOME="$TMPROOT/home"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_CONF="$TMPROOT/fleet-up.conf"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
export FLEET_CLAIMS_DIR="$TMPROOT/claims"
export FLEET_SESSION="fleet-test-$$"
export FLEET_DISPATCH_MIN_GAP_SECONDS=0
export FLEET_CONCURRENCY_MERGER=1
export FLEET_CAP_MODE=strict
export BOOT_FANOUT_WINDOW_SECONDS=0
export FLEET_TARGET_DISPATCH_CAP=2
mkdir -p "$HOME" "$FLEET_STATE_DIR/projections" "$FLEET_STATE_DIR/dispatch" \
         "$FLEET_STATE_DIR/triggers" "$FLEET_RESERVATIONS_DIR" "$FLEET_SESSIONS_DIR"
touch "$FLEET_CONF"

STUB_BIN="$TMPROOT/bin"; mkdir -p "$STUB_BIN"
export STUB_LOG="$TMPROOT/stub.log"
# <repo name>-<N> holds a PR's live document, or `fail`; absent = open, no labels.
export LIVE_PR_DIR="$TMPROOT/live-prs"; mkdir -p "$LIVE_PR_DIR"
cat > "$STUB_BIN/tmux" <<'TMUXEOF'
#!/usr/bin/env bash
sub="$1"; shift
case "$sub" in
    has-session) exit 0 ;;
    list-panes) printf '%%1|pool|zsh\n%%2|pool|zsh\n'; exit 0 ;;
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
    send-keys) exit 0 ;;
    *) exit 0 ;;
esac
TMUXEOF
printf '#!/usr/bin/env bash\nexit 1\n' > "$STUB_BIN/pgrep"
# The merger lane is claimless: any fleet-claim call from it is a defect.
cat > "$STUB_BIN/fleet-claim" <<'CLAIMEOF'
#!/usr/bin/env bash
[[ "${1:-}" == host ]] && { echo mac; exit 0; }
echo "unexpected fleet-claim call from the merger lane: $*" >&2
printf 'fleet-claim %s\n' "$*" >> "$STUB_LOG"
exit 99
CLAIMEOF
# WAIT_PULL is the state and labels the decline-wait check reads for PR 77.
export OPEN_PULL='"state":"open","labels":[]'
cat > "$STUB_BIN/gh" <<'GHEOF'
#!/usr/bin/env bash
printf 'gh %s\n' "$*" >> "$STUB_LOG"
case "$*" in
    *"/issues/77/comments?per_page=100 --paginate")
        [[ "${WAIT_THREAD:-}" != unreadable ]] || exit 0
        echo "${WAIT_THREAD:-[]}" ;;
    *"/comments?per_page=100 --paginate") echo '[]' ;;
    *"/pulls/77") echo "{${WAIT_PULL-$OPEN_PULL},\"mergeable\":true,\"head\":{\"sha\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}}" ;;
esac
if [[ "${1:-} ${2:-}" == "pr view" ]]; then
    [[ $# -eq 7 && "$4" == --repo && "$6" == --json && "$7" == state,labels ]] \
        || { echo "gh stub: unmodelled pr view: $*" >&2; exit 2; }
    live="$LIVE_PR_DIR/${5##*/}-$3"
    [[ -f "$live" ]] || { echo '{"state":"OPEN","labels":[]}'; exit 0; }
    [[ "$(cat "$live")" != fail ]] || { echo "HTTP 502" >&2; exit 1; }
    cat "$live"
fi
exit 0
GHEOF
cat > "$STUB_BIN/fleet-rebase" <<'REBASEEOF'
#!/usr/bin/env bash
printf 'fleet-rebase %s\n' "$*" >> "$STUB_LOG"
exit 0
REBASEEOF
cat > "$STUB_BIN/fleet-master-red" <<'REDEOF'
#!/usr/bin/env bash
printf 'fleet-master-red %s\n' "$*" >> "$STUB_LOG"
exit 1
REDEOF
chmod +x "$STUB_BIN"/*
export PATH="$STUB_BIN:$PATH"
unset FLEET_RUNTIMES FLEET_CROSS_PROVIDER_REVIEW FLEET_WORKER_RUNTIME

TRIGGER="$FLEET_STATE_DIR/triggers/merger"
SLICE="$FLEET_STATE_DIR/projections/merger.json"
cat > "$SLICE" <<'JSON'
{"prs": [], "merger_candidates": [
  {"number": 77, "repo": "engine", "labels": ["fleet:approved", "fleet:author-claude"], "signal": "needs-resolve"},
  {"number": 78, "repo": "game", "labels": ["fleet:author-claude"], "signal": "llm"}
]}
JSON

# Absolute, so T5's narrowed PATH still reaches it.
TIMEOUT_BIN=""
if command -v timeout >/dev/null 2>&1; then TIMEOUT_BIN="$(command -v timeout)"
elif command -v gtimeout >/dev/null 2>&1; then TIMEOUT_BIN="$(command -v gtimeout)"; fi
PYTHON_DIR="$(dirname "$(command -v python3)")"
tick() {  # one dispatch_role merger tick; prints the log
    : > "$STUB_LOG"
    if [[ -n "$TIMEOUT_BIN" ]]; then
        "$TIMEOUT_BIN" 20 "$DISPATCHER" --dispatch-role merger 2>&1 >/dev/null
    else
        "$DISPATCHER" --dispatch-role merger 2>&1 >/dev/null
    fi
}
reset_state() {
    rm -f "$FLEET_STATE_DIR/dispatch"/*.json "$TRIGGER" "$STUB_LOG"
    rm -rf "$FLEET_STATE_DIR/target-dispatch-counts" "$FLEET_STATE_DIR/empty-streak" \
           "$FLEET_STATE_DIR/standdown"
    touch "$STUB_LOG"
}
# Wait for the backgrounded tier-0 spawn to land in the stub log.
spawned_tier0() {
    local i
    for i in 1 2 3 4 5 6 7 8 9 10; do
        grep -q '^fleet-rebase --auto --rearm-trigger$' "$STUB_LOG" 2>/dev/null && return 0
        sleep 0.2
    done
    return 1
}
records_targets() { grep -ho '"target":"[^"]*"' "$FLEET_STATE_DIR/dispatch"/*.json 2>/dev/null | sort | tr '\n' ' '; }

echo "T1: a bare scout touch spawns tier-0 and consumes the trigger"
reset_state
: > "$TRIGGER"
out=$(tick)
assert_contains "$out" "merger: spawned tier-0 fleet-rebase" "tier-0 spawn logged"
spawned_tier0 && ok "fleet-rebase --auto --rearm-trigger was spawned" || bad "fleet-rebase not spawned: $(cat "$STUB_LOG")"
assert_absent "$out" "dispatching merger" "no LLM launch off a bare touch"
[[ -e "$TRIGGER" ]] && bad "trigger consumed by the tier-0 spawn" || ok "trigger consumed by the tier-0 spawn"
assert_eq "$(records_targets)" "" "no dispatch record written"

echo "T2: the legacy 'llm' content is not a target — tier-0 again, no launch"
reset_state
printf 'llm\n' > "$TRIGGER"
out=$(tick)
assert_contains "$out" "merger: spawned tier-0 fleet-rebase" "tier-0 spawn logged"
assert_absent "$out" "dispatching merger" "never an untargeted LLM launch"
[[ -e "$TRIGGER" ]] && bad "legacy trigger consumed" || ok "legacy trigger consumed"

echo "T3: two target lines, cap 1 -> one targeted launch per iteration, lines popped in order"
reset_state
printf 'merge:engine:77\nmerge:game:78\n' > "$TRIGGER"
out=$(tick)
assert_contains "$out" "dispatching merger -> %1 [target=merge:engine:77]" "first launch carries the first line as its target"
assert_absent "$out" "spawned tier-0" "target lines do not spawn tier-0"
assert_eq "$(records_targets)" '"target":"merge:engine:77" ' "one dispatch record, bound to the target"
assert_eq "$(cat "$TRIGGER" 2>/dev/null)" "merge:game:78" "the launched line is popped; the other survives"
assert_contains "$out" "target line(s) remain — trigger kept" "retention logged"
assert_absent "$(cat "$STUB_LOG")" "fleet-claim" "the merger lane takes no fleet-claim lock"
out=$(tick)
assert_contains "$out" "merger at concurrency cap" "the cap holds the second line while the first iteration runs"
assert_eq "$(cat "$TRIGGER" 2>/dev/null)" "merge:game:78" "the held line is untouched"
rm -f "$FLEET_STATE_DIR/dispatch"/*.json   # the first iteration ended
out=$(tick)
assert_contains "$out" "dispatching merger -> %1 [target=merge:game:78]" "the next tick launches the remaining line"
[[ -e "$TRIGGER" ]] && bad "trigger consumed once every line launched" || ok "trigger consumed once every line launched"
for key in merge-engine-77 merge-game-78; do
    assert_eq "$(cat "$FLEET_STATE_DIR/target-dispatch-counts/$key" 2>/dev/null)" "1" "$key dispatch counted"
done

echo "T4: a line whose PR is in flight is skipped; nothing else claimable consumes the trigger"
reset_state
printf 'merge:engine:77\n' > "$TRIGGER"
printf '{"role":"merger","pane":"%%9","class":"","target":"merge:engine:77","agent":"pool-9","runtime":"claude","dispatched_epoch":%s}\n' "$(date +%s)" \
    > "$FLEET_STATE_DIR/dispatch/pane-9.json"
out=$(tick)
assert_contains "$out" "merger at concurrency cap" "an in-flight merger holds the cap"
export FLEET_CONCURRENCY_MERGER=2
out=$(tick)
assert_absent "$out" "dispatching merger" "the in-flight PR is not launched twice"
assert_contains "$out" "no candidate could be claimed" "the lane stands down"
[[ -e "$TRIGGER" ]] && bad "trigger consumed (tier-0 re-emits if the PR still needs judgment)" || ok "trigger consumed (tier-0 re-emits if the PR still needs judgment)"
export FLEET_CONCURRENCY_MERGER=1

echo "T5: no fleet-rebase on PATH and no line -> stand down"
reset_state
: > "$TRIGGER"
mv "$STUB_BIN/fleet-rebase" "$STUB_BIN/fleet-rebase.off"
out=$(PATH="$STUB_BIN:$PYTHON_DIR:/usr/bin:/bin" tick)   # no ~/bin: the installed fleet-rebase must not leak in
assert_contains "$out" "no fleet-rebase on PATH and no target line; standing down" "stand-down logged"
assert_absent "$out" "dispatching merger" "no launch without a classifier"
mv "$STUB_BIN/fleet-rebase.off" "$STUB_BIN/fleet-rebase"

echo "T8: fleet-automerge on PATH runs first in the tier-0 chain, with no class or env override"
reset_state
cat > "$STUB_BIN/fleet-ratchet-tighten" <<'TIGHTENEOF'
#!/usr/bin/env bash
echo fleet-ratchet-tighten >> "$STUB_LOG"
exit 0
TIGHTENEOF
chmod +x "$STUB_BIN/fleet-ratchet-tighten"
cat > "$STUB_BIN/fleet-automerge" <<'AUTOEOF'
#!/usr/bin/env bash
printf 'fleet-automerge %s classes_env=%s\n' "$*" "${FLEET_AUTOMERGE_CLASSES:-unset}" >> "$STUB_LOG"
exit 0
AUTOEOF
chmod +x "$STUB_BIN/fleet-automerge"
: > "$TRIGGER"
out=$(tick)
assert_contains "$out" "merger: tier-0 ratchet tightening and auto-merge run before fleet-rebase" "tier-0 chain logged"
assert_contains "$out" "merger: spawned tier-0 fleet-rebase" "tier-0 spawn still logged (the line other suites key on)"
spawned_tier0 && ok "fleet-rebase --auto --rearm-trigger was spawned after the auto-merge pass" || bad "fleet-rebase not spawned: $(cat "$STUB_LOG")"
assert_eq "$(grep -c '^fleet-automerge --auto --repo engine classes_env=unset$' "$STUB_LOG")" "1" "fleet-automerge --auto ran once for engine, with no class in its environment"
assert_eq "$(grep -c '^fleet-automerge --auto --repo game classes_env=unset$' "$STUB_LOG")" "1" "fleet-automerge --auto ran once for game (its own conf gate decides)"
assert_eq "$(grep -c '^fleet-automerge' "$STUB_LOG")" "2" "exactly one auto-merge pass per repo"
assert_eq "$(head -1 "$STUB_LOG")" "fleet-ratchet-tighten" "ratchet tightening runs first"
auto_rows=$(sed -n '2,3p' "$STUB_LOG" | cut -d' ' -f1 | sort -u)
[[ "$auto_rows" == fleet-automerge ]] && ok "both fleet-automerge passes ran before fleet-rebase" || bad "order wrong: $(cat "$STUB_LOG")"
assert_eq "$(sed -n 4p "$STUB_LOG")" "fleet-master-red --auto --repo engine" "fleet-master-red runs after both auto-merge passes, and its failure still hands over to fleet-rebase"
[[ -e "$TRIGGER" ]] && bad "trigger consumed with the chain" || ok "trigger consumed with the chain"

echo "T9: a failing fleet-automerge still hands the tick to fleet-rebase"
reset_state
printf '#!/usr/bin/env bash\nprintf "fleet-automerge %%s\\n" "$*" >> "$STUB_LOG"\nexit 1\n' > "$STUB_BIN/fleet-automerge"
: > "$TRIGGER"
out=$(tick)
spawned_tier0 && ok "fleet-rebase spawned despite the auto-merge failure" || bad "fleet-rebase not spawned after a failing auto-merge: $(cat "$STUB_LOG")"
assert_eq "$(grep -c '^fleet-automerge --auto --repo game$' "$STUB_LOG")" "1" "a failing engine pass still runs the game pass"
rm -f "$STUB_BIN/fleet-automerge"

echo "T6: under provider routing an unroutable line is dropped, not a standing block"
reset_state
printf 'merge:engine:99\nmerge:engine:77\n' > "$TRIGGER"
out=$(FLEET_RUNTIMES=claude tick)
assert_contains "$out" "merger: dropped merge:engine:99 — no longer routable" "the line whose record left the slice is dropped"
[[ -s "$FLEET_STATE_DIR/merger-retry-at" ]] && ok "tier-0 looks at the dropped line's PR again" \
    || bad "a dropped line must leave tier-0 a deadline"
assert_contains "$out" "dispatching merger -> %1 [target=merge:engine:77]" "the next line launches"
assert_absent "$out" "claim budget" "no gate block on the lane"
[[ -e "$TRIGGER" ]] && bad "trigger consumed" || ok "trigger consumed"

reset_state
printf 'merge:engine:77\n' > "$TRIGGER"
out=$(WAIT_THREAD=unreadable tick)
assert_absent "$out" "dispatching merger" "unreadable thread blocks launch"
assert_eq "$(cat "$TRIGGER")" "merge:engine:77" "unreadable thread keeps line"
wait_thread=$(jq -cn --arg date "$(date -u +%FT%TZ)" '[{id:1,user:{login:"jakildev"},created_at:$date,body:"declined: merger/sonnet @mac-pool-2 [wait-head aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa] hold\nfleet-wait [\"merge:engine:77\",[]]"}]')
out=$(WAIT_THREAD="$wait_thread" tick)
assert_absent "$out" "dispatching merger" "standing wait blocks launch"
[[ ! -e "$TRIGGER" ]] && ok "waiting line consumed" || bad "empty trigger left"
assert_eq "$(records_targets)" "" "no dispatch record on either skip"
[[ ! -e "$FLEET_STATE_DIR/target-dispatch-counts/merge-engine-77" ]] \
    && ok "no charge on either skip" || bad "charged skip"

echo "T7: the per-target dispatch cap parks a target that keeps being launched"
reset_state
mkdir -p "$FLEET_STATE_DIR/target-dispatch-counts"
echo 2 > "$FLEET_STATE_DIR/target-dispatch-counts/merge-engine-77"
printf 'merge:engine:77\n' > "$TRIGGER"
out=$(tick)
assert_contains "$out" "dispatch circuit breaker: parked merge:engine:77 after 2 dispatches" "parked at the cap"
assert_contains "$(cat "$STUB_LOG")" "gh api repos/jakildev/IrredenEngine/issues/77/labels --method POST -f labels[]=fleet:needs-human" "fleet:needs-human added"
assert_absent "$out" "dispatching merger" "no launch past the cap"

echo "T7b: the next tick after the park does not re-launch it"
[[ -e "$TRIGGER" ]] && bad "the whole trigger is consumed by the park, not just the parked line" \
    || ok "the whole trigger is consumed by the park, not just the parked line"
out=$(tick)
assert_absent "$out" "dispatching merger" "no re-launch on the tick right after the park"
assert_absent "$out" "dispatch circuit breaker" "nothing left to park a second time"

live_pr() { printf '%s\n' "$2" > "$LIVE_PR_DIR/$1"; }  # $1 = <repo name>-<N>, $2 = document
charged() { cat "$FLEET_STATE_DIR/target-dispatch-counts/$1" 2>/dev/null || echo 0; }

echo "T7c: at the cap, only a target the live labels still give the merger is parked"
for doc in '{"state":"OPEN","labels":[{"name":"fleet:semantic-conflict"}]}' \
        '{"state":"OPEN","labels":[{"name":"fleet:reviewing-linux-pool-8"}]}' fail; do
    case "$doc" in
        *semantic-conflict*) name=conflicted reason="live label [fleet:semantic-conflict] bars the merger" ;;
        *reviewing*) name=held reason="live claim [fleet:reviewing-linux-pool-8] holds the target" ;;
        *) name=unreadable reason="live target state unreadable" ;;
    esac
    reset_state
    mkdir -p "$FLEET_STATE_DIR/target-dispatch-counts"
    echo 2 > "$FLEET_STATE_DIR/target-dispatch-counts/merge-engine-77"
    live_pr IrredenEngine-77 "$doc"
    printf 'merge:engine:77\n' > "$TRIGGER"
    out=$(tick)
    assert_absent "$(cat "$STUB_LOG")" "--method POST" "$name: no label is added"
    assert_absent "$out" "circuit breaker" "$name: no park is reported"
    assert_absent "$out" "dispatching merger" "$name: nothing launches"
    assert_contains "$out" "$reason" "$name: the reason is named at the cap"
    if [[ "$doc" == fail ]]; then
        assert_eq "$(cat "$TRIGGER" 2>/dev/null)" "merge:engine:77" "an unreadable target keeps its line at the cap"
    else
        [[ -e "$TRIGGER" ]] && bad "$name: the line is spent at the cap" || ok "$name: the line is spent at the cap"
    fi
done
rm -f "$LIVE_PR_DIR"/*

echo "T10: a line whose live labels bar the merger is dropped; the next eligible line launches"
reset_state
live_pr IrredenEngine-77 '{"state":"OPEN","labels":[{"name":"fleet:approved"},{"name":"fleet:semantic-conflict"}]}'
live_pr irreden-78 '{"state":"OPEN","labels":[{"name":"fleet:amending-mac-pool-3"}]}'
live_pr IrredenEngine-79 '{"state":"MERGED","labels":[]}'
live_pr IrredenEngine-80 '{"state":"OPEN","labels":[{"name":"fleet:approved"}]}'
printf 'merge:engine:77\nmerge:game:78\nmerge:engine:79\nmerge:engine:80\n' > "$TRIGGER"
export FLEET_CONCURRENCY_MERGER=2
out=$(tick)
export FLEET_CONCURRENCY_MERGER=1
assert_eq "$(grep -c 'merger: claim of merge:engine:77 .*live label \[fleet:semantic-conflict\] bars the merger' <<< "$out")" "1" "one line names the lane, the target and the stale label"
assert_eq "$(grep -c 'merger: claim of merge:game:78 .*live label \[fleet:amending-mac-pool-3\] bars the merger' <<< "$out")" "1" "one line names a per-host claim label, read from the game repo"
assert_eq "$(grep -c 'merger: claim of merge:engine:79 .*live state is MERGED' <<< "$out")" "1" "one line names a merged PR"
assert_eq "$(records_targets)" '"target":"merge:engine:80" ' "only the eligible line launches, once"
assert_eq "$(charged merge-engine-77)$(charged merge-game-78)$(charged merge-engine-79)" "000" "a stale line is not charged a dispatch"
assert_eq "$(charged merge-engine-80)" "1" "the launch is charged"
[[ -e "$TRIGGER" ]] && bad "every line is spent: $(cat "$TRIGGER")" || ok "every line is spent"

rm -f "$LIVE_PR_DIR"/*
park_labels=$(PYTHONPATH="$SCRIPT_DIR" python3 -c 'import fleet_launch_admission as a
print(*sorted(a.MERGER_PROJECTION_SKIP_LABELS | a.MERGER_LLM_SKIP_LABELS), sep="\n")' | tr -d '\r')
assert_contains "$park_labels" "fleet:gated" "the shared set holds the gated park"
assert_contains "$park_labels" "fleet:design-proposed" "the shared set holds the design-proposal park"
reset_state
wrong=""
while IFS= read -r label; do
    rm -f "$FLEET_STATE_DIR/dispatch"/*.json
    live_pr IrredenEngine-77 "{\"state\":\"OPEN\",\"labels\":[{\"name\":\"$label\"}]}"
    printf 'merge:engine:77\n' > "$TRIGGER"
    out=$(tick)
    [[ "$out" == *"live label [$label] bars the merger"* && -z "$(records_targets)" && ! -e "$TRIGGER" ]] \
        || wrong+=" $label"
done <<< "$park_labels"
assert_eq "$wrong" "" "each park label drops the line without a launch"
assert_eq "$(charged merge-engine-77)" "0" "no park label charges a dispatch"

echo "T10b: a held target comes back through the tier-0 deadline"
RETRY_AT="$FLEET_STATE_DIR/merger-retry-at"
held_case() {  # $1 = labels, comma-separated; $2 = dispatches already charged
    local names="${1//,/\"\},\{\"name\":\"}"
    reset_state
    rm -f "$RETRY_AT"
    mkdir -p "$FLEET_STATE_DIR/target-dispatch-counts"
    echo "$2" > "$FLEET_STATE_DIR/target-dispatch-counts/merge-engine-77"
    live_pr IrredenEngine-77 "{\"state\":\"OPEN\",\"labels\":[{\"name\":\"$names\"}]}"
    printf 'merge:engine:77\n' > "$TRIGGER"
    out=$(tick)
    [[ ! -e "$TRIGGER" && -z "$(records_targets)" ]] && ok "$1: the line is spent without a launch" \
        || bad "$1: the line must be spent without a launch"
}
for spec in fleet:amending-mac-pool-3:0 fleet:claim-mac-pool-3:0 fleet:reviewing-linux-pool-8:2 \
        fleet:resolving-linux-pool-8:2; do
    began=$(date +%s)
    held_case "${spec%:*}" "${spec##*:}"
    due=$(cat "$RETRY_AT" 2>/dev/null || echo 0)
    (( due >= began + 300 && due <= $(date +%s) + 300 )) && ok "${spec%:*}: tier-0 is due again in 300 s" \
        || bad "${spec%:*}: tier-0 must be due again in 300 s (began $began, due $due)"
done
held_case fleet:semantic-conflict,fleet:resolving-linux-pool-8 2
[[ -e "$RETRY_AT" ]] && bad "a settled target must set no deadline" \
    || ok "a settled target that is also held sets no deadline"
echo 1 > "$RETRY_AT"
printf 'merge:engine:80\n' > "$TRIGGER"
"$DISPATCHER" --rearm-merger-due >/dev/null 2>&1
assert_eq "$(cat "$RETRY_AT" 2>/dev/null)" "1" "an elapsed deadline waits while the trigger names a target"
rm -f "$TRIGGER"
"$DISPATCHER" --rearm-merger-due >/dev/null 2>&1
[[ -f "$TRIGGER" && ! -s "$TRIGGER" && ! -e "$RETRY_AT" ]] && ok "then it wakes tier-0 once" \
    || bad "an elapsed deadline must wake tier-0 once the lines are spent"
rm -f "$TRIGGER" "$LIVE_PR_DIR"/*

echo "T10c: the labels that clear a decline wait are judged before the launch"
cleared_wait() {  # $1 = the state and labels the wait check reads
    reset_state
    rm -f "$RETRY_AT"
    printf 'merge:engine:77\n' > "$TRIGGER"
    out=$(WAIT_THREAD="$wait_thread" WAIT_PULL="$1" tick)
}
for spec in 'open|fleet:semantic-conflict|live label [fleet:semantic-conflict] bars the merger|settled' \
        'open|fleet:needs-fix|live label [fleet:needs-fix] bars the merger|settled' \
        'closed||live state is CLOSED|settled' \
        'open|fleet:approved"},{"name":"fleet:amending-mac-pool-3|live label [fleet:amending-mac-pool-3] bars the merger|held'; do
    IFS='|' read -r state labels reason ending <<< "$spec"
    cleared_wait "\"state\":\"$state\",\"labels\":[${labels:+{\"name\":\"$labels\"\}}]"
    assert_eq "$(grep 'claim of merge:engine:77 ' <<< "$out" | grep -cF "$reason")" "1" "$reason: named once"
    assert_eq "$(records_targets)$(charged merge-engine-77)" "0" "$reason: no launch and no charge"
    [[ -e "$TRIGGER" ]] && bad "$reason: the line is spent" || ok "$reason: the line is spent"
    assert_eq "$([[ -s "$RETRY_AT" ]] && echo held || echo settled)" "$ending" "$reason: only a held target sets the tier-0 deadline"
done
cleared_wait '"state":"open","labels":[{"name":"fleet:approved"}]'
assert_eq "$(records_targets)$(charged merge-engine-77)" '"target":"merge:engine:77" 1' "a label change that leaves the PR to the merger launches once"
[[ -e "$TRIGGER" ]] && bad "the launch spends the line" || ok "the launch spends the line"
cleared_wait '"labels":[{"name":"fleet:approved"}]'
assert_eq "$(records_targets)$(charged merge-engine-77)$(cat "$TRIGGER" 2>/dev/null)" "0merge:engine:77" "a reading with no state launches nothing and keeps the line"
rm -f "$RETRY_AT"

echo "T11: a line GitHub will not describe is kept, and launches once it can be read"
reset_state
live_pr IrredenEngine-77 fail
live_pr irreden-78 '{"state":"OPEN"}'
printf 'merge:engine:77\nmerge:game:78\n' > "$TRIGGER"
: > "$STUB_LOG"
out=$("$DISPATCHER" --dispatch-role merger 3 2>&1 >/dev/null)
assert_absent "$out" "dispatching merger" "an unreadable target is never launched"
assert_eq "$(grep -c 'claim of merge:engine:77 .*live target state unreadable' <<< "$out")" "1" "a failed read is reported once over three ticks"
assert_eq "$(grep -c 'claim of merge:game:78 .*live target state unreadable' <<< "$out")" "1" "a document with no label list is not an empty label set"
assert_eq "$(grep -c '^gh pr view 77 ' "$STUB_LOG")" "1" "ticks inside the refusal TTL do not re-read"
assert_contains "$out" "target-state-unreadable" "the kept trigger names its cause"
assert_eq "$(cat "$TRIGGER" 2>/dev/null)" $'merge:engine:77\nmerge:game:78' "both lines stay in the trigger"
rm -f "$LIVE_PR_DIR"/*
out=$(tick)
assert_contains "$out" "dispatching merger -> %1 [target=merge:engine:77]" "the line launches once it can be read"
assert_eq "$(cat "$TRIGGER" 2>/dev/null)" "merge:game:78" "the next line waits its turn"

echo "T12: tier-0 hands only scout candidates to provider routing"
reset_state
python3 - "$SCRIPT_DIR/fleet-state-scout" > "$SLICE" <<'PYEOF'
import json, runpy, sys

slice_merger = runpy.run_path(sys.argv[1])["slice_merger"]
prs = [{"number": n, "headRefName": f"topic-{n}", "baseRefName": "master",
        "mergeable": "CONFLICTING", "labels": labels}
       for n, labels in [(81, ["fleet:gated"]), (82, ["fleet:design-proposed"]), (83, [])]]
print(json.dumps(slice_merger({"repos": {"engine": {"prs": prs}}})))
PYEOF
FLEET_ENGINE_ROOT="$TMPROOT/engine" "$SCRIPT_DIR/fleet-rebase" --auto --dry-run --rearm-trigger
assert_eq "$(cat "$TRIGGER")" "merge:engine:83" "only the eligible conflict reaches the trigger"
out=$(FLEET_RUNTIMES=claude tick)
assert_absent "$out" "dropped merge:" "no excluded target reaches routing"
assert_eq "$(records_targets)" '"target":"merge:engine:83" ' "the eligible conflict launches once"
assert_absent "$(cat "$FLEET_STATE_DIR"/runtime-problems/*.json 2>/dev/null)" "route:merge:engine:8" "no mixed fixture routing problem"

summarize "fleet-dispatcher merger target binding"
