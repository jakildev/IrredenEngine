#!/usr/bin/env bash
# Tests for fleet-dispatch-wrap's session-id persistence + interrupted-session
# resume (workers + reviewers).
#
# The launch DECISION (fresh vs resume, argv, stored-config) is checked via the
# FLEET_DISPATCH_PRINT_LAUNCH inspection hook (prints + exits before claude).
# The sidecar LIFECYCLE (keep on in-flight / clear on done / clear on failed
# resume) is checked by running to completion with stubbed claude/git/fleet-claim.
#
# Covers:
#   - fresh dispatch: --session-id, /role-<role>, sidecar written (worker,
#     reviewer, merger — every dispatched role resumes now)
#   - non-dispatched role (queue-manager): no sidecar, no resume
#   - resume: sidecar present -> --resume <id> with the STORED model/effort
#     (not the dispatcher-passed class)
#   - cleanup: failed resume keeps the sidecar ONCE (transient tolerance),
#     clears on the second straight failure; quota (the stream's rejected
#     flag on rc=1, or the legacy rc=2) and short-window 429 failures never
#     count against the streak
#   - usage wall (T5d/T5e): the stream's FLEET_QUOTA_FLAG on a non-zero exit
#     writes the pane's usage-limit cooldown marker; a clean exit does not
#   - cleanup: in-flight work (claude/* branch + dirty) keeps the sidecar
#   - cleanup: in-flight work (reservation present, branch otherwise clean) keeps the sidecar
#   - cleanup: in-flight work (claude/* branch, clean but ahead of master) keeps the sidecar
#   - cleanup: finished/no-op (clean master) clears the sidecar
#   - GitHub CLI accounting: the exported gh function reaches the provider
#     only while accounting is on; a Codex dispatch's raw gh from its zsh
#     tool shell, which drops that function, is counted once through the shim
#   - planning assignment: 7th plan= arg -> FLEET_PLAN_ISSUE export;
#     absent/bare arg stays unset; a resume releases the pre-claim instead
#   - merged-work brief (T10f): a task, stack or plan target that merged PRs
#     name with `Refs` is briefed after the role and mode; every other launch
#     keeps its prompt
#   - hermeticity: the suite is immune to an inherited FLEET_PLAN_ISSUE
#     (every planning-assigned worker iteration exports it, so any such
#     iteration that runs this suite — e.g. while build-verifying a
#     scripts/fleet PR — must not see a spurious 2-assertion red)

set -uo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
WRAP="$SCRIPT_DIR/fleet-dispatch-wrap"
[[ -x "$WRAP" ]] || { echo "test setup: $WRAP not found"; exit 1; }

# fleet-dispatch-wrap only ever SETS FLEET_PLAN_ISSUE (from its own 7th argv,
# when present) — it never unsets it when the arg is absent. Every
# planning-assigned dispatch exports FLEET_PLAN_ISSUE, so this suite's own
# process inherits it whenever it's run from inside such an iteration, and
# an absent-arg case would then see it leak straight through into the wrap's
# launch. Scrub it once here, in this process's own environment, before any
# dispatch call runs — the fix belongs in the test harness, not the wrap,
# which has no way to distinguish "caller wants no plan" from "caller's shell
# happens to have one lying around". (Audited siblings: FLEET_ROLE_MODEL is
# always freshly exported by the wrap itself regardless of argv, so it has no
# leak path; FLEET_ASSIGNED_WORKTREE is not read by fleet-dispatch-wrap at
# all.)
unset FLEET_PLAN_ISSUE
# Same class, same fix, one variable over: FLEET_DISPATCH_TARGET and its parts
# are exported by EVERY assigned dispatch, and the wrap only ever sets them
# from its own 7th argv — so an "absent arg exports nothing" case would read
# the caller's leftovers instead. Any fleet iteration that runs this suite (a
# worker build-verifying a scripts/fleet PR is the common one) otherwise sees
# spurious reds. Scrubbed here, in the harness: the wrap cannot tell "caller
# wants no target" from "caller's shell has one".
unset FLEET_DISPATCH_TARGET FLEET_DISPATCH_KIND FLEET_DISPATCH_REPO \
      FLEET_DISPATCH_NUMBER FLEET_DISPATCH_REASON

# PASS/FAIL, ok/bad and `summarize` come from the shared helper: its
# "passed: N  failed: M" line is what fleet-positive-control scores; a
# hand-rolled "PASS: n FAIL: m" tally reads as an aborted run.
# shellcheck source=scripts/fleet/tests/lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"
TMPROOT=""; cleanup(){ [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"

export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
export FLEET_STATE_DIR="$TMPROOT/state"
mkdir -p "$FLEET_SESSIONS_DIR" "$FLEET_STATE_DIR"

# --- stubs ---------------------------------------------------------------
BIN="$TMPROOT/bin"; mkdir -p "$BIN"
export CLAUDE_ARGV_LOG="$TMPROOT/claude-argv.log"; : > "$CLAUDE_ARGV_LOG"
export CODEX_ARGV_LOG="$TMPROOT/codex-argv.log"; : > "$CODEX_ARGV_LOG"
cat > "$BIN/codex" <<'EOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$CODEX_ARGV_LOG"
exit 1
EOF
# Only the lease fixtures put the real tool ahead of this stub. Other launches
# must never create leases in the caller's lock root. It answers every call as
# done: the wrapper launches nothing until its lease is registered.
cat > "$BIN/ir-acquire" <<'EOF'
#!/usr/bin/env bash
exit 0
EOF
cat > "$BIN/fleet-quiet-wait" <<'EOF'
#!/usr/bin/env bash
exit 0
EOF
cat > "$BIN/claude" <<'EOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$CLAUDE_ARGV_LOG"
exit "${STUB_CLAUDE_RC:-0}"
EOF
cat > "$BIN/fleet-claude-stream" <<'EOF'
#!/usr/bin/env bash
# STUB_TOUCH_THROTTLE simulates the real stream formatter spotting a
# short-window 429 and touching the wrap-exported flag file;
# STUB_TOUCH_QUOTA the same for a rejected rate_limit_event (the wall).
[[ -n "${STUB_TOUCH_THROTTLE:-}" && -n "${FLEET_THROTTLE_FLAG:-}" ]] && touch "$FLEET_THROTTLE_FLAG"
[[ -n "${STUB_TOUCH_QUOTA:-}" && -n "${FLEET_QUOTA_FLAG:-}" ]] && touch "$FLEET_QUOTA_FLAG"
cat >/dev/null 2>&1 || true
EOF
cat > "$BIN/fleet-claim" <<'EOF'
#!/usr/bin/env bash
[[ -n "${FLEET_CLAIM_LOG:-}" ]] && printf '%s\n' "$*" >> "$FLEET_CLAIM_LOG"
[[ "$1" == "reservation-of" ]] && { [[ -n "${STUB_RESERVATION:-}" ]] && echo "$STUB_RESERVATION"; }
exit 0
EOF
cat > "$BIN/git" <<'EOF'
#!/usr/bin/env bash
case "$*" in
  # WT is a plain dir, so it carries no linked-worktree `.git` file and the
  # wrapper's cleanup stays unauthorized; that arm is
  # test_dispatch_wrap_clean_pane.sh's subject, against a real worktree.
  *"rev-parse --is-inside-work-tree"*) exit 1 ;;
  *"rev-parse --show-toplevel"*) pwd ;;
  *"rev-parse --abbrev-ref HEAD"*) echo "${STUB_BRANCH:-master}" ;;
  *"rev-parse --verify --quiet refs/remotes/origin/"*) exit "${STUB_REMOTE_REF_RC:-1}" ;;
  *"status --porcelain"*)
    [[ -n "${STUB_DIRTY:-}" ]] && echo " M f"
    [[ -n "${STUB_UNTRACKED:-}" ]] && echo "?? junk/"
    ;;
  *"rev-list --count origin/master..HEAD"*) echo "${STUB_AHEAD:-0}" ;;
  *"rev-list --count"*) echo "${STUB_AHEAD_OWN:-0}" ;;
  *) : ;;
