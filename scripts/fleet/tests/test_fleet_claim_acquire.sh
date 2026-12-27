#!/usr/bin/env bash
# Tests for fleet-claim's atomic-claim primitive (_acquire_label_on) and its
# pure decision seam (_claim_decision).
#
# A claimant wins only as the sole holder of the prefix: if others are present
# and it is the lex-min it drops and retries (so a simultaneous race converges
# to one winner); if an earlier/lex-smaller holder remains it yields. Two
# same-prefix claims can therefore never coexist regardless of arrival order
# or lex order.
#
# _claim_decision is table-tested directly (pure, no gh). _acquire_label_on is
# driven end-to-end through a stateful gh stub for the terminal behaviors
# (two-read sole-holder win, persistent-holder yield).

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

assert_eq() {
    local actual="$1" expected="$2" msg="$3"
    if [[ "$actual" == "$expected" ]]; then
        PASS=$((PASS + 1))
        echo "  ok: $msg"
    else
        FAIL=$((FAIL + 1))
        echo "  FAIL: $msg"
        echo "        expected: '$expected'"
        echo "        actual:   '$actual'"
    fi
}

assert_exit() {
    local actual_exit="$1" expected_exit="$2" msg="$3"
    if [[ "$actual_exit" -eq "$expected_exit" ]]; then
        PASS=$((PASS + 1))
        echo "  ok: $msg"
    else
        FAIL=$((FAIL + 1))
        echo "  FAIL: $msg"
        echo "        expected exit: $expected_exit"
        echo "        actual exit:   $actual_exit"
    fi
}

# Source fleet-claim as a library (defines helpers, skips the dispatch). Clear
# positional args first so the script's top-level --repo parse is a no-op.
set --
FLEET_CLAIM_LIB=1 source "$FLEET_CLAIM"

# Label names used throughout. opus-worker-1 is lex-SMALLER than
# sonnet-fleet-2 ('o' 0x6f < 's' 0x73).
P="fleet:reviewing-windows-"
SMALL="${P}opus-worker-1"
LARGE="${P}sonnet-fleet-2"

echo "== _claim_decision (pure) =="

# T1: sole holder → win.
echo "T1: sole holder of the prefix → win"
assert_eq "$(_claim_decision "$SMALL" "$SMALL")" "win" \
    "only my label present → win"

# T2: I am the later, lex-smaller claimant; an existing holder is present —
# this must return 'retry' (drop + re-acquire alone), never an outright
# co-win.
echo "T2: later lex-smaller claimant + existing holder → retry (NOT win)"
assert_eq "$(_claim_decision "$SMALL" "$SMALL" "$LARGE")" "retry" \
    "lex-min among present holders → retry, not a co-win"

# T3: I am the lex-larger of two present holders → yield to the smaller one.
echo "T3: lex-larger claimant + lex-smaller holder present → lose"
assert_eq "$(_claim_decision "$LARGE" "$SMALL" "$LARGE")" "lose" \
    "an earlier/lex-smaller holder remains → lose"

# T4: order-independence — the matching set is the same regardless of the
# order labels are passed; decision must not depend on arg order.
echo "T4: decision is independent of argument order"
assert_eq "$(_claim_decision "$LARGE" "$LARGE" "$SMALL")" "lose" \
    "reversed arg order still yields lose for the lex-larger label"

# T5: three-way contention — lex-min wins-to-retry, the rest lose.
echo "T5: three present holders — only the lex-min retries"
THIRD="${P}sonnet-fleet-9"
assert_eq "$(_claim_decision "$SMALL" "$SMALL" "$LARGE" "$THIRD")" "retry" \
    "lex-min of three → retry"
assert_eq "$(_claim_decision "$LARGE" "$SMALL" "$LARGE" "$THIRD")" "lose" \
    "middle of three → lose"
assert_eq "$(_claim_decision "$THIRD" "$SMALL" "$LARGE" "$THIRD")" "lose" \
    "lex-max of three → lose"

echo "== _acquire_label_on (end-to-end via gh stub) =="

# Stateful gh stub. STUB_HOLDERS = labels already present on the target; live
# reads return those plus the current candidate. Removal is a no-op success.
STUB_HOLDERS=""
STUB_POST_LOG=""
gh() {
    case "${1:-}" in
        api)
            local posted="" slurp=0 a
            for a in "$@"; do
                case "$a" in
                    labels\[\]=*) posted="${a#labels[]=}" ;;
                    --slurp) slurp=1 ;;
                esac
            done
            if [[ -n "$posted" && -n "$STUB_POST_LOG" ]]; then
                printf 'POST\n' >> "$STUB_POST_LOG"
            fi
            local out='[' first=1 h
            for h in $STUB_HOLDERS ${posted:-$STUB_MINE}; do
                [[ $first -eq 1 ]] || out+=','
                out+="{\"name\":\"$h\"}"
                first=0
            done
            out+=']'
            if [[ "$slurp" -eq 1 ]]; then
                printf '[%s]\n' "$out"
            else
                printf '%s\n' "$out"
            fi
            return 0
            ;;
        issue|pr|label)
            return 0  # edit/remove-label/etc. → no-op success
            ;;
        *)
            return 0
            ;;
    esac
}

