#!/usr/bin/env bash
# Tests for the epic-steward claim class: steward-claim /
# steward-release on an umbrella ISSUE via the fleet:stewarding-<host>-<agent>
# label, and the cleanup --gh third pass that sweeps stale stewarding labels
# off open fleet:epic issues after FLEET_CLAIM_STALE_SECS_STEWARD.
#
# The claim path reuses _acquire_label_on / _claim_decision, whose race
# semantics are exhaustively covered by test_fleet_claim_acquire.sh — here we
# pin the steward-specific wiring: the prefix, the issue-target wording, the
# sole-holder win/yield through the wrappers, and the TTL sweep (separate
# third pass over open fleet:epic issues; the PR pass never sees these
# labels), where another host's label waits out the cross-host backstop.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
FLEET_CLAIM="$SCRIPT_DIR/fleet-claim"

if [[ ! -x "$FLEET_CLAIM" ]]; then
    echo "test setup: fleet-claim not found at $FLEET_CLAIM" >&2
    exit 1
fi

PASS=0
FAIL=0
TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT

ok()  { PASS=$((PASS + 1)); echo "  ok: $1"; }
bad() { FAIL=$((FAIL + 1)); echo "  FAIL: $1"; }

assert_eq() {
    local actual="$1" expected="$2" msg="$3"
    if [[ "$actual" == "$expected" ]]; then
        ok "$msg"
    else
        bad "$msg (expected '$expected', got '$actual')"
    fi
}

assert_exit() {
    local actual_exit="$1" expected_exit="$2" msg="$3"
    if [[ "$actual_exit" -eq "$expected_exit" ]]; then
        ok "$msg"
    else
        bad "$msg (expected exit $expected_exit, got $actual_exit)"
    fi
}

TMPROOT=$(mktemp -d)
# The pane running this suite may itself be a dispatched fleet iteration.
unset FLEET_DISPATCH_ID
export FLEET_CLAIMS_DIR="$TMPROOT/claims"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_HEARTBEATS_DIR="$TMPROOT/heartbeats"
export FLEET_RESERVATIONS_DIR="$TMPROOT/reservations"
mkdir -p "$FLEET_CLAIMS_DIR" "$FLEET_STATE_DIR/dispatch" "$FLEET_STATE_DIR/dispatch-current" \
    "$FLEET_HEARTBEATS_DIR" "$FLEET_RESERVATIONS_DIR"
export FLEET_ORPHANS_DIR="$TMPROOT/orphans"
export FLEET_TEST_HOST="mac"
export FLEET_CLAIM_NO_SLEEP=1
export FLEET_CLAIM_ACQUIRE_RETRIES=2

# Source fleet-claim as a library (defines helpers, skips the dispatch). Clear
# positional args first so the script's top-level --repo parse is a no-op.
set --
FLEET_CLAIM_LIB=1 source "$FLEET_CLAIM"

P="fleet:stewarding-mac-"
MINE="${P}epic-steward"
OTHER="fleet:stewarding-linux-epic-steward"

echo "== steward-claim / steward-release wrappers (gh stub) =="

# Stateful gh stub for the claim path. STUB_HOLDERS = stewarding labels
# already present on the umbrella; live reads echo those plus the candidate.
# remove-label calls are logged so yield-self-removal and
# release are observable.
STUB_HOLDERS=""
REMOVE_LOG="$TMPROOT/remove.log"; : > "$REMOVE_LOG"
gh() {
    case "${1:-}" in
        api)
            local posted="" a
            for a in "$@"; do
                case "$a" in
                    labels\[\]=*) posted="${a#labels[]=}" ;;
                esac
            done
            local out='[' first=1 h
            for h in $STUB_HOLDERS ${posted:-${FLEET_CLAIM_CANDIDATE:-}}; do
                [[ $first -eq 1 ]] || out+=','
                out+="{\"name\":\"$h\"}"
                first=0
            done
            out+=']'
            if [[ -n "$posted" ]]; then printf '%s\n' "$out"; else printf '[%s]\n' "$out"; fi
            return 0
            ;;
        issue)
            if [[ "${2:-}" == "edit" ]]; then
                printf '%s\n' "$*" >> "$REMOVE_LOG"
            fi
            return 0
            ;;
        *)
            return 0
            ;;
    esac
}

