#!/usr/bin/env bash
# Exercises the entry points against throwaway git repos:
#   clone_behind_count  — rev-parse-only behind count (no fetch)
#   assert_clone_fresh  — fail-loud claim gate
#   advance_main_clone  — guarded, rate-limited ff-only advance; the guards
#                         are the point — never clobber an off-master / dirty
#                         / diverged shared main clone.
#   restore_main_clone_to_master — the fleet-up-time variant
# plus the half-applied fast-forward both of the last two finish.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
HELPER="$SCRIPT_DIR/fleet-clone-freshness.sh"

if [[ ! -f "$HELPER" ]]; then
    echo "SKIP: helper not found at $HELPER" >&2
    exit 3  # skip status — run_all.sh must not count this as a pass
fi
if ! command -v git >/dev/null 2>&1; then
    echo "SKIP: git not available" >&2
    exit 0
fi

# shellcheck source=/dev/null
source "$HELPER"

PASS=0
FAIL=0
TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d)

# Isolate the rate-limit sentinel and the persistent-skip counter from the real
# ~/.fleet/state, and the escalation alert file from the real ~/.fleet/alerts.
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
mkdir -p "$FLEET_STATE_DIR" "$FLEET_ALERTS_DIR"

ok()   { echo "  ok: $1";   PASS=$((PASS+1)); }
fail() { echo "  FAIL: $1"; FAIL=$((FAIL+1)); }

git_q() { git -C "$1" "${@:2}" >/dev/null 2>&1; }

# Build an origin (bare) + a working clone on master with one commit pushed.
ORIGIN="$TMPROOT/origin.git"
CLONE="$TMPROOT/clone"
PUSHER="$TMPROOT/pusher"

git init --bare -q "$ORIGIN"
git -c init.defaultBranch=master init -q "$CLONE"
git -C "$CLONE" config user.email t@t
git -C "$CLONE" config user.name test
git -C "$CLONE" remote add origin "$ORIGIN"
echo "v1" > "$CLONE/file"
git_q "$CLONE" add file
git_q "$CLONE" commit -m v1
git_q "$CLONE" branch -M master
git_q "$CLONE" push -u origin master

# Second clone used only to push new commits to origin (simulate other merges).
git clone -q "$ORIGIN" "$PUSHER"
git -C "$PUSHER" config user.email t@t
git -C "$PUSHER" config user.name test

push_new_commit() {  # $1 = content tag
    echo "$1" >> "$PUSHER/file"
    git_q "$PUSHER" add file
    git_q "$PUSHER" commit -m "$1"
    git_q "$PUSHER" push origin master
}

reset_rate_limit() { rm -f "$FLEET_STATE_DIR"/.*-clone-advanced 2>/dev/null || true; }

# Skip-counter + alert reset, so each escalation test starts from count 0.
reset_skip_counter() {
    rm -f "$FLEET_STATE_DIR"/.*-freshness-skip "$FLEET_ALERTS_DIR"/clone-freshness-* 2>/dev/null || true
}

# --- T1: fresh clone -> behind 0, assert passes ------------------------------
echo "T1: fresh clone (master == origin/master)"
git_q "$CLONE" fetch origin master
behind=$(clone_behind_count "$CLONE")
[[ "$behind" == "0" ]] && ok "clone_behind_count == 0 when current" || fail "behind=$behind, expected 0"
if assert_clone_fresh "$CLONE" 2>/dev/null; then ok "assert_clone_fresh exits 0 when current"; else fail "assert refused a fresh clone"; fi

# --- T2: origin ahead by 2 -> behind 2, assert refuses (no fetch in helper) ---
echo "T2: origin advanced by 2 commits, clone fetched but not merged"
push_new_commit a
push_new_commit b
git_q "$CLONE" fetch origin master   # origin/master ref now ahead; master unchanged
behind=$(clone_behind_count "$CLONE")
[[ "$behind" == "2" ]] && ok "clone_behind_count == 2" || fail "behind=$behind, expected 2"
if assert_clone_fresh "$CLONE" 2>/dev/null; then fail "assert passed a stale clone"; else ok "assert_clone_fresh refuses (exit 1) when behind"; fi

# --- T3: advance_main_clone fast-forwards a clean on-master clone -------------
echo "T3: advance_main_clone ff-only advances a clean on-master clone"
reset_rate_limit
advance_main_clone "$CLONE" 2>/dev/null
behind=$(clone_behind_count "$CLONE")
[[ "$behind" == "0" ]] && ok "clone is current after advance (behind 0)" || fail "behind=$behind after advance, expected 0"
local_head=$(git -C "$CLONE" rev-parse master)
origin_head=$(git -C "$CLONE" rev-parse origin/master)
[[ "$local_head" == "$origin_head" ]] && ok "master == origin/master after advance" || fail "heads differ after advance"

# --- T4: rate-limit — second advance within 60s skips the fetch --------------
echo "T4: rate-limit suppresses the fetch within 60s"
push_new_commit c                       # origin moves ahead again
advance_main_clone "$CLONE" 2>/dev/null # sentinel fresh (T3) -> no fetch, no advance
head_after=$(git -C "$CLONE" rev-parse master)
[[ "$head_after" == "$local_head" ]] && ok "rate-limited call did not advance" || fail "advanced despite rate-limit"
reset_rate_limit
advance_main_clone "$CLONE" 2>/dev/null # sentinel cleared -> fetches + advances
behind=$(clone_behind_count "$CLONE")
[[ "$behind" == "0" ]] && ok "advances once rate-limit window cleared" || fail "behind=$behind after rate-limit reset"

# --- T5: off-master guard — never advance a checked-out feature branch --------
echo "T5: off-master guard"
git_q "$CLONE" checkout -b feature/x
feat_head=$(git -C "$CLONE" rev-parse HEAD)
push_new_commit d
reset_rate_limit
out=$(advance_main_clone "$CLONE" 2>&1 || true)
[[ "$(git -C "$CLONE" rev-parse HEAD)" == "$feat_head" ]] && ok "feature branch HEAD untouched" || fail "advance moved a feature branch"
echo "$out" | grep -q "not master" && ok "warns about non-master clone" || fail "no off-master warning: $out"
git_q "$CLONE" checkout master
git_q "$CLONE" branch -D feature/x

# --- T5b: reviewer-scratch self-heal — clean tree parked on scratch heals ----
echo "T5b: reviewer-scratch self-heal (clean tree)"
reset_rate_limit
advance_main_clone "$CLONE" 2>/dev/null            # sync to origin first
git_q "$CLONE" checkout -B claude/opus-reviewer-scratch origin/master
push_new_commit s1
reset_rate_limit
out=$(advance_main_clone "$CLONE" 2>&1 || true)
[[ "$(git -C "$CLONE" rev-parse --abbrev-ref HEAD)" == "master" ]] && ok "clone put back on master" || fail "clone still on $(git -C "$CLONE" rev-parse --abbrev-ref HEAD)"
behind=$(clone_behind_count "$CLONE")
[[ "$behind" == "0" ]] && ok "advance continued after self-heal (behind 0)" || fail "behind=$behind after self-heal"
if git -C "$CLONE" rev-parse --verify --quiet refs/heads/claude/opus-reviewer-scratch >/dev/null; then fail "junk scratch branch not deleted"; else ok "junk scratch branch deleted"; fi
echo "$out" | grep -q "self-healed" && ok "logs the self-heal" || fail "no self-heal log: $out"

