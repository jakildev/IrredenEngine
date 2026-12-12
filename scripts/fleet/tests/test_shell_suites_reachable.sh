#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/lib_assert.sh"
REPO_ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"

unrun_suites() {
    local root="$1"
    python3 - "$root" <<'PYEOF'
import pathlib
import re
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
tracked = subprocess.check_output(
    ["git", "-C", root, "ls-files"], text=True
).splitlines()
workflows = list((root / ".github" / "workflows").glob("*.yml"))
for path in tracked:
    if not re.fullmatch(r"(?:test|scripts)/.*_test\.sh", path):
        continue
    reachable = path.startswith("scripts/fleet/tests/test_")
    for workflow in workflows:
        text = workflow.read_text()
        if any(path in block for block in re.findall(r"(?ms)^\s*run:\s*(?:\|\s*$)?(.*?)(?=^\s*[-\w]+:|\Z)", text)):
            reachable = True
    if not reachable:
        print(path)
PYEOF
}

make_fixture() {
    local root="$1" suite="$2" workflow="$3"
    mkdir -p "$root/.github/workflows" "$(dirname "$root/$suite")"
    printf '#!/usr/bin/env bash\nexit 0\n' > "$root/$suite"
    chmod +x "$root/$suite"
    printf '%s\n' "$workflow" > "$root/.github/workflows/check.yml"
    git -C "$root" init -q
    git -C "$root" add .
    git -C "$root" -c user.name=test -c user.email=test@example.invalid commit -qm fixture
}

echo "T1: the tracked repository has no unreachable shell suite"
assert_eq "$(unrun_suites "$REPO_ROOT")" "" "every tracked shell suite is reached by a runner or workflow step"

TMP_ROOT="$(mktemp -d)"
trap 'rm -rf "$TMP_ROOT"' EXIT

echo "T2: an unrun fixture is named and fails"
make_fixture "$TMP_ROOT/unrun" "scripts/unrun_test.sh" $'name: check\non: push\njobs:\n  test:\n    runs-on: ubuntu-latest\n    steps:\n      - run: bash test/reachable_test.sh'
mkdir -p "$TMP_ROOT/unrun/test"
printf '#!/usr/bin/env bash\nexit 0\n' > "$TMP_ROOT/unrun/test/reachable_test.sh"
git -C "$TMP_ROOT/unrun" add test/reachable_test.sh
git -C "$TMP_ROOT/unrun" -c user.name=test -c user.email=test@example.invalid commit -qm reachable
assert_contains "$(unrun_suites "$TMP_ROOT/unrun")" "scripts/unrun_test.sh" "unrun fixture path is reported"

echo "T3: a workflow path filter does not make a suite reachable"
make_fixture "$TMP_ROOT/filter" "scripts/filter_only_test.sh" $'name: check\non:\n  push:\n    paths:\n      - scripts/filter_only_test.sh\njobs:\n  test:\n    runs-on: ubuntu-latest\n    steps:\n      - run: echo no-suite'
assert_contains "$(unrun_suites "$TMP_ROOT/filter")" "scripts/filter_only_test.sh" "path-filter-only fixture is reported"

summarize "test_shell_suites_reachable.sh"