echo "T1: sole holder → steward-claim acquires (exit 0), issue-worded output"
STUB_HOLDERS=""
rc=0
out=$(cmd_steward_claim 1661 epic-steward 2>&1) || rc=$?
assert_exit "$rc" 0 "no existing stewarding holder → exit 0"
case "$out" in
    *"issue#1661"*) ok "acquire message names the umbrella as an issue" ;;
    *) bad "acquire message should say issue#1661, got: $out" ;;
esac

echo "T2: another host already stewarding → yield (exit 1) + self-remove"
STUB_HOLDERS="$OTHER"
: > "$REMOVE_LOG"
rc=0
cmd_steward_claim 1661 epic-steward >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 1 "persistent stewarding holder → exit 1 (never a co-win)"
if grep -q -- "--remove-label $MINE" "$REMOVE_LOG"; then
    ok "losing claimant self-removed its stewarding label"
else
    bad "losing claimant did not self-remove (log: $(cat "$REMOVE_LOG"))"
fi

echo "T3: non-numeric umbrella rejected with issue wording (exit 2)"
rc=0
out=$(cmd_steward_claim not-a-number epic-steward 2>&1) || rc=$?
assert_exit "$rc" 2 "non-numeric target → exit 2"
case "$out" in
    *"issue must be a number"*) ok "rejection message uses issue wording" ;;
    *) bad "expected 'issue must be a number', got: $out" ;;
esac

echo "T4: steward-release removes the label"
: > "$REMOVE_LOG"
rc=0
cmd_steward_release 1661 epic-steward >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 0 "release exits 0"
if grep -q -- "--remove-label $MINE" "$REMOVE_LOG"; then
    ok "release removed $MINE"
else
    bad "release did not remove $MINE (log: $(cat "$REMOVE_LOG"))"
fi

echo "T5: _claim_decision geometry holds for the stewarding prefix"
# Lex order: ...-linux-... < ...-mac-... ('l' < 'm'), so MINE (mac) is the
# lex-larger of the pair and must yield; OTHER (linux) retries as lex-min.
assert_eq "$(_claim_decision "$MINE" "$MINE")" "win" \
    "sole stewarding holder → win"
assert_eq "$(_claim_decision "$MINE" "$MINE" "$OTHER")" "lose" \
    "lex-larger stewarding claimant vs existing holder → lose"
assert_eq "$(_claim_decision "$OTHER" "$MINE" "$OTHER")" "retry" \
    "lex-min stewarding claimant amid contention → retry, never co-win"

echo "== cleanup --gh third pass: stale stewarding sweep over fleet:epic =="

# Fresh stub for the cleanup path. Surfaces:
#   pr list                          → []   (first pass: nothing)
#   issue list --search fleet:queued → []   (second pass: nothing)
#   issue list --label fleet:epic    → two umbrellas, one stale stewarding
#                                      label (#70, added 2h ago) and one
#                                      fresh (#71, added 10s ago)
#   api .../labels                   → the umbrella's label and the sweep's own
#   api .../events                   → the canned labeled-event timestamp
#                                      for whichever label is being aged
# Removals are logged; only the stale one may be swept at the default TTL.
NOW_EPOCH=$(date +%s)
STALE_AT=$(python3 -c "
import datetime
print(datetime.datetime.fromtimestamp($NOW_EPOCH - 7200,
      datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ'))")
FRESH_AT=$(python3 -c "
import datetime
print(datetime.datetime.fromtimestamp($NOW_EPOCH - 10,
      datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ'))")
export STALE_AT FRESH_AT

EPICS_JSON="$TMPROOT/epics.json"
cat > "$EPICS_JSON" <<JSON
[
  {"number":70,"labels":[{"name":"fleet:epic"},{"name":"fleet:stewarding-mac-epic-steward"}]},
  {"number":71,"labels":[{"name":"fleet:epic"},{"name":"fleet:stewarding-linux-epic-steward"}]}
]
JSON
export EPICS_JSON

gh() {
    case "${1:-}" in
        pr)
            [[ "${2:-}" == "list" ]] && { echo "[]"; return 0; }
            return 0
            ;;
        issue)
            case "${2:-}" in
                list)
                    if printf '%s ' "$@" | grep -q -- "--label fleet:epic"; then
                        cat "$EPICS_JSON"
                    else
                        echo "[]"
                    fi
                    return 0
                    ;;
                edit)
                    printf '%s\n' "$*" >> "$REMOVE_LOG"
                    return 0
                    ;;
                *) return 0 ;;
            esac
            ;;
        api)
            # The sweep's own reads of an umbrella's labels: its label (the
            # candidate) beside the umbrella's.
            if [[ "$*" == *"/labels"* ]]; then
                local held="$OTHER"
                [[ "$*" == *"issues/70/"* ]] && held="$MINE"
                printf '[[{"name":"%s"},{"name":"%s"}]]\n' "$held" "${FLEET_CLAIM_CANDIDATE:-$held}"
                return 0
            fi
            # label_added_epoch events lookup: stale timestamp for #70's
            # label, fresh for #71's. The target number rides in the path arg.
            if printf '%s ' "$@" | grep -q "issues/70/"; then
                echo "$STALE_AT"
            else
                echo "$FRESH_AT"
            fi
            return 0
            ;;
        *)
            return 0
            ;;
    esac
}

