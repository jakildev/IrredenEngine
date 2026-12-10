#!/usr/bin/env bash
# perf-session.sh <tag> <flavour> <cell>:<stage> [<cell>:<stage>...] — the capture's three-run
# rule for the cells that share one matrix: base, base again, then each cell, back to back,
# every run one IRPerfGrid matrix through ir-perf-grid. Each cell's reading is the triple
# (base, base repeat, that cell).
#
# <flavour> picks the scene: `default` is the capture's matrix; `rotated` adds `--yaw 0.35` to
# every matrix cell (the pose of the tracked zoom1_rot / zoom4_rot Render regression shots);
# `rotated-static-cycle` adds `--wave-freeze --static-cycle` as well, the scene of the tracked
# static_cycle pass, the only one whose rotated shots the overflow-faces kernel changes.
#
# A run the quiet-window guard rejects (ir-perf-grid exit 76) is retried under a new label, up
# to three attempts; the rejected attempts are listed in <out>/<tag>.attempts.txt. Run
# directories are copied (without logs) to <out>, default /tmp/w5472/runs, which is outside the
# repository so the base runs record a clean tree. Nothing else may run from this session while
# a matrix is in flight: the guard counts this session's own processes.
set -uo pipefail
ROOT="$(git rev-parse --show-toplevel)"
SPIKE="$ROOT/spike/single-source-shaders"
TAG="${1:?usage: perf-session.sh <tag> <flavour> <cell>:<stage>...}"
FLAVOUR="${2:?}"
shift 2
EXTRA=()
case "$FLAVOUR" in
    default) ;;
    rotated) EXTRA=(--demo-arg --yaw --demo-arg 0.35) ;;
    rotated-static-cycle) EXTRA=(--demo-arg --yaw --demo-arg 0.35 --demo-arg --wave-freeze --demo-arg --static-cycle) ;;
    *) echo "perf-session.sh: unknown flavour $FLAVOUR" >&2; exit 2 ;;
esac
OUT="${SPIKE_RUNS_OUT:-/tmp/w5472/runs}"
LOGS="${SPIKE_OUT:-/tmp/w5472}"
mkdir -p "$OUT"
: > "$OUT/$TAG.attempts.txt"

run_one() {   # <cell-or-base> <label> -> prints the copied run directory
    "$SPIKE/apply.sh" "$1" >&2 || return 2
    fleet-build --target IRPerfGrid > "$LOGS/build-perf-$2.log" 2>&1 || { echo "  $2: build failed" >&2; return 2; }
    local attempt label log status dir
    for attempt in 1 2 3; do
        label="$2"
        [[ $attempt -gt 1 ]] && label="$2-try$attempt"
        log="$LOGS/perf-$label.log"
        caffeinate -d -i ir-perf-grid --label "$label" ${EXTRA[@]+"${EXTRA[@]}"} > "$log" 2>&1
        status=$?
        dir="$(sed -n 's/^perf_grid_matrix: done, output in //p' "$log" | tail -1)"
        echo "$label exit $status $(grep -h -o 'QUIET-BREACH [0-9a-f-]* [a-z-]*' "$log" | sort -u | tr '\n' ';')" >> "$OUT/$TAG.attempts.txt"
        echo "  $label: ir-perf-grid exit $status at $(date +%H:%M:%S)" >&2
        if [[ $status -eq 0 && -n "$dir" && -d "$dir" ]]; then
            local dest="$OUT/$(basename "$dir")"
            mkdir -p "$dest"
            find "$dir" -maxdepth 1 -type f ! -name '*.log' ! -name '.cell_marker' -exec cp {} "$dest/" \;
            grep -h -c 'RESULT=CLEAN' "$dir"/*.log 2>/dev/null | awk -v l="$label" '{s+=$1} END {print "  " l ": " s+0 " clean cell(s)"}' >&2
            echo "$dest"
            return 0
        fi
    done
    return 1
}

BASE="$(run_one base "$TAG-base")" || { echo "perf-session $TAG: base run failed"; exit 1; }
REPEAT="$(run_one base "$TAG-base2")" || { echo "perf-session $TAG: repeat run failed"; exit 1; }
for spec in "$@"; do
    cell="${spec%%:*}"
    stage="${spec#*:}"
    if VARIANT="$(run_one "$cell" "$TAG-$cell")"; then
        python3 "$SPIKE/frame_eval.py" "$BASE" "$REPEAT" "$VARIANT" --stage "$stage" > "$OUT/$cell.eval.txt" 2>&1
        tail -n 2 "$OUT/$cell.eval.txt" | sed "s/^/  $cell: /"
    else
        echo "perf-session $TAG: $cell run failed"
    fi
done
"$SPIKE/apply.sh" base >&2
