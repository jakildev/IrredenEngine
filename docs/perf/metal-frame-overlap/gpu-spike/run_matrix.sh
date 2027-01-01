#!/usr/bin/env bash
# The gpu-spike corpus: a control build (injection and records, sample limit
# off) and a head build (limit on), both Release IRPerfGrid trees.
#
#   CONTROL_BUILD=<dir> HEAD_BUILD=<dir> OUT=<absolute dir> \
#     ir-acquire --quiet-guard --quiet-report <OUT>/quiet.report benchmark -- bash run_matrix.sh
#
# Run it from the head checkout. No run is retried.
set -uo pipefail
: "${CONTROL_BUILD:?}" "${HEAD_BUILD:?}" "${OUT:?}"
million=(--auto-profile 300 --yaw 0 --wave-freeze --no-overlay --pivot-origin)
spike=configs/perf/million-profiling-off-gpu-spike
status=0

run() {
  local name=$1 build=$2 preset=$3
  python3 scripts/perf/repeat_profile.py --build-dir "$build" --target IRPerfGrid \
    --repeats 1 --timeout 60 --output "$OUT/$name" -- "${million[@]}" --config-preset "$preset" \
    || status=1
}

run control-overlap "$CONTROL_BUILD" "$spike.lua"
run head-overlap-1 "$HEAD_BUILD" "$spike.lua"
run control-blocking "$CONTROL_BUILD" "$spike-blocking.lua"
run head-overlap-2 "$HEAD_BUILD" "$spike.lua"
run head-blocking "$HEAD_BUILD" "$spike-blocking.lua"
run head-overlap-3 "$HEAD_BUILD" "$spike.lua"
run head-steady-1 "$HEAD_BUILD" configs/perf/million-profiling-off.lua
run head-steady-2 "$HEAD_BUILD" configs/perf/million-profiling-off.lua
exit "$status"
