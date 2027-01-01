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
try:
    tracked = subprocess.check_output(
        ["git", "-C", root, "ls-files"], text=True, stderr=subprocess.DEVNULL
    ).splitlines()
except subprocess.CalledProcessError:
    tracked = [
        path.relative_to(root).as_posix()
        for prefix in ("test", "scripts")
        for path in (root / prefix).rglob("*_test.sh")
        if path.is_file()
    ]
workflows = list((root / ".github" / "workflows").glob("*.yml"))


def strip_trailing_comment(line):
    quote = None
    escaped = False
    for index, char in enumerate(line):
        if escaped:
            escaped = False
        elif char == "\\" and quote != "'":
            escaped = True
        elif quote:
            if char == quote:
                quote = None
        elif char in "'\"":
            quote = char
        elif char == "#" and index > 0 and line[index - 1].isspace():
            return line[:index].rstrip()
    return line


def run_blocks(text):
    lines = text.splitlines()
    for index, line in enumerate(lines):
        match = re.match(r"^(\s*)(?:(-\s+))?run:\s*(.*)$", line)
        if not match:
            continue
        indent = len(match.group(1)) + len(match.group(2) or "")
        value = strip_trailing_comment(match.group(3)).strip()
        if value and not re.fullmatch(r"[|>][-+]?", value):
            if not value.startswith("#"):
                yield value
            continue
        block = []
        for body_line in lines[index + 1:]:
            if body_line.strip() and len(body_line) - len(body_line.lstrip()) <= indent:
                break
            if not body_line.lstrip().startswith("#"):
                block.append(strip_trailing_comment(body_line))
        yield "\n".join(block)


commands = [block for workflow in workflows for block in run_blocks(workflow.read_text())]
controls = set()
if (root / "scripts/fleet/tests/test_perf_gate_controls.py").is_file():
    sys.path.insert(0, str(root / "scripts/fleet"))
    from fleet_test_subjects import PERF_CONTROLS
    controls = {p.relative_to(root).as_posix() for pattern in PERF_CONTROLS for p in root.glob(pattern)}
for path in tracked:
    if not re.fullmatch(r"(?:test|scripts)/.*_test\.sh", path):
        continue
    reachable = bool(re.fullmatch(r"scripts/fleet/tests/test_[^/]+\.sh", path))
    if path in controls or any(path in command for command in commands):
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

echo "T2: a reachable-only fixture is clean"
make_fixture "$TMP_ROOT/reachable" "test/reachable_test.sh" $'name: check\non: push\njobs:\n  test:\n    runs-on: ubuntu-latest\n    steps:\n      - run: bash test/reachable_test.sh'
assert_eq "$(unrun_suites "$TMP_ROOT/reachable")" "" "dash-prefixed inline run step reaches its suite"

echo "T3: an unrun fixture is named"
make_fixture "$TMP_ROOT/unrun" "scripts/unrun_test.sh" $'name: check\non: push\njobs:\n  test:\n    runs-on: ubuntu-latest\n    steps:\n      - run: echo no-suite'
assert_contains "$(unrun_suites "$TMP_ROOT/unrun")" "scripts/unrun_test.sh" "unrun fixture path is reported"

echo "T4: a workflow path filter does not make a suite reachable"
make_fixture "$TMP_ROOT/filter" "scripts/filter_only_test.sh" $'name: check\non:\n  push:\n    paths:\n      - scripts/filter_only_test.sh\njobs:\n  test:\n    runs-on: ubuntu-latest\n    steps:\n      - run: echo no-suite'
assert_contains "$(unrun_suites "$TMP_ROOT/filter")" "scripts/filter_only_test.sh" "path-filter-only fixture is reported"

echo "T5: comments and later list items do not make a suite reachable"
make_fixture "$TMP_ROOT/comment" "test/comment_only_test.sh" $'name: check\non: push\njobs:\n  test:\n    runs-on: ubuntu-latest\n    steps:\n      - run: |\n          # bash test/comment_only_test.sh\n      - name: test/comment_only_test.sh\n        run: echo no-suite'
assert_contains "$(unrun_suites "$TMP_ROOT/comment")" "test/comment_only_test.sh" "comment-only fixture is reported"

echo "T6: sibling keys and trailing comments do not make a suite reachable"
make_fixture "$TMP_ROOT/sibling" "test/sibling_env_test.sh" $'name: check\non: push\njobs:\n  test:\n    runs-on: ubuntu-latest\n    steps:\n      - run: |\n          echo no-suite\n        env:\n          SUITE: test/sibling_env_test.sh'
assert_contains "$(unrun_suites "$TMP_ROOT/sibling")" "test/sibling_env_test.sh" "sibling-key-only fixture is reported"
make_fixture "$TMP_ROOT/trailing" "test/trailing_comment_test.sh" $'name: check\non: push\njobs:\n  test:\n    runs-on: ubuntu-latest\n    steps:\n      - run: echo no-suite # bash test/trailing_comment_test.sh'
assert_contains "$(unrun_suites "$TMP_ROOT/trailing")" "test/trailing_comment_test.sh" "trailing-comment-only fixture is reported"

echo "T7: nested fleet suites are not reached by the direct-child runner glob"
make_fixture "$TMP_ROOT/nested" "scripts/fleet/tests/nested/test_nested_test.sh" $'name: check\non: push\njobs:\n  test:\n    runs-on: ubuntu-latest\n    steps:\n      - run: echo no-suite'
assert_contains "$(unrun_suites "$TMP_ROOT/nested")" "scripts/fleet/tests/nested/test_nested_test.sh" "nested fleet suite is reported"

summarize "test_shell_suites_reachable.sh"