# --- T5c: reviewer-scratch + dirty tree — refuse self-heal, warn loudly ------
echo "T5c: reviewer-scratch with dirty tree is NOT self-healed"
git_q "$CLONE" checkout -B claude/sonnet-reviewer-scratch origin/master
echo "dirt" >> "$CLONE/file"
push_new_commit s2
reset_rate_limit
out=$(advance_main_clone "$CLONE" 2>&1 || true)
[[ "$(git -C "$CLONE" rev-parse --abbrev-ref HEAD)" == "claude/sonnet-reviewer-scratch" ]] && ok "dirty scratch clone left untouched" || fail "branch changed on dirty scratch clone"
echo "$out" | grep -q "FROZEN" && ok "loud frozen-master warning" || fail "no loud warning: $out"
git_q "$CLONE" checkout -- file
git_q "$CLONE" checkout master
git_q "$CLONE" branch -D claude/sonnet-reviewer-scratch

# --- T6: dirty guard — never clobber uncommitted work ------------------------
echo "T6: dirty working tree guard"
reset_rate_limit
advance_main_clone "$CLONE" 2>/dev/null   # land any pending origin commits first
clean_head=$(git -C "$CLONE" rev-parse master)
echo "uncommitted" >> "$CLONE/file"
push_new_commit e
reset_rate_limit
out=$(advance_main_clone "$CLONE" 2>&1 || true)
[[ "$(git -C "$CLONE" rev-parse master)" == "$clean_head" ]] && ok "dirty clone not advanced" || fail "advanced over uncommitted changes"
echo "$out" | grep -q "uncommitted changes" && ok "warns about dirty tree" || fail "no dirty warning: $out"
git_q "$CLONE" checkout -- file

# --- T7: diverged guard — refuse a non-fast-forwardable advance --------------
echo "T7: diverged guard"
reset_rate_limit
advance_main_clone "$CLONE" 2>/dev/null   # sync to origin first
echo "local-only" >> "$CLONE/file"        # commit a local-only change -> diverge
git_q "$CLONE" add file
git_q "$CLONE" commit -m local-only
diverged_head=$(git -C "$CLONE" rev-parse master)
push_new_commit f                          # origin also moves -> true divergence
reset_rate_limit
out=$(advance_main_clone "$CLONE" 2>&1 || true)
[[ "$(git -C "$CLONE" rev-parse master)" == "$diverged_head" ]] && ok "diverged clone not advanced" || fail "advanced a diverged clone"
echo "$out" | grep -q "diverged" && ok "warns about divergence" || fail "no diverge warning: $out"

# --- T8: missing repo is a safe no-op ----------------------------------------
echo "T8: nonexistent root is a safe no-op"
behind=$(clone_behind_count "$TMPROOT/does-not-exist")
[[ "$behind" == "0" ]] && ok "clone_behind_count 0 for missing repo" || fail "behind=$behind for missing repo"
if advance_main_clone "$TMPROOT/does-not-exist" 2>/dev/null; then ok "advance no-ops on missing repo"; else fail "advance errored on missing repo"; fi

# --- restore_main_clone_to_master (fleet-up-time restore) --------------------
# Fresh fixture: CLONE is left diverged by T7, so restore tests get their own.
CLONE2="$TMPROOT/clone2"
git clone -q "$ORIGIN" "$CLONE2"
git -C "$CLONE2" config user.email t@t
git -C "$CLONE2" config user.name test

# --- T9: parked on a feature branch, clean tree -> restored + ff-advanced ----
echo "T9: parked branch, clean tree -> checkout master + ff-advance"
git_q "$CLONE2" checkout -b claude/parked-pr
push_new_commit t9
git_q "$CLONE2" fetch origin master
out=$(restore_main_clone_to_master "$CLONE2" 2>&1 || true)
branch=$(git -C "$CLONE2" rev-parse --abbrev-ref HEAD)
[[ "$branch" == "master" ]] && ok "returned to master" || fail "still on $branch"
[[ "$(git -C "$CLONE2" rev-parse master)" == "$(git -C "$CLONE2" rev-parse origin/master)" ]] \
    && ok "master ff-advanced to origin/master" || fail "master not advanced"
echo "$out" | grep -q "returned to master" && ok "logs the restore" || fail "no restore log: $out"

# --- T10: parked branch WITH tracked modification -> untouched ----------------
echo "T10: parked branch with tracked WIP -> left alone"
git_q "$CLONE2" checkout -b claude/live-wip
echo "wip" >> "$CLONE2/file"
out=$(restore_main_clone_to_master "$CLONE2" 2>&1 || true)
branch=$(git -C "$CLONE2" rev-parse --abbrev-ref HEAD)
[[ "$branch" == "claude/live-wip" ]] && ok "branch untouched" || fail "branch switched to $branch"
grep -q "wip" "$CLONE2/file" && ok "WIP preserved" || fail "WIP lost"
echo "$out" | grep -q "live WIP wins" && ok "warns loudly" || fail "no WIP warning: $out"
git_q "$CLONE2" checkout -- file   # clean up for T11

# --- T11: parked branch with only untracked junk -> restored, junk kept ------
echo "T11: parked branch with untracked junk only -> restored"
touch "$CLONE2/.review-body.md"
out=$(restore_main_clone_to_master "$CLONE2" 2>&1 || true)
branch=$(git -C "$CLONE2" rev-parse --abbrev-ref HEAD)
[[ "$branch" == "master" ]] && ok "returned to master past untracked junk" || fail "still on $branch"
[[ -f "$CLONE2/.review-body.md" ]] && ok "untracked file preserved" || fail "untracked file lost"

# --- T12: detached HEAD, clean -> restored ------------------------------------
echo "T12: detached HEAD, clean tree -> restored to master"
git_q "$CLONE2" checkout --detach origin/master
out=$(restore_main_clone_to_master "$CLONE2" 2>&1 || true)
branch=$(git -C "$CLONE2" rev-parse --abbrev-ref HEAD)
[[ "$branch" == "master" ]] && ok "detached HEAD returned to master" || fail "HEAD is $branch"

# --- T13: missing repo is a safe no-op ----------------------------------------
echo "T13: nonexistent root is a safe no-op for restore"
if restore_main_clone_to_master "$TMPROOT/does-not-exist" 2>/dev/null; then
    ok "restore no-ops on missing repo"
else
    fail "restore errored on missing repo"
fi

# --- T14: ALREADY on master, disjoint tracked dirty file -> NOT advanced -------
# The restore-side mirror of T6: a disjoint dirty tree would ff-advance fine on
# its own (the incoming commits touch a different file), so only the
# tracked-WIP guard stops it — this covers the guard firing on-master, not
# just on a parked branch.
echo "T14: on master with disjoint tracked WIP -> master NOT advanced"
git_q "$CLONE2" checkout master
on_master_head=$(git -C "$CLONE2" rev-parse master)
echo "disjoint-wip" > "$CLONE2/other"   # tracked WIP on a file the incoming commit won't touch
git_q "$CLONE2" add other
push_new_commit t14                      # origin advances 'file' (disjoint from 'other')
out=$(restore_main_clone_to_master "$CLONE2" 2>&1 || true)
[[ "$(git -C "$CLONE2" rev-parse master)" == "$on_master_head" ]] \
    && ok "on-master disjoint-dirty clone NOT advanced" || fail "advanced master under uncommitted WIP"