# Keep retries/sleeps test-fast and deterministic.
export FLEET_CLAIM_NO_SLEEP=1
export FLEET_CLAIM_ACQUIRE_RETRIES=2

# T6: no existing holder → sole-holder win (exit 0).
echo "T6: no existing holder → acquire succeeds"
STUB_HOLDERS=""
STUB_MINE="$SMALL"
rc=0
_acquire_label_on "owner/repo" 1 "$SMALL" "$P" >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 0 "sole holder → exit 0 (own the lock)"

# T7: persistent lex-LARGER holder, I am lex-smaller and arrive later. I
# retry (drop + re-POST) but the holder never yields, so after the bounded
# retries I lose. Critically: I do NOT co-win.
echo "T7: later lex-smaller claimant vs persistent holder → yield (exit 1)"
STUB_HOLDERS="$LARGE"
STUB_MINE="$SMALL"
STUB_POST_LOG=$(mktemp "${TMPDIR:-/tmp}/fleet-claim-posts.XXXXXX")
unset FLEET_CLAIM_NO_SLEEP
export FLEET_CLAIM_ACQUIRE_SETTLE_SECS=1
rc=0
_acquire_label_on "owner/repo" 1 "$SMALL" "$P" >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 1 "persistent holder present → exit 1 (never a co-win)"
post_count=$(wc -l < "$STUB_POST_LOG" | tr -d ' ')
if [[ "$post_count" -le $((FLEET_CLAIM_ACQUIRE_RETRIES + 1)) ]]; then
    PASS=$((PASS + 1))
    echo "  ok: persistent holder stays within the per-pass POST ceiling"
else
    FAIL=$((FAIL + 1))
    echo "  FAIL: persistent holder used $post_count POSTs; ceiling is $((FLEET_CLAIM_ACQUIRE_RETRIES + 1))"
fi
rm -f "$STUB_POST_LOG"
STUB_POST_LOG=""
unset FLEET_CLAIM_ACQUIRE_SETTLE_SECS
export FLEET_CLAIM_NO_SLEEP=1

# T7b: zero configured retries make no acquisition attempt.
echo "T7b: zero retries reports zero attempts"
STUB_HOLDERS="$LARGE"
STUB_MINE="$SMALL"
export FLEET_CLAIM_ACQUIRE_RETRIES=0
rc=0
output=$(_acquire_label_on "owner/repo" 1 "$SMALL" "$P" 2>&1) || rc=$?
assert_exit "$rc" 1 "zero retries → exit 1"
assert_eq "$([[ "$output" == *"gave up after 0 attempt(s)"* ]] && echo 1 || echo 0)" 1 \
    "zero retries report no acquisition attempts"
export FLEET_CLAIM_ACQUIRE_RETRIES=2

# T8: persistent lex-SMALLER holder, I am lex-larger → immediate yield.
echo "T8: lex-larger claimant vs lex-smaller holder → yield (exit 1)"
STUB_HOLDERS="$SMALL"
STUB_MINE="$LARGE"
rc=0
_acquire_label_on "owner/repo" 1 "$LARGE" "$P" >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 1 "earlier/lex-smaller holder remains → exit 1"

echo "== _acquire_label_on force-sweep of a dead persistent holder (#2099) =="