esac
exit 0
EOF
cat > "$BIN/tmux" <<'EOF'
#!/usr/bin/env bash
exit 0
EOF
cat > "$BIN/fleet-gh-token" <<'EOF'
#!/usr/bin/env bash
exit 0
EOF
cat > "$BIN/fleet-runtime" <<'EOF'
#!/usr/bin/env bash
[[ "${1:-}" == ready ]] || exit 99
[[ -n "${STUB_CODEX_COOLDOWN:-}" ]] && exit 1
exit 0
EOF
chmod +x "$BIN"/*
export PATH="$BIN:$PATH"

# A worktree dir to run from (its basename is the worktree name / sidecar key).
WT="$TMPROOT/worker-1"; mkdir -p "$WT"
SIDECAR="$FLEET_SESSIONS_DIR/worker-1.session.json"

run_wrap() {  # runs dispatch-wrap from the worktree dir; args: model effort role [fallback] [mode]
  ( cd "$WT" && "$WRAP" "pane-3" "$1" "$2" "$3" "${4:-}" "${5:-live}" 2>>"$TMPROOT/stderr.log" )
}

# =========================================================================
echo "T1: fresh worker dispatch — --session-id, /role-worker, sidecar written"
rm -f "$SIDECAR"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 "claude-opus-4-8[1m]" xhigh worker "" live 2>/dev/null)
[[ "$out" == resumed=0* ]] && ok "fresh: resumed=0" || bad "fresh resumed flag: $out"
[[ "$out" == *"--session-id "* ]] && ok "fresh: passes --session-id" || bad "fresh missing --session-id: $out"
[[ "$out" == *"/role-worker live"* ]] && ok "fresh: runs /role-worker" || bad "fresh prompt: $out"
[[ -f "$SIDECAR" ]] && ok "fresh: sidecar written" || bad "fresh: sidecar NOT written"
python3 -c "import json,sys;d=json.load(open(sys.argv[1]));assert d['role']=='worker' and d['model']=='claude-opus-4-8[1m]' and d['effort']=='xhigh'" "$SIDECAR" 2>/dev/null \
  && ok "fresh: sidecar records role/model/effort" || bad "fresh: sidecar fields wrong"

echo "T2: merger is resume-eligible — fresh dispatch writes a sidecar"
rm -f "$FLEET_SESSIONS_DIR/worker-1.session.json"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high merger "" live 2>/dev/null)
[[ "$out" == resumed=0* ]] && ok "merger: resumed=0" || bad "merger resumed: $out"
python3 -c "import json,sys;d=json.load(open(sys.argv[1]));assert d['role']=='merger'" "$SIDECAR" 2>/dev/null \
  && ok "merger: sidecar written (crash recovery)" || bad "merger: no/wrong sidecar"
rm -f "$SIDECAR"

echo "T2b: non-dispatched role (queue-manager) — no sidecar, no resume"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high queue-manager "" live 2>/dev/null)
[[ "$out" == resumed=0* ]] && ok "queue-manager: resumed=0" || bad "queue-manager resumed: $out"
[[ ! -f "$SIDECAR" ]] && ok "queue-manager: no sidecar written" || bad "queue-manager wrote a sidecar"

echo "T3: resume — sidecar present -> --resume <id> with STORED model/effort"
printf '{"session_id":"SID-123","role":"worker","model":"claude-opus-4-8[1m]","effort":"xhigh","created_epoch":1}\n' > "$SIDECAR"
# dispatcher passes a DIFFERENT class (sonnet/high) — resume must ignore it.
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live 2>/dev/null)
[[ "$out" == resumed=1* ]] && ok "resume: resumed=1" || bad "resume flag: $out"
[[ "$out" == *"--resume SID-123"* ]] && ok "resume: --resume <stored id>" || bad "resume id: $out"
[[ "$out" == *"--model claude-opus-4-8[1m] --effort xhigh"* ]] && ok "resume: uses STORED model/effort" || bad "resume config: $out"
[[ "$out" == *"--session-id"* ]] && bad "resume: should NOT pass --session-id" || ok "resume: no --session-id"

# The agent notes what the sidecar says as it starts.
RESUME_BIN="$TMPROOT/resume-bin"; mkdir -p "$RESUME_BIN"
cat > "$RESUME_BIN/claude" <<'EOF'
#!/usr/bin/env bash
cp "$FLEET_SESSIONS_DIR/worker-1.session.json" "$CLAUDE_ARGV_LOG.sidecar"
EOF
chmod +x "$RESUME_BIN/claude"
sidecar_times() { python3 -c "import json,sys;d=json.load(open(sys.argv[1]));print(d.get('created_epoch'), d.get('resumed_epoch'))" "$1" 2>/dev/null | tr -d '\r'; }
read -r created resumed <<< "$(sidecar_times "$SIDECAR")"
assert_eq "$resumed" None "resume: a launch that is only printed is no resume"
chmod 600 "$SIDECAR"
( umask 022; PATH="$RESUME_BIN:$PATH" STUB_RESERVATION=1 run_wrap sonnet high worker )
mode=$(python3 -c 'import os,sys;print(oct(os.stat(sys.argv[1]).st_mode & 0o777))' "$SIDECAR" | tr -d '\r')
# Windows has no such bits.
[[ "$mode" == 0o600 || "${OSTYPE:-}" == msys* ]] && ok "resume: the sidecar stays readable by its owner only" || bad "resume: the sidecar has mode $mode"
read -r created resumed <<< "$(sidecar_times "$CLAUDE_ARGV_LOG.sidecar")"
assert_eq "$created" 1 "resume: the sidecar keeps the time of the first launch"
[[ "$resumed" =~ ^[0-9]+$ ]] && (( $(date +%s) - resumed < 600 )) && ok "resume: and records its own" || bad "resume: recorded '$resumed'"
NOTE="$TMPROOT/note"
# start_status <command>... — the exit status of a resume whose agent is <command>,
# and what the note for the wrapper says then.
start_status() {
    echo launched > "$NOTE"
    bash "$(dirname "$WRAP")/fleet_start_resumed.sh" worker-1 9 "$NOTE" "$@" 2>/dev/null
    echo "$? $(cat "$NOTE")"
}
assert_eq "$(start_status bash -c 'exit 7')" "7 launched" "resume: the status is that of its agent"
assert_eq "$(start_status no-such-agent)" "127 launched" "resume: that of a shell when there is no agent"
# Nothing but the helper stands between the date and the agent, so no other tool
# can be missing there.
FEW_BIN="$TMPROOT/few-bin"; mkdir "$FEW_BIN"
for tool in python3 dirname; do
    printf '#!%s\nexec "%s" "$@"\n' "$BASH" "$(command -v "$tool")" > "$FEW_BIN/$tool"
    chmod +x "$FEW_BIN/$tool"
done
echo '{"session_id":"SID-123","role":"worker","created_epoch":1,"resumed_epoch":5}' > "$SIDECAR"
PATH="$FEW_BIN" "$BASH" "$(dirname "$WRAP")/fleet_start_resumed.sh" worker-1 9 "$NOTE" "$BASH" -c 'exit 7' 2>/dev/null
rc=$?
assert_eq "$rc $(sidecar_times "$SIDECAR")" "7 1 9" "resume: with no tool but python3 and dirname it starts and is dated"
cp "$RESUME_BIN/claude" "$TMPROOT/noting-claude"
# Agents only a shell can start: neither Python nor the system runs a file without
# an interpreter line, and native Windows no file without an extension.
RESUME_NOTE='printf "%s\n" "$@" > "$CLAUDE_ARGV_LOG.shell"; exit 7'
for kind in script function; do
    echo '{"session_id":"SID-123","role":"worker","model":"sonnet","effort":"high","created_epoch":1}' > "$SIDECAR"
    rm -f "$CLAUDE_ARGV_LOG.shell"
    (
        if [[ "$kind" == script ]]; then
            printf '%s\n' "$RESUME_NOTE" > "$RESUME_BIN/claude"
        else
            eval "claude() { $RESUME_NOTE; }"
            export -f claude
        fi
        PATH="$RESUME_BIN:$PATH" run_wrap sonnet high worker
    )
    assert_eq "$(sed -n '1,2p;$p' "$CLAUDE_ARGV_LOG.shell" 2>/dev/null | tr '\n' '|')" \
        "--resume|SID-123|Resume the task you were working on before the interruption; continue from where you left off.|" \
        "resume: a shell $kind named claude is its agent, with the arguments as they are"
    read -r created resumed <<< "$(sidecar_times "$SIDECAR")"
    [[ "$resumed" =~ ^[0-9]+$ ]] && ok "resume: and a shell $kind dates it" || bad "resume: a shell $kind recorded '$resumed'"
    cp "$TMPROOT/noting-claude" "$RESUME_BIN/claude"
done
# An agent that is there and that the system refuses to start.
printf '#!%s/no-interpreter\n' "$TMPROOT" > "$RESUME_BIN/claude"
echo '{"session_id":"SID-123","role":"worker","model":"sonnet","effort":"high","created_epoch":1,"resumed_epoch":5}' > "$SIDECAR"
( PATH="$RESUME_BIN:$PATH" run_wrap sonnet high worker )
assert_eq "$(sidecar_times "$SIDECAR")" "1 5" "resume: a session whose agent cannot be started is as old as before"
assert_eq "$(sed -n 's/.*"resume_failures": *\([0-9]*\).*/\1/p' "$SIDECAR")" 1 "resume: and that counts as a failed resume"
cp "$TMPROOT/noting-claude" "$RESUME_BIN/claude"
echo '{"session_id":"SID-123","role":"worker","model":"claude-opus-4-8[1m]","effort":"xhigh","created_epoch":1}' > "$SIDECAR"
# The writer of the sidecar cannot replace it.
cat > "$RESUME_BIN/python3" <<EOF
#!/usr/bin/env bash
[[ "\$*" != *"fleet_dispatch_scratch.py resumed"* ]] || exit 1
exec "$(command -v python3)" "\$@"
EOF
chmod +x "$RESUME_BIN/python3"
cp "$SIDECAR" "$TMPROOT/saved-sidecar.json"
rm "$CLAUDE_ARGV_LOG.sidecar"
( PATH="$RESUME_BIN:$PATH" run_wrap sonnet high worker )
assert_eq "$?" 1 "resume: one that cannot be recorded exits 1"
[[ ! -e "$CLAUDE_ARGV_LOG.sidecar" ]] && ok "resume: and launches nothing" || bad "resume: launched without a record of it"
cmp -s "$SIDECAR" "$TMPROOT/saved-sidecar.json" && ok "resume: the session stays resumable" || bad "resume: the sidecar changed"
[[ -s "$FLEET_STATE_DIR/rate-limit/pane-3.throttle.ts" && -e "$FLEET_STATE_DIR/triggers/worker" ]] \
    && ok "resume: the role is armed again after a short cooldown" || bad "resume: no retry armed"