grep -q "disjoint-wip" "$CLONE2/other" && ok "on-master WIP preserved" || fail "WIP lost"
echo "$out" | grep -q "live WIP wins" && ok "warns loudly on-master too" || fail "no WIP warning: $out"

# --- scratch-namespace self-heal + persistent-skip escalation ---------------
# Fresh fixture again: CLONE is diverged (T7) and CLONE2 carries the T14 WIP.
CLONE3="$TMPROOT/clone3"
git clone -q "$ORIGIN" "$CLONE3"
git -C "$CLONE3" config user.email t@t
git -C "$CLONE3" config user.name test
COUNTER3="$FLEET_STATE_DIR/.$(basename "$CLONE3")-freshness-skip"
ALERT3="$FLEET_ALERTS_DIR/clone-freshness-$(basename "$CLONE3")"

# --- T15: live-Cursor-session shape -> NEVER healed --------------------------
# FLEET.md rule 1 puts Cursor / ad-hoc sessions on claude/<area>-<topic>, and
# commit-and-push leaves that session clean-and-pushed while the human sits on
# the PR. That HEAD is "recoverable" (contained by origin/<branch>) yet
# emphatically live, so recoverability must NOT authorize a heal — only the
# scratch namespace does.
echo "T15: clean, pushed claude/<area>-<topic> (live Cursor session) -> left alone"
reset_skip_counter
git_q "$CLONE3" checkout -b claude/render-glow-pulse
echo "branch-work" >> "$CLONE3/file"
git_q "$CLONE3" add file
git_q "$CLONE3" commit -m branch-work
git_q "$CLONE3" push -u origin claude/render-glow-pulse   # clean + pushed: the steady state
session_head=$(git -C "$CLONE3" rev-parse HEAD)
push_new_commit t15                                        # origin/master moves ahead
reset_rate_limit
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
[[ "$(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)" == "claude/render-glow-pulse" ]] && ok "live cursor-session park untouched" || fail "healed a live session onto $(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)"
[[ "$(git -C "$CLONE3" rev-parse HEAD)" == "$session_head" ]] && ok "session HEAD unmoved" || fail "HEAD moved under a live session"
! echo "$out" | grep -q "self-healed" && ok "no self-heal attempted" || fail "self-healed a live session: $out"
echo "$out" | grep -q "not master" && ok "warns (escalates) instead of healing" || fail "no park warning: $out"

# --- T16: pool scratch ref -> healed, junk ref dropped -----------------------
# The namespace that IS junk: claude/pool-<N>-scratch (and its game twin /
# the legacy claude/<role>-reviewer-scratch) only ever belongs in a worktree.
echo "T16: claude/pool-N-scratch park -> self-healed, junk ref deleted"
reset_skip_counter
git_q "$CLONE3" checkout master
reset_rate_limit
advance_main_clone "$CLONE3" 2>/dev/null                   # sync origin/master first
git_q "$CLONE3" checkout -B claude/pool-7-scratch origin/master
push_new_commit t16                                        # origin/master moves ahead
reset_rate_limit
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
[[ "$(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)" == "master" ]] && ok "pool scratch park healed to master" || fail "still on $(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)"
behind=$(clone_behind_count "$CLONE3")
[[ "$behind" == "0" ]] && ok "advance continued after the heal (behind 0)" || fail "behind=$behind after heal"
if git -C "$CLONE3" rev-parse --verify --quiet refs/heads/claude/pool-7-scratch >/dev/null; then fail "junk scratch ref not deleted"; else ok "junk scratch ref deleted"; fi
[[ "$(echo "$out" | grep -c "self-healed")" == "1" ]] && ok "exactly one self-heal line" || fail "expected 1 self-heal line, got: $out"

# --- T17: scratch ref carrying a unique commit -> untouched ------------------
# Clean + in-namespace is not enough: a scratch ref holding a commit that
# origin/master does not contain is not provably junk, so leave it.
echo "T17: claude/*-scratch with a unique local commit -> left alone"
reset_skip_counter
git_q "$CLONE3" checkout -b claude/pool-8-scratch
echo "unpushed" >> "$CLONE3/file"
git_q "$CLONE3" add file
git_q "$CLONE3" commit -m unpushed
unpushed_head=$(git -C "$CLONE3" rev-parse HEAD)
push_new_commit t17
reset_rate_limit
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
[[ "$(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)" == "claude/pool-8-scratch" ]] && ok "scratch ref with unique commit untouched" || fail "branch switched to $(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)"
[[ "$(git -C "$CLONE3" rev-parse HEAD)" == "$unpushed_head" ]] && ok "unique commit preserved" || fail "HEAD moved under a unique commit"
echo "$out" | grep -q "not master" && ok "warns about the unhealed park" || fail "no park warning: $out"

# --- T18: scratch ref with a dirty tree -> untouched -------------------------
echo "T18: claude/*-scratch with a dirty tree -> left alone"
reset_skip_counter
git_q "$CLONE3" checkout master
reset_rate_limit
advance_main_clone "$CLONE3" 2>/dev/null                   # sync origin/master first
git_q "$CLONE3" checkout -B claude/pool-9-scratch origin/master
echo "dirt" >> "$CLONE3/file"
push_new_commit t18
reset_rate_limit
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
[[ "$(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)" == "claude/pool-9-scratch" ]] && ok "dirty scratch park untouched" || fail "branch switched on a dirty scratch park"
echo "$out" | grep -q "not master" && ok "warns about the dirty park" || fail "no park warning: $out"
git_q "$CLONE3" checkout -- file

# --- T19: persistent identical skip escalates once, then goes quiet ----------
echo "T19: persistent skip -> one ESCALATION + alert file, then silence"
reset_skip_counter
git_q "$CLONE3" checkout master
git_q "$CLONE3" checkout -b feature/persistent   # non-claude/*: never healed
export FLEET_FRESHNESS_SKIP_ESCALATE_N=3
reset_rate_limit; esc1=$(advance_main_clone "$CLONE3" 2>&1 || true)
reset_rate_limit; esc2=$(advance_main_clone "$CLONE3" 2>&1 || true)
reset_rate_limit; esc3=$(advance_main_clone "$CLONE3" 2>&1 || true)
# Snapshot the alert AT the escalation tick: ticks past N deliberately refresh
# it (T22), so its count= advances from here on.
alert_at_n=$(cat "$ALERT3" 2>/dev/null || true)
reset_rate_limit; esc4=$(advance_main_clone "$CLONE3" 2>&1 || true)
echo "$esc1" | grep -q "not master" && ! echo "$esc1" | grep -q "ESCALATION" && ok "tick 1 warns normally" || fail "tick 1 wrong: $esc1"
echo "$esc2" | grep -q "not master" && ! echo "$esc2" | grep -q "ESCALATION" && ok "tick 2 warns normally" || fail "tick 2 wrong: $esc2"
echo "$esc3" | grep -q "ESCALATION" && ok "tick 3 (== N) escalates" || fail "tick 3 did not escalate: $esc3"
[[ -n "$alert_at_n" ]] && ok "alert file written" || fail "no alert file at $ALERT3"
echo "$alert_at_n" | grep -q "reason=parked" && ok "alert records reason=parked" || fail "alert missing reason: $alert_at_n"
echo "$alert_at_n" | grep -q "count=3" && ok "alert records count=3" || fail "alert missing count: $alert_at_n"
echo "$alert_at_n" | grep -q "branch=feature/persistent" && ok "alert records the parked branch" || fail "alert missing branch: $alert_at_n"
[[ -z "$esc4" ]] && ok "tick 4 (> N) is silent" || fail "tick 4 still warned: $esc4"