echo "T6: default TTL (3600) sweeps the 2h-old label, keeps the fresh one"
: > "$REMOVE_LOG"
unset FLEET_CLAIM_STALE_SECS_STEWARD
out=$(cmd_cleanup_gh "jakildev/IrredenEngine" 2>&1)
if grep -q -- "--remove-label fleet:stewarding-mac-epic-steward" "$REMOVE_LOG"; then
    ok "stale stewarding label on epic#70 swept"
else
    bad "stale label not swept (log: $(cat "$REMOVE_LOG"); out: $out)"
fi
if grep -q -- "--remove-label fleet:stewarding-linux-epic-steward" "$REMOVE_LOG"; then
    bad "fresh stewarding label on epic#71 wrongly swept"
else
    ok "fresh stewarding label on epic#71 kept"
fi
case "$out" in
    *"removed stale 'fleet:stewarding-mac-epic-steward'"*) ok "sweep reported the removal" ;;
    *) bad "sweep output missing removal line: $out" ;;
esac

echo "T7: FLEET_CLAIM_STALE_SECS_STEWARD override keeps even the 2h-old label"
: > "$REMOVE_LOG"
export FLEET_CLAIM_STALE_SECS_STEWARD=999999
cmd_cleanup_gh "jakildev/IrredenEngine" >/dev/null 2>&1
if grep -q -- "--remove-label fleet:stewarding-" "$REMOVE_LOG"; then
    bad "label swept despite TTL override (log: $(cat "$REMOVE_LOG"))"
else
    ok "TTL override respected; nothing swept"
fi
unset FLEET_CLAIM_STALE_SECS_STEWARD

echo "T8: steward-claim stamps its dispatch, steward-release removes the stamp"
STAMP="$FLEET_CLAIMS_DIR/_steward-engine-70-epic-steward.json"
claim_stub() {
    case "${1:-} ${2:-}" in
        api*) printf '[[{"name":"%s"}]]\n' "${FLEET_CLAIM_CANDIDATE:-$MINE}" ;;
        *)    return 0 ;;
    esac
}
eval "sweep_$(declare -f gh)"
gh() { claim_stub "$@"; }
FLEET_DISPATCH_ID=D1
cmd_steward_claim 70 epic-steward >/dev/null 2>&1 || bad "steward-claim 70 failed"
assert_eq "$(cat "$STAMP" 2>/dev/null)" \
    '{"umbrella":70,"repo":"engine","agent":"epic-steward","dispatch_id":"D1"}' \
    "the stamp names the umbrella, repository, agent and dispatch"
cmd_steward_release 70 epic-steward >/dev/null 2>&1
[[ ! -e "$STAMP" ]] && ok "release removed the stamp" || bad "release left the stamp"
cmd_steward_claim 70 epic-steward >/dev/null 2>&1 || bad "second steward-claim 70 failed"
unset FLEET_DISPATCH_ID
cmd_steward_claim 70 epic-steward >/dev/null 2>&1 || bad "id-less steward-claim 70 failed"
[[ ! -e "$STAMP" ]] && ok "an id-less claim drops an earlier pass's stamp" \
    || bad "an id-less claim left an earlier pass's stamp"

echo "T9: a live stewardship survives the TTL; an ended or later one does not"
gh() { sweep_gh "$@"; }
sweep() { : > "$REMOVE_LOG"; cmd_cleanup_gh "jakildev/IrredenEngine" 2>&1; }
swept() { grep -c -- "issue edit 70 .*--remove-label fleet:stewarding-mac-epic-steward" "$REMOVE_LOG" || true; }
steward_record() {
    printf '{"role":"%s","pane":"%%2","agent":"epic-steward"}\n' "$1" \
        > "$FLEET_STATE_DIR/dispatch/pane-2.json"
}
printf '%s\n' '{"umbrella":70,"repo":"engine","agent":"epic-steward","dispatch_id":"D1"}' > "$STAMP"
printf 'D1\n' > "$FLEET_STATE_DIR/dispatch-current/epic-steward"
steward_record epic-steward
out=$(sweep)
assert_eq "$(swept)" 0 "a 2h-old claim with its own live dispatch is kept"
case "$out" in
    *"owner live: steward-dispatch"*) ok "the keep names the live owner" ;;
    *) bad "sweep output missing the keep line: $out" ;;
