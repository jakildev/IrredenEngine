#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
tool="$SCRIPT_DIR/fleet-assert-worktree"
if [[ ! -f "$tool" ]]; then
    echo "SKIP: $tool missing" >&2
    exit 3
fi

root=$(mktemp -d "${TMPDIR:-/tmp}/assert-worktree.XXXXXX")
trap 'rm -rf -- "$root"' EXIT
export HOME="$root" FLEET_ENGINE_ROOT="$root/main"
unset FLEET_ALLOW_MAIN_CLONE GIT_DIR GIT_WORK_TREE GIT_COMMON_DIR GIT_INDEX_FILE
main="$root/main"
desktop="$root/.codex/worktrees/session-7/project"
fleet="$main/.claude/worktrees/pool-3"
standalone="$root/.codex/worktrees/session-8/project"
git init -q "$main"
git -C "$main" -c user.name=Fixture -c user.email=fixture@example.invalid commit -qm seed --allow-empty
git -C "$main" worktree add -q --detach "$desktop"
git -C "$main" worktree add -q --detach "$fleet"
git -C "$main" worktree add -q --detach "$root/unassigned"
git init -q "$standalone"
mkdir "$desktop/subdir"

check_status() {
    local expected=$1 label=$2 directory=$3 result=0
    shift 3
    (cd "$directory" && bash "$tool" "$@") >/dev/null 2>&1 || result=$?
    assert_eq "$result" "$expected" "$label"
}

check_status 0 "linked Codex checkout" "$desktop"
check_status 0 "identity from parent directory" "$desktop/subdir" session-7
check_status 1 "repository name is not the worktree identity" "$desktop" project
check_status 1 "wrong Codex session" "$desktop" session-8
check_status 1 "ordinary repository in a Codex-shaped path" "$standalone"
check_status 1 "shared clone" "$main"
check_status 1 "unassigned linked checkout" "$root/unassigned"
check_status 0 "fleet worktree" "$fleet" pool-3
check_status 1 "wrong fleet worker" "$fleet" pool-4
summarize