# --- T20: a different skip key restarts the count ---------------------------
echo "T20: changing the skip condition re-arms the warning"
git_q "$CLONE3" checkout -b feature/other
reset_rate_limit
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
echo "$out" | grep -q "not master" && ok "new key warns again (not suppressed)" || fail "new key stayed suppressed: $out"
! echo "$out" | grep -q "ESCALATION" && ok "new key does not re-escalate immediately" || fail "re-escalated on a fresh key: $out"

# --- T21: clearing the condition removes the counter and the alert ----------
echo "T21: healthy pass clears the counter + alert file"
git_q "$CLONE3" checkout master
push_new_commit t21
reset_rate_limit
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
behind=$(clone_behind_count "$CLONE3")
[[ "$behind" == "0" ]] && ok "clone advanced once back on master" || fail "behind=$behind after restoring master"
[[ ! -f "$COUNTER3" ]] && ok "skip counter removed on the healthy pass" || fail "counter survived: $(cat "$COUNTER3" 2>/dev/null)"
[[ ! -f "$ALERT3" ]] && ok "alert file removed on the healthy pass" || fail "alert survived: $(cat "$ALERT3" 2>/dev/null)"

# --- T22: the alert is refreshed past N, not stamped once --------------------
# Past N stderr goes quiet, so the alert file is the ONLY standing signal. If it
# were written once at count == N, a human triaging ~/.fleet/alerts would
# silence a still-live condition forever, and count= would freeze at the
# escalation instant. Delete it mid-outage and assert it comes back, current.
echo "T22: alert refreshes past N (cleared inbox re-arms, count stays honest)"
reset_skip_counter
git_q "$CLONE3" checkout -b feature/refresh
export FLEET_FRESHNESS_SKIP_ESCALATE_N=2
reset_rate_limit; advance_main_clone "$CLONE3" 2>/dev/null || true   # count=1
reset_rate_limit; advance_main_clone "$CLONE3" 2>/dev/null || true   # count=2 == N
[[ -f "$ALERT3" ]] && ok "alert written at N" || fail "no alert at N"
rm -f "$ALERT3"                                                      # human clears the inbox
reset_rate_limit; out=$(advance_main_clone "$CLONE3" 2>&1 || true)   # count=3 > N
[[ -f "$ALERT3" ]] && ok "alert re-created past N" || fail "alert stayed gone past N — condition permanently silent"
grep -q "count=3" "$ALERT3" 2>/dev/null && ok "refreshed alert carries the current count" || fail "stale count: $(cat "$ALERT3" 2>/dev/null)"
[[ -z "$out" ]] && ok "refresh stays silent on stderr past N" || fail "tick past N warned: $out"
git_q "$CLONE3" checkout master
unset FLEET_FRESHNESS_SKIP_ESCALATE_N

# --- T23: a refused `branch -D` is reported honestly, not as a delete --------
# The delete is refusable two ways: another worktree holds the ref (the live
# pool worktree owning claude/pool-<N>-scratch, reachable through the
# checkout-master→delete window or a stale worktree admin entry), or a
# refs/heads lock survives a killed git process — the fixture here. The heal
# itself still succeeded, so the line must say the ref was LEFT: an operator
# reading it mid-outage acts on that claim.
echo "T23: heal with a refused branch -D -> reports the ref as left, not deleted"
reset_skip_counter
git_q "$CLONE3" checkout master
reset_rate_limit
advance_main_clone "$CLONE3" 2>/dev/null                   # sync origin/master first
git_q "$CLONE3" checkout -B claude/pool-6-scratch origin/master
push_new_commit t23                                        # origin/master moves ahead
: > "$CLONE3/.git/refs/heads/claude/pool-6-scratch.lock"   # killed-git-process leftover
reset_rate_limit
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
[[ "$(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)" == "master" ]] && ok "healed to master despite the refused delete" || fail "still on $(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)"
if git -C "$CLONE3" rev-parse --verify --quiet refs/heads/claude/pool-6-scratch >/dev/null; then ok "ref survives the refusal (fixture reproduces it)"; else fail "ref deleted — fixture did not reproduce the refusal"; fi
echo "$out" | grep -q "left the junk branch in place" && ok "line reports the ref as left" || fail "wrong heal line: $out"
! echo "$out" | grep -q "deleted the junk branch" && ok "no false delete claim" || fail "claimed a delete git refused: $out"
behind=$(clone_behind_count "$CLONE3")
[[ "$behind" == "0" ]] && ok "advance continued past the refusal (behind 0)" || fail "behind=$behind after the refused delete"
rm -f "$CLONE3/.git/refs/heads/claude/pool-6-scratch.lock"

# --- T24: the namespace conjunct, isolated from the containment one ----------
# T15's session carries a commit origin/master does not, so the containment
# check alone already refuses it — leaving the scratch-namespace half of the
# predicate unproven. A session branched at origin/master's tip with nothing
# committed yet is clean AND contained, so only the namespace glob can refuse
# it. That shape is the common one (branch, get pulled away, come back), and
# healing it switches the human's branch out from under them: recoverable is
# not idle.
echo "T24: clean claude/<area>-<topic> at origin/master's tip -> left alone"
reset_skip_counter
git_q "$CLONE3" checkout master
reset_rate_limit
advance_main_clone "$CLONE3" 2>/dev/null                   # sync origin/master first
git_q "$CLONE3" checkout -B claude/editor-timeline-polish origin/master
session_head=$(git -C "$CLONE3" rev-parse HEAD)
push_new_commit t24                                        # origin/master moves ahead
reset_rate_limit
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
[[ "$(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)" == "claude/editor-timeline-polish" ]] && ok "contained-HEAD session park untouched" || fail "healed a contained session onto $(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)"
[[ "$(git -C "$CLONE3" rev-parse HEAD)" == "$session_head" ]] && ok "session HEAD unmoved" || fail "HEAD moved under a contained session"
! echo "$out" | grep -q "self-healed" && ok "namespace refuses it (containment alone would not)" || fail "self-healed a contained session: $out"
echo "$out" | grep -q "not master" && ok "warns (escalates) instead of healing" || fail "no park warning: $out"
git_q "$CLONE3" checkout master

