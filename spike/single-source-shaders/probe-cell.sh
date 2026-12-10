#!/usr/bin/env bash
# probe-cell.sh <cell> <metal file under shaders/metal> [mtlprobe args] — compile one cell's
# Metal program outside the engine through tools/mtlprobe (built to $MTLPROBE, default
# /tmp/w5472/mtlprobe), from the scratch tree tree.sh builds.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CELL="${1:?usage: probe-cell.sh <cell> <file.metal> [mtlprobe args]}"
FILE="${2:?}"
shift 2
SHADERS="$("$HERE/tree.sh" "$CELL")"
"${MTLPROBE:-/tmp/w5472/mtlprobe}" "$SHADERS/metal/$FILE" "$@"