rm -f "$FLEET_STATE_DIR/rate-limit/pane-3.throttle.ts" "$FLEET_STATE_DIR/triggers/worker"
# fleet_codex.py says so in the note, its last argument.
cat > "$RESUME_BIN/python3" <<EOF
#!/usr/bin/env bash
[[ "\$*" != *"fleet_codex.py --role"* ]] || { : > "\${!#}"; exit 1; }
exec "$(command -v python3)" "\$@"
EOF
echo '{"session_id":"SID-9","role":"worker","runtime":"codex","target":"task:engine:9","created_epoch":1}' > "$SIDECAR"
cp "$SIDECAR" "$TMPROOT/codex-sidecar.json"
( cd "$WT" && PATH="$RESUME_BIN:$PATH" "$WRAP" pane-3 gpt-6-astra high worker "" live target=task:engine:9 codex opus 2>>"$TMPROOT/stderr.log" )
assert_eq "$?" 1 "Codex resume: one that cannot be recorded exits 1"
cmp -s "$SIDECAR" "$TMPROOT/codex-sidecar.json" && ok "Codex resume: the session stays resumable" || bad "Codex resume: the sidecar changed"
[[ -s "$FLEET_STATE_DIR/rate-limit/pane-3.throttle.ts" && -e "$FLEET_STATE_DIR/triggers/worker" ]] \
    && ok "Codex resume: the role is armed again after a short cooldown" || bad "Codex resume: no retry armed"
rm -f "$FLEET_STATE_DIR/rate-limit/pane-3.throttle.ts" "$FLEET_STATE_DIR/triggers/worker"
cp "$TMPROOT/saved-sidecar.json" "$SIDECAR"

echo "T3a: dry-run preserves interrupted work without launching either provider"
cp "$SIDECAR" "$TMPROOT/saved-sidecar.json"
cp "$CLAUDE_ARGV_LOG" "$TMPROOT/saved-argv.log"
cp "$CODEX_ARGV_LOG" "$TMPROOT/saved-codex-argv.log"
for runtime in claude codex; do
    cp "$TMPROOT/saved-sidecar.json" "$SIDECAR"
    cp "$TMPROOT/saved-argv.log" "$CLAUDE_ARGV_LOG"
    out=$(cd "$WT" && "$WRAP" pane-3 sonnet high worker "" dry-run "" "$runtime" 2>/dev/null)
    assert_eq "$?" "0" "$runtime dry-run exits cleanly"
    assert_contains "$out" "no agent launched" "$runtime dry-run skips the agent"
    cmp -s "$SIDECAR" "$TMPROOT/saved-sidecar.json" && ok "$runtime dry-run preserves recovery bytes" || bad "$runtime dry-run changed recovery record"
    cmp -s "$CLAUDE_ARGV_LOG" "$TMPROOT/saved-argv.log" && ok "$runtime dry-run never calls Claude" || bad "$runtime dry-run called Claude"
    cmp -s "$CODEX_ARGV_LOG" "$TMPROOT/saved-codex-argv.log" && ok "$runtime dry-run never calls Codex" || bad "$runtime dry-run called Codex"
done

echo "T3b: role-mismatched sidecar (pool pane) -> fresh launch, not a cross-role resume"
# Pool panes host every transient role: a hard-killed reviewer's sidecar
# must not be resumed by a worker dispatch landing on the same worktree.
printf '{"session_id":"SID-REV","role":"sonnet-reviewer","model":"sonnet","effort":"high","created_epoch":1}\n' > "$SIDECAR"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live 2>/dev/null)
[[ "$out" == resumed=0* ]] && ok "role mismatch: resumed=0" || bad "role mismatch resumed flag: $out"
[[ "$out" == *"--resume"* ]] && bad "role mismatch: must not --resume the foreign session" || ok "role mismatch: no --resume"
rm -f "$SIDECAR"

echo "T3c: dispatch identity (#2973) — fresh mints + records, resume inherits"
# fleet-claim needs a per-ITERATION id to tell a live fleet:amending-* claim
# from one whose owning iteration died: the pane heartbeat cannot, since step 0
# of five role docs touches it under the same worktree basename. The wrap mints
# the id, records it at $FLEET_STATE_DIR/dispatch-current/<worktree>, and stores
# it in the sidecar so a --resume (same iteration continuing) inherits it.
DC="$FLEET_STATE_DIR/dispatch-current/worker-1"
sidecar_dispatch_id() { python3 -c "import json,sys;print(json.load(open(sys.argv[1])).get('dispatch_id',''))" "$1" 2>/dev/null; }

rm -f "$SIDECAR" "$DC"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live 2>/dev/null)
[[ -s "$DC" ]] && ok "fresh: dispatch-current/<worktree> recorded" || bad "fresh: no dispatch-current record"
_dc_first=$(cat "$DC" 2>/dev/null || true)
assert_eq "$(sidecar_dispatch_id "$SIDECAR")" "$_dc_first" "fresh: sidecar stores the same id (what a resume inherits)"

# The dispatch record names the temp dir inventory of this launch; a resume can
# only keep it when the sidecar carries it on.
sidecar_inventory() { python3 -c "import json,sys;print(json.load(open(sys.argv[1])).get('scratch_inventory'))" "$1" 2>/dev/null | tr -d '\r'; }
assert_eq "$(sidecar_inventory "$SIDECAR")" "" "fresh: no record, no inventory in the sidecar"
rm -f "$SIDECAR"
mkdir -p "$FLEET_STATE_DIR/dispatch"
printf '{"role":"worker","pane":"%%3","runtime":"claude","agent":"worker-1","wrapper_pid":0,"scratch_inventory":"0123456789abcdef0123456789abcdef"}\n' \
    > "$FLEET_STATE_DIR/dispatch/pane-3.json"
(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live >/dev/null 2>&1)
assert_eq "$(sidecar_inventory "$SIDECAR")" "0123456789abcdef0123456789abcdef" "fresh: the sidecar carries the record's inventory"
rm -f "$FLEET_STATE_DIR/dispatch/pane-3.json"

# The geometry this guards: a worker iteration dies mid-amend (its sidecar
# survives the hard kill), then a REVIEWER dispatch lands in the same pane —
# the shape that renews the pane heartbeat and would keep a dead claim alive.
# That dispatch is role-mismatched, so it launches
# fresh, and it MUST supersede: the worker's iteration is provably over.
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high sonnet-reviewer "" review-only 2>/dev/null)
[[ "$out" == resumed=0* ]] && ok "cross-role dispatch into the pane launches fresh" || bad "cross-role dispatch resumed: $out"
_dc_second=$(cat "$DC" 2>/dev/null || true)
if [[ -n "$_dc_second" && "$_dc_second" != "$_dc_first" ]]; then
    ok "a fresh launch supersedes the recorded dispatch (the sweep's proof the owner ended)"
else
    bad "fresh launch did not supersede the record: '$_dc_first' -> '$_dc_second'"
fi

printf '{"session_id":"SID-DC","role":"worker","model":"sonnet","effort":"high","dispatch_id":"D-KEEP","created_epoch":1}\n' > "$SIDECAR"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live 2>/dev/null)
[[ "$out" == *"--resume SID-DC"* ]] && ok "resume: setup resumed as expected" || bad "resume setup failed: $out"
assert_eq "$(cat "$DC" 2>/dev/null || true)" "D-KEEP" "resume inherits the owning dispatch id (a hard kill must not cost the claim)"

# A dry-run preserves the interrupted session, so it must not supersede its
# ownership either — it launches no agent, so no new iteration owns the pane.
printf '{"session_id":"SID-DR","role":"worker","model":"sonnet","effort":"high","dispatch_id":"D-DRY","created_epoch":1}\n' > "$SIDECAR"
printf 'D-DRY\n' > "$DC"
(cd "$WT" && "$WRAP" pane-3 sonnet high worker "" dry-run >/dev/null 2>&1) || true
assert_eq "$(cat "$DC" 2>/dev/null || true)" "D-DRY" "dry-run launches nothing and leaves the recorded dispatch untouched"

# Runtime independence: SESSION_ID is deliberately "" for codex
# dispatches, so an id derived from it would be blank for every one of them —
# routing every codex-owned amend claim back into the pane-keyed fallback.
rm -f "$SIDECAR" "$DC"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live "" codex 2>/dev/null)
[[ -s "$DC" ]] && ok "codex dispatch records a dispatch id too (not session-derived)" || bad "codex dispatch recorded no dispatch id"
rm -f "$SIDECAR" "$DC"

echo "T4: reviewer fresh dispatch resumable + writes sidecar"
rm -f "$FLEET_SESSIONS_DIR/opus-reviewer.session.json"
WT2="$TMPROOT/opus-reviewer"; mkdir -p "$WT2"
out=$(cd "$WT2" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-7 "claude-opus-4-8[1m]" xhigh opus-reviewer "" review-only 2>/dev/null)
[[ "$out" == *"/role-opus-reviewer review-only"* ]] && ok "reviewer: /role-opus-reviewer" || bad "reviewer prompt: $out"
[[ -f "$FLEET_SESSIONS_DIR/opus-reviewer.session.json" ]] && ok "reviewer: sidecar written" || bad "reviewer: no sidecar"

# --- cleanup lifecycle (full run, stubbed claude) ------------------------
echo "T5: cleanup — one failed resume is tolerated (transient), the second clears"
printf '{"session_id":"SID-9","role":"worker","model":"sonnet","effort":"high","created_epoch":1}\n' > "$SIDECAR"
STUB_CLAUDE_RC=1 run_wrap sonnet high worker
[[ -f "$SIDECAR" ]] && ok "1st failed resume kept the sidecar (one retry)" || bad "1st failed resume cleared the sidecar"
python3 -c "import json,sys;d=json.load(open(sys.argv[1]));assert d.get('resume_failures')==1" "$SIDECAR" 2>/dev/null \
  && ok "failure streak recorded (resume_failures=1)" || bad "failure streak missing: $(cat "$SIDECAR" 2>/dev/null)"
