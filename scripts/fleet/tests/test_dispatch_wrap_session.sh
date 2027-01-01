#!/usr/bin/env bash
# Tests for fleet-dispatch-wrap's session-id persistence + interrupted-session
# resume (workers + reviewers).
#
# The launch DECISION (fresh vs resume, argv, stored-config) is checked via the
# FLEET_DISPATCH_PRINT_LAUNCH inspection hook (prints + exits before claude).
# The sidecar LIFECYCLE (keep on in-flight / clear on done / clear on failed
# resume) is checked by running to completion with stubbed claude/git/fleet-claim.
#
# The session parker is test_dispatch_wrap_parker.sh's subject, and the
# dispatch target is test_dispatch_wrap_targets.sh's.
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
#     only while accounting is on

set -uo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_dispatch_wrap.sh
source "$(dirname "$0")/lib_dispatch_wrap.sh"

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