# --- T25: a persistently refused ff-only advance escalates like any other skip -
# A refusal is not self-limiting. A stale .git/index.lock (any git process
# killed mid-op — routine for fleet roles) refuses `merge --ff-only` on EVERY
# subsequent tick while `status --porcelain` still reads clean, so guards 1 and
# 2 both pass and the tail is reached every time. The clone then stays behind
# origin/master forever and assert_clone_fresh refuses every claim on the repo,
# with nothing but one stderr line per minute to show for it — the 30-min
# silent-freeze failure mode this escalation exists to eliminate. Counting is
# right precisely BECAUSE refusals are sometimes transient: reaching N is what
# discriminates the two.
echo "T25: stale .git/index.lock -> ff-refused escalates, then the removal clears it"
reset_skip_counter
git_q "$CLONE3" checkout master
reset_rate_limit
advance_main_clone "$CLONE3" 2>/dev/null                   # sync origin/master first
push_new_commit t25                                        # origin/master moves ahead by 1
: > "$CLONE3/.git/index.lock"                              # killed-git-process leftover
export FLEET_FRESHNESS_SKIP_ESCALATE_N=3
reset_rate_limit; ff1=$(advance_main_clone "$CLONE3" 2>&1 || true)
reset_rate_limit; ff2=$(advance_main_clone "$CLONE3" 2>&1 || true)
reset_rate_limit; ff3=$(advance_main_clone "$CLONE3" 2>&1 || true)
# Snapshot at the escalation tick: ticks past N refresh the alert (T22).
ff_alert_at_n=$(cat "$ALERT3" 2>/dev/null || true)
reset_rate_limit; ff4=$(advance_main_clone "$CLONE3" 2>&1 || true)
# The premise: the wedge is invisible to every guard ahead of the tail.
[[ -z "$(git -C "$CLONE3" status --porcelain 2>/dev/null)" ]] \
    && ok "tree still reads clean (guard 2 cannot catch the wedge)" || fail "fixture dirtied the tree: $(git -C "$CLONE3" status --porcelain)"
[[ "$(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)" == "master" ]] \
    && ok "still on master (guard 1 cannot catch it either)" || fail "left master: $(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)"
behind=$(clone_behind_count "$CLONE3")
[[ "$behind" == "1" ]] && ok "clone stayed behind across all 4 ticks" || fail "behind=$behind, expected 1 (the refusal should never advance)"
echo "$ff1" | grep -q "refused" && ! echo "$ff1" | grep -q "ESCALATION" && ok "tick 1 warns normally" || fail "tick 1 wrong: $ff1"
echo "$ff2" | grep -q "refused" && ! echo "$ff2" | grep -q "ESCALATION" && ok "tick 2 warns normally" || fail "tick 2 wrong: $ff2"
echo "$ff3" | grep -q "ESCALATION" && ok "tick 3 (== N) escalates" || fail "tick 3 did not escalate: $ff3"
[[ -n "$ff_alert_at_n" ]] && ok "alert file written" || fail "no alert file at $ALERT3"
echo "$ff_alert_at_n" | grep -q "reason=ff-refused" && ok "alert records reason=ff-refused" || fail "alert missing/wrong reason: $ff_alert_at_n"
echo "$ff_alert_at_n" | grep -q "count=3" && ok "alert records count=3" || fail "alert missing count: $ff_alert_at_n"
[[ -z "$ff4" ]] && ok "tick 4 (> N) is silent" || fail "tick 4 still warned: $ff4"
# Pin that both artifacts are actually present here: a tail that never wrote
# either file would satisfy the two clear-assertions below trivially.
[[ -f "$COUNTER3" ]] && ok "counter present before the clear (clear-assertions are not vacuous)" || fail "no counter at $COUNTER3"
[[ -f "$ALERT3" ]] && ok "alert present before the clear" || fail "no alert at $ALERT3"
# Removing the lock is the healthy pass: it advances and clears both artifacts.
rm -f "$CLONE3/.git/index.lock"
reset_rate_limit
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
behind=$(clone_behind_count "$CLONE3")
[[ "$behind" == "0" ]] && ok "advances once the stale lock is gone" || fail "behind=$behind after removing the lock"
[[ ! -f "$COUNTER3" ]] && ok "ff-refused counter cleared on the healthy pass" || fail "counter survived: $(cat "$COUNTER3" 2>/dev/null)"
[[ ! -f "$ALERT3" ]] && ok "ff-refused alert cleared on the healthy pass" || fail "alert survived: $(cat "$ALERT3" 2>/dev/null)"
unset FLEET_FRESHNESS_SKIP_ESCALATE_N

# --- T26: the uncounted caller still keeps no state on a refusal --------------
# The counting in T25 is opt-in via the tail's second arg, and only
# advance_main_clone passes it. restore_main_clone_to_master is a fleet-up
# one-shot with no loop behind it, so counting there would either double-count
# against the dispatcher's own streak or spuriously clear it. Pin that the
# refusal branch honours the same opt-in the diverged branch does: warn, write
# nothing.
echo "T26: refused ff on the fleet-up one-shot warns without touching the counter"
reset_skip_counter
git_q "$CLONE3" checkout master
push_new_commit t26                                        # origin/master moves ahead by 1
: > "$CLONE3/.git/index.lock"                              # same wedge as T25
out=$(restore_main_clone_to_master "$CLONE3" 2>&1 || true)
echo "$out" | grep -q "refused" && ok "one-shot warns on the refusal" || fail "no refusal warning: $out"
! echo "$out" | grep -q "ESCALATION" && ok "one-shot never escalates" || fail "one-shot escalated: $out"
[[ ! -f "$COUNTER3" ]] && ok "one-shot wrote no skip counter" || fail "one-shot wrote a counter: $(cat "$COUNTER3" 2>/dev/null)"
[[ ! -f "$ALERT3" ]] && ok "one-shot wrote no alert" || fail "one-shot wrote an alert: $(cat "$ALERT3" 2>/dev/null)"
behind=$(clone_behind_count "$CLONE3")
[[ "$behind" == "1" ]] && ok "one-shot did not advance past the refusal" || fail "behind=$behind, expected 1"
rm -f "$CLONE3/.git/index.lock"

# --- T27: untracked-only tree -> advances (guard 2 gates on tracked-dirty) ----
# A stray untracked file (a __pycache__ left by a Python import, a 0-byte `=`)
# must not freeze the advance: ff-only cannot clobber an untracked file, and
# refuses on its own if an incoming commit adds the same path.
echo "T27: untracked-only clone advances"
reset_skip_counter
rm -f "$CLONE3/.git/index.lock"
git_q "$CLONE3" checkout master
advance_main_clone "$CLONE3" 2>/dev/null   # land the T26 commit
push_new_commit t27
mkdir -p "$CLONE3/pycache_junk"
: > "$CLONE3/pycache_junk/x.pyc"
: > "$CLONE3/="
reset_rate_limit
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
[[ "$(git -C "$CLONE3" rev-parse master)" == "$(git -C "$CLONE3" rev-parse origin/master)" ]] \
    && ok "untracked-only clone advanced to origin/master" || fail "untracked junk blocked the advance: $out"