STUB_CLAUDE_RC=1 run_wrap sonnet high worker
[[ ! -f "$SIDECAR" ]] && ok "2nd failed resume cleared the sidecar (poisoned session)" || bad "2nd failed resume left the sidecar"

echo "T5a: a resumed agent that started is judged by the same rules whatever it exits with"
STATUS_BIN="$TMPROOT/status-bin"; mkdir "$STATUS_BIN"
# As fleet_codex.py does for a Codex that ran: its status, and the note untouched.
cat > "$STATUS_BIN/python3" <<EOF
#!/usr/bin/env bash
if [[ "\$*" == *"fleet_codex.py --role"* ]]; then
    [[ -z "\${STUB_TOUCH_QUOTA:-}" ]] || touch "\$FLEET_QUOTA_FLAG"
    exit "\$STUB_CLAUDE_RC"
fi
exec "$(command -v python3)" "\$@"
EOF
chmod +x "$STATUS_BIN/python3"
# resumed_run <claude|codex> <state dir>
resumed_run() {
    ( cd "$WT" && PATH="$STATUS_BIN:$PATH" FLEET_STATE_DIR="$2" "$WRAP" pane-3 sonnet high worker "" live \
        target=task:engine:9 "$1" opus 2>>"$TMPROOT/stderr.log" )
}
# old_note <state dir> — what a killed wrapper may leave: a note already emptied.
old_note() { mkdir -p "$1/rate-limit"; : > "$1/rate-limit/pane-3.resume-launch"; }
for runtime in claude codex; do
    wall=pane-3.ts
    [[ "$runtime" == claude ]] || wall=pane-3.codex.ts
    session='{"session_id":"SID-75","role":"worker","runtime":"'$runtime'","target":"task:engine:9","model":"sonnet","effort":"high","created_epoch":1}'
    for status in 1 75; do
        label="$runtime resume, exit $status"
        state="$TMPROOT/state-$runtime-$status"
        old_note "$state"
        echo "$session" > "$SIDECAR"
        STUB_CLAUDE_RC=$status resumed_run "$runtime" "$state"
        assert_eq "$(sed -n 's/.*"resume_failures": *\([0-9]*\).*/\1/p' "$SIDECAR")" 1 "$label: the first counts as a failed resume"
        STUB_CLAUDE_RC=$status resumed_run "$runtime" "$state"
        [[ ! -e "$SIDECAR" ]] && ok "$label: the second ends the session" || bad "$label: the session goes on after two"
        [[ ! -e "$state/rate-limit/pane-3.throttle.ts" ]] && ok "$label: no cooldown of one that never started" || bad "$label: paced as one that never started"
        echo "$session" > "$SIDECAR"
        STUB_TOUCH_QUOTA=1 STUB_CLAUDE_RC=$status resumed_run "$runtime" "$state"
        [[ -s "$state/rate-limit/$wall" && ! -e "$state/rate-limit/pane-3.quota-seen" ]] \
            && ok "$label: a usage limit is recorded and its flag consumed" || bad "$label: a usage limit is lost"
        grep -q resume_failures "$SIDECAR" && bad "$label: a usage limit counts as a failed resume" || ok "$label: and is no failed resume"
        [[ ! -e "$state/rate-limit/pane-3.resume-launch" ]] && ok "$label: no note is left" || bad "$label: the note is left"
    done
done
state="$TMPROOT/state-fresh"
old_note "$state"
echo '{"session_id":"","role":"worker"}' > "$SIDECAR"
FLEET_STATE_DIR="$state" STUB_CLAUDE_RC=1 run_wrap sonnet high worker
[[ ! -e "$state/rate-limit/pane-3.throttle.ts" ]] && ok "fresh: an old note is not read" || bad "fresh: an old note was read as its own"
# With no place for the note, a resume could not say that it never started.
state="$TMPROOT/state-no-note"
mkdir -p "$state/rate-limit/pane-3.resume-launch"
echo '{"session_id":"SID-123","role":"worker","model":"sonnet","effort":"high","created_epoch":1}' > "$SIDECAR"
cp "$SIDECAR" "$TMPROOT/saved-sidecar.json"
cp "$CLAUDE_ARGV_LOG" "$TMPROOT/saved-argv.log"
FLEET_STATE_DIR="$state" run_wrap sonnet high worker
assert_eq "$?" 1 "resume: without a note it exits 1"
cmp -s "$CLAUDE_ARGV_LOG" "$TMPROOT/saved-argv.log" && ok "resume: and launches nothing" || bad "resume: launched without a note"
cmp -s "$SIDECAR" "$TMPROOT/saved-sidecar.json" && ok "resume: and the session stays as it is" || bad "resume: the sidecar changed"

echo "T5b: quota exit (rc=2) on a resume keeps the sidecar untouched"
printf '{"session_id":"SID-Q","role":"worker","model":"sonnet","effort":"high","created_epoch":1}\n' > "$SIDECAR"
STUB_CLAUDE_RC=2 run_wrap sonnet high worker
[[ -f "$SIDECAR" ]] && ok "quota failure kept the sidecar" || bad "quota failure cleared the sidecar"
python3 -c "import json,sys;d=json.load(open(sys.argv[1]));assert not d.get('resume_failures')" "$SIDECAR" 2>/dev/null \
  && ok "quota failure did not count against the streak" || bad "quota failure bumped resume_failures"

echo "T5c: short-window 429 (throttle flag) on a resume keeps the sidecar untouched"
printf '{"session_id":"SID-T","role":"worker","model":"sonnet","effort":"high","created_epoch":1}\n' > "$SIDECAR"
STUB_TOUCH_THROTTLE=1 STUB_CLAUDE_RC=1 run_wrap sonnet high worker
[[ -f "$SIDECAR" ]] && ok "throttled failure kept the sidecar" || bad "throttled failure cleared the sidecar"
python3 -c "import json,sys;d=json.load(open(sys.argv[1]));assert not d.get('resume_failures')" "$SIDECAR" 2>/dev/null \
  && ok "throttled failure did not count against the streak" || bad "throttled failure bumped resume_failures"
rm -f "$SIDECAR"

echo "T5d: the usage wall (rejected flag + rc=1) writes the cooldown marker and spares the sidecar"
RL_TS="$FLEET_STATE_DIR/rate-limit/pane-3.ts"
rm -f "$RL_TS" "$FLEET_STATE_DIR/rate-limit/pane-3.throttle.ts"   # T5c's throttle marker
printf '{"session_id":"SID-W","role":"worker","model":"sonnet","effort":"high","created_epoch":1}\n' > "$SIDECAR"
before=$(date +%s)
STUB_TOUCH_QUOTA=1 STUB_CLAUDE_RC=1 run_wrap sonnet high worker
[[ -f "$RL_TS" ]] && ok "wall on rc=1: usage-limit cooldown marker written" || bad "wall on rc=1: no cooldown marker (the rc=2 key never matches the CLI's exit)"
ts=$(cat "$RL_TS" 2>/dev/null || echo 0)
[[ "$ts" =~ ^[0-9]+$ && "$ts" -ge "$before" ]] && ok "marker carries this exit's epoch" || bad "marker epoch wrong: $ts"
[[ -f "$SIDECAR" ]] && ok "wall failure kept the sidecar" || bad "wall failure cleared the sidecar"
python3 -c "import json,sys;d=json.load(open(sys.argv[1]));assert not d.get('resume_failures')" "$SIDECAR" 2>/dev/null \
  && ok "wall failure did not count against the streak" || bad "wall failure bumped resume_failures"
[[ ! -f "$FLEET_STATE_DIR/rate-limit/pane-3.throttle.ts" ]] && ok "not misread as a short-window throttle" || bad "throttle marker written for a quota exit"
[[ ! -f "$FLEET_STATE_DIR/rate-limit/pane-3.quota-seen" ]] && ok "quota flag consumed" || bad "quota flag left behind"
grep -q "usage limit on worker (pane-3, rc=1)" "$TMPROOT/stderr.log" && ok "wall logged with the real exit code" || bad "no wall log line"
# The dispatcher consumed the role's trigger at launch, and a kept claim +
# reservation is invisible to every other re-arm; the wrap must write the
# edge the resume needs, as the throttle arm does.
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] && ok "wall exit re-armed the worker trigger" || bad "no trigger after a wall exit — a kept mid-task claim has no edge to resume on"
rm -f "$SIDECAR" "$RL_TS" "$FLEET_STATE_DIR/triggers/worker"

echo "T5e: the flag without a failure is not a wall exit"
STUB_TOUCH_QUOTA=1 STUB_CLAUDE_RC=0 run_wrap sonnet high worker
[[ ! -f "$RL_TS" ]] && ok "rc=0 with the flag writes no cooldown" || bad "cooldown written on a clean exit"
[[ ! -f "$FLEET_STATE_DIR/triggers/worker" ]] && ok "rc=0 with the flag re-arms nothing" || bad "trigger written on a clean exit"
STUB_CLAUDE_RC=1 run_wrap sonnet high worker
[[ ! -f "$RL_TS" ]] && ok "rc=1 without the flag is a crash, not a wall" || bad "cooldown written for an ordinary crash"
STUB_CLAUDE_RC=2 run_wrap sonnet high worker
[[ -f "$RL_TS" ]] && ok "legacy rc=2 still writes the cooldown" || bad "rc=2 cooldown regressed"
[[ -f "$FLEET_STATE_DIR/triggers/worker" ]] && ok "legacy rc=2 re-arms too" || bad "rc=2 wrote no trigger"
rm -f "$SIDECAR" "$RL_TS" "$FLEET_STATE_DIR/triggers/worker"

