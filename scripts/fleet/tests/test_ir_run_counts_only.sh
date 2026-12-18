#!/usr/bin/env bash
# test_ir_run_counts_only.sh — `ir-run --counts-only` against the live
# ir-acquire.
#
# A counts-only profile launch reads the report's counts, never its timing,
# so it must hold the gpu lock (it still serializes with other GPU users) and
# raise no benchmark quiet window. A fake exe records, from inside the run,
# what the lock root looks like: the quiet-window state, the held locks, and
# whether a second gpu acquisition can get in. The same probe under a guarded
# plain `--auto-profile` launch reads a held window, which proves the probe can
# see one, and under the default guard reads none; that launch is otherwise covered by test_ir_acquire_concurrency.sh and
# test_ir_run_exit_code.sh. FLEET_DISPLAY_PLATFORM=linux skips the macOS
# display hold every --auto-* launch takes; nothing here draws.

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/lib_assert.sh"
REPO_ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
IR_RUN="$REPO_ROOT/engine/tools/bin/ir-run"
export IR_ACQUIRE_UNDER_TEST="$REPO_ROOT/engine/tools/bin/ir-acquire"

SCRATCH="$(mktemp -d "${TMPDIR:-/tmp}/ir-run-counts-only.XXXXXX")"
trap 'rm -rf "$SCRATCH"' EXIT
export IR_LOCK_ROOT="$SCRATCH/locks"
export IR_CPU_BUDGET=4
export FLEET_DISPLAY_PLATFORM=linux
# Every window asserted here is opted in; test_quiet_guard.sh owns the default.
export IR_QUIET_GUARD=on
export IR_HOST_TOML="$SCRATCH/no-host.toml"
unset IR_QUIET_OWNER IR_ACQUIRE_HOLDER_PID IR_ACQUIRE_HELD_VERB
unset FLEET_RUN_DEFAULT_TIMEOUT

BUILD_DIR="$SCRATCH/build"
mkdir -p "$BUILD_DIR/creations/demos/probe"
PROBE="$BUILD_DIR/creations/demos/probe/IRFakeProbe"
cat > "$PROBE" <<'EOF'
#!/usr/bin/env bash
out="$IR_PROBE_OUT"
"$IR_ACQUIRE_UNDER_TEST" --quiet-status --json > "$out.quiet" 2>&1
"$IR_ACQUIRE_UNDER_TEST" --info > "$out.info" 2>&1
if "$IR_ACQUIRE_UNDER_TEST" --nonblock gpu -- true > /dev/null 2>&1; then
    echo granted > "$out.second-gpu"
else
    echo refused > "$out.second-gpu"
fi
touch "$out.ran"
exit 0
EOF
chmod +x "$PROBE"

check() {
    local label="$1" expect="$2" actual="$3"
    if [[ "$expect" == "$actual" ]]; then
        ok "$label"
    else
        bad "$label (expected '$expect', got '$actual')"
    fi
}
has() { grep -qF -- "$2" "$1" && echo yes || echo no; }
quiet_field() {
    python3 -c 'import json, sys
d = json.load(open(sys.argv[1]))
print(d["state"] if sys.argv[2] == "state" else len(d.get("records", [])))' "$1" "$2"
}

echo "[1] counts-only profile: gpu held, no quiet window, unguarded marker"
export IR_PROBE_OUT="$SCRATCH/counts"
"$IR_RUN" --counts-only --build-dir "$BUILD_DIR" --timeout 30 IRFakeProbe \
    --auto-profile 1 > "$SCRATCH/counts.log" 2>&1
check "ir-run exits 0" "0" "$?"
check "probe ran" "yes" "$([[ -e "$IR_PROBE_OUT.ran" ]] && echo yes || echo no)"
check "quiet state off inside the run" "off" "$(quiet_field "$IR_PROBE_OUT.quiet" state)"
check "no quiet records inside the run" "0" "$(quiet_field "$IR_PROBE_OUT.quiet" records)"
check "gpu lock held" "yes" "$(has "$IR_PROBE_OUT.info" "gpu lock: held")"
check "perf lock free" "yes" "$(has "$IR_PROBE_OUT.info" "perf lock: free")"
check "a second gpu acquisition is refused" "refused" "$(cat "$IR_PROBE_OUT.second-gpu")"
check "prints QUIET=unguarded" "yes" "$(has "$SCRATCH/counts.log" "QUIET=unguarded exe=IRFakeProbe")"
check "reports RESULT=CLEAN" "yes" "$(has "$SCRATCH/counts.log" "RESULT=CLEAN exe=IRFakeProbe exit=0")"
check "no QUIET=refused" "no" "$(has "$SCRATCH/counts.log" "QUIET=refused")"
check "no QUIET=breach" "no" "$(has "$SCRATCH/counts.log" "QUIET=breach")"
check "gpu released after the run" "yes" \
    "$("$IR_ACQUIRE_UNDER_TEST" --nonblock gpu -- true > /dev/null 2>&1 && echo yes || echo no)"

