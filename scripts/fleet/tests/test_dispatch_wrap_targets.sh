#!/usr/bin/env bash
# Tests for fleet-dispatch-wrap's 7th argument, the dispatch target:
#   - target=<kind>:<repo>:<N> exports FLEET_DISPATCH_TARGET and its parts, and
#     a plan target FLEET_PLAN_ISSUE too; an absent, bare or malformed argument
#     exports nothing
#   - a resume releases the target through its lane's own arm, or keeps it when
#     the resumed session was dispatched on it
#   - merged-work brief (T10f): a task, stack or plan target that merged PRs
#     name with `Refs` is briefed after the role and mode; every other launch
#     keeps its prompt
#   - hermeticity: the suite passes with these variables already exported, as
#     every assigned fleet iteration that runs it has them

set -uo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_dispatch_wrap.sh
source "$(dirname "$0")/lib_dispatch_wrap.sh"

# --- dispatch targets: 7th arg target=<kind>:<repo>:<N>[:x] ------------------
echo "T8: the legacy plan=<repo>:<N> spelling (#2197) is the plan target"
# An older dispatcher mid rolling-upgrade may still pass it; it parses as
# target=plan:<repo>:<N>, so the same target grammar covers it.
rm -f "$SIDECAR"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 "claude-fable-5[1m]" xhigh worker "" live "plan=engine:2197" 2>/dev/null)
[[ "$out" == *" target=plan:engine:2197 reason=plan engine#2197 plan=engine:2197 prompt="* ]] \
  && ok "plan=engine:2197 -> target plan:engine:2197 + FLEET_PLAN_ISSUE" || bad "legacy plan= alias: $out"
rm -f "$SIDECAR"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live 2>/dev/null)
[[ "$out" == *" target= reason= plan= prompt="* ]] && ok "absent 7th arg: nothing exported" || bad "absent-arg leak: $out"
rm -f "$SIDECAR"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live "plan=" 2>/dev/null)
[[ "$out" == *" target= reason= plan= prompt="* ]] && ok "bare plan=: not exported (dual-spelling guard)" || bad "bare plan= leaked: $out"
rm -f "$SIDECAR"

echo "T10b: target= exports FLEET_DISPATCH_TARGET and its parts; a plan target keeps FLEET_PLAN_ISSUE"
rm -f "$SIDECAR"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live "target=task:engine:1969" 2>/dev/null)
[[ "$out" == *" target=task:engine:1969 reason=task engine#1969 plan= prompt="* ]] \
  && ok "task target: FLEET_DISPATCH_TARGET + REASON exported, no FLEET_PLAN_ISSUE" \
  || bad "task target export: $out"
rm -f "$SIDECAR"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 "claude-fable-5[1m]" xhigh worker "" live "target=plan:game:7" 2>/dev/null)
[[ "$out" == *" target=plan:game:7 reason=plan game#7 plan=game:7 prompt="* ]] \
  && ok "plan target: FLEET_PLAN_ISSUE=game:7 also exported (the #2197 spelling)" \
  || bad "plan target export: $out"
rm -f "$SIDECAR"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high sonnet-reviewer "" live "target=review:game:12" 2>/dev/null)
[[ "$out" == *" target=review:game:12 reason=review game#12 plan= prompt="* ]] \
  && ok "review target on a reviewer dispatch" || bad "review target export: $out"
rm -f "$SIDECAR"
# The parts are exported individually too — the role docs key on
# FLEET_DISPATCH_KIND. The wrap exports into the claude process, so assert
# through a claude stub that prints its environment, then restore the plain
# stub afterward.
cat > "$BIN/claude" <<'EOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$CLAUDE_ARGV_LOG"
printf 'ENV kind=%s repo=%s num=%s target=%s reason=%s\n' \
  "${FLEET_DISPATCH_KIND:-}" "${FLEET_DISPATCH_REPO:-}" "${FLEET_DISPATCH_NUMBER:-}" \
  "${FLEET_DISPATCH_TARGET:-}" "${FLEET_DISPATCH_REASON:-}" >> "$CLAUDE_ARGV_LOG"
exit "${STUB_CLAUDE_RC:-0}"
EOF
chmod +x "$BIN/claude"
: > "$CLAUDE_ARGV_LOG"
(cd "$WT" && "$WRAP" pane-3 sonnet high worker "" live "target=stack:engine:344:397" >/dev/null 2>&1)
grep -q '^ENV kind=stack repo=engine num=344 target=stack:engine:344:397 reason=stack engine#344$' "$CLAUDE_ARGV_LOG" \
  && ok "stack target: KIND/REPO/NUMBER parts reach the claude process" \
  || bad "stack target parts: $(grep '^ENV' "$CLAUDE_ARGV_LOG")"