echo "T5f: one session parker row while the runtime runs, none after the wrapper"
QUIET_BIN="$TMPROOT/quiet-bin"; mkdir -p "$QUIET_BIN" "$TMPROOT/quiet-locks"
ln -s "$SCRIPT_DIR/../../engine/tools/bin/ir-acquire" "$QUIET_BIN/ir-acquire"
cat > "$QUIET_BIN/fleet-quiet-wait" <<'EOF'
#!/usr/bin/env bash
python3 - "$IR_LOCK_ROOT" <<'PY'
import json, pathlib, sys, time
root = pathlib.Path(sys.argv[1])
for attempt in range(200):
    rows = list(root.glob("quiet/leases/*/parkers/*/*.json"))
    if rows:
        break
    time.sleep(.05)
(root / "waiting").write_text(json.dumps([str(rows[0]), time.time()]))
PY
EOF
cat > "$QUIET_BIN/check-launch" <<'EOF'
#!/usr/bin/env bash
python3 - "$IR_LOCK_ROOT" "$1" <<'PY'
import json, pathlib, sys, time
root = pathlib.Path(sys.argv[1])
row, waited = json.loads((root / "waiting").read_text())
lease = pathlib.Path(row).parents[2]
meta = json.loads((lease / "lease.json").read_text())
stamp = json.loads((lease / ("launch-" + meta["id"])).read_text())
if meta["created_at"] < waited < stamp["at"] <= time.time() and pathlib.Path(row).exists():
    (root / sys.argv[2]).touch()
PY
EOF
chmod +x "$QUIET_BIN/fleet-quiet-wait" "$QUIET_BIN/check-launch"
cat > "$QUIET_BIN/claude" <<'EOF'
#!/usr/bin/env bash
session_rows() { cat "$IR_LOCK_ROOT"/quiet/leases/*/parkers/*/*.json 2>/dev/null | grep -c '"session": true'; }
for _attempt in $(seq 1 200); do
    (( $(session_rows) > 0 )) && break
    sleep 0.05
done
check-launch claude-start
session_rows > "$IR_LOCK_ROOT/rows-while-running"
python3 -c 'import glob, json, sys
print(json.load(open(glob.glob(sys.argv[1])[0]))["pid"])' \
    "$IR_LOCK_ROOT/quiet/leases/*/parkers/*/*.json" | tr -d '\r' > "$IR_LOCK_ROOT/session.pid"
EOF
chmod +x "$QUIET_BIN/claude"
( export IR_LOCK_ROOT="$TMPROOT/quiet-locks" PATH="$QUIET_BIN:$PATH"
  export IR_HOST_TOML="$TMPROOT/no-host.toml"
  run_wrap sonnet high worker )
assert_eq "$(tr -d ' \r' < "$TMPROOT/quiet-locks/rows-while-running")" "1" \
  "one session row while the runtime runs"
[[ -f "$TMPROOT/quiet-locks/claude-start" ]] && ok "Claude launch after wait" || bad "Claude launch stamp"
assert_eq "$(find "$TMPROOT/quiet-locks/quiet/leases" -name '*.json' | wc -l | tr -d ' ')" "0" \
  "no lease and no row after the wrapper exits"
_session_pid=$(cat "$TMPROOT/quiet-locks/session.pid" 2>/dev/null)
if [[ -n "$_session_pid" ]] && ! kill -0 "$_session_pid" 2>/dev/null; then
  ok "the session parker ended with the wrapper"
else
  bad "the session parker outlived the wrapper (pid '$_session_pid')"
fi

