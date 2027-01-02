# Shared fixture of the fleet-dispatch-wrap launch suites. Sourced, never
# executed; the name keeps it out of the test_*.sh glob. The suite sets
# SCRIPT_DIR (scripts/fleet) and sources lib_preflight.sh first:
#
#     source "$(dirname "$0")/lib_dispatch_wrap.sh"
#
# Provides WRAP, TMPROOT with every fleet state directory under it, stubs for
# the programs a launch calls ($BIN, first on PATH), the worktree WT with its
# session record SIDECAR, and run_wrap. A suite that needs a real program puts
# it ahead of $BIN for that launch alone.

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
source "$(dirname "${BASH_SOURCE[0]}")/lib_assert.sh"
TMPROOT=""; cleanup(){ [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d)
source "$(dirname "${BASH_SOURCE[0]}")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"

export FLEET_SESSIONS_DIR="$TMPROOT/sessions"
export FLEET_STATE_DIR="$TMPROOT/state"
export FLEET_ALERTS_DIR="$TMPROOT/alerts"
export IR_LOCK_ROOT="$TMPROOT/locks"
mkdir -p "$FLEET_SESSIONS_DIR" "$FLEET_STATE_DIR" "$FLEET_ALERTS_DIR" "$IR_LOCK_ROOT"

# --- stubs ---------------------------------------------------------------
BIN="$TMPROOT/bin"; mkdir -p "$BIN"
export CLAUDE_ARGV_LOG="$TMPROOT/claude-argv.log"; : > "$CLAUDE_ARGV_LOG"
export CODEX_ARGV_LOG="$TMPROOT/codex-argv.log"; : > "$CODEX_ARGV_LOG"
cat > "$BIN/codex" <<'EOF'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$CODEX_ARGV_LOG"
exit 1
EOF
# The adapter reads this override ahead of PATH and, on Windows, ahead of the
# desktop app's install: a launch here starts this stub or nothing.
export FLEET_CODEX_BIN="$BIN/codex"
# Only the lease fixtures put the real tools ahead of these stubs. Another
# launch registers no real lease, so it can neither park behind a quiet window
# on this host nor start a session parker. The lock tool answers every call as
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
