#!/usr/bin/env bash
# Execute the merged-parent command fences in the author and reviewer procedures.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
ROOT=$(cd "$SCRIPT_DIR/../.." && pwd)

TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(mktemp -d)
source "$(dirname "$0")/lib_hermetic.sh"
hermetic_poison_gh_env "$TMPROOT"
mkdir -p "$TMPROOT/bin"
export PATH="$TMPROOT/bin:$PATH"
export EVENT_LOG="$TMPROOT/events.log"

extract_fence() {
    python3 - "$1" "$2" "$3" <<'PY'
import pathlib
import sys

source, heading, output = sys.argv[1:]
text = pathlib.Path(source).read_text().split(heading, 1)[1]
fence = text.split("```bash\n", 1)[1].split("```", 1)[0]
pathlib.Path(output).write_text(fence)
PY
}

STACKABLE="$ROOT/.claude/skills/commit-and-push/procedures/stackable-on.md"
NATIVE="$ROOT/.claude/skills/commit-and-push/procedures/native-stack-link.md"
REVIEW="$ROOT/.claude/skills/review-pr/procedures/stacked-pr-review.md"
extract_fence "$STACKABLE" "2. Base and claim→open repair:" "$TMPROOT/stackable.sh"
extract_fence "$STACKABLE" "## Open (or reconcile)" "$TMPROOT/open.sh"
extract_fence "$NATIVE" "Idempotent:" "$TMPROOT/native.sh"
extract_fence "$REVIEW" "## Merged-parent gate" "$TMPROOT/review.sh"
assert_contains "$(cat "$TMPROOT/native.sh")" \
    "--json number,state,headRefOid,baseRefName" \
    "native link reads the parent's base branch"
sed -i.bak 's/"<N>"/"42"/g' "$TMPROOT/stackable.sh"
sed -i.bak 's/^base=<the PR.*/base="parent"/; s/^child_pr=.*/child_pr=200/' "$TMPROOT/native.sh"
sed -i.bak 's/^base=<the child.*/base="parent"/; s/^child_pr=.*/child_pr=200/' "$TMPROOT/review.sh"

cat > "$TMPROOT/bin/fleet-claim" <<'STUB'
#!/usr/bin/env bash
if [[ "$MODE" == merged || "$MODE" == merged-existing || "$MODE" == rebase-fail ]]; then
    echo "fleet-claim claim-base: blocker PR #90 merged after the claim; run: git rebase --onto origin/master abc123" >&2
    echo master
else
    echo parent
fi
STUB
chmod +x "$TMPROOT/bin/fleet-claim"

cat > "$TMPROOT/bin/git" <<'STUB'
#!/usr/bin/env bash
case "$1 $2" in
    "branch --show-current") echo child ;;
    "rev-parse refs/remotes/origin/child") echo oldsha ;;
    "fetch origin") [[ "$3" == master ]] ;;
    "rebase --onto")
        echo rebase >> "$EVENT_LOG"
        [[ "$MODE" != "rebase-fail" ]]
        ;;
    "push origin") echo push >> "$EVENT_LOG" ;;
    *) exit 90 ;;
esac
STUB
chmod +x "$TMPROOT/bin/git"

cat > "$TMPROOT/bin/gh" <<'STUB'
#!/usr/bin/env python3
import json
import os
import sys

args = sys.argv[1:]
mode = os.environ["MODE"]
log = os.environ["EVENT_LOG"]

def event(value):
    with open(log, "a", encoding="utf-8") as handle:
        handle.write(value + "\n")