echo "T5g: a session parker that no signal reaches ends on its dropped lease"
STANDIN_BIN="$TMPROOT/standin-bin"; mkdir -p "$STANDIN_BIN"
cat > "$STANDIN_BIN/ir-acquire" <<'EOF'
#!/usr/bin/env bash
# Stand-in lock tool. The lease is one file, and the session parker takes no
# TERM: it ends when the lease is gone, or with STUB_PARKER_KEEPS set only when
# it is killed outright. STUB_PARKER_ENDS makes it end at once, and
# STUB_PARKER_TAKES_TERM lets the first signal end it. A call it does not
# model is written down: the wrapper goes on when most of its calls fail, and
# the run would then test nothing.
lease="$IR_LOCK_ROOT/lease"
lease_id=standin-lease
refuse() { printf '%s\n' "$*" >> "$IR_LOCK_ROOT/unmodeled"; exit 2; }
case "${1:-}" in
    --quiet-lease)
        case "${3:-}" in
            create)
                [[ "${4:-}" =~ ^[0-9]+$ ]] || refuse "$@"
                case "$#:${5:-}" in
                    4:) ;;
                    5:--print-id) echo "$lease_id" ;;
                    *) refuse "$@" ;;
                esac
                echo "$4" > "$lease"
                ;;
            drop)
                [[ $# -eq 3 ]] || refuse "$@"
                rm -f "$lease"
                ;;
            *) refuse "$@" ;;
        esac
        ;;
    --quiet-launch)
        [[ $# -eq 3 && "$3" == "$lease_id" ]] || refuse "$@"
        echo "$3" > "$IR_LOCK_ROOT/launched"
        ;;
    --quiet-session)
        [[ $# -eq 3 && "$3" =~ ^[0-9]+$ ]] || refuse "$@"
        [[ -n "${STUB_PARKER_TAKES_TERM:-}" ]] || trap '' TERM
        echo "$$" > "$IR_LOCK_ROOT/session.pid"
        [[ -z "${STUB_PARKER_ENDS:-}" ]] || exit 0
        while [[ -f "$lease" || -n "${STUB_PARKER_KEEPS:-}" ]]; do sleep 0.05; done
        ;;
    *) refuse "$@" ;;
esac
EOF
cat > "$STANDIN_BIN/fleet-quiet-wait" <<'EOF'
#!/usr/bin/env bash
exit 0
EOF
cat > "$STANDIN_BIN/claude" <<'EOF'
#!/usr/bin/env bash
# Ends once the parker refuses TERM, so the wrapper's signal is always lost.
# With STUB_PARKER_ENDS it outlasts the parker: it ends once the wrapper's
# shell has reaped it, which frees the parker's number.
for _attempt in $(seq 1 400); do
    [[ -s "$IR_LOCK_ROOT/session.pid" ]] && break
    sleep 0.05
done
[[ -n "${STUB_PARKER_ENDS:-}" ]] || exit 0
for _attempt in $(seq 1 400); do
    builtin kill -0 "$(cat "$IR_LOCK_ROOT/session.pid")" 2>/dev/null || break
    sleep 0.05
done
# With STUB_CLAUDE_STAYS the dispatch goes on for that many seconds more.
[[ -z "${STUB_CLAUDE_STAYS:-}" ]] || sleep "$STUB_CLAUDE_STAYS"
EOF
chmod +x "$STANDIN_BIN"/*

# run_standin <name> [VAR=value ...] — runs the wrapper against the stand-in
# lock tool on its own lock root and returns its exit status, or 124 when it
# still runs after STANDIN_BOUND_SECS.
#
# The run is a job with a process group of its own (`set -m`), which holds
# every process the run starts. A watcher in the group lives exactly as long as
# this suite does, so the group's number is the run's for as long as the suite
# can signal it, and ends the group if the suite is gone. The bound ends the
# whole group; no number read from a file is signalled. With job control on a
# job keeps the suite's stdin, hence the redirect.
run_standin() {
    STANDIN_LOCKS="$TMPROOT/standin-$1"; mkdir -p "$STANDIN_LOCKS"
    shift
    local group pid rc=124 deadline=$(( SECONDS + ${STANDIN_BOUND_SECS:-30} ))
    set -m
    ( ( while builtin kill -0 "$$" 2>/dev/null; do sleep 1; done; builtin kill -KILL 0 ) &
      export IR_LOCK_ROOT="$STANDIN_LOCKS" PATH="$STANDIN_BIN:$PATH" "$@"
      cd "$WT" && "$WRAP" pane-3 sonnet high worker "" live 2>"$STANDIN_LOCKS/stderr"
      echo "$?" > "$STANDIN_LOCKS/rc"
      wait ) </dev/null &
    group=$!
    set +m
    while [[ ! -s "$STANDIN_LOCKS/rc" ]] && (( SECONDS < deadline )); do sleep 0.1; done
    [[ ! -s "$STANDIN_LOCKS/rc" ]] || rc=$(cat "$STANDIN_LOCKS/rc")
    # Read before the group is ended, which ends a parker the wrapper left.
    STANDIN_PARKER_GONE=0
    pid=$(cat "$STANDIN_LOCKS/session.pid" 2>/dev/null)
    [[ -n "$pid" ]] && ! kill -0 "$pid" 2>/dev/null && STANDIN_PARKER_GONE=1
    kill -KILL -- "-$group" 2>/dev/null
    wait "$group" 2>/dev/null
    # A killed member takes a moment to end.
    local tries=0
    STANDIN_GROUP_LEFT=$(standin_group_running "$group")
    while [[ "$STANDIN_GROUP_LEFT" != 0 && "$STANDIN_GROUP_LEFT" != unread ]] && (( tries++ < 100 )); do
        sleep 0.1
        STANDIN_GROUP_LEFT=$(standin_group_running "$group")
    done
    assert_eq "$(cat "$STANDIN_LOCKS/unmodeled" 2>/dev/null)" "" \
        "the wrapper makes no call the stand-in lock tool does not model"
    assert_eq "$(cat "$STANDIN_LOCKS/launched" 2>/dev/null)" "standin-lease" \
        "the wrapper stamps its launch with the lease id the stand-in gave it"
    return "$rc"
}
# standin_group_running <group> — how many processes of the group still run, or
# "unread" when ps cannot list process groups here: the count is then unknown,
# never 0. One that has ended and waits to be collected is not running: its new
# parent collects it in its own time, or never does in a container.
standin_group_running() {
    local rows
    if ! rows=$(ps -eo pgid=,stat= 2>/dev/null); then
        echo unread
        return
    fi
    awk -v group="$1" '$1 == group && $2 !~ /^Z/ { n++ } END { print n + 0 }' <<<"$rows"
}
# standin_assert_nothing_left <left> <uname> — nothing of a run is left. MSYS ps
# takes no -o and lists no process groups, so there an unread table is noted
# and asserts nothing; on every other host it fails.
standin_assert_nothing_left() {
    case "$1:$2" in
        unread:MINGW*|unread:MSYS*|unread:CYGWIN*)
            echo "  note: what the run left is not read here: this ps lists no process groups" ;;
        *) assert_eq "$1" "0" "nothing of the run outlives it" ;;
    esac
}
# True when the parker had ended by the time the wrapper returned or was stopped.
standin_parker_gone() { (( STANDIN_PARKER_GONE )); }

run_standin lease-ends-it
assert_eq "$?" "0" "the wrapper returns without its signal reaching the parker"
[[ ! -e "$STANDIN_LOCKS/lease" ]] && ok "the lease is dropped" || bad "the lease is still there"
standin_parker_gone && ok "the parker ended" || bad "the parker outlived the wrapper"
assert_absent "$(cat "$STANDIN_LOCKS/stderr")" "outlived its dropped lease" \
  "a parker that ends on the drop is not reported"

echo "T5h: a session parker that outlives its dropped lease is killed and named"
run_standin nothing-ends-it STUB_PARKER_KEEPS=1 FLEET_QUIET_SESSION_END_SECS=1
assert_eq "$?" "0" "the wrapper returns although the parker ignores the drop"
standin_parker_gone && ok "the parker was killed" || bad "the parker outlived the wrapper"
assert_contains "$(cat "$STANDIN_LOCKS/stderr")" \
  "session parker $(cat "$STANDIN_LOCKS/session.pid" 2>/dev/null) outlived its dropped lease" \
  "the line names the parker's pid"
[[ ! -e "$STANDIN_LOCKS/lease" ]] && ok "the lease is dropped all the same" || bad "the lease is still there"

# Every bash of a run that names this file in BASH_ENV reads it first, the
# wrapper included. Its kill is the real one until the parker's number is free;
# from then on it answers as the process that took the number would, alive to
# every probe, and records what was sent there. With STUB_PARKER_ENDS_IN_KILL
# set the parker ends, and its number is freed, after the wrapper has decided to
# signal and before the signal goes out. A job spec is passed on: bash itself
# keeps a job's signal from a number it has reaped.
REUSED_PID_KILL="$TMPROOT/reused-pid-kill.bash"
cat > "$REUSED_PID_KILL" <<'EOF'
echo "${0##*/}" >> "${IR_LOCK_ROOT:-/dev/null}/kill-stand-in-read-by"
kill() {
    local parker
    parker=$(cat "${IR_LOCK_ROOT:-}/session.pid" 2>/dev/null)
    if [[ -n "${STUB_PARKER_ENDS_IN_KILL:-}" && -n "$parker" && "$1" != -0 ]] \
        && [[ "${*: -1}" == "$parker" || "${*: -1}" == %* ]] \
        && builtin kill -KILL "$parker" 2>/dev/null; then
        while builtin kill -0 "$parker" 2>/dev/null; do sleep 0.05; done
        echo "$*" >> "$IR_LOCK_ROOT/ended-in-kill"
    fi
    if [[ -n "$parker" && "${*: -1}" == "$parker" ]] && ! builtin kill -0 "$parker" 2>/dev/null; then
        echo "$*" >> "$IR_LOCK_ROOT/sent-to-reused-number"
        return 0
    fi
    builtin kill "$@"
}
EOF
# assert_reused_number_untouched <case> — the checks both reuse cases share.
assert_reused_number_untouched() {
    assert_contains "$(cat "$STANDIN_LOCKS/kill-stand-in-read-by" 2>/dev/null)" "fleet-dispatch-wrap" \
      "$1: the wrapper ran with the stand-in kill"
    if [[ -e "$STANDIN_LOCKS/sent-to-reused-number" ]]; then
        bad "$1: sent to the reused number: $(tr '\n' ';' < "$STANDIN_LOCKS/sent-to-reused-number")"
    else
        ok "$1: nothing is sent to the reused number"
    fi
    [[ ! -e "$STANDIN_LOCKS/lease" ]] && ok "$1: the lease is dropped" || bad "$1: the lease is still there"
    assert_absent "$(cat "$STANDIN_LOCKS/stderr")" "outlived its dropped lease" \
      "$1: an ended parker is not reported as outliving its lease"
}

echo "T5i: a parker that ended during the dispatch is not signalled under its reused number"
run_standin ended-early STUB_PARKER_ENDS=1 FLEET_QUIET_SESSION_END_SECS=1 BASH_ENV="$REUSED_PID_KILL"
assert_eq "$?" "0" "the wrapper returns"
assert_reused_number_untouched "ended early"

echo "T5j: a parker the first signal ends is not signalled again under its reused number"
run_standin ended-on-signal STUB_PARKER_TAKES_TERM=1 FLEET_QUIET_SESSION_END_SECS=1 BASH_ENV="$REUSED_PID_KILL"
assert_eq "$?" "0" "the wrapper returns"
standin_parker_gone && ok "the parker ended on the signal" || bad "the parker outlived the wrapper"
assert_reused_number_untouched "ended on the signal"

echo "T5k: a parker that ends between the wrapper's decision and its signal is not signalled under its reused number"
run_standin ended-in-kill STUB_PARKER_ENDS_IN_KILL=1 FLEET_QUIET_SESSION_END_SECS=1 BASH_ENV="$REUSED_PID_KILL"
assert_eq "$?" "0" "the wrapper returns"
[[ -s "$STANDIN_LOCKS/ended-in-kill" ]] && ok "the parker ended inside the wrapper's kill" \
  || bad "the parker did not end inside the wrapper's kill"
assert_reused_number_untouched "ended in the kill"

echo "T5l: a wrapper still blocked at the bound is ended with its group, and no number from a file is signalled"
# Records what run_standin signals. A signal for the number the ended parker
# left in its file is recorded and not sent.
kill() {
    echo "$*" >> "$TMPROOT/supervisor-signals"
    if [[ "$1" != -0 && "${*: -1}" == "$(cat "$STANDIN_LOCKS/session.pid" 2>/dev/null)" ]]; then
        return 0
    fi
    builtin kill "$@"
}
blocked_started=$SECONDS
STANDIN_BOUND_SECS=12 run_standin blocked STUB_PARKER_ENDS=1 STUB_CLAUDE_STAYS=60
blocked_rc=$?
unset -f kill
assert_eq "$blocked_rc" "124" "the run returns 124"
(( SECONDS - blocked_started <= 30 )) && ok "it returns at its bound" \
  || bad "the run took $(( SECONDS - blocked_started )) s against a bound of 12"
standin_parker_gone && ok "the parker had ended while the wrapper stayed blocked" \
  || bad "the parker was still there at the bound"
stale_parker=$(cat "$STANDIN_LOCKS/session.pid" 2>/dev/null)
sent_to_stale=$(grep -E "(^| )${stale_parker:-none}\$" "$TMPROOT/supervisor-signals" | grep -v '^-0 ' | tr '\n' ';')
assert_eq "$sent_to_stale" "" "the parker's old number is not signalled"
assert_contains "$(cat "$TMPROOT/supervisor-signals")" "-KILL -- -" "the run's group is what is ended"
standin_assert_nothing_left "$STANDIN_GROUP_LEFT" "$(uname -s)"

echo "T5m: a process table that cannot be listed is not read as an empty group"
assert_eq "$( ps() { return 1; }; standin_group_running 4242 )" "unread" \
  "a ps that fails reads unread, not 0"
assert_eq "$( ps() { printf '4242 S\n4242 Z\n77 R\n'; }; standin_group_running 4242 )" "1" \
  "a running member is counted and an ended one is not"
assert_eq "$( ps() { printf '77 R\n'; }; standin_group_running 4242 )" "0" \
  "a table with no member of the group reads 0"
assert_eq "$( FAIL=0; standin_assert_nothing_left unread Linux >/dev/null; echo "$FAIL" )" "1" \
  "off MSYS an unread table fails the leftover assertion"
assert_eq "$( PASS=0; FAIL=0; standin_assert_nothing_left unread MINGW64_NT-10.0 >/dev/null; echo "$PASS:$FAIL" )" "0:0" \
  "on MSYS it is noted, and neither passes nor fails"
rm -f "$SIDECAR" "$RL_TS" "$FLEET_STATE_DIR/triggers/worker"

echo "T6: cleanup — in-flight (claude/* branch + dirty) keeps the sidecar"
rm -f "$SIDECAR"
STUB_BRANCH="claude/123-foo" STUB_DIRTY=1 STUB_CLAUDE_RC=0 run_wrap "claude-opus-4-8[1m]" xhigh worker
[[ -f "$SIDECAR" ]] && ok "in-flight worker kept the sidecar (resumes next dispatch)" || bad "in-flight: sidecar wrongly cleared"

echo "T6b: cleanup — in-flight (reservation present, branch otherwise clean) keeps the sidecar"
rm -f "$SIDECAR"
STUB_RESERVATION="163" STUB_BRANCH="master" STUB_DIRTY="" STUB_AHEAD=0 STUB_CLAUDE_RC=0 run_wrap "claude-opus-4-8[1m]" xhigh worker
[[ -f "$SIDECAR" ]] && ok "reservation-only in-flight kept the sidecar" || bad "reservation-only: sidecar wrongly cleared"

echo "T6c: cleanup — in-flight (claude/* branch, clean but ahead of master) keeps the sidecar"
rm -f "$SIDECAR"
STUB_BRANCH="claude/123-foo" STUB_DIRTY="" STUB_AHEAD=2 STUB_CLAUDE_RC=0 run_wrap "claude-opus-4-8[1m]" xhigh worker
[[ -f "$SIDECAR" ]] && ok "ahead-only in-flight kept the sidecar" || bad "ahead-only: sidecar wrongly cleared"

echo "T7: cleanup — finished/no-op (clean master) clears the sidecar"
rm -f "$SIDECAR"
STUB_BRANCH="master" STUB_DIRTY="" STUB_CLAUDE_RC=0 run_wrap "claude-opus-4-8[1m]" xhigh worker
[[ ! -f "$SIDECAR" ]] && ok "done/no-op worker cleared the sidecar (fresh next)" || bad "done: sidecar wrongly kept"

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

# --- in-flight false positives + resume-loop breaker -------------------------
echo "T11: scratch branch is never in-flight — sidecar cleared even when dirty"
rm -f "$SIDECAR"
STUB_BRANCH="claude/worker-1-scratch" STUB_DIRTY=1 STUB_CLAUDE_RC=0 run_wrap "claude-opus-4-8[1m]" xhigh worker
[[ ! -f "$SIDECAR" ]] && ok "scratch branch cleared the sidecar" || bad "scratch branch kept the sidecar"

echo "T12: untracked-only junk is not in-flight — sidecar cleared"
rm -f "$SIDECAR"
STUB_BRANCH="claude/123-foo" STUB_UNTRACKED=1 STUB_CLAUDE_RC=0 run_wrap "claude-opus-4-8[1m]" xhigh worker
[[ ! -f "$SIDECAR" ]] && ok "untracked-only cleared the sidecar" || bad "untracked junk kept the sidecar"

echo "T13: fully-pushed branch (own remote ref current) is not in-flight"
rm -f "$SIDECAR"
# Remote ref exists (RC=0); 0 unpushed vs own ref; 5 "ahead" of master (the
# squash-merge illusion) — must clear.
STUB_BRANCH="claude/123-foo" STUB_REMOTE_REF_RC=0 STUB_AHEAD=5 STUB_AHEAD_OWN=0 STUB_CLAUDE_RC=0 run_wrap "claude-opus-4-8[1m]" xhigh worker
[[ ! -f "$SIDECAR" ]] && ok "pushed branch cleared the sidecar (no squash-merge pin)" || bad "pushed branch kept the sidecar"

echo "T14: resume-loop breaker — clean resumed exit twice while in-flight clears"
printf '{"session_id":"SID-LOOP","role":"worker","model":"sonnet","effort":"high","created_epoch":1}\n' > "$SIDECAR"
# 1st resumed clean exit, genuinely in-flight (task branch + tracked dirty): kept, resumes=1.
STUB_BRANCH="claude/123-foo" STUB_DIRTY=1 STUB_CLAUDE_RC=0 run_wrap sonnet high worker
[[ -f "$SIDECAR" ]] && ok "1st clean resume kept the sidecar" || bad "1st clean resume cleared too early"
python3 -c "import json,sys;d=json.load(open(sys.argv[1]));assert d.get('resumes')==1" "$SIDECAR" 2>/dev/null \
  && ok "resume counter recorded (resumes=1)" || bad "resume counter missing/wrong: $(cat "$SIDECAR" 2>/dev/null)"
# 2nd resumed clean exit, still in-flight: breaker fires, sidecar cleared.
STUB_BRANCH="claude/123-foo" STUB_DIRTY=1 STUB_CLAUDE_RC=0 run_wrap sonnet high worker
[[ ! -f "$SIDECAR" ]] && ok "2nd clean resume cleared the sidecar (loop broken)" || bad "2nd clean resume kept the sidecar (loop!)"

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

echo "T15: a clean resumed exit resets the transient-failure streak"
printf '{"session_id":"SID-OK","role":"worker","model":"sonnet","effort":"high","created_epoch":1,"resume_failures":1}\n' > "$SIDECAR"
STUB_BRANCH="claude/123-foo" STUB_DIRTY=1 STUB_CLAUDE_RC=0 run_wrap sonnet high worker
python3 -c "import json,sys;d=json.load(open(sys.argv[1]));assert d.get('resume_failures')==0 and d.get('resumes')==1" "$SIDECAR" 2>/dev/null \
  && ok "clean resume zeroed resume_failures (and bumped resumes)" || bad "streak not reset: $(cat "$SIDECAR" 2>/dev/null)"
rm -f "$SIDECAR"


echo "T16: Codex resumes only the same target and retains its class"
printf '{"session_id":"codex-sid","role":"worker","runtime":"codex","target":"task:engine:910","model":"gpt-6-astra","effort":"xhigh","class":"fable"}' > "$SIDECAR"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 gpt-5.6-sol high worker "" live target=task:engine:910 codex fable 2>/dev/null)
assert_contains "$out" "resumed=1 target=task:engine:910" "same Codex assignment resumes"
assert_contains "$out" "model=gpt-6-astra effort=xhigh class=fable" "original model and task class retained"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 gpt-5.6-sol high worker "" live target=task:engine:911 codex opus 2>/dev/null)
assert_contains "$out" "resumed=0 target=task:engine:911" "different target starts fresh"
out=$(cd "$WT" && FLEET_DISPATCH_PRINT_LAUNCH=1 "$WRAP" pane-3 sonnet high worker "" live target=task:engine:911 claude sonnet 2>/dev/null)
assert_contains "$out" "resumed=0" "provider switch never resumes the other CLI session"
rm -f "$SIDECAR"