! echo "$out" | grep -q "uncommitted changes" && ok "no dirty warning for untracked junk" || fail "warned on untracked junk: $out"
[[ ! -f "$COUNTER3" ]] && ok "no skip counted" || fail "skip counter written: $(cat "$COUNTER3" 2>/dev/null)"
[[ -f "$CLONE3/pycache_junk/x.pyc" ]] && ok "untracked junk left in place" || fail "untracked junk was removed"

# --- T28: a tracked modification still skips, naming the path in warn + alert --
echo "T28: tracked-dirty clone skips and names the first tracked path"
reset_skip_counter
export FLEET_FRESHNESS_SKIP_ESCALATE_N=1
push_new_commit t28
head_before=$(git -C "$CLONE3" rev-parse master)
echo "wip" >> "$CLONE3/file"
reset_rate_limit
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
unset FLEET_FRESHNESS_SKIP_ESCALATE_N
[[ "$(git -C "$CLONE3" rev-parse master)" == "$head_before" ]] && ok "tracked-dirty clone not advanced" || fail "advanced over a tracked modification"
echo "$out" | grep -q "uncommitted changes" && ok "tracked-dirty warns" || fail "no dirty warning: $out"
echo "$out" | grep -q "first tracked path: file" && ok "warn names the tracked path" || fail "warn lacks the path: $out"
alert_t28=$(cat "$ALERT3" 2>/dev/null || true)
echo "$alert_t28" | grep -q "reason=dirty" && ok "alert records reason=dirty" || fail "alert missing reason: $alert_t28"
echo "$alert_t28" | grep -q "detail='file'" && ok "alert names the tracked path" || fail "alert lacks the path: $alert_t28"
grep -q "dirty|master" "$COUNTER3" 2>/dev/null && ok "dirty|master counter written" || fail "no dirty|master counter: $(cat "$COUNTER3" 2>/dev/null)"
git_q "$CLONE3" checkout -- file

# --- T29: a failing `git status` fails closed on both tracked-WIP callers -----
# The shadow fails only `status`, so fetch / merge --ff-only would succeed:
# only the guard itself stands between an unreadable tree and the mutation.
echo "T29: failing git status -> neither advance nor restore mutates the clone"
status_fails() { git() { [[ " $* " == *" status "* ]] && return 128; command git "$@"; }; }
reset_skip_counter
export FLEET_FRESHNESS_SKIP_ESCALATE_N=1
push_new_commit t29
head_before=$(git -C "$CLONE3" rev-parse master)
reset_rate_limit
status_fails
out=$(advance_main_clone "$CLONE3" 2>&1 || true)
unset -f git
unset FLEET_FRESHNESS_SKIP_ESCALATE_N
[[ "$(git -C "$CLONE3" rev-parse master)" == "$head_before" ]] \
    && ok "advance skipped on a failed status" || fail "advanced past a failed git status"
echo "$out" | grep -q "'git status' failed" && ok "advance warns on the failed status" || fail "no status-failed warning: $out"
grep -q "reason=status-failed" "$ALERT3" 2>/dev/null && ok "alert records reason=status-failed" || fail "alert missing reason: $(cat "$ALERT3" 2>/dev/null)"
reset_rate_limit
advance_main_clone "$CLONE3" 2>/dev/null
[[ "$(git -C "$CLONE3" rev-parse master)" == "$(git -C "$CLONE3" rev-parse origin/master)" ]] \
    && ok "same fixture advances once status reads again" || fail "fixture blocked by another guard"

git_q "$CLONE3" checkout -b claude/t29-parked
push_new_commit t29b
git_q "$CLONE3" fetch origin master
head_before=$(git -C "$CLONE3" rev-parse master)
status_fails
out=$(restore_main_clone_to_master "$CLONE3" 2>&1 || true)
unset -f git
[[ "$(git -C "$CLONE3" rev-parse --abbrev-ref HEAD)" == "claude/t29-parked" ]] \
    && ok "restore left the parked branch alone" || fail "restore switched branches past a failed status"
[[ "$(git -C "$CLONE3" rev-parse master)" == "$head_before" ]] \
    && ok "restore did not advance master" || fail "restore advanced master past a failed status"
echo "$out" | grep -q "'git status' failed" && ok "restore warns on the failed status" || fail "no status-failed warning: $out"
git_q "$CLONE3" checkout master
git_q "$CLONE3" branch -D claude/t29-parked

# --- half-applied fast-forward ----------------------------------------------
# HEAD and index at A, working tree at C, C a strict ancestor of origin/master:
# what `git merge --ff-only` leaves when it dies between the file writes and
# the index write.
ORIGIN4="$TMPROOT/origin4.git"
PUSHER4="$TMPROOT/pusher4"
git init --bare -q "$ORIGIN4"
git -c init.defaultBranch=master init -q "$PUSHER4"
git -C "$PUSHER4" config user.email t@t
git -C "$PUSHER4" config user.name test
git -C "$PUSHER4" remote add origin "$ORIGIN4"
commit4() { git_q "$PUSHER4" add -A; git_q "$PUSHER4" commit -m "$1"; }
for f in edited gone keep later; do echo "$f v1" > "$PUSHER4/$f"; done
printf '#!/bin/sh\n' > "$PUSHER4/script"
commit4 A
git_q "$PUSHER4" branch -M master
A4=$(git -C "$PUSHER4" rev-parse HEAD)
# One commit ahead of C, so C is not simply the first candidate.
echo "edited v1.5" > "$PUSHER4/edited"
commit4 between
mkdir "$PUSHER4/dir"
# Not the length of A's version, so the size alone tells the two apart however
# fast `half_apply` swaps them. T36 holds the equal-sized cases.
echo "edited v2, longer" > "$PUSHER4/edited"
echo "added v1" > "$PUSHER4/dir/added file"
rm "$PUSHER4/gone"
chmod +x "$PUSHER4/script"
git_q "$PUSHER4" add -A
git_q "$PUSHER4" update-index --chmod=+x script
git_q "$PUSHER4" commit -m C
C4=$(git -C "$PUSHER4" rev-parse HEAD)
echo "later v2" > "$PUSHER4/later"
commit4 tip
git_q "$PUSHER4" push -u origin master
git -C "$ORIGIN4" symbolic-ref HEAD refs/heads/master

CLONE4="$TMPROOT/clone4"
COUNTER4="$FLEET_STATE_DIR/.clone4-freshness-skip"
ALERT4="$FLEET_ALERTS_DIR/clone-freshness-clone4"

# -p: an interrupted merge leaves an index older than the files it wrote.
half_apply() {  # $1 = clone, $2 = commit whose files land
    cp -p "$1/.git/index" "$TMPROOT/saved-index"
    git_q "$1" read-tree -m -u HEAD "$2"
    cp -p "$TMPROOT/saved-index" "$1/.git/index"
}

fresh_clone_at() {  # $1 = commit
    rm -rf "$CLONE4"
    git clone -q "$ORIGIN4" "$CLONE4"
    git -C "$CLONE4" config user.email t@t
    git -C "$CLONE4" config user.name test
    git_q "$CLONE4" checkout -B master "$1"
}

