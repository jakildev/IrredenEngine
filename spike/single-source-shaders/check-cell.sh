#!/usr/bin/env bash
# check-cell.sh <cell> [out-dir] — apply one cell, stage it, and run Render regression on
# IRPerfGrid. Writes <out-dir>/rv-<cell>.log and .json and prints the tally and every row
# that is not PASS.
set -uo pipefail
ROOT="$(git rev-parse --show-toplevel)"
CELL="${1:?usage: check-cell.sh <cell> [out-dir]}"
OUT="${2:-/tmp/w5472}"
mkdir -p "$OUT"
"$ROOT/spike/single-source-shaders/apply.sh" "$CELL" || exit 2
fleet-build --target IRPerfGrid > "$OUT/build-$CELL.log" 2>&1 || { echo "check-cell: build failed, see $OUT/build-$CELL.log"; exit 2; }
python3 "$ROOT/scripts/render-verify.py" --target IRPerfGrid --no-build \
    --json-out "$OUT/rv-$CELL.json" > "$OUT/rv-$CELL.log" 2>&1
echo "check-cell $CELL: render-verify exit $?"
grep -E '^\[render-verify\] (all|[0-9]+)' "$OUT/rv-$CELL.log" | tail -2
grep -E 'Metal shader compile failed|Metal shader function|pipeline creation failed|failed assertion' "$OUT/rv-$CELL.log" | cut -c1-600 | sort | uniq -c | head -5
python3 - "$OUT/rv-$CELL.json" <<'PY'
import json, sys
try:
    rows = json.load(open(sys.argv[1]))["rows"]
except Exception as e:
    print("  no json:", e); sys.exit(0)
bad = [r for r in rows if r.get("verdict") != "PASS"]
print(f"  rows {len(rows)}, not PASS {len(bad)}")
for r in bad:
    m = r.get("metrics", {})
    print(f"    {r.get('pass','default')}:{r.get('shot')} {r.get('verdict')} match={m.get('match_pct')} max_delta={m.get('max_delta')}")
PY