echo "T17: a launched wrapper records its PID in the pane dispatch record"
mkdir -p "$FLEET_STATE_DIR/dispatch"
printf '{"role":"queue-manager","pane":"%%3","wrapper_pid":0,"sentinel":"kept"}\n' \
  > "$FLEET_STATE_DIR/dispatch/pane-3.json"
run_wrap sonnet high queue-manager >/dev/null
python3 -c "import json,sys;d=json.load(open(sys.argv[1]));assert d['wrapper_pid'] > 0 and d['sentinel'] == 'kept'" \
  "$FLEET_STATE_DIR/dispatch/pane-3.json" 2>/dev/null \
  && ok "wrapper PID stamped without losing record fields" || bad "wrapper PID missing or record fields changed"

echo "T17b: accounting on hands the provider the exported gh function; off hands it nothing"
cat > "$BIN/claude" <<'EOF'
#!/usr/bin/env bash
printf 'GH %s\n' "$(type -t gh)" >> "$CLAUDE_ARGV_LOG"
exit 0
EOF
chmod +x "$BIN/claude"
rm -f "$FLEET_STATE_DIR/dispatch/pane-3.json"   # T17's record names another launch
: > "$CLAUDE_ARGV_LOG"
(cd "$WT" && env -u 'BASH_FUNC_gh%%' FLEET_GH_ACCOUNTING=1 \
    FLEET_GH_LAUNCHER="$SCRIPT_DIR/gh-accounting-bin/gh" \
    "$WRAP" pane-3 sonnet high queue-manager "" live >/dev/null 2>&1)
assert_eq "$(grep '^GH ' "$CLAUDE_ARGV_LOG")" "GH function" "accounting on: gh is the exported function"
: > "$CLAUDE_ARGV_LOG"
(cd "$WT" && env -u 'BASH_FUNC_gh%%' -u FLEET_GH_ACCOUNTING -u FLEET_GH_LAUNCHER \
    "$WRAP" pane-3 sonnet high queue-manager "" live >/dev/null 2>&1)
assert_contains "$(grep '^GH ' "$CLAUDE_ARGV_LOG")" "GH" "accounting off: the provider still launched"
assert_absent "$(grep '^GH ' "$CLAUDE_ARGV_LOG")" "function" "accounting off: no gh function"
cat > "$BIN/claude" <<'EOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$CLAUDE_ARGV_LOG"
exit "${STUB_CLAUDE_RC:-0}"
EOF
chmod +x "$BIN/claude"