esac
printf 'D2\n' > "$FLEET_STATE_DIR/dispatch-current/epic-steward"
sweep >/dev/null
assert_eq "$(swept)" 1 "a later steward dispatch in the same pane does not keep it"
printf 'D1\n' > "$FLEET_STATE_DIR/dispatch-current/epic-steward"
rm -f "$FLEET_STATE_DIR/dispatch/pane-2.json"
sweep >/dev/null
assert_eq "$(swept)" 1 "an ended dispatch does not keep it"
steward_record epic-steward
rm -f "$STAMP"
sweep >/dev/null
assert_eq "$(swept)" 1 "a label with no stamp ages out as before"

echo "T10: another host's stewarding label waits out the cross-host backstop"
ago() {
    python3 -c "
import datetime
print(datetime.datetime.fromtimestamp($NOW_EPOCH - $1,
      datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ'))"
}
PAST_TTL_AT=$(ago 3660)
PAST_BACKSTOP_AT=$(ago 46800)
swept_other() { grep -c -- "issue edit 71 .*--remove-label $OTHER" "$REMOVE_LOG" || true; }
unset FLEET_CLAIM_CROSSHOST_STALE_SECS
printf '%s\n' '{"umbrella":71,"repo":"engine","agent":"epic-steward","dispatch_id":"D1"}' \
    > "$FLEET_CLAIMS_DIR/_steward-engine-71-epic-steward.json"
STALE_AT="$PAST_TTL_AT" FRESH_AT="$PAST_TTL_AT" sweep >/dev/null
assert_eq "$(swept_other)" 0 "another host's 61-minute-old label is kept"
assert_eq "$(swept)" 1 "this host's 61-minute-old label with no live dispatch is swept"
FRESH_AT="$PAST_BACKSTOP_AT" sweep >/dev/null
assert_eq "$(swept_other)" 1 \
    "another host's 13-hour-old label is swept, despite a same-named local stamp"

echo "T11: --own-host sweeps this host's dead steward label and no other host's"
STALE_AT="$PAST_TTL_AT" FRESH_AT="$PAST_BACKSTOP_AT" CLEANUP_OWN_HOST=1 sweep >/dev/null
assert_eq "$(swept)" 1 "--own-host sweeps this host's 61-minute-old dead label"
assert_eq "$(swept_other)" 0 "--own-host leaves another host's 13-hour-old label"

echo "== every order of a sweep and a claim that reuses the label's name =="

# GitHub as state, for umbrella 70: a file per label that is on, and per label
# the time of its newest `labeled` event. Every gh call is one step. Before step
# HOOK_AT the function HOOK runs whole; with DIE_AT the caller dies there.
HOOK="" HOOK_AT=0 DIE_AT=0 GH_EDIT_FAILS=0
hub_stamp() { TZ=UTC0 printf '%(%Y-%m-%dT%H:%M:%SZ)T\n' "$1"; }
# Each part below has its own GitHub and host state, so parts run side by side.
hub_init() {
    HUB="$TMPROOT/hub-$1"
    HOST_STATE="$HUB-mac/state"
    HOST_CLAIMS="$HUB-mac/claims"
    CLAIMS_DIR="$HOST_CLAIMS"
    STAMP="$HOST_CLAIMS/_steward-engine-70-epic-steward.json"
    export FLEET_STATE_DIR="$HOST_STATE" FLEET_ORPHANS_DIR="$HUB-mac/orphans"
    mkdir -p "$HOST_CLAIMS" "$HOST_STATE/dispatch" "$HOST_STATE/dispatch-current"
    hub_reset
}
hub_reset() {
    rm -rf "$HUB" "$FLEET_ORPHANS_DIR" "$STAMP" "$FLEET_STATE_DIR/dispatch/pane-2.json"
    mkdir -p "$HUB/on" "$HUB/events" "$FLEET_ORPHANS_DIR"
    echo 0 > "$HUB/steps"
}
# hub_label <label> <age-secs>: put a label on, added that long ago.
hub_label() {
    : > "$HUB/on/${1#fleet:}"
    hub_stamp "$(( $(date +%s) - $2 ))" > "$HUB/events/${1#fleet:}"
}
hub_on() { [[ -e "$HUB/on/${1#fleet:}" ]]; }
hub_fences() { find "$HUB/on" -name 'stewarding-*-sweep-*' | wc -l | tr -d ' '; }
hub_list() {
    local f sep=""
    printf '['
    for f in "$HUB"/on/*; do
        [[ -e "$f" ]] || continue
        printf '%s{"name":"fleet:%s"}' "$sep" "${f##*/}"
        sep=","
    done
    printf ']'
}
gh() {
    local step name="" a hook="$HOOK"
    step=$(( $(<"$HUB/steps") + 1 ))
    echo "$step" > "$HUB/steps"
    if [[ -n "$hook" && "$step" -eq "$HOOK_AT" ]]; then
        ( HOOK="" DIE_AT=0; "$hook" ) >/dev/null 2>&1
    fi
    if [[ "$step" -eq "$DIE_AT" ]]; then
        : > "$HUB/died"
    fi
    # Every later call of a dead caller, also from its subshells, does nothing.
    [[ -e "$HUB/died" && "$DIE_AT" -gt 0 ]] && return 1
    case "$*" in
        "api "*"/labels --method POST"*)
            for a in "$@"; do [[ "$a" == labels\[\]=* ]] && name="${a#labels[]=fleet:}"; done
            # A label already on creates no event.
            if [[ ! -e "$HUB/on/$name" ]]; then
                : > "$HUB/on/$name"
                hub_stamp "$(date +%s)" > "$HUB/events/$name"
            fi
            ;;
        "api "*"/labels?"*) printf '[%s]\n' "$(hub_list)" ;;
        "api "*"/events"*) cat "$HUB/events/${FLEET_LABEL_NAME#fleet:}" 2>/dev/null || true ;;
        "issue edit "*)
            (( GH_EDIT_FAILS )) && return 1
            for a in "$@"; do name="${a#fleet:}"; done
            rm -f "$HUB/on/$name"
            ;;
        "label delete "*) rm -f "$HUB/on/${3#fleet:}" ;;
        "issue list "*"--label fleet:epic"*)
            [[ "$*" == *IrredenEngine* ]] && printf '[{"number":70,"labels":%s}]\n' "$(hub_list)"
            ;;
        *" list "*) echo "[]" ;;
    esac
    return 0
}
# The pane's next pass claims umbrella 70 under a live dispatch.
hub_claim() {
    local rc=0
    export FLEET_TEST_HOST=mac FLEET_STATE_DIR="$HOST_STATE" FLEET_DISPATCH_ID=D2
    CLAIMS_DIR="$HOST_CLAIMS"
    printf 'D2\n' > "$FLEET_STATE_DIR/dispatch-current/epic-steward"
    steward_record epic-steward
    cmd_steward_claim 70 epic-steward || rc=$?
    echo "$rc" > "$HUB/claim-rc"
}
sweep_own()   { CLEANUP_OWN_HOST=1 cmd_cleanup_gh "jakildev/IrredenEngine"; }
sweep_other() {
    export FLEET_TEST_HOST=linux FLEET_STATE_DIR="$HUB-linux/state"
    CLAIMS_DIR="$HUB-linux/claims"
    CLEANUP_OWN_HOST=0 cmd_cleanup_gh "jakildev/IrredenEngine"
}
# every_order <first> <second>: <second> runs whole before each gh call of
# <first>, until <first> has no such call. Prints the orders in which a won claim
# lost its label, those that left a sweep label, and the outcome counts.
every_order() {
    local first="$1" second="$2" k steps lost="" fences="" won=0 refused=0
    hub_init "$first-$second"
    for (( k = 1; k <= 60; k++ )); do
        hub_reset
        hub_label "$MINE" 46800
        ( HOOK="$second" HOOK_AT=$k; "$first" ) >/dev/null 2>&1 || true
        steps=$(<"$HUB/steps")
        [[ "$first" != hub_claim && ! -e "$HUB/claim-rc" ]] && break
        [[ "$first" == hub_claim && "$k" -gt "$steps" ]] && break
        if [[ "$(<"$HUB/claim-rc")" == 0 ]]; then
            won=$((won + 1))
            hub_on "$MINE" || lost+=" $k"
        else
            refused=$((refused + 1))
        fi
        [[ "$(hub_fences)" == 0 ]] || fences+=" $k"
    done
    printf '%s|%s|%s|%s\n' "$lost" "$fences" "$won" "$refused"
}
# every_death: an own-host sweep dies at each gh call, then one more sweep and a
# claim run. Prints the deaths that left the umbrella stuck, and how many left
# the sweep's own label.
every_death() {
    local k stuck="" left=0
    hub_init death
    for (( k = 1; k <= 60; k++ )); do
        hub_reset
        hub_label "$MINE" 46800
        ( DIE_AT=$k; sweep_own ) >/dev/null 2>&1 || true
        [[ -e "$HUB/died" ]] || break
        [[ "$(hub_fences)" == 0 ]] || left=$((left + 1))
        ( sweep_own ) >/dev/null 2>&1
        ( hub_claim ) >/dev/null 2>&1
        [[ "$(hub_fences)" == 0 && "$(<"$HUB/claim-rc")" == 0 ]] || stuck+=" $k"
    done
    printf '%s|%s\n' "$stuck" "$left"
}