echo "[2] counts-only, no watchdog: same lock and marker"
export IR_PROBE_OUT="$SCRATCH/counts-exec"
"$IR_RUN" --counts-only --build-dir "$BUILD_DIR" IRFakeProbe \
    --auto-profile=1 > "$SCRATCH/counts-exec.log" 2>&1
check "ir-run exits 0" "0" "$?"
check "quiet state off inside the run" "off" "$(quiet_field "$IR_PROBE_OUT.quiet" state)"
check "gpu lock held" "yes" "$(has "$IR_PROBE_OUT.info" "gpu lock: held")"
check "prints QUIET=unguarded" "yes" "$(has "$SCRATCH/counts-exec.log" "QUIET=unguarded exe=IRFakeProbe")"

echo "[3] counts-only without --auto-profile: usage error, nothing launches"
export IR_PROBE_OUT="$SCRATCH/refused"
"$IR_RUN" --counts-only --build-dir "$BUILD_DIR" --timeout 30 IRFakeProbe \
    > "$SCRATCH/refused.log" 2>&1
check "ir-run exits 2" "2" "$?"
check "probe never ran" "no" "$([[ -e "$IR_PROBE_OUT.ran" ]] && echo yes || echo no)"
"$IR_RUN" --counts-only --build-dir "$BUILD_DIR" --timeout 30 IRFakeProbe \
    --auto-screenshot 1 > "$SCRATCH/refused-shot.log" 2>&1
check "with only --auto-screenshot: exits 2" "2" "$?"
check "with only --auto-screenshot: probe never ran" "no" \
    "$([[ -e "$IR_PROBE_OUT.ran" ]] && echo yes || echo no)"

echo "[4] contrast: plain --auto-profile raises a window the probe can see"
export IR_PROBE_OUT="$SCRATCH/plain"
"$IR_RUN" --build-dir "$BUILD_DIR" --timeout 30 IRFakeProbe \
    --auto-profile 1 > "$SCRATCH/plain.log" 2>&1
check "ir-run exits 0" "0" "$?"
check "quiet state held inside the run" "held" "$(quiet_field "$IR_PROBE_OUT.quiet" state)"
check "perf lock held" "yes" "$(has "$IR_PROBE_OUT.info" "perf lock: held")"
check "prints a guarded QUIET line" "yes" "$(has "$SCRATCH/plain.log" "QUIET=guarded exe=IRFakeProbe")"

echo "[5] default guard: plain --auto-profile holds the locks but raises no window"
export IR_PROBE_OUT="$SCRATCH/default"
# A fresh lock root: [4]'s released record still lingers in the shared one.
export IR_LOCK_ROOT="$SCRATCH/locks-default"
env -u IR_QUIET_GUARD "$IR_RUN" --build-dir "$BUILD_DIR" --timeout 30 IRFakeProbe \
    --auto-profile 1 > "$SCRATCH/default.log" 2>&1
check "ir-run exits 0" "0" "$?"
check "quiet state off inside the run" "off" "$(quiet_field "$IR_PROBE_OUT.quiet" state)"
check "no quiet records inside the run" "0" "$(quiet_field "$IR_PROBE_OUT.quiet" records)"
check "perf lock held" "yes" "$(has "$IR_PROBE_OUT.info" "perf lock: held")"
check "prints QUIET=unguarded" "yes" "$(has "$SCRATCH/default.log" "QUIET=unguarded exe=IRFakeProbe")"
check "reports RESULT=CLEAN" "yes" "$(has "$SCRATCH/default.log" "RESULT=CLEAN exe=IRFakeProbe exit=0")"

summarize "test_ir_run_counts_only.sh"
