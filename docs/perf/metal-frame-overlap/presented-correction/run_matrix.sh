#!/bin/bash
# Presented correction matrix: exact-parent and head Release binaries.
# Usage: run_matrix.sh <absolute-out-root> <first-round> <last-round> <scene million|cpu> <arm>...
# Arms: parent-overlap, head-overlap, head-blocking, parent-blocking.
# PARENT_BUILD and HEAD_BUILD name the two build-release trees. The arm order
# rotates every round. Each run retries until QUIET=guarded and RESULT=CLEAN;
# rejected attempts move to <run>.rejected-<n>.
set -u
ROOT="$1"; FIRST="$2"; LAST="$3"; SCENE="$4"; shift 4
ARMS=("$@")
: "${PARENT_BUILD:?}" "${HEAD_BUILD:?}"
cd "$(git rev-parse --show-toplevel)"
case "$SCENE" in
  million)
    ARGS=(--auto-profile 300 --yaw 0 --wave-freeze --no-overlay --pivot-origin --window-mode background)
    PRESET_overlap=configs/perf/million-profiling-off.lua
    PRESET_blocking=configs/perf/million-profiling-off-blocking.lua ;;
  cpu)
    ARGS=(--auto-profile 300 --yaw 0 --no-overlay --pivot-origin --worker-threads 0 --window-mode background)
    PRESET_overlap=configs/perf/profiling-off.lua
    PRESET_blocking=configs/perf/profiling-off-blocking.lua ;;
  *) echo "unknown scene $SCENE" >&2; exit 2 ;;
esac
run() {
  local out="$1" build="$2"; shift 2
  local attempt
  for attempt in 1 2 3 4 5 6; do
    python3 scripts/perf/repeat_profile.py --build-dir "$build" --target IRPerfGrid --repeats 1 --timeout 120 --output "$out" -- "$@" > "$out.driver.log" 2>&1
    local rc=$?
    local verdict
    verdict=$(grep -ho 'QUIET=[a-z]*\|RESULT=[A-Z-]*' "$out"/run-1.log 2>/dev/null | sort -u | tr '\n' ' ')
    echo "$(date -u +%H:%M:%S) $out attempt=$attempt rc=$rc $verdict"
    if [[ $rc -eq 0 && "$verdict" == *"QUIET=guarded"* && "$verdict" == *"RESULT=CLEAN"* ]]; then
      return 0
    fi
    mv "$out" "$out.rejected-$attempt"; mv "$out.driver.log" "$out.rejected-$attempt.driver.log"
    sleep 20
  done
  echo "$(date -u +%H:%M:%S) $out GAVE UP"
}
for r in $(seq "$FIRST" "$LAST"); do
  mkdir -p "$ROOT/r$r"
  for (( i = 0; i < ${#ARMS[@]}; ++i )); do
    arm=${ARMS[$(( (i + r) % ${#ARMS[@]} ))]}
    binary=${arm%%-*}
    mode=${arm#*-}
    build=$PARENT_BUILD
    [[ "$binary" == head ]] && build=$HEAD_BUILD
    var="PRESET_$mode"
    run "$ROOT/r$r/$SCENE-$arm" "$build" "${ARGS[@]}" --config-preset "${!var}"
  done
done
echo "MATRIX DONE"