for sweeper in sweep_own sweep_other; do
    every_order "$sweeper" hub_claim > "$TMPROOT/$sweeper-hub_claim" &
    every_order hub_claim "$sweeper" > "$TMPROOT/hub_claim-$sweeper" &
done
every_death > "$TMPROOT/deaths" &
wait

echo "T12: a sweep never takes the label of a claim won meanwhile"
for order in sweep_own-hub_claim sweep_other-hub_claim hub_claim-sweep_own hub_claim-sweep_other; do
    what="${order#*-} before each call of ${order%-*}"
    IFS='|' read -r lost fences won refused < "$TMPROOT/$order"
    assert_eq "$lost" "" "$what: a won claim keeps its label ($won won, $refused refused)"
    assert_eq "$fences" "" "$what: no sweep label is left"
    # A claim inside a sweep must also meet the sweep's own label.
    if (( won > 0 )) && [[ "$order" == hub_claim-* || "$refused" -gt 0 ]]; then
        ok "$what: the orders reach every outcome"
    else
        bad "$what: vacuous ($won won, $refused refused)"
    fi
done

echo "T13: a sweep that dies at any call costs one more sweep"
IFS='|' read -r stuck left < "$TMPROOT/deaths"
assert_eq "$stuck" "" "the next sweep clears both labels and the umbrella can be claimed"
(( left > 0 )) && ok "$left of the deaths left the sweep's own label" \
    || bad "no death left the sweep's own label"