echo "T17c: a Codex dispatch's raw gh from its zsh tool shell is counted once, as the role"
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*)
    echo "  SKIP: the Codex runtime is POSIX-only; native Windows panes run Claude" ;;
  *)
    # The real wrapper and fleet_codex.py; only the codex binary is a stub. It
    # runs the sandbox preflight's argv, and runs one tool command the way
    # Codex does: in zsh (which never imports the exported bash function),
    # after a login profile that puts ~/bin first, then reports a turn.
    CODEX_WT="$TMPROOT/codex-engine/.claude/worktrees/pool-9"
    CODEX_SHIM_DIR="$TMPROOT/codex-home/bin"
    CODEX_REAL_DIR="$TMPROOT/codex-real"
    CODEX_EVENTS="$TMPROOT/codex-gh-events"
    export STUB_TOOL_LOG="$TMPROOT/codex-tool.log"; : > "$STUB_TOOL_LOG"
    codex_role=sonnet-reviewer
    mkdir -p "$CODEX_WT/.claude/commands" "$CODEX_SHIM_DIR" "$CODEX_REAL_DIR"
    echo "stub role" > "$CODEX_WT/.claude/commands/role-$codex_role.md"
    ln -s "$SCRIPT_DIR/gh" "$CODEX_SHIM_DIR/gh"
    printf '#!/usr/bin/env bash\necho "REAL $*"\n' > "$CODEX_REAL_DIR/gh"
    chmod +x "$CODEX_REAL_DIR/gh"
    if command -v zsh >/dev/null 2>&1; then
      tool_shell="zsh -fc"
    else
      echo "  (no zsh on PATH: the tool shell is a bash with the function stripped)"
      tool_shell="env -u BASH_FUNC_gh%% bash --norc --noprofile -c"
    fi
    cp "$BIN/codex" "$TMPROOT/codex.saved"
    cat > "$BIN/codex" <<'EOF'
#!/usr/bin/env bash
if [[ "$1" == sandbox ]]; then
    while [[ $# -gt 0 && "$1" != "--" ]]; do shift; done
    shift
    exec "$@"
fi
if [[ -n "${STUB_CODEX_QUOTA:-}" ]]; then
    [[ -n "${FLEET_QUOTA_FLAG:-}" ]] && touch "$FLEET_QUOTA_FLAG"
    echo "You've hit your usage limit" >&2
    exit 1
fi
if [[ "$*" == *"resume"* ]]; then check-launch codex-resume; fi
read -ra shell <<<"$STUB_TOOL_SHELL"
PATH="$STUB_LOGIN_PATH:$PATH" "${shell[@]}" \
    'whence -w gh 2>/dev/null || type -t gh; gh issue view 7; echo "rc=$?"' >> "$STUB_TOOL_LOG" 2>&1
echo '{"type":"turn.completed","usage":{}}'
EOF
    chmod +x "$BIN/codex"
    # fleet_codex.py asks git for the worktree's gitdirs (sandbox roots).
    cp "$BIN/git" "$TMPROOT/git.saved"
    { head -n 1 "$TMPROOT/git.saved"
      echo '[[ "$*" == *"--absolute-git-dir --git-common-dir"* ]] && { echo "$PWD/.git"; echo "$PWD/.git"; exit 0; }'
      tail -n +2 "$TMPROOT/git.saved"; } > "$BIN/git"
    printf '%s' '{"session_id":"resume-test","role":"sonnet-reviewer","runtime":"codex","target":"review:engine:77","dispatch_id":"reused"}' > "$FLEET_SESSIONS_DIR/pool-9.session.json"
    ( cd "$CODEX_WT" && env -u 'BASH_FUNC_gh%%' -u FLEET_GH_ACTOR -u FLEET_GH_IDENTITY \
        -u FLEET_GH_LAUNCH_DEPTH FLEET_GH_ACCOUNTING=1 \
        FLEET_GH_LAUNCHER="$SCRIPT_DIR/gh-accounting-bin/gh" FLEET_GH_REAL="$CODEX_SHIM_DIR/gh" \
        FLEET_GH_PYTHON="$(command -v python3)" FLEET_GH_EVENT_ROOT="$CODEX_EVENTS" \
        PATH="$QUIET_BIN:$PATH" IR_LOCK_ROOT="$TMPROOT/quiet-locks" IR_HOST_TOML="$TMPROOT/no-host.toml" \
        STUB_TOOL_SHELL="$tool_shell" STUB_LOGIN_PATH="$CODEX_SHIM_DIR:$CODEX_REAL_DIR" \
        "$WRAP" pane-9 gpt-5.6-terra high "$codex_role" "" live target=review:engine:77 codex sonnet \
        >/dev/null 2>>"$TMPROOT/stderr.log" )
    [[ -f "$TMPROOT/quiet-locks/codex-resume" ]] && ok "Codex resume after wait" || bad "Codex resume stamp"
    tool_out="$(cat "$STUB_TOOL_LOG")"
    assert_absent "$tool_out" "function" "the tool shell sees no gh function"
    assert_contains "$tool_out" "REAL issue view 7" "the tool shell's raw gh reached the real gh"
    assert_contains "$tool_out" "rc=0" "the real gh's status came back"
    events="$(python3 - "$CODEX_EVENTS" <<'PYEOF'
import json, pathlib, sys
root = pathlib.Path(sys.argv[1])
for path in sorted(root.rglob("*.json")) if root.is_dir() else []:
    if not path.name.startswith("."):
        event = json.loads(path.read_text())
        print(event["actor"], event["runtime"], event["route"], event["access"])
PYEOF
)"
    assert_eq "$events" "sonnet-reviewer codex graphql read" "exactly one event, the Codex role's"
    rm -f "$FLEET_STATE_DIR/rate-limit/pane-9.ts" \
        "$FLEET_STATE_DIR/rate-limit/pane-9.codex.ts" "$FLEET_STATE_DIR/triggers/$codex_role"
    ( cd "$CODEX_WT" && env -u 'BASH_FUNC_gh%%' STUB_CODEX_QUOTA=1 \
        "$WRAP" pane-9 gpt-5.6-terra high "$codex_role" "" live \
        target=review:engine:77 codex sonnet >/dev/null 2>>"$TMPROOT/stderr.log" ) || true
    [[ -f "$FLEET_STATE_DIR/rate-limit/pane-9.codex.ts" ]] \
        && ok "Codex rc=1 with the quota flag writes the Codex marker" \
        || bad "Codex quota exit wrote no Codex marker"
    [[ ! -f "$FLEET_STATE_DIR/rate-limit/pane-9.ts" ]] \
        && ok "Codex quota exit does not write the Claude marker" \
        || bad "Codex quota exit wrote the Claude marker"
    cp "$TMPROOT/codex.saved" "$BIN/codex"
    cp "$TMPROOT/git.saved" "$BIN/git"
    ;;
esac

echo "T18: Codex failures re-arm merger targets"
BATCH_RUNTIME="$TMPROOT/batch-runtime"
BATCH_WT="$TMPROOT/batch-worktree"
mkdir -p "$BATCH_RUNTIME" "$BATCH_WT" "$FLEET_STATE_DIR/runtime-cooldown" \
  "$FLEET_STATE_DIR/triggers"
cp "$WRAP" "$BATCH_RUNTIME/fleet-dispatch-wrap"
cp "$SCRIPT_DIR/fleet-common.sh" "$BATCH_RUNTIME/fleet-common.sh"
cat > "$BATCH_RUNTIME/fleet_codex.py" <<'PYEOF'
import json
import os
import sys
import time
from pathlib import Path

if os.environ.get("STUB_CODEX_COOLDOWN"):
    path = Path(os.environ["FLEET_STATE_DIR"]) / "runtime-cooldown/codex.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps({"until": int(time.time()) + 900}) + "\n")
sys.exit(int(os.environ.get("STUB_CODEX_RC", "0")))
PYEOF
rm -f "$FLEET_STATE_DIR/triggers/merger"
( cd "$BATCH_WT" && STUB_CODEX_RC=1 \
    "$BATCH_RUNTIME/fleet-dispatch-wrap" pane-8 gpt-5.6-terra medium merger "" live \
    target=merge:engine:811 codex sonnet >/dev/null 2>>"$TMPROOT/stderr.log" ) || true
[[ "$(cat "$FLEET_STATE_DIR/triggers/merger" 2>/dev/null)" == "merge:engine:811" ]] \
  && ok "failed Codex merger restored its exact target" \
  || bad "failed Codex merger lost its exact target"
rm -f "$FLEET_STATE_DIR/triggers/merger"
( cd "$BATCH_WT" && STUB_CODEX_RC=2 STUB_CODEX_COOLDOWN=1 \
    "$BATCH_RUNTIME/fleet-dispatch-wrap" pane-8 gpt-5.6-terra medium merger "" live \
    target=merge:engine:812 codex sonnet >/dev/null 2>>"$TMPROOT/stderr.log" ) || true
[[ "$(cat "$FLEET_STATE_DIR/triggers/merger" 2>/dev/null)" == "merge:engine:812" ]] \
  && ok "Codex preflight/cooldown exit restored the merger target" \
  || bad "Codex preflight/cooldown exit lost the merger target"
rm -f "$FLEET_STATE_DIR/triggers/merger" "$FLEET_STATE_DIR/runtime-cooldown/codex.json"
( cd "$BATCH_WT" && STUB_CODEX_RC=0 \
    "$BATCH_RUNTIME/fleet-dispatch-wrap" pane-8 gpt-5.6-terra medium merger "" live \
    target=merge:engine:812 codex sonnet >/dev/null 2>>"$TMPROOT/stderr.log" )
[[ ! -f "$FLEET_STATE_DIR/triggers/merger" ]] \
  && ok "clean Codex merger exit does not re-arm" \
  || bad "clean Codex merger exit wrote a trigger"

rm -f "$FLEET_STATE_DIR/triggers/triage"
( cd "$BATCH_WT" && STUB_CODEX_RC=2 \
    "$BATCH_RUNTIME/fleet-dispatch-wrap" pane-8 gpt-6.3-astra high triage "" live \
    "" codex opus >/dev/null 2>>"$TMPROOT/stderr.log" ) || true
[[ -f "$FLEET_STATE_DIR/triggers/triage" ]] \
  && ok "failed Codex triage launch re-arms the targetless lane" \
  || bad "failed Codex triage launch lost its edge"

summarize "fleet-dispatch-wrap session tests"