cat > "$BIN/claude" <<'EOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$CLAUDE_ARGV_LOG"
exit "${STUB_CLAUDE_RC:-0}"
EOF
chmod +x "$BIN/claude"
rm -f "$SIDECAR"

echo "T10c: a malformed target exports nothing (dual-spelling guard)"
for bad_arg in "target=" "target=bogus:engine:1" "target=task:engine:abc" "target=task:other:1" "target=task" "target=:engine:1"; do
  rm -f "$SIDECAR"
  out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live "$bad_arg" 2>/dev/null)
  [[ "$out" == *" target= reason= plan= prompt="* ]] && ok "'$bad_arg' -> nothing exported" || bad "'$bad_arg' leaked: $out"
done
rm -f "$SIDECAR"

echo "T10d: a resume releases the target through its lane's own release arm"
printf '{"session_id":"SID-78","role":"worker","model":"sonnet","effort":"high","created_epoch":1}\n' > "$SIDECAR"
export FLEET_CLAIM_LOG="$TMPROOT/wrap-claim.log"; : > "$FLEET_CLAIM_LOG"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live "target=task:game:7" 2>/dev/null)
[[ "$out" == resumed=1* && "$out" == *" target= reason= plan= prompt="* ]] && ok "resume: target dropped from env" || bad "resume target handling: $out"
grep -q -- '^--repo game release 7$' "$FLEET_CLAIM_LOG" \
  && ok "resume: task target released with a plain release (drops lock, label, reservation)" \
  || bad "resume: no task release call: $(cat "$FLEET_CLAIM_LOG")"
printf '{"session_id":"SID-79","role":"sonnet-reviewer","model":"sonnet","effort":"high","created_epoch":1}\n' > "$SIDECAR"
: > "$FLEET_CLAIM_LOG"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high sonnet-reviewer "" live "target=review:engine:3074" 2>/dev/null)
grep -q -- '^review-release 3074 worker-1$' "$FLEET_CLAIM_LOG" \
  && ok "resume: review target released via review-release under the basename" \
  || bad "resume: no review-release call: $(cat "$FLEET_CLAIM_LOG")"

echo "T10e: a resume dispatched on its own sidecar's target keeps the assignment"
# The dispatcher's abandon pin re-dispatches the abandoned target to the pane
# whose sidecar resumes it; that claim is the resumed session's to finish.
printf '{"session_id":"SID-80","role":"worker","model":"sonnet","effort":"high","target":"feedback:engine:3763","created_epoch":1}\n' > "$SIDECAR"
: > "$FLEET_CLAIM_LOG"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live "target=feedback:engine:3763" 2>/dev/null)
[[ "$out" == resumed=1* && "$out" == *" target=feedback:engine:3763 "* ]] \
  && ok "matching target: resumed with the target still exported" || bad "matching target handling: $out"
assert_eq "$(cat "$FLEET_CLAIM_LOG")" "" "matching target: no release invoked"
: > "$FLEET_CLAIM_LOG"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live "target=feedback:engine:4012" 2>/dev/null)
grep -q -- '^amending-release 4012 worker-1$' "$FLEET_CLAIM_LOG" \
  && ok "control: a different target is still released" \
  || bad "control: no amending-release for the mismatched target: $(cat "$FLEET_CLAIM_LOG")"
unset FLEET_CLAIM_LOG
rm -f "$SIDECAR"

