#!/usr/bin/env bash
# perf-cell.sh <cell> <tag> <stage> [--rotated] — the capture's three-run rule for one cell:
# base, base again, then the cell, back to back, each a default IRPerfGrid matrix through
# ir-perf-grid. --rotated adds `--yaw 0.35` to every matrix cell (the pose of the tracked
# zoom1_rot / zoom4_rot Render regression shots), for the two kernels that dispatch only
# while the camera sits off a cardinal. Copies the three run directories (without logs) to
# spike/single-source-shaders/runs/ and prints the frame_eval.py verdict.
set -uo pipefail
ROOT="$(git rev-parse --show-toplevel)"
SPIKE="$ROOT/spike/single-source-shaders"
CELL="${1:?usage: perf-cell.sh <cell> <tag> <stage> [--rotated]}"
TAG="${2:?}"
STAGE="${3:?}"
EXTRA=()
[[ "${4:-}" == "--rotated" ]] && EXTRA=(--demo-arg --yaw --demo-arg 0.35)
OUT="${SPIKE_OUT:-/tmp/w5472}"

run_one() {   # <cell-or-base> <label> -> prints the run directory
    "$SPIKE/apply.sh" "$1" >&2 || return 2
    fleet-build --target IRPerfGrid > "$OUT/build-perf-$2.log" 2>&1 || { echo "build failed" >&2; return 2; }
    local log="$OUT/perf-$2.log"
    caffeinate -d -i ir-perf-grid --label "$2" ${EXTRA[@]+"${EXTRA[@]}"} > "$log" 2>&1
    local status=$?
    local dir
    dir="$(sed -n 's/^perf_grid_matrix: done, output in //p' "$log" | tail -1)"
    echo "  $2: ir-perf-grid exit $status, $(grep -c 'RESULT=CLEAN' "$dir"/*.log 2>/dev/null | awk -F: '{s+=$2} END {print s+0}') clean cell(s), dir $dir" >&2
    [[ $status -eq 0 && -n "$dir" ]] || return 1
    echo "$dir"
}

BASE="$(run_one base "$TAG-base")" || { echo "perf-cell $CELL: base run failed"; exit 1; }
REPEAT="$(run_one base "$TAG-base2")" || { echo "perf-cell $CELL: repeat run failed"; exit 1; }
VARIANT="$(run_one "$CELL" "$TAG-variant")" || { "$SPIKE/apply.sh" base >&2; echo "perf-cell $CELL: variant run failed"; exit 1; }
"$SPIKE/apply.sh" base >&2

mkdir -p "$SPIKE/runs"
for d in "$BASE" "$REPEAT" "$VARIANT"; do
    dest="$SPIKE/runs/$(basename "$d")"
    rm -rf "$dest"
    mkdir -p "$dest"
    find "$d" -maxdepth 1 -type f ! -name '*.log' ! -name '.cell_marker' -exec cp {} "$dest/" \;
done
python3 "$SPIKE/frame_eval.py" "$BASE" "$REPEAT" "$VARIANT" --stage "$STAGE" | tee "$SPIKE/runs/$TAG.eval.txt"