hub_init rest
hub_label "fleet:stewarding-mac-sweep-$$-7" 600
( sweep_own ) >/dev/null 2>&1
assert_eq "$(hub_fences)" 1 "the label of a sweep still running is kept"

echo "T14: no steward removal is queued or replayed by name"
queued() { find "$FLEET_ORPHANS_DIR" -name '*stewarding*' | wc -l | tr -d ' '; }
hub_reset
hub_label "$MINE" 46800
out=$(GH_EDIT_FAILS=1; sweep_own 2>&1)
case "$out" in
    *"WARN left '$MINE'"*"the removal failed"*) ok "a failed sweep is reported" ;;
    *) bad "sweep output missing the failure line: $out" ;;
esac
( GH_EDIT_FAILS=1; hub_claim ) >/dev/null 2>&1
assert_eq "$(<"$HUB/claim-rc")" 1 "a claim that cannot clear a leftover label is refused"
( GH_EDIT_FAILS=1; cmd_steward_release 70 epic-steward ) >/dev/null 2>&1 || true
assert_eq "$(queued)" 0 "a failed sweep, claim or release queues nothing"
# An older fleet-claim on the authoritative host queued this host's label.
write_orphan_sentinel "jakildev/IrredenEngine" 70 "$MINE" \
    "cleanup --gh: steward remove-label failed" 2>/dev/null
assert_eq "$(queued)" 1 "a removal queued by an older version is present"
( hub_claim ) >/dev/null 2>&1
( export FLEET_TEST_HOST=linux FLEET_STATE_DIR="$HUB-linux/state"
  CLAIMS_DIR="$HUB-linux/claims"
  cmd_cleanup --gh ) >/dev/null 2>&1
hub_on "$MINE" && ok "the queued removal leaves the new claim" \
    || bad "the queued removal took the new claim's label"
assert_eq "$(queued)" 0 "the queued removal is dropped"

echo
echo "================================"
echo "  PASS: $PASS    FAIL: $FAIL"
echo "================================"
[[ "$FAIL" -eq 0 ]]