# --- hermeticity regression lock ---------------------------------------------
# The absent-arg cases only prove they're clean in THIS process, already
# running after the setup scrub. That alone doesn't lock the scrub against
# removal — a future edit could delete the `unset FLEET_PLAN_ISSUE` line and
# every case here would still pass, because none of them re-introduce an
# ambient value once the process starts. Re-invoke this whole suite as a
# child process instead, with FLEET_PLAN_ISSUE ambiently exported, and assert
# the child still exits 0. The child hits the setup scrub before its own run,
# so this fails iff that scrub regresses. FLEET_TEST_SELFCHECK guards against
# a second level of recursion — the child must not spawn a grandchild.
if [[ -z "${FLEET_TEST_SELFCHECK:-}" ]]; then
    echo "T10b: suite is hermetic against an ambient FLEET_PLAN_ISSUE (#2836 repro, regression lock)"
    if FLEET_TEST_SELFCHECK=1 FLEET_PLAN_ISSUE="engine:9999" bash "$0" >"$TMPROOT/selfcheck.log" 2>&1; then
        ok "suite exits 0 when launched with FLEET_PLAN_ISSUE ambiently set"
    else
        bad "suite fails under an ambient FLEET_PLAN_ISSUE (setup scrub regressed): $(tail -5 "$TMPROOT/selfcheck.log")"
    fi
    # Same lock for the dispatch-target family. A guard scoped to one variable
    # of a set that leaks identically reads as complete while the rest are
    # untouched, so the repro covers every variable the scrub names.
    if FLEET_TEST_SELFCHECK=1 FLEET_DISPATCH_TARGET="task:engine:1" \
            FLEET_DISPATCH_KIND=task FLEET_DISPATCH_REPO=engine \
            FLEET_DISPATCH_NUMBER=1 FLEET_DISPATCH_REASON="task engine#1" \
            bash "$0" >"$TMPROOT/selfcheck-target.log" 2>&1; then
        ok "suite exits 0 when launched with an ambient FLEET_DISPATCH_TARGET"
    else
        bad "suite fails under an ambient FLEET_DISPATCH_TARGET (setup scrub regressed): $(tail -5 "$TMPROOT/selfcheck-target.log")"
    fi
fi

echo "T10f: merged work on the target issue is briefed below the slash command"
cat > "$FLEET_STATE_DIR/state.json" <<'JSON'
{"repos": {"engine": {"merged_refs": [
   {"issue": 1969, "pr": 30, "mergedAt": "2026-12-03T10:00:00Z"},
   {"issue": 1969, "pr": 29, "mergedAt": "2026-12-01T10:00:00Z", "baseRefName": "claude/1900-parent"},
   {"issue": 344, "pr": 31, "mergedAt": "2026-12-04T10:00:00Z"}]},
 "game": {"merged_refs": [{"issue": 7, "pr": 70, "mergedAt": "2026-12-02T10:00:00Z"}]}}}
JSON
brief_prompt() {  # <target arg> -> the prompt field of a fresh worker launch
  local out
  rm -f "$SIDECAR"
  out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live "$1" 2>/dev/null)
  out="${out#* prompt=}"; printf '%s' "${out% argv=claude *}"
}
p=$(brief_prompt "target=task:engine:1969")
[[ "$p" == $'/role-worker live\n\nCheck this before any other work: engine issue #1969 '* ]] \
  && ok "task: role and mode still open the prompt, the check comes next" || bad "task brief: $p"
assert_contains "$p" 'PR #30 (merged 2026-12-03), PR #29 (merged 2026-12-01 into `claude/1900-parent`, not `master`)' \
  "task: each PR named with its merge date and non-master base"
assert_contains "$p" "before you branch or plan" "task: the comparison precedes branching"
assert_contains "$p" 'fleet-claim decline task 1969 --reason "<why>" --delivered-by <PR>' "task: the nothing-left exit"
assert_absent "$p" "#31" "task: another issue's PR is not named"
p=$(brief_prompt "target=plan:game:7")
assert_contains "$p" "game issue #7 is open" "plan: the planner is briefed too"
assert_contains "$p" 'fleet-pr view <PR> --repo game' "plan: the read names the game repo"
assert_contains "$p" 'fleet-claim --repo game decline plan 7' "plan: the decline names the game repo and kind"
p=$(brief_prompt "target=stack:engine:344:397")
assert_contains "$p" "PR #31 (merged 2026-12-04)" "stack: briefed"
for arg in "target=task:engine:7" "target=feedback:engine:1969" ""; do
  assert_eq "$(brief_prompt "$arg")" "/role-worker live" "no rows for '$arg': the bare prompt, byte for byte"
done
printf '{"session_id":"SID-81","role":"worker","model":"sonnet","effort":"high","target":"task:engine:1969","created_epoch":1}\n' > "$SIDECAR"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live "target=task:engine:1969" 2>/dev/null)
assert_contains "$out" "prompt=Resume the task you were working on before the interruption; continue from where you left off. argv=claude" \
  "resume: prompt unchanged"
for broken in '{"repos": {"engine": {"merged_refs": [{"issue": 1969}]}}}' '{not json' '[]'; do
  printf '%s' "$broken" > "$FLEET_STATE_DIR/state.json"
  assert_eq "$(brief_prompt "target=task:engine:1969")" "/role-worker live" "unreadable state '$broken': no text, still launches"
done
rm -f "$FLEET_STATE_DIR/state.json"
assert_eq "$(brief_prompt "target=task:engine:1969")" "/role-worker live" "missing state: no text, still launches"
rm -f "$SIDECAR"

summarize "fleet-dispatch-wrap target tests"
