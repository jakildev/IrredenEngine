#!/usr/bin/env bash
# Tests for the epic-steward claim class: steward-claim /
# steward-release on an umbrella ISSUE via a fleet:stewarding-<host>-<agent>.<umbrella>-<token>
# label named anew for every claim, and the cleanup --gh third pass that sweeps stale stewarding labels
# off open fleet:epic issues after FLEET_CLAIM_STALE_SECS_STEWARD.
#
# The claim path reuses _acquire_label_on / _claim_decision, whose race
# semantics are exhaustively covered by test_fleet_claim_acquire.sh — here we
# pin the steward-specific wiring: the prefix, the issue-target wording, the
# sole-holder win/yield through the wrappers, and the TTL sweep (separate
# third pass over open fleet:epic issues; the PR pass never sees these
# labels), where another host's label waits out the cross-host backstop. The last
# part runs claims, releases and sweeps against each other in every order, also
# with a removal that lands after its client gave up.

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
# The labels of one claim each. A token starts with its dispatch's tag: xsrzf for
# D1, rov5l for D2.
MINE_CLAIM="$MINE.70-xsrzf0a1b2"
OTHER_CLAIM="$OTHER.71-xsrzf5e6f7"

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
        issue|label)
            case "${2:-}" in
                edit|delete) printf '%s\n' "$*" >> "$REMOVE_LOG" ;;
            esac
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
STUB_HOLDERS="$OTHER_CLAIM"
: > "$REMOVE_LOG"
rc=0
cmd_steward_claim 1661 epic-steward >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 1 "persistent stewarding holder → exit 1 (never a co-win)"
if grep -qE -- "^label delete $MINE\.1661-[0-9a-z]{10} " "$REMOVE_LOG"; then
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
STUB_HOLDERS="$MINE_CLAIM $OTHER_CLAIM ${MINE}2.70-xsrzf0a1b2 $MINE.70-rov5l0a1b2 $MINE.71-xsrzf0a1b2"
: > "$REMOVE_LOG"
rc=0
FLEET_DISPATCH_ID=D1 cmd_steward_release 70 epic-steward >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 0 "release exits 0"
assert_eq "$(cat "$REMOVE_LOG")" "label delete $MINE_CLAIM --repo jakildev/IrredenEngine --yes" \
    "release removed its own claim's label and no other agent's, dispatch's or umbrella's"
STUB_HOLDERS=""

echo "T5: _claim_decision geometry holds for the stewarding prefix"
# Lex order: ...-linux-... < ...-mac-... ('l' < 'm'), so MINE (mac) is the
# lex-larger of the pair and must yield; OTHER (linux) retries as lex-min.
assert_eq "$(_claim_decision "$MINE_CLAIM" "$MINE_CLAIM")" "win" \
    "sole stewarding holder → win"
assert_eq "$(_claim_decision "$MINE_CLAIM" "$MINE_CLAIM" "$OTHER_CLAIM")" "lose" \
    "lex-larger stewarding claimant vs existing holder → lose"
assert_eq "$(_claim_decision "$OTHER_CLAIM" "$MINE_CLAIM" "$OTHER_CLAIM")" "retry" \
    "lex-min stewarding claimant amid contention → retry, never co-win"

echo "== cleanup --gh third pass: stale stewarding sweep over fleet:epic =="

# Fresh stub for the cleanup path. Surfaces:
#   pr list                          → []   (first pass: nothing)
#   issue list --search fleet:queued → []   (second pass: nothing)
#   issue list --label fleet:epic    → two umbrellas, one stale stewarding
#                                      label (#70, added 2h ago) and one
#                                      fresh (#71, added 10s ago)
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
  {"number":70,"labels":[{"name":"fleet:epic"},{"name":"$MINE_CLAIM"}]},
  {"number":71,"labels":[{"name":"fleet:epic"},{"name":"$OTHER_CLAIM"}]}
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
        label)
            printf '%s\n' "$*" >> "$REMOVE_LOG"
            return 0
            ;;
        api)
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
if grep -q -- "label delete $MINE_CLAIM " "$REMOVE_LOG"; then
    ok "stale stewarding label on epic#70 swept"
