#!/usr/bin/env bash
# creation-control.sh <program> [out-dir] — replace one Metal program with a file that cannot
# compile and run the first Render regression pass of IRPerfGrid once. A run that creates the
# program's pipeline dies naming the file; a run that never creates it exits cleanly.
set -uo pipefail
ROOT="$(git rev-parse --show-toplevel)"
PROGRAM="${1:?usage: creation-control.sh <program> [out-dir]}"
OUT="${2:-/tmp/w5472}"
mkdir -p "$OUT"
"$ROOT/spike/single-source-shaders/apply.sh" "control-break-$PROGRAM" || exit 2
fleet-build --target IRPerfGrid > "$OUT/build-control-$PROGRAM.log" 2>&1 || { echo "build failed"; exit 2; }
fleet-run --timeout 60 IRPerfGrid --auto-screenshot 10 --mode voxel_set --no-overlay \
    --wave-amplitude 0 --subdivision-mode none --no-occlusion-cull > "$OUT/control-$PROGRAM.log" 2>&1
echo "creation-control $PROGRAM: run exit $?"
grep -E 'Metal shader compile failed|RESULT=' "$OUT/control-$PROGRAM.log" | cut -c1-300 | head -3
