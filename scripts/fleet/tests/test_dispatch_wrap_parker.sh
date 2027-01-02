#!/usr/bin/env bash
# Tests for fleet-dispatch-wrap's quiet lease and session parker: the parker
# lives exactly as long as the dispatch, and the provider (Claude or Codex)
# starts after the quiet wait.
#
# T5f and T17c run the real ir-acquire on a lock root of their own. T5g to T5m
# run a stand-in lock tool whose parker takes no signal, ends early, or never
# ends. T17c also covers GitHub CLI accounting: a Codex dispatch's raw gh from
# its zsh tool shell, which drops the exported gh function, is counted once
# through the shim.

set -uo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=scripts/fleet/tests/lib_dispatch_wrap.sh
source "$(dirname "$0")/lib_dispatch_wrap.sh"

echo "T5f: one session parker row while the runtime runs, none after the wrapper"
QUIET_BIN="$TMPROOT/quiet-bin"; mkdir -p "$QUIET_BIN" "$TMPROOT/quiet-locks"
# MSYS2's `ln -s` copies, and a copied ir-acquire cannot find its library: the
# wrapper would then wait for a lease without end.
printf '#!/usr/bin/env bash\nexec "%s" "$@"\n' "$SCRIPT_DIR/../../engine/tools/bin/ir-acquire" \
    > "$QUIET_BIN/ir-acquire"
chmod +x "$QUIET_BIN/ir-acquire"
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
# Bash expands the pattern: MSYS2 hands a native Python an argument that holds
# a wildcard unconverted, and the POSIX path then matches nothing.
rows=("$IR_LOCK_ROOT"/quiet/leases/*/parkers/*/*.json)
python3 -c 'import json, sys
print(json.load(open(sys.argv[1]))["pid"])' "${rows[0]}" | tr -d '\r' > "$IR_LOCK_ROOT/session.pid"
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
rm -f "$SIDECAR"

echo "T17c: a Codex dispatch's raw gh from its zsh tool shell is counted once, as the role"
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*)
    echo "  SKIP: the case models Codex's zsh tool shell with a script stub; on native Windows that shell is PowerShell and the adapter starts only a real executable" ;;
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

summarize "fleet-dispatch-wrap session parker tests"
