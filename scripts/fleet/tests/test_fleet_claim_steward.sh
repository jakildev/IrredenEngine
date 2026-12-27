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

echo "T12: a failed removal never takes the label of a later claim"
# GitHub as state: LIVE_LABEL exists while this host's label is on umbrella 70,
# and GH_EDIT_FAILS makes every label edit fail.
LIVE_LABEL="$TMPROOT/live-label"
GH_EDIT_FAILS=0
gh() {
    case "${1:-} ${2:-}" in
        "issue edit")
            (( GH_EDIT_FAILS )) && return 1
            [[ "$*" == *"issue edit 70 "*"--remove-label $MINE"* ]] && rm -f "$LIVE_LABEL"
            sweep_gh "$@"
            ;;
        "issue list")
            if [[ -e "$LIVE_LABEL" ]]; then sweep_gh "$@"; else echo "[]"; fi
            ;;
        *) sweep_gh "$@" ;;
    esac
}
follower() { STALE_AT="$1" cmd_cleanup --gh --own-host 2>&1; }
queued() { find "$FLEET_ORPHANS_DIR" -name '*stewarding*' 2>/dev/null | wc -l | tr -d ' '; }
label_state() { [[ -e "$LIVE_LABEL" ]] && echo present || echo absent; }
# The same pane claims umbrella 70 again under a live dispatch.
reclaim() {
    touch "$LIVE_LABEL"
    printf '%s\n' '{"umbrella":70,"repo":"engine","agent":"epic-steward","dispatch_id":"D2"}' > "$STAMP"
    printf 'D2\n' > "$FLEET_STATE_DIR/dispatch-current/epic-steward"
    steward_record epic-steward
}
end_pass() { rm -f "$STAMP" "$FLEET_STATE_DIR/dispatch/pane-2.json"; }

end_pass
touch "$LIVE_LABEL"
GH_EDIT_FAILS=1
out=$(follower "$PAST_BACKSTOP_AT")
assert_eq "$(label_state)" present "the follower's removal of the dead label fails"
case "$out" in
    *"WARN could not remove stale '$MINE'"*) ok "the failed sweep is reported" ;;
    *) bad "sweep output missing the failure line: $out" ;;
esac
assert_eq "$(queued)" 0 "the failed sweep queues no removal by name"
GH_EDIT_FAILS=0
# The authoritative host's sweep takes the dead label, then the pane claims again.
rm -f "$LIVE_LABEL"
reclaim
follower "$(ago 10)" >/dev/null
assert_eq "$(label_state)" present "the new live claim survives the follower's next run"

end_pass
follower "$PAST_BACKSTOP_AT" >/dev/null
assert_eq "$(label_state)" absent "a dead label left by a failed sweep goes on the next one"

touch "$LIVE_LABEL"
GH_EDIT_FAILS=1
cmd_steward_release 70 epic-steward >/dev/null 2>&1 || true
assert_eq "$(queued)" 1 "a failed steward-release queues its removal"
GH_EDIT_FAILS=0
reclaim
follower "$(ago 10)" >/dev/null
assert_eq "$(label_state)" present "a queued release leaves the pane's new live claim"
assert_eq "$(queued)" 0 "the overtaken release is dropped from the queue"
end_pass
GH_EDIT_FAILS=1
cmd_steward_release 70 epic-steward >/dev/null 2>&1 || true
GH_EDIT_FAILS=0
follower "$(ago 10)" >/dev/null
assert_eq "$(label_state)" absent "a queued release with no new claim is still replayed"

echo
echo "================================"
echo "  PASS: $PASS    FAIL: $FAIL"
echo "================================"
[[ "$FAIL" -eq 0 ]]