fresh_half_applied() {
    fresh_clone_at "$A4"
    half_apply "$CLONE4" "$C4"
}

snapshot() {  # HEAD, branch, index entries, and every file's bytes and x bit
    git -C "$1" rev-parse HEAD
    git -C "$1" symbolic-ref -q HEAD || true
    git -C "$1" ls-files -s
    (cd "$1" && find . -path ./.git -prune -o -type f -print | LC_ALL=C sort | while IFS= read -r f; do
        x=-; [[ -x "$f" ]] && x=x
        echo "$x $(cksum < "$f") $f"
    done)
}

alert_field() {  # $1 = alert file, $2 = field, read the way the consumers do
    python3 - "$SCRIPT_DIR" "$1" "$2" <<'PY' | tr -d '\r'
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import fleet_alerts
path = Path(sys.argv[2])
text = path.read_text(encoding="utf-8") if path.is_file() else ""
print(fleet_alerts.parse_fields(text).get(sys.argv[3], ""))
PY
}

run_path() {  # $1 = tick | boot
    if [[ "$1" == tick ]]; then
        reset_rate_limit
        advance_main_clone "$CLONE4" 2>&1 || true
    else
        restore_main_clone_to_master "$CLONE4" 2>&1 || true
    fi
}

# --- T30: the half-applied state heals on both paths -------------------------
echo "T30: half-applied fast-forward -> healed and advanced"
fresh_half_applied
[[ "$(git -C "$CLONE4" rev-parse HEAD)" == "$A4" && -f "$CLONE4/dir/added file" && ! -e "$CLONE4/gone" ]] \
    && ok "fixture holds C's files with HEAD at A" || fail "fixture did not half-apply"
! git_q "$CLONE4" merge --ff-only origin/master && ok "a plain ff-only merge cannot clear it" || fail "fixture is not wedged"

for path in tick boot; do
    fresh_half_applied
    : > "$CLONE4/unrelated"
    reset_skip_counter
    # State left by earlier skipped ticks.
    echo "3 1 dirty|master" > "$COUNTER4"
    echo "stale" > "$ALERT4"
    out=$(run_path "$path")
    [[ "$(git -C "$CLONE4" rev-parse HEAD)" == "$(git -C "$CLONE4" rev-parse origin/master)" ]] \
        && ok "$path: HEAD at origin/master" || fail "$path: HEAD not advanced: $out"
    [[ "$(git -C "$CLONE4" status --porcelain)" == "?? unrelated" ]] \
        && ok "$path: only the unrelated untracked file is left" || fail "$path: porcelain: $(git -C "$CLONE4" status --porcelain)"
    [[ "$(echo "$out" | grep -c "half-applied")" == "1" ]] && echo "$out" | grep "half-applied" | grep -q "${C4:0:9}" \
        && ok "$path: one line names the heal and C" || fail "$path: heal line: $out"
    if [[ "$path" == tick ]]; then
        [[ ! -f "$COUNTER4" && ! -f "$ALERT4" ]] && ok "tick: earlier counter and alert cleared" || fail "tick: counter or alert survived the heal"
    fi

    fresh_half_applied
    out=$(run_path "$path")
    [[ -z "$(git -C "$CLONE4" status --porcelain)" && "$(clone_behind_count "$CLONE4")" == 0 ]] \
        && ok "$path: porcelain is empty without the unrelated file" || fail "$path: not clean and current: $out"

    # The executable-bit change is invisible in the worktree on such a clone.
    fresh_half_applied
    git -C "$CLONE4" config core.fileMode false
    out=$(run_path "$path")
    [[ -z "$(git -C "$CLONE4" status --porcelain)" && "$(clone_behind_count "$CLONE4")" == 0 ]] \
        && ok "$path: heals under core.fileMode=false" || fail "$path: core.fileMode=false not healed: $out"
done
reset_skip_counter

# --- T31: anything short of the exact state is live work ----------------------
echo "T31: near misses of the half-applied state -> untouched, warned as before"
break_tracked_byte()    { echo "edited v3, longer" > "$CLONE4/edited"; }
break_added_byte()      { echo "added v2" > "$CLONE4/dir/added file"; }
break_staged()          { git_q "$CLONE4" add edited; }
break_file_at_a()       { git -C "$CLONE4" show "$A4:edited" > "$CLONE4/edited"; }
break_added_missing()   { rm "$CLONE4/dir/added file"; }
break_deleted_present() { git -C "$CLONE4" show "$A4:gone" > "$CLONE4/gone"; }
break_extra_edit()      { echo wip > "$CLONE4/keep"; }
break_index_lock()      { : > "$CLONE4/.git/index.lock"; }
break_merge_head()      { echo "$C4" > "$CLONE4/.git/MERGE_HEAD"; }
break_no_commit()       { git_q "$CLONE4" checkout -f -- .; rm -rf "$CLONE4/dir"; echo wip > "$CLONE4/keep"; }
# A local commit the candidate does not contain, under a tree that equals it.
break_local_commit() {
    fresh_clone_at "$A4"
    echo mine > "$CLONE4/keep"
    git_q "$CLONE4" commit -am mine
    half_apply "$CLONE4" "$C4"
}
for path in tick boot; do
    for miss in tracked_byte added_byte staged file_at_a added_missing deleted_present \
                extra_edit index_lock merge_head no_commit local_commit; do
        fresh_half_applied
        "break_$miss"
        first=$(git -C "$CLONE4" status --porcelain | grep -v '^??' | head -n1 | cut -c4-)
        before=$(snapshot "$CLONE4")
        reset_skip_counter
        out=$(run_path "$path")
        if [[ "$path" == tick ]]; then
            want="fleet-clone-freshness: $CLONE4 has uncommitted changes (first tracked path: $first) — skipping advance."
        else
            want="fleet-clone-freshness: $CLONE4 has tracked modifications on 'master' — leaving it alone (live WIP wins). Claims stay blocked until it is clean and on master; commit or ship the WIP, then rerun fleet-up."
        fi
        [[ "$(snapshot "$CLONE4")" == "$before" ]] && ok "$path/$miss: HEAD, index and files unchanged" || fail "$path/$miss: clone changed: $out"
        [[ "$out" == "$want" ]] && ok "$path/$miss: warns exactly as before" || fail "$path/$miss: warning: $out"
    done
done
fresh_half_applied
git_q "$CLONE4" checkout -b claude/session-branch
before=$(snapshot "$CLONE4")
out=$(run_path boot)
[[ "$(snapshot "$CLONE4")" == "$before" ]] && ok "boot: the same tree on a session branch is untouched" || fail "boot: moved a session branch: $out"
reset_skip_counter

# --- T32: an add-only commit leaves no tracked change -------------------------
echo "T32: half-applied add-only fast-forward -> healed from the refused merge"
D4=$(git -C "$PUSHER4" rev-parse HEAD)
echo "solo" > "$PUSHER4/solo"
commit4 add-only
E4=$(git -C "$PUSHER4" rev-parse HEAD)
echo "later v3" > "$PUSHER4/later"
commit4 after-add-only
F4=$(git -C "$PUSHER4" rev-parse HEAD)
git_q "$PUSHER4" push origin master
for path in tick boot; do
    fresh_clone_at "$D4"
    half_apply "$CLONE4" "$E4"
    [[ "$(git -C "$CLONE4" status --porcelain)" == "?? solo" ]] && ok "$path: fixture is untracked-only" || fail "$path: fixture: $(git -C "$CLONE4" status --porcelain)"
    out=$(run_path "$path")
    [[ -z "$(git -C "$CLONE4" status --porcelain)" && "$(clone_behind_count "$CLONE4")" == 0 ]] \
        && ok "$path: add-only state healed" || fail "$path: add-only state left: $out"