else
    bad "stale label not swept (log: $(cat "$REMOVE_LOG"); out: $out)"
fi
if grep -q -- "label delete $OTHER_CLAIM " "$REMOVE_LOG"; then
    bad "fresh stewarding label on epic#71 wrongly swept"
else
    ok "fresh stewarding label on epic#71 kept"
fi
case "$out" in
    *"removed stale '$MINE_CLAIM'"*) ok "sweep reported the removal" ;;
    *) bad "sweep output missing removal line: $out" ;;
esac

echo "T7: FLEET_CLAIM_STALE_SECS_STEWARD override keeps even the 2h-old label"
: > "$REMOVE_LOG"
export FLEET_CLAIM_STALE_SECS_STEWARD=999999
cmd_cleanup_gh "jakildev/IrredenEngine" >/dev/null 2>&1
if grep -q -- "fleet:stewarding-" "$REMOVE_LOG"; then
    bad "label swept despite TTL override (log: $(cat "$REMOVE_LOG"))"
else
    ok "TTL override respected; nothing swept"
fi
unset FLEET_CLAIM_STALE_SECS_STEWARD

echo "T9: a live stewardship survives the TTL; an ended or later one does not"
sweep() { : > "$REMOVE_LOG"; cmd_cleanup_gh "jakildev/IrredenEngine" 2>&1; }
swept() { grep -cE -- "(label delete|--remove-label) $MINE_CLAIM( |\$)" "$REMOVE_LOG" || true; }
steward_record() {
    printf '{"role":"%s","pane":"%%2","agent":"epic-steward"}\n' "$1" \
        > "$FLEET_STATE_DIR/dispatch/pane-2.json"
}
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

