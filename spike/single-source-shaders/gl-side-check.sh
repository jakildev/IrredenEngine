#!/usr/bin/env bash
# gl-side-check.sh <cell> <stage> <top-level.glsl> [generator flags] — translate one GLSL
# program from the base tree and from the cell's tree WITHOUT the Metal define, and compare.
# Identical output means the cell's GLSL edits change nothing OpenGL compiles.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
G="${GLSL2MSL:-/tmp/w5472/route_c_build/glsl2msl}"
CELL="$1"; STAGE="$2"; FILE="$3"; shift 3
BASE="$("$HERE/tree.sh" base)"
TREE="$("$HERE/tree.sh" "$CELL")"
A="$(mktemp)"; B="$(mktemp)"
"$G" --stage "$STAGE" --in "$BASE/$FILE" --entry k "$@" --out "$A" 2>/dev/null
"$G" --stage "$STAGE" --in "$TREE/$FILE" --entry k "$@" --out "$B" 2>/dev/null
[[ -s "$A" && -s "$B" ]] || { echo "$CELL $FILE: generation failed"; exit 2; }
if diff <(tail -n +2 "$A") <(tail -n +2 "$B") > /dev/null; then
    echo "$CELL $FILE: OpenGL-side translation identical to base ($(wc -l < "$A" | tr -d ' ') lines)"
else
    echo "$CELL $FILE: OpenGL-side translation DIFFERS"; diff <(tail -n +2 "$A") <(tail -n +2 "$B") | head -8
fi