done
reset_skip_counter

# --- T33: the repair itself backs off ----------------------------------------
echo "T33: a change under the match or a refused reset leaves the clone alone"
fresh_half_applied
target_fn=$(declare -f _half_applied_target || true)
_half_applied_target() { git_q "$CLONE4" update-ref refs/heads/master "$C4"; echo "$A4"; }
_heal_half_applied_ff "$CLONE4" 2>/dev/null && fail "healed over a HEAD that moved" || ok "gives up when HEAD moved"
[[ "$(git -C "$CLONE4" rev-parse HEAD)" == "$C4" ]] && ok "master not moved backwards" || fail "master moved backwards"

fresh_half_applied
_half_applied_target() { git_q "$CLONE4" checkout -b claude/session-branch; echo "$C4"; }
_heal_half_applied_ff "$CLONE4" 2>/dev/null && fail "healed over a branch switch" || ok "gives up when the branch switched"
[[ "$(git -C "$CLONE4" rev-parse claude/session-branch)" == "$A4" ]] \
    && ok "session branch not moved" || fail "session branch moved"

fresh_half_applied
_half_applied_target() { git_q "$CLONE4" add edited; echo "$C4"; }
_heal_half_applied_ff "$CLONE4" 2>/dev/null && fail "healed over a new staged entry" || ok "gives up when something was staged"
[[ "$(git -C "$CLONE4" diff --cached --name-only)" == edited ]] \
    && ok "staged entry kept" || fail "staged entry dropped"
eval "$target_fn"

export FLEET_FRESHNESS_SKIP_ESCALATE_N=1
for path in tick boot; do
    fresh_half_applied
    before=$(snapshot "$CLONE4")
    git() { [[ " $* " == *" reset "* ]] && { echo "fatal: reset 'refused' here" >&2; return 128; }; command git "$@"; }
    out=$(run_path "$path")
    unset -f git
    [[ "$(snapshot "$CLONE4")" == "$before" ]] && ok "$path: refused reset leaves the clone unchanged" || fail "$path: refused reset changed the clone"
    echo "$out" | grep -q "fatal: reset 'refused' here" && ok "$path: warn carries the reset's reason" || fail "$path: no reset reason: $out"
done
[[ "$(alert_field "$ALERT4" detail)" == *"fatal: reset refused here" ]] \
    && ok "alert detail carries the reset's reason" || fail "alert: $(cat "$ALERT4" 2>/dev/null)"
unset FLEET_FRESHNESS_SKIP_ESCALATE_N
reset_skip_counter

# --- T34: a refused fast-forward keeps git's reason ---------------------------
echo "T34: refused ff-only advance reports what git said"
fresh_clone_at "$C4"
: > "$CLONE4/.git/index.lock"
export FLEET_FRESHNESS_SKIP_ESCALATE_N=1
for path in tick boot; do
    out=$(run_path "$path")
    echo "$out" | grep "refused" | grep -q "index.lock': File exists" \
        && ok "$path: warn carries git's message" || fail "$path: no git message: $out"
done
detail=$(alert_field "$ALERT4" detail)
[[ "$detail" == *"Unable to create"*"index.lock: File exists"* ]] \
    && ok "alert detail holds the message past the lock path" || fail "detail cut or missing: $detail"
grep -q "ff-refused|master$" "$COUNTER4" 2>/dev/null && ok "message stays out of the counter key" || fail "counter: $(cat "$COUNTER4" 2>/dev/null)"
rm -f "$CLONE4/.git/index.lock"

# --- T35: the remedy fits the reason -----------------------------------------
echo "T35: alert remedy by reason"
reset_skip_counter
echo wip > "$CLONE4/keep"
out=$(run_path tick)
remedy=$(alert_field "$ALERT4" remedy)
[[ "$(alert_field "$ALERT4" reason)" == dirty && -n "$remedy" ]] && ok "dirty alert has a remedy" || fail "alert: $(cat "$ALERT4" 2>/dev/null)"
[[ "$remedy" != *"merge --ff-only"* && "$remedy" != *"fleet-up"* ]] && ok "dirty remedy names neither ff-only nor fleet-up" || fail "dirty remedy: $remedy"
[[ "$remedy" == *"resumes by itself" ]] && ok "dirty remedy parses whole" || fail "dirty remedy cut: $remedy"
git_q "$CLONE4" checkout -- keep
reset_skip_counter
git_q "$CLONE4" checkout -b claude/t35-parked
out=$(run_path tick)
[[ "$(alert_field "$ALERT4" remedy)" == "git -C $CLONE4 checkout master && git -C $CLONE4 merge --ff-only origin/master  (or rerun fleet-up)" ]] \
    && ok "parked remedy unchanged" || fail "parked remedy: $(alert_field "$ALERT4" remedy)"
unset FLEET_FRESHNESS_SKIP_ESCALATE_N
reset_skip_counter

# --- T36: equal-sized changes inside one second ------------------------------
# Calls _half_applied_target directly: both callers run `git status` first, which
# rewrites the index with the doubtful entries marked and hides the difference.
echo "T36: an equal-sized change within the index's own second is read, not assumed"
stamp_one_second() {  # $1 = clone: every tracked file and the index get one time
    (cd "$1" && git ls-files -z | while IFS= read -r -d '' f; do
        [[ ! -e "$f" ]] || touch -t 202001010000.00 "$f"
    done)
    touch -t 202001010000.00 "$1/.git/index"
}
half_apply_in_one_second() {  # $1 = commit under HEAD, $2 = commit whose files land, $3 = keep's live text
    fresh_clone_at "$1"
    # Otherwise the change time and inode number give the rewrite away.
    git -C "$CLONE4" config core.checkStat minimal
    stamp_one_second "$CLONE4"
    git_q "$CLONE4" update-index --refresh
    half_apply "$CLONE4" "$2"
    [[ -z "${3:-}" ]] || echo "$3" > "$CLONE4/keep"
    # Last: any git command that refreshes the index gives it a new time.
    stamp_one_second "$CLONE4"
}
half_apply_in_one_second "$E4" "$F4"
[[ "$(_half_applied_target "$CLONE4" "$E4")" == "$F4" ]] \
    && ok "equal-sized upstream change is matched" || fail "equal-sized upstream change missed"
half_apply_in_one_second "$A4" "$C4" "keep v9"
[[ -z "$(_half_applied_target "$CLONE4" "$A4")" ]] \
    && ok "equal-sized live edit blocks the match" || fail "equal-sized live edit taken for upstream content"

echo ""
echo "PASS: $PASS  FAIL: $FAIL"
[[ $FAIL -eq 0 ]]