# When the lex-min retry loop exhausts against a holder that never yields — a
# dead/abandoned (classically cross-host) claimant — a live lex-smaller
# claimant would lose the tie-break forever. The exhaustion path force-sweeps
# any TTL-stale holder once, then re-acquires. Stateful gh stub: POST
# echoes holders + posted; verification GETs echo holders + the candidate;
# events → STUB_EVENTS_TS for label_added_epoch; remove-label mutates holders.
STUB_EVENTS_TS="2020-01-01T00:00:00Z"   # long past any TTL → holder is sweepable
STUB_PAGE1_HOLDERS=""
STUB_PAGE2_HOLDERS=""
STUB_CALL_LOG=""
gh() {
    case "${1:-}" in
        api)
            [[ -z "$STUB_CALL_LOG" ]] || printf '%s\n' "$*" >> "$STUB_CALL_LOG"
            local a posted="" is_events=0 paginate=0 slurp=0
            for a in "$@"; do
                case "$a" in
                    labels\[\]=*) posted="${a#labels[]=}" ;;
                    *events*) is_events=1 ;;
                    --paginate) paginate=1 ;;
                    --slurp) slurp=1 ;;
                esac
            done
            if [[ "$is_events" -eq 1 ]]; then
                printf '%s\n' "$STUB_EVENTS_TS"
                return 0
            fi
            local visible_holders="$STUB_PAGE1_HOLDERS"
            if [[ -n "$posted" || "$paginate" -eq 1 ]]; then
                visible_holders+=" ${STUB_PAGE2_HOLDERS}"
            fi
            local out='[' first=1 h
            for h in $visible_holders ${posted:-$STUB_MINE}; do
                [[ $first -eq 1 ]] || out+=','
                out+="{\"name\":\"$h\"}"
                first=0
            done
            out+=']'
            if [[ "$slurp" -eq 1 ]]; then
                printf '[%s]\n' "$out"
            else
                printf '%s\n' "$out"
            fi
            return 0
            ;;
        issue|pr)
            local args=("$@") i rl=""
            for (( i = 0; i < ${#args[@]}; i++ )); do
                [[ "${args[i]}" == "--remove-label" ]] && rl="${args[i+1]}"
            done
            if [[ -n "$rl" ]]; then
                local newh="" h
                for h in $STUB_PAGE1_HOLDERS; do
                    [[ "$h" == "$rl" ]] || newh+=" $h"
                done
                STUB_PAGE1_HOLDERS="${newh# }"
                newh=""
                for h in $STUB_PAGE2_HOLDERS; do
                    [[ "$h" == "$rl" ]] || newh+=" $h"
                done
                STUB_PAGE2_HOLDERS="${newh# }"
            fi
            return 0
            ;;
        *) return 0 ;;
    esac
}

export FLEET_TEST_HOST="mac"
HBROOT=$(mktemp -d)
HEARTBEATS_DIR="$HBROOT/heartbeats"
# The amending force-sweep is fenced on the per-PR amend lock its one real
# caller (cmd_amending_claim) holds; the amending cases below take it the
# same way. Sandboxed so the lock and record never touch the live ~/.fleet.
export FLEET_STATE_DIR="$HBROOT/state"
FLEET_AMEND_SNAPSHOTS_DIR="$HBROOT/amend-snapshots"
mkdir -p "$HEARTBEATS_DIR" "$FLEET_STATE_DIR/dispatch-current" "$FLEET_AMEND_SNAPSHOTS_DIR"
amending_acquire() { _amend_lock_acquire 1 && { _acquire_label_on "$@"; local rc=$?; _amend_lock_release 1; return $rc; }; }
STUB_CALL_LOG="$HBROOT/gh-calls.log"
touch "$STUB_CALL_LOG"
trap 'rm -rf "$HBROOT"' EXIT

# T9: dead persistent reviewing holder, past TTL → force-swept, I re-acquire.
# The acquire prefix is the canonical host-agnostic "fleet:reviewing-" (the
# <host> is part of the label, not the prefix) — that's what the real
# review-claim path passes, and what the force-sweep's prefix gate matches.
RP="fleet:reviewing-"
echo "T9: lex-min claimant vs TTL-stale persistent holder → force-sweep + win"
STUB_PAGE1_HOLDERS=""
STUB_PAGE2_HOLDERS="$LARGE"
STUB_MINE=""
control=$(gh api "repos/owner/repo/issues/1/labels?per_page=100")
assert_eq "$control" "[]" "page-2 holder is absent when --paginate is omitted"
STUB_MINE="$SMALL"
: > "$STUB_CALL_LOG"
rc=0
_acquire_label_on "owner/repo" 1 "$SMALL" "$RP" >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 0 "TTL-stale reviewing holder force-swept → exit 0 (took the lock)"
# Every label read — the per-attempt verification GETs and the sweep's own —
# must page; a single unpaged read would hide the page-2 holder.
paginate_calls=$(grep -Fc \
    "api repos/owner/repo/issues/1/labels?per_page=100 --paginate" \
    "$STUB_CALL_LOG" || true)
unpaged_reads=$(grep -F "api repos/owner/repo/issues/1/labels" "$STUB_CALL_LOG" \
    | grep -Fv -- '--method POST' | grep -Fvc -- '--paginate' || true)
assert_eq "$(( paginate_calls >= 1 ))" "1" \
    "stale-holder sweep requests 100-item pages and pagination"
assert_eq "$unpaged_reads" "0" \
    "no label read on the acquire path omits pagination"

# T10: dead cross-host amending holder, basename collides with a live local
# worker. Host-qualified heartbeat check does NOT vouch for the cross-host
# owner, so the stale label is force-swept.
echo "T10: cross-host dead amending holder (basename collision) → force-sweep + win"
AP="fleet:amending-"
AMINE="${AP}mac-worker-2"          # lex-smaller than windows-worker-1
ADEAD="${AP}windows-worker-1"
touch "$HEARTBEATS_DIR/worker-1"   # live LOCAL worker-1 (spoof bait)
STUB_PAGE1_HOLDERS="$ADEAD"
STUB_PAGE2_HOLDERS=""
STUB_MINE="$AMINE"
rc=0
amending_acquire "owner/repo" 1 "$AMINE" "$AP" >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 0 "cross-host amending holder force-swept despite local same-basename heartbeat → exit 0"

# T11: live SAME-HOST amending holder with a fresh heartbeat → NOT swept; the
# lex-min claimant correctly yields rather than stealing an active amend.
echo "T11: live same-host amending holder (fresh heartbeat) → not swept, yield"
ALIVE="${AP}mac-worker-3"
AMINE2="${AP}mac-worker-1"          # lex-smaller than mac-worker-3
touch "$HEARTBEATS_DIR/worker-3"   # owner of the held label is alive
STUB_PAGE1_HOLDERS="$ALIVE"
STUB_PAGE2_HOLDERS=""
STUB_MINE="$AMINE2"
rc=0
amending_acquire "owner/repo" 1 "$AMINE2" "$AP" >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 1 "live same-host amending owner kept → exit 1 (yield, no theft)"

# T12: same-host amending holder past TTL whose owning DISPATCH has been
# superseded. Its pane heartbeat is fresh — every role's step 0 touches
# that file under the same worktree basename, so a later reviewer/merger
# dispatch into the pane would renew a dead claim forever. The ownership record
# names dispatch D1; the worktree is now on D2, which proves the owner ended.
# Force-swept, claimant wins. T11 is the control: identical geometry minus
# the two records, still yields.
echo "T12: same-host amending holder with a superseded dispatch → force-sweep + win"
ADEAD2="${AP}mac-worker-5"
AMINE3="${AP}mac-worker-4"          # lex-smaller than mac-worker-5
touch "$HEARTBEATS_DIR/worker-5"   # pane alive, iteration dead
printf '{"pr":1,"agent":"worker-5","acquired_epoch":1,"dispatch_id":"D1"}\n' \
    > "$FLEET_AMEND_SNAPSHOTS_DIR/1.json"
printf 'D2\n' > "$FLEET_STATE_DIR/dispatch-current/worker-5"
STUB_PAGE1_HOLDERS="$ADEAD2"
STUB_PAGE2_HOLDERS=""
STUB_MINE="$AMINE3"
rc=0
amending_acquire "owner/repo" 1 "$AMINE3" "$AP" >/dev/null 2>&1 || rc=$?
assert_exit "$rc" 0 "superseded-dispatch amending holder force-swept despite a fresh pane heartbeat → exit 0"

echo
# Cross-host holders outlive the local TTL even on the acquire retry path.
STUB_PAGE1_HOLDERS=""
two_hours_ago=$(python3 -c 'import time; print(time.strftime("%Y-%m-%dT%H:%M:%SZ",time.gmtime(time.time()-7200)))' | tr -d '\r')
for prefix in fleet:reviewing- fleet:resolving- fleet:planning-; do
    STUB_MINE="${prefix}mac-worker-1"
    STUB_PAGE2_HOLDERS="${prefix}windows-worker-2"
    STUB_EVENTS_TS="$two_hours_ago"
    _sweep_stale_prefix_holders owner/repo 1 "$prefix" "$STUB_MINE" || true
    assert_eq "$STUB_PAGE2_HOLDERS" "${prefix}windows-worker-2" "$prefix survives two hours"
    STUB_EVENTS_TS="2020-01-01T00:00:00Z"
    _sweep_stale_prefix_holders owner/repo 1 "$prefix" "$STUB_MINE" || true
    assert_eq "$STUB_PAGE2_HOLDERS" "" "$prefix expires after the remote backstop"
done

mkdir -p "$FLEET_STATE_DIR/dispatch"
printf '%s\n' '{"agent":"pool-2","target":"plan:engine:42"}' > "$FLEET_STATE_DIR/dispatch/planner.json"
STUB_MINE="fleet:planning-mac-pool-1"
STUB_PAGE2_HOLDERS="fleet:planning-mac-pool-2"
STUB_EVENTS_TS="$two_hours_ago"
_sweep_stale_prefix_holders owner/repo 42 fleet:planning- "$STUB_MINE" || true
assert_eq "$STUB_PAGE2_HOLDERS" "fleet:planning-mac-pool-2" "live planner survives local TTL"
_sweep_stale_prefix_holders owner/repo 43 fleet:planning- "$STUB_MINE" || true
assert_eq "$STUB_PAGE2_HOLDERS" "" "dispatch for another issue cannot protect a stale planning claim"

echo "fleet-claim acquire tests: $PASS passed, $FAIL failed"
[[ "$FAIL" -eq 0 ]]