echo "T10: another host's stewarding label waits out the cross-host backstop"
ago() {
    python3 -c "
import datetime
print(datetime.datetime.fromtimestamp($NOW_EPOCH - $1,
      datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ'))"
}
PAST_TTL_AT=$(ago 3660)
PAST_BACKSTOP_AT=$(ago 46800)
swept_other() { grep -cE -- "(label delete|--remove-label) $OTHER_CLAIM( |\$)" "$REMOVE_LOG" || true; }
unset FLEET_CLAIM_CROSSHOST_STALE_SECS
rm -f "$FLEET_STATE_DIR/dispatch/pane-2.json"
STALE_AT="$PAST_TTL_AT" FRESH_AT="$PAST_TTL_AT" sweep >/dev/null
assert_eq "$(swept_other)" 0 "another host's 61-minute-old label is kept"
assert_eq "$(swept)" 1 "this host's 61-minute-old label with no live dispatch is swept"
steward_record epic-steward
FRESH_AT="$PAST_BACKSTOP_AT" sweep >/dev/null
rm -f "$FLEET_STATE_DIR/dispatch/pane-2.json"
assert_eq "$(swept_other)" 1 \
    "another host's 13-hour-old label is swept, despite a live local dispatch with its tag"

echo "T11: --own-host sweeps this host's dead steward label and no other host's"
STALE_AT="$PAST_TTL_AT" FRESH_AT="$PAST_BACKSTOP_AT" CLEANUP_OWN_HOST=1 sweep >/dev/null
assert_eq "$(swept)" 1 "--own-host sweeps this host's 61-minute-old dead label"
assert_eq "$(swept_other)" 0 "--own-host leaves another host's 13-hour-old label"

echo "T12: every claim has a label name of its own, which the liveness check reads"
first=$(_new_steward_label "$MINE" 70) || first=""
second=$(_new_steward_label "$MINE" 70) || second=""
[[ "$first" != "$second" && "$first" =~ ^$MINE\.70-[0-9a-z]{10}$ ]] \
    && ok "two claims by one agent have two names" || bad "claim names '$first' and '$second'"
assert_eq "$(python3 -c '
import sys
sys.path.insert(0, sys.argv[1])
from fleet_claim_liveness import parse_claim_label
print(*parse_claim_label(sys.argv[2]) or ())' "$SCRIPT_DIR" "$first" | tr -d '\r')" \
    "stewarding mac epic-steward" "the liveness check reads the agent without the token"
longest=$(_new_steward_label "fleet:stewarding-windows-pool-10" 123456) || longest=""
assert_eq "${#longest}" 50 "a pool pane on the longest host fits GitHub's 50 characters"
rc=0
out=$(_new_steward_label "fleet:stewarding-windows-pool-100" 123456 2>&1) || rc=$?
[[ "$rc" -ne 0 && "$out" == *"50 characters"* ]] \
    && ok "a longer name is refused with the reason" || bad "a 51-character name: exit $rc, $out"

# The claim numbers: made by many at once, with the clock set back, after a caller
# that died before it deleted the lower numbers, and with the directory lost.
serials="$FLEET_STATE_DIR/steward-claim-serial"
mkdir -p "$serials"
serial_value() { find "$serials" -type f | sed 's|.*/||' | sort -n | tail -1; }
for (( i = 0; i < 12; i++ )); do
    ( for (( j = 0; j < 8; j++ )); do _next_steward_serial; done ) > "$TMPROOT/serials-$i" &
done
wait
assert_eq "$(cat "$TMPROOT"/serials-* | sort -u | wc -l | tr -d ' ')" 96 "96 numbers made by 12 callers at once all differ"
# Two other callers run whole between this one's choice of a number and its file.
number_beside_two_others() (
    python3() {
        OTHER="$2" command python3 -c 'import os, subprocess, sys
create = os.open
def late(*args):
    os.open = create
    for _ in range(2):
        subprocess.run([sys.executable, "-c", os.environ["OTHER"], sys.argv[1]], check=True)
    return create(*args)
os.open = late
'"$2" "${@:3}"
    }
    _next_steward_serial
)
assert_eq "$(number_beside_two_others | sort -u | wc -l | tr -d ' ')" 3 \
    "a number that others took and deleted meanwhile is not given out again"
: > "$serials/$(( $(serial_value) + 1000 ))"
before=$(serial_value)
_next_steward_serial >/dev/null || true
assert_eq "$(find "$serials" -type f | sed 's|.*/||')" "$((before + 1))" \
    "the next number follows the highest one, though it is ahead of the clock, and only it is kept"
rm -rf "$serials"
_next_steward_serial >/dev/null || true
(( $(serial_value) > (NOW_EPOCH - 60) * 1000 )) \
    && ok "a lost directory starts again at the time" || bad "restarted at $(serial_value)"

echo "== every order of claims, releases and sweeps by one pane =="

# GitHub as state, for umbrella 70: a file per label that is on, and per label
# the time of its newest `labeled` event. Every gh call is one step.
#   HOOK/HOOK_AT   the function HOOK runs whole before step HOOK_AT.
#   DIE_AT         the caller dies at that step.
#   LATE_NTH       that removal fails for its client, but GitHub applies it
#                  before step LAND_AT, or at hub_land.
HOOK="" HOOK_AT=0 DIE_AT=0 REMOVALS_FAIL=0 LATE_NTH=0 LAND_AT=0
sleep() { :; }
hub_stamp() { TZ=UTC0 printf '%(%Y-%m-%dT%H:%M:%SZ)T\n' "$1"; }
# Each part below has its own GitHub and host state, so parts run side by side.
hub_init() {
    HUB="$TMPROOT/hub-$1"
    HOST_STATE="$HUB-mac/state"
    HOST_CLAIMS="$HUB-mac/claims"
    CLAIMS_DIR="$HOST_CLAIMS"
    export FLEET_STATE_DIR="$HOST_STATE" FLEET_ORPHANS_DIR="$HUB-mac/orphans"
    mkdir -p "$HOST_CLAIMS" "$HOST_STATE/dispatch" "$HOST_STATE/dispatch-current"
    hub_reset
}
hub_reset() {
    rm -rf "$HUB" "$FLEET_ORPHANS_DIR" "$FLEET_STATE_DIR/dispatch/pane-2.json"
    mkdir -p "$HUB/on" "$HUB/events" "$FLEET_ORPHANS_DIR"
    echo 0 > "$HUB/steps"
    echo 0 > "$HUB/removals"
}
# hub_label <label> <age-secs>: put a label on, added that long ago.
hub_label() {
    : > "$HUB/on/${1#fleet:}"
    hub_stamp "$(( $(date +%s) - $2 ))" > "$HUB/events/${1#fleet:}"
}
hub_on() { [[ -e "$HUB/on/${1#fleet:}" ]]; }
# How many labels this pane has on the umbrella, whatever their names.
hub_mine() { find "$HUB/on" -name "${MINE#fleet:}*" | wc -l | tr -d ' '; }
# A claim whose dispatch ended 13 hours ago without a release.
hub_leftover() {
    local f
    hub_claim D1 >/dev/null 2>&1
    for f in "$HUB"/on/*; do hub_label "fleet:${f##*/}" 46800; done
    rm -f "$HUB/claim-rc" "$HUB/claim-on" "$FLEET_STATE_DIR/dispatch/pane-2.json"
    echo 0 > "$HUB/steps"
    echo 0 > "$HUB/removals"
}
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
hub_land() {
    [[ -s "$HUB/late" ]] || return 0
    rm -f "$HUB/on/$(<"$HUB/late")"
    : > "$HUB/late"
}
# hub_remove <name>: exit 0 removed, 1 the client saw a failure, 2 not there.
hub_remove() {
    local nth
    (( REMOVALS_FAIL )) && return 1
    nth=$(( $(<"$HUB/removals") + 1 ))
    echo "$nth" > "$HUB/removals"
    if [[ "$nth" -eq "$LATE_NTH" ]]; then
        printf '%s' "$1" > "$HUB/late"
        cp "$HUB/steps" "$HUB/late-step"
        return 1
    fi
    [[ -e "$HUB/on/$1" ]] || return 2
    rm -f "$HUB/on/$1"
}
gh() {
    local step name="" a rc=0 hook="$HOOK"
    step=$(( $(<"$HUB/steps") + 1 ))
    echo "$step" > "$HUB/steps"
    if [[ -n "$hook" && "$step" -eq "$HOOK_AT" ]]; then
        ( HOOK="" DIE_AT=0; "$hook" ) >/dev/null 2>&1
    fi
    [[ "$step" -eq "$LAND_AT" ]] && hub_land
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
            for a in "$@"; do name="${a#fleet:}"; done
            hub_remove "$name" || rc=$?
            [[ "$rc" -ne 1 ]] || return 1
            ;;
        "label delete "*)
            hub_remove "${3#fleet:}" || rc=$?
            [[ "$rc" -ne 2 ]] || echo "HTTP 404: Not Found (https://api.github.com/)" >&2
            [[ "$rc" -eq 0 ]] || return 1
            ;;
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
    export FLEET_TEST_HOST=mac FLEET_STATE_DIR="$HOST_STATE" FLEET_DISPATCH_ID="${1:-D2}"
    CLAIMS_DIR="$HOST_CLAIMS"
    printf '%s\n' "$FLEET_DISPATCH_ID" > "$FLEET_STATE_DIR/dispatch-current/epic-steward"
    steward_record epic-steward
    cmd_steward_claim 70 epic-steward || rc=$?
    find "$HUB/on" -name "${MINE#fleet:}*" > "$HUB/claim-on"
    echo "$rc" > "$HUB/claim-rc"
}
# The next two are commands of dispatch D1, which may have ended by then.
hub_release() { FLEET_DISPATCH_ID="${1:-D1}" cmd_steward_release 70 epic-steward; }
late_claim()  { FLEET_DISPATCH_ID=D1 cmd_steward_claim 70 epic-steward; }
# The pane's claim was won and its label is on, and no other of the pane's.
hub_held() {
    [[ "$(<"$HUB/claim-rc")" == 0 && "$(hub_mine)" == 1 && -e "$(<"$HUB/claim-on")" ]]
}
# A claim that meets another host's label, which goes before its first removal.
RIVAL="fleet:stewarding-windows-pool-2.70-0a1b2c3d4e"
rival_leaves() { rm -f "$HUB/on/${RIVAL#fleet:}"; }
contended_claim() {
    rm -f "$HUB"/on/*
    hub_label "$RIVAL" 60
    HOOK=rival_leaves HOOK_AT=4 hub_claim
}
sweep_own()   { CLEANUP_OWN_HOST=1 cmd_cleanup_gh "jakildev/IrredenEngine"; }
sweep_other() {
    export FLEET_TEST_HOST=linux FLEET_STATE_DIR="$HUB-linux/state"
    CLAIMS_DIR="$HUB-linux/claims"
    CLEANUP_OWN_HOST=0 cmd_cleanup_gh "jakildev/IrredenEngine"
}
# every_order <first> <second>: <second> runs whole before each gh call of
# <first>, until <first> has no such call. Prints the orders in which the claim
# was won but its label is not the one on, how many orders ran, and in how many
# the claim was refused.
every_order() {
    local first="$1" second="$2" k wrong="" ran=0 refused=0
    hub_init "$first-$second"
    for (( k = 1; k <= 60; k++ )); do
        hub_reset
        hub_leftover
        ( HOOK="$second" HOOK_AT=$k; "$first" ) >/dev/null 2>&1 || true
        [[ "$first" != hub_claim && ! -e "$HUB/claim-rc" ]] && break
        [[ "$first" == hub_claim && "$k" -gt "$(<"$HUB/steps")" ]] && break
        ran=$((ran + 1))
        if [[ "$(<"$HUB/claim-rc")" != 0 ]]; then
            refused=$((refused + 1))
        elif ! hub_held; then
            wrong+=" $k"
        fi
    done
    printf '%s|%s|%s\n' "$wrong" "$ran" "$refused"
}
# every_death <actor>: it dies at each gh call, then a sweep and a claim run.
# Prints the deaths after which the claim was not won, and how many there were.
every_death() {
    local actor="$1" k stuck="" ran=0
    hub_init "death-$actor"
    for (( k = 1; k <= 60; k++ )); do
        hub_reset
        hub_leftover
        ( DIE_AT=$k; "$actor" ) >/dev/null 2>&1 || true
        [[ -e "$HUB/died" ]] || break
        ran=$((ran + 1))
        ( sweep_own; hub_claim D3 ) >/dev/null 2>&1
        hub_held || stuck+=" $k"
    done
    printf '%s|%s\n' "$stuck" "$ran"
}
# every_late <actor>: each removal <actor> issues fails for its client and lands
# later: before each following gh call, up to the end of the pane's next claim,
# or after it. Prints the cases in which a won claim lost its label, and how many
# claims were won.
every_late() {
    local actor="$1" nth land last lost="" won=0
    hub_init "late-$actor"
    for (( nth = 1; nth <= 20; nth++ )); do
        last=60
        for (( land = 1; land <= last + 1; land++ )); do
            hub_reset
            hub_leftover
            (
                LATE_NTH=$nth LAND_AT=$land
                "$actor" || true
                [[ -e "$HUB/late" ]] || exit 0
                [[ "$(cat "$HUB/claim-rc" 2>/dev/null)" == 0 ]] || hub_claim
            ) >/dev/null 2>&1 || true
            [[ -e "$HUB/late" ]] || break 2
            last=$(<"$HUB/steps")
            # A landing before the removal was issued is no case.
            (( land > $(<"$HUB/late-step") )) || continue
            hub_land
            [[ "$(<"$HUB/claim-rc")" == 0 ]] || continue
            won=$((won + 1))
            [[ "$(hub_mine)" == 1 ]] || lost+=" $nth/$land"
        done
    done
    printf '%s|%s\n' "$lost" "$won"
}

ORDERS=(sweep_own-hub_claim sweep_other-hub_claim hub_claim-sweep_own hub_claim-sweep_other
    hub_release-hub_claim hub_claim-hub_release late_claim-hub_claim hub_claim-late_claim)
LATE_ACTORS=(sweep_own sweep_other hub_claim hub_release contended_claim)
for order in "${ORDERS[@]}"; do
    every_order "${order%-*}" "${order#*-}" > "$TMPROOT/$order" &
done
for actor in sweep_own hub_claim; do every_death "$actor" > "$TMPROOT/death-$actor" & done
for actor in "${LATE_ACTORS[@]}"; do every_late "$actor" > "$TMPROOT/late-$actor" & done
wait

echo "T13: a won claim keeps its label beside a sweep or an ended dispatch's command"
for order in "${ORDERS[@]}"; do
    what="${order#*-} before each call of ${order%-*}"
    IFS='|' read -r wrong ran refused < "$TMPROOT/$order"
    assert_eq "$wrong" "" "$what ($ran orders)"
    (( ran > 1 && refused < ran )) || bad "$what: $ran orders ran, $refused refused"
    # Two claims at once may cost the live one a refusal; nothing else may.
    [[ "$order" == hub_claim-late_claim || "$refused" -eq 0 ]] \
        || bad "$what: the claim was refused in $refused orders"
done

echo "T14: a removal that lands after its client gave up never takes a later claim"
for actor in "${LATE_ACTORS[@]}"; do
    IFS='|' read -r lost won < "$TMPROOT/late-$actor"
    assert_eq "$lost" "" "each removal of $actor, landing at every later call ($won won claims)"
    (( won > 2 )) || bad "$actor: only $won claims were won"
done

echo "T15: a sweep or claim that dies at any call does not block the pane's next claim"
for actor in sweep_own hub_claim; do
    IFS='|' read -r stuck ran < "$TMPROOT/death-$actor"
    assert_eq "$stuck" "" "$actor dying at each call ($ran deaths)"
    (( ran > 2 )) || bad "$actor: only $ran deaths ran"
done

echo "T16: a failed removal is asked again, or replayed for its own claim only"
hub_init fails
queued() { find "$FLEET_ORPHANS_DIR" -name '*stewarding*' | wc -l | tr -d ' '; }
cleanup_as_linux() (
    export FLEET_TEST_HOST=linux FLEET_STATE_DIR="$HUB-linux/state"
    CLAIMS_DIR="$HUB-linux/claims"
    cmd_cleanup --gh
)
hub_leftover
out=$(REMOVALS_FAIL=1; sweep_own 2>&1)
case "$out" in
    *"WARN could not remove '$MINE"*) ok "a failed sweep is reported" ;;
    *) bad "sweep output missing the failure line: $out" ;;
esac
( REMOVALS_FAIL=1; hub_claim ) >/dev/null 2>&1
assert_eq "$(<"$HUB/claim-rc")" 1 "a claim that cannot clear a leftover label is refused"
assert_eq "$(queued)" 0 "neither queues a removal"
( REMOVALS_FAIL=1; hub_release D1 ) >/dev/null 2>&1 || true
assert_eq "$(queued)" 1 "a failed release queues its claim's label"
( hub_claim ) >/dev/null 2>&1
cleanup_as_linux >/dev/null 2>&1
assert_eq "$(queued) $(hub_mine)" "0 1" "the replay ends and leaves the pane's next claim"
( REMOVALS_FAIL=1; hub_release D2 ) >/dev/null 2>&1 || true
cleanup_as_linux >/dev/null 2>&1
assert_eq "$(queued) $(hub_mine)" "0 0" "the replay removes a label that is still on"

echo "T17: labels an older fleet-claim named without a token"
hub_reset
hub_label "$MINE" 60
write_orphan_sentinel "jakildev/IrredenEngine" 70 "$MINE" \
    "cleanup --gh: steward remove-label failed" 2>/dev/null
cleanup_as_linux >/dev/null 2>&1
assert_eq "$(queued) $(hub_mine)" "0 1" "a queued removal of a shared name is dropped"
( hub_claim ) >/dev/null 2>&1
hub_on "$MINE" && bad "a claim left the pane's old label on" || ok "a claim clears the pane's old label"
assert_eq "$(<"$HUB/claim-rc") $(hub_mine)" "0 1" "and is won"
hub_reset
hub_label "$MINE" 46800
( sweep_own ) >/dev/null 2>&1
assert_eq "$(hub_mine)" 0 "a sweep removes a stale one"
# legacy_claim <dispatch> [<current-dispatch>]: a 13-hour-old claim that an older
# fleet-claim made for that dispatch. The pane's live dispatch is <current-dispatch>.
legacy_claim() {
    hub_reset
    hub_label "$MINE" 46800
    printf '{"umbrella":70,"repo":"engine","agent":"epic-steward","dispatch_id":"%s"}\n' "$1" \
        > "$CLAIMS_DIR/_steward-engine-70-epic-steward.json"
    printf '%s\n' "${2:-$1}" > "$FLEET_STATE_DIR/dispatch-current/epic-steward"
    steward_record epic-steward
}
legacy_claim D1
( sweep_own ) >/dev/null 2>&1
hub_on "$MINE" && ok "a sweep keeps the one its live dispatch holds" || bad "a sweep took a live claim without a token"
( hub_release D2 ) >/dev/null 2>&1
( FLEET_DISPATCH_ID=D2 cmd_steward_claim 70 epic-steward ) >/dev/null 2>&1 && bad "a claim was won over a live one"
hub_on "$MINE" && ok "another dispatch's release and claim leave it" || bad "another dispatch took it"
( hub_release D1 ) >/dev/null 2>&1
assert_eq "$(hub_mine)" 0 "its own dispatch releases it"
legacy_claim D1
( hub_claim D1 ) >/dev/null 2>&1
hub_on "$MINE" && bad "the old label is still on" || ok "its own dispatch can claim again"
assert_eq "$(<"$HUB/claim-rc") $(hub_mine)" "0 1" "and holds the umbrella by the new label"
legacy_claim D1 D2
( sweep_own ) >/dev/null 2>&1
assert_eq "$(hub_mine)" 0 "a sweep removes the one of an ended dispatch"
rm -f "$CLAIMS_DIR"/_steward-*

echo "T18: a command of an ended dispatch, or of none, leaves the pane's live claim"
hub_reset
( hub_claim D1; hub_release D1; hub_claim D2 ) >/dev/null 2>&1
rc=0
( hub_release D1 ) >/dev/null 2>&1 || rc=$?
hub_held && ok "a retried release (exit $rc)" || bad "a retried release took the newer claim"
( late_claim ) >/dev/null 2>&1 && bad "a retried claim was won over the live one"
hub_held && ok "a retried claim is refused" || bad "a retried claim took the newer claim"
( cmd_steward_claim 70 epic-steward ) >/dev/null 2>&1 && bad "a claim with no dispatch was won"
( cmd_steward_release 70 epic-steward ) >/dev/null 2>&1 || true
hub_held && ok "a claim and a release with no dispatch id" || bad "a command with no dispatch id took it"
( hub_release D2 ) >/dev/null 2>&1
assert_eq "$(hub_mine)" 0 "its own dispatch still releases it"
( unset FLEET_DISPATCH_ID; rm -f "$FLEET_STATE_DIR/dispatch/pane-2.json"
  cmd_steward_claim 70 epic-steward; cmd_steward_release 70 epic-steward ) >/dev/null 2>&1
assert_eq "$? $(hub_mine)" "0 0" "a session with no dispatch id claims and releases its own"

echo "T19: a late removal and a new claim by one dispatch, with the clock set back between"
hub_reset
(
    # Every clock read returns the same millisecond.
    python3() {
        [[ "$1" == -c && "$2" == *time_ns* ]] || { command python3 "$@"; return; }
        command python3 -c "import time; time.time_ns = lambda: 1766000000000000000
$2" "${@:3}"
    }
    hub_claim D1
    LATE_NTH=1 hub_release D1
    hub_claim D1
    hub_land
) >/dev/null 2>&1
[[ -e "$HUB/late" ]] || bad "no removal was late"
assert_eq "$(<"$HUB/claim-rc") $(hub_mine)" "0 1" "the new claim keeps its label"

echo "T20: two umbrellas of one dispatch, both claimed at the same moment"
# Every token this shell makes ends in the same characters.
python3() {
    local out rc=0
    out=$(command python3 "$@") || rc=$?
    [[ "$1" == -c && "$out" =~ ^[0-9a-z]{4,5}$ ]] && out="${out//?/a}"
    [[ -z "$out" ]] || printf '%s\n' "$out"
    return "$rc"
}
# GitHub with two umbrellas: a directory for each, with a file per label on it.
gh() {
    local umbrella="" a found=1
    [[ "$*" =~ issues/([0-9]+)/ || "$*" =~ ^issue\ edit\ ([0-9]+)\  ]] && umbrella="${BASH_REMATCH[1]}"
    case "$*" in
        "api "*"/labels --method POST"*)
            for a in "$@"; do [[ "$a" == labels\[\]=* ]] && : > "$TWO/$umbrella/${a#labels[]=fleet:}"; done ;;
        "api "*"/labels?"*) printf '[%s]\n' "$(two_list "$umbrella")" ;;
        "api "*"/events"*)
            [[ "$umbrella" == 70 ]] && hub_stamp "$(( $(date +%s) - 7200 ))" || hub_stamp "$(date +%s)" ;;
        "issue edit "*) for a in "$@"; do :; done; rm -f "$TWO/$umbrella/${a#fleet:}" ;;
        "label delete "*)
            for a in 70 71; do
                [[ -e "$TWO/$a/${3#fleet:}" ]] && found=0
                rm -f "$TWO/$a/${3#fleet:}"
            done
            (( found == 0 )) || { echo "HTTP 404: Not Found" >&2; return 1; } ;;
        "issue list "*"--label fleet:epic"*)
            [[ "$*" == *IrredenEngine* ]] && printf '[{"number":70,"labels":%s},{"number":71,"labels":%s}]\n' \
                "$(two_list 70)" "$(two_list 71)" ;;
        *" list "*) echo "[]" ;;
    esac
    return 0
}
two_list() { HUB="$TWO/list-$1" hub_list; }
two_on() { echo "$(find "$TWO/70" -type f | wc -l | tr -d ' ') $(find "$TWO/71" -type f | wc -l | tr -d ' ')"; }
two_claims() {
    rm -rf "$TWO"
    mkdir -p "$TWO/70" "$TWO/71" "$TWO/list-70" "$TWO/list-71"
    ln -s ../70 "$TWO/list-70/on"
    ln -s ../71 "$TWO/list-71/on"
    printf 'D1\n' > "$FLEET_STATE_DIR/dispatch-current/epic-steward"
    steward_record epic-steward
    ( export FLEET_DISPATCH_ID=D1
      cmd_steward_claim 70 epic-steward && cmd_steward_claim 71 epic-steward ) >/dev/null 2>&1
}
TWO="$TMPROOT/two"
two_claims && assert_eq "$(two_on)" "1 1" "both are won" || bad "a claim was refused"
( FLEET_DISPATCH_ID=D1 cmd_steward_release 70 epic-steward ) >/dev/null 2>&1
assert_eq "$(two_on)" "0 1" "a release of one leaves the other"
two_claims || bad "a claim was refused"
rm -f "$FLEET_STATE_DIR/dispatch/pane-2.json"
( sweep_own ) >/dev/null 2>&1
assert_eq "$(two_on)" "0 1" "a sweep of one leaves the other"
two_claims || bad "a claim was refused"
rm -f "$TWO"/70/*
cp "$TWO"/71/* "$TWO/70/"
( FLEET_DISPATCH_ID=D1 cmd_steward_claim 70 epic-steward ) >/dev/null 2>&1 || bad "the claim over a copied label was refused"
assert_eq "$(two_on)" "1 1" "a claim that clears a label copied from the other leaves the other"

echo
echo "================================"
echo "  PASS: $PASS    FAIL: $FAIL"
echo "================================"
[[ "$FAIL" -eq 0 ]]
