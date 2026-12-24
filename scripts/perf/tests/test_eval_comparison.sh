#!/usr/bin/env bash
# Executed control for the supplemental C++/CODEGEN/EVAL matrix.

set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "$SCRIPT_DIR/../../.." && pwd)"
MATRIX="$REPO_ROOT/scripts/perf/perf_grid_matrix.sh"
LAB="$(mktemp -d "${TMPDIR:-/tmp}/perf-eval-comparison.XXXXXX")"
trap 'rm -rf "$LAB"' EXIT

ROOT="$LAB/root"
mkdir -p "$ROOT" "$LAB/bin"
touch "$ROOT/CMakePresets.json"
git init -q "$ROOT"
git -C "$ROOT" add CMakePresets.json
git -C "$ROOT" -c user.email=perf-test@example.com -c user.name="perf test" \
  commit -q -m root
SHA="$(git -C "$ROOT" rev-parse --short HEAD)"
export FLEET_ENGINE_ROOT="$ROOT"
export STUB_ENGINE_ROOT="$ROOT"
export STUB_ARGV_LOG="$LAB/argv.log"

cat > "$LAB/bin/fleet-run" <<'STUB'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$STUB_ARGV_LOG"
shift 2
dir="$STUB_ENGINE_ROOT/build/stub/save_files"
mkdir -p "$dir"
printf 'Frame time: avg=1.0ms p50=1.0ms p95=1.0ms p99=1.0ms min=1.0ms max=1.0ms\n' \
  > "$dir/profile_report.txt"
STUB
chmod +x "$LAB/bin/fleet-run"
export PATH="$LAB/bin:$PATH"

(cd "$ROOT" && "$MATRIX" --eval-comparison --frames 7 \
  --eval-grid-64-frames 3 --timeout 11 \
  --label eval-control) > "$LAB/matrix.out"

RUN="$ROOT/save_files/perf/$SHA-eval-control"
python3 - "$RUN/manifest.json" "$LAB/argv.log" <<'PY'
import json
import sys

manifest = json.load(open(sys.argv[1]))
calls = open(sys.argv[2]).read().splitlines()
assert manifest["matrix"] == "eval_comparison"
assert len(manifest["cells"]) == 4
assert [cell["target"] for cell in manifest["cells"]] == [
    "IRPerfGrid", "IRLuaPerfGrid", "IRLuaPerfGridEval", "IRLuaPerfGridEval"
]
assert [cell["grid"] for cell in manifest["cells"]] == [16, 16, 16, 64]
assert manifest["frames"] == {"grid_16": 7, "grid_64": 3}
assert [cell["frames"] for cell in manifest["cells"]] == [7, 7, 7, 3]
assert all("--auto-profile 7" in call for call in calls[:3])
assert "--auto-profile 3" in calls[-1]
assert all(call.startswith("--timeout 11 ") for call in calls)
assert calls[-1].endswith("--grid-size 64")
PY

echo "eval-comparison matrix control: PASS"