if args[:2] == ["pr", "list"]:
    if "--head" in args and args[args.index("--head") + 1] == "parent":
        merged = {"number": 90, "state": "MERGED", "headRefOid": "abc123",
                  "baseRefName": "master"}
        opened = {"number": 91, "state": "OPEN", "headRefOid": "def456",
                  "baseRefName": "middle" if mode in {"chain", "no-ancestor"} else "master"}
        rows = []
        if mode in {"merged", "both", "rebase-fail"}:
            rows.append(merged)
        if mode in {"open", "both", "page2", "chain", "no-ancestor"}:
            rows.append(opened)
        print(json.dumps(rows))
    elif "--head" in args and args[args.index("--head") + 1] == "middle":
        rows = [] if mode == "no-ancestor" else [{"number": 80, "baseRefName": "bottom"}]
        print(json.dumps(rows))
    elif "--head" in args and args[args.index("--head") + 1] == "bottom":
        print(json.dumps([{"number": 70, "baseRefName": "master"}]))
    elif "--head" in args and args[args.index("--head") + 1] == "child":
        if mode == "merged-existing":
            print("https://example.test/pr/200")
    else:
        pass
    raise SystemExit(0)
if args[:1] == ["api"]:
    if "--slurp" in args and ("--jq" in args or "--template" in args):
        print("the --slurp option is not supported with --jq or --template", file=sys.stderr)
        raise SystemExit(1)
    if mode == "page2":
        pages = [[], [{"number": 77, "open": True,
                       "pull_requests": [{"number": 91}]}]]
    elif mode == "linked":
        pages = [[{"number": 77, "open": True,
                   "pull_requests": [{"number": 200}]}]]
    else:
        pages = [[]]
    print(json.dumps(pages))
    raise SystemExit(0)
if args[:2] == ["stack", "link"]:
    event("link:" + ":".join(args[2:]))
    raise SystemExit(0)
if args[:2] == ["pr", "create"]:
    event("create:" + args[args.index("--base") + 1])
    print("https://example.test/pr/200")
    raise SystemExit(0)
if args[:2] == ["pr", "edit"]:
    if "--base" in args:
        event("retarget:" + args[args.index("--base") + 1])
    else:
        event("edit")
    raise SystemExit(0)
raise SystemExit(91)
STUB
chmod +x "$TMPROOT/bin/gh"

mkdir -p "$TMPROOT/scripts"
cat > "$TMPROOT/scripts/short_checks.py" <<'STUB'
import os
import sys

if sys.argv[1:] != ["--base", "origin/master"]:
    sys.exit(90)
with open(os.environ["EVENT_LOG"], "a") as log:
    log.write("gate\n")
sys.exit(int(os.environ.get("GATE_RC", 0)))
STUB
cd "$TMPROOT"

echo "T1: stackable-on merged row replays and pushes before PR creation"
export MODE=merged
: > "$EVENT_LOG"
bash -c 'source "$1"; source "$2"' _ "$TMPROOT/stackable.sh" "$TMPROOT/open.sh" >/dev/null
assert_eq "$(cat "$EVENT_LOG")" $'rebase\ngate\npush\ncreate:master' \
    "claim→open merged repair is ordered"

echo "T1b: stackable-on retargets an existing PR before the replay push"
export MODE=merged-existing
: > "$EVENT_LOG"
bash -c 'source "$1"; source "$2"' _ "$TMPROOT/stackable.sh" "$TMPROOT/open.sh" >/dev/null
assert_eq "$(sed -n '1,4p' "$EVENT_LOG")" $'rebase\ngate\nretarget:master\npush' \
    "existing claim→open repair retargets before push"

echo "T2: stackable-on open row does not replay"
export MODE=open
: > "$EVENT_LOG"
bash -c 'source "$1"; source "$2"' _ "$TMPROOT/stackable.sh" "$TMPROOT/open.sh" >/dev/null
assert_eq "$(cat "$EVENT_LOG")" "create:parent" "open parent retains its feature base"

echo "T2b: stackable-on stops publication when replay conflicts"
export MODE=rebase-fail
: > "$EVENT_LOG"
set +e
bash -c 'source "$1"; source "$2"' _ "$TMPROOT/stackable.sh" "$TMPROOT/open.sh" >/dev/null
STACKABLE_FAIL_RC=$?
set -e
assert_eq "$STACKABLE_FAIL_RC" 1 "failed stackable replay exits non-zero"
assert_eq "$(cat "$EVENT_LOG")" "rebase" "failed stackable replay neither pushes nor publishes"

