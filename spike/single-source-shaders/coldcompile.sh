#!/usr/bin/env bash
# coldcompile.sh [runs] — the cold-compile reading for the base and every cell: the median of
# <runs> (default five) newLibrary calls on the resolved source, through probe-cell.sh. Each
# call carries a unique unused constant so no compile is served from Metal's source cache.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RUNS="${1:-5}"
one() {   # <cell> <file> [entry]
    echo "== $1 ${2%.metal}"
    if [[ -n "${3:-}" ]]; then
        "$HERE/probe-cell.sh" "$1" "$2" --runs "$RUNS" --entry "$3" 2>&1 | grep -E '^(source|newLibrary|entry|.*error)'
    else
        "$HERE/probe-cell.sh" "$1" "$2" --runs "$RUNS" 2>&1 | grep -E '^(source|newLibrary|.*error)'
    fi
}
for cell in base c-compact b-compact; do one "$cell" c_per_axis_cell_compact.metal c_per_axis_cell_compact; done
for cell in base c-stage1 b-stage1; do one "$cell" c_voxel_to_trixel_stage_1.metal c_voxel_to_trixel_stage_1; done
for cell in base c-overflow b-overflow; do one "$cell" c_light_overflow_faces.metal c_light_overflow_faces; done
for cell in base c-raster b-raster; do one "$cell" framebuffer_to_screen.metal; done
