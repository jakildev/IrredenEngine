#!/bin/bash
# Presented overlap diagnosis matrix, on one Release binary.
# Usage: run_matrix.sh <absolute-out-root> <first-round> <last-round> <with-cpu 0|1>
# Million arms rotate their order each round; the CPU-bound pair alternates.
# MATRIX_ARMS overrides the million arm list (the follow-up ran
# MATRIX_ARMS="lead-long lead-long-spin").
# Each run retries until QUIET=guarded and RESULT=CLEAN; rejected attempts move
# to <run>.rejected-<n>.
set -u
ROOT="$1"; FIRST="$2"; LAST="$3"; WITH_CPU="$4"
cd "$(git rev-parse --show-toplevel)"
MILLION=(--auto-profile 300 --yaw 0 --wave-freeze --no-overlay --pivot-origin --window-mode background)
CPU=(--auto-profile 300 --yaw 0 --no-overlay --pivot-origin --worker-threads 0 --window-mode background)
ARMS=(${MATRIX_ARMS:-blocking overlap spin lead-short lead-long})
PRESET_blocking=million-profiling-off-blocking.lua
PRESET_overlap=million-profiling-off.lua
PRESET_spin=million-profiling-off-start-spin-only.lua
PRESET_lead_short=million-profiling-off-lead-short.lua
PRESET_lead_long=million-profiling-off-lead-long.lua
PRESET_lead_long_spin=million-profiling-off-lead-long-spin.lua
run() {
  local out="$1"; shift
  local attempt
  for attempt in 1 2 3 4 5 6; do
    python3 scripts/perf/repeat_profile.py --release --target IRPerfGrid --repeats 1 --timeout 120 --output "$out" -- "$@" > "$out.driver.log" 2>&1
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
    var="PRESET_${arm//-/_}"
    run "$ROOT/r$r/million-$arm" "${MILLION[@]}" --config-preset "configs/perf/${!var}"
  done
  if [[ "$WITH_CPU" == 1 ]]; then
    if (( r % 2 )); then
      run "$ROOT/r$r/cpu-blocking" "${CPU[@]}" --config-preset configs/perf/profiling-off-blocking.lua
      run "$ROOT/r$r/cpu-overlap" "${CPU[@]}" --config-preset configs/perf/profiling-off.lua
    else
      run "$ROOT/r$r/cpu-overlap" "${CPU[@]}" --config-preset configs/perf/profiling-off.lua
      run "$ROOT/r$r/cpu-blocking" "${CPU[@]}" --config-preset configs/perf/profiling-off-blocking.lua
    fi
  fi
done
echo "MATRIX DONE"