run_native() {
    export MODE="$1"
    local shell_name="${2:-bash}"
    : > "$EVENT_LOG"
    if [[ "$shell_name" == "zsh" ]]; then
        zsh -f "$TMPROOT/native.sh" >"$TMPROOT/native.out" 2>"$TMPROOT/native.err"
    else
        bash "$TMPROOT/native.sh" >"$TMPROOT/native.out" 2>"$TMPROOT/native.err"
    fi
}

for GATE_RC in 1 2; do
    export GATE_RC
    for MODE in merged merged-existing; do
        export MODE
        : > "$EVENT_LOG"
        rc=0
        bash -c 'source "$1"; source "$2"' _ "$TMPROOT/stackable.sh" "$TMPROOT/open.sh" || rc=$?
        assert_eq "$rc" "$GATE_RC" "$MODE propagates gate status"
        assert_eq "$(cat "$EVENT_LOG")" $'rebase\ngate' "$MODE stops before publication"
    done
    rc=0
    run_native merged || rc=$?
    assert_eq "$rc" "$GATE_RC" "native replay propagates gate status"
    assert_eq "$(cat "$EVENT_LOG")" $'rebase\ngate' "native replay stops before publication"
done
unset GATE_RC

echo "T3: native link state table"
for native_shell in bash zsh; do
    if [[ "$native_shell" == "zsh" ]] && ! command -v zsh >/dev/null; then
        echo "SKIP: zsh is unavailable; native-link zsh cases not run"
        continue
    fi
    run_native open "$native_shell"
    assert_eq "$(cat "$EVENT_LOG")" "link:91:200" \
        "$native_shell: open parent creates a stack"
    run_native chain "$native_shell"
    assert_eq "$(cat "$EVENT_LOG")" "link:70:80:91:200" \
        "$native_shell: unstacked ancestors are linked bottom-first without retargeting"
    set +e
    run_native no-ancestor "$native_shell"
    NO_ANCESTOR_RC=$?
    set -e
    assert_eq "$NO_ANCESTOR_RC" 1 \
        "$native_shell: a missing open ancestor exits non-zero"
    assert_eq "$(cat "$EVENT_LOG")" "" \
        "$native_shell: a missing open ancestor does not link a partial chain"
done
run_native merged
assert_eq "$(cat "$EVENT_LOG")" $'rebase\ngate\nretarget:master\npush' \
    "merged parent retargets before push"
set +e
run_native rebase-fail
NATIVE_FAIL_RC=$?
set -e
assert_eq "$NATIVE_FAIL_RC" 1 "failed native replay exits non-zero"
assert_eq "$(cat "$EVENT_LOG")" "rebase" \
    "failed native replay neither pushes nor retargets"
run_native both
assert_eq "$(cat "$EVENT_LOG")" "link:91:200" "open parent wins over merged history"
run_native none
assert_eq "$(cat "$EVENT_LOG")" "" "missing parent skips without mutation"
assert_contains "$(cat "$TMPROOT/native.err")" "skipping link" "missing parent reports the skip"
run_native page2
assert_eq "$(cat "$EVENT_LOG")" "link:77:200" "second-page parent stack is joined"

run_review() {
    export MODE="$1"
    : > "$EVENT_LOG"
    set +e
    bash "$TMPROOT/review.sh" >"$TMPROOT/review.out" 2>"$TMPROOT/review.err"
    REVIEW_RC=$?
    set -e
}

echo "T4: reviewer rejects only an unlinked merged-parent child"
run_review merged
assert_eq "$REVIEW_RC" 1 "orphan review fence fails"
assert_contains "$(cat "$TMPROOT/review.err")" "not approvable" "orphan verdict is explicit"
assert_contains "$(cat "$TMPROOT/review.err")" \
    "gh pr edit --base master, then push" "reviewer names retarget-before-push order"
run_review open
assert_eq "$REVIEW_RC" 0 "open-parent child remains approvable"
run_review linked
assert_eq "$REVIEW_RC" 0 "native-stack member remains approvable"

summarize
