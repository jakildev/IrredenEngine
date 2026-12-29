#!/usr/bin/env bash
# Tests for fleet-clean: the dry-run report, the guarded --apply, --wipe-builds,
# and argument parsing.
#
# Fixture: an engine clone and a nested game clone, each with an origin. The
# engine clone carries pool worktrees in every kept state (idle, reserved,
# claimed, dispatched, heartbeating, dirty, on a feature branch), orphan dirs
# under .claude/worktrees/ (clean, holding unsaved work, just created), temp
# worktrees outside the clone (clean, dirty, HEAD on no ref), worktrees outside
# the pool layout and outside a temp dir (clean, dirty), root-level build dirs
# for game worktrees, and git garbage. Under ~/.fleet sit a throwaway clone, a
# retired-worktree husk, a bare repository, an unreadable checkout and
# platform-catchup run logs; T7-T9 add an agents' temp dir for --temp-scratch.
# Ages are set from one clock that FLEET_CLEAN_NOW pins for the subject. The
# whole fixture sits in a temp dir, so FLEET_CLEAN_TEMP_ROOT narrows "temp" to
# the bisect dir; T6 unsets it.
#
# The scratch classes read change time beside modification time, and no
# fixture can set change time back. T7-T9 therefore make their stale entries
# first and pin the subject's clock 14 days past that moment: what existed
# then is stale, what is written after is fresh. A fixture that must stay
# fresh under that clock too carries a modification time 39 days ahead.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
source "$(dirname "$0")/lib_preflight.sh"
CLEAN="$SCRIPT_DIR/fleet-clean"

if [[ ! -f "$CLEAN" ]]; then
    echo "SKIP: fleet-clean absent at $CLEAN" >&2
    exit 3
fi

source "$(dirname "$0")/lib_assert.sh"

TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT

TMPROOT=$(mktemp -d)
export HOME="$TMPROOT/home"
export FLEET_ENGINE_ROOT="$TMPROOT/src/IrredenEngine"
unset FLEET_GAME_ROOT FLEET_STATE_DIR FLEET_CLAIMS_DIR FLEET_RESERVATIONS_DIR \
    FLEET_HEARTBEATS_DIR FLEET_REBASE_SCRATCH
mkdir -p "$HOME"
export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@test
export GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@test
export GIT_CONFIG_NOSYSTEM=1

NOW=$(date +%s)
export FLEET_CLEAN_NOW="$NOW"
export FLEET_CLEAN_TEMP_ROOT="$TMPROOT/bisect"

# age_stamp <days> — the `touch -t` stamp of <days> ago; negative is ahead.
age_stamp() {
    local epoch=$((NOW - $1 * 86400))
    date -u -d "@$epoch" +%Y%m%d%H%M.%S 2>/dev/null || date -u -r "$epoch" +%Y%m%d%H%M.%S
}

# set_age <days> <path>... — every file and dir under each path last modified
# <days> ago.
set_age() {
    local stamp
    stamp=$(age_stamp "$1")
    shift
    find "$@" -exec env TZ=UTC touch -t "$stamp" {} +
}

# make_build <dir> <days> — a build dir with one artifact, all <days> old.
make_build() {
    mkdir -p "$1/bin"
    printf 'artifact %s\n' "$1" > "$1/bin/app.exe"
    set_age "$2" "$1"
}

# make_cmake_build <dir> <days> — a build dir a CMake cache marks as one.
make_cmake_build() {
    mkdir -p "$1"
    echo cache > "$1/CMakeCache.txt"
    make_build "$1" "$2"
}

ENGINE="$FLEET_ENGINE_ROOT"
GAME="$ENGINE/creations/game"
POOL="$ENGINE/.claude/worktrees"

make_clone() {
    local dir="$1" label="$2"
    git init -q --bare -b master "$TMPROOT/$label.git"
    git clone -q "$TMPROOT/$label.git" "$dir" 2>/dev/null
    git -C "$dir" config commit.gpgsign false
    printf 'build*/\ncmake-build-*/\nsave_files/\n.claude/worktrees/\ncreations/game/\n' > "$dir/.gitignore"
    echo init > "$dir/readme.txt"
    git -C "$dir" add .gitignore readme.txt
    git -C "$dir" commit -q -m init
    git -C "$dir" push -q origin master
}

mkdir -p "$ENGINE"
make_clone "$ENGINE" engine-origin
make_clone "$GAME" game-origin

add_pool() {   # add_pool <clone> <name> [branch]
    if [[ -n "${3:-}" ]]; then
        git -C "$1" worktree add -q -b "$3" "$1/.claude/worktrees/$2"
    else
        git -C "$1" worktree add -q --detach "$1/.claude/worktrees/$2"
    fi
}

mkdir -p "$POOL" "$GAME/.claude/worktrees"
add_pool "$ENGINE" pool-1
add_pool "$ENGINE" pool-2 claude/pool-2-scratch
for n in 3 5 6 7; do add_pool "$ENGINE" "pool-$n"; done
add_pool "$ENGINE" pool-4 claude/feature-x
add_pool "$ENGINE" pool-8 claude/pool-8-scratch
add_pool "$GAME" pool-1 claude/game-pool-1-scratch
add_pool "$GAME" pool-2 claude/game-pool-2-scratch

# A tracked file in a build-named dir of the main checkout, committed after the
# pools branched so only the main clone has it.
mkdir -p "$ENGINE/build-release"
echo keep > "$ENGINE/build-release/keep.txt"
git -C "$ENGINE" add -f build-release/keep.txt
git -C "$ENGINE" commit -q -m "tracked file in a build-named dir"
git -C "$ENGINE" push -q origin master

# pool-1: idle. build-game/ stale, build-release/ fresh, build/ fresh with one
# old and one new capture each of *.prof and save_files/.
make_build "$POOL/pool-1/build-game" 30
make_build "$POOL/pool-1/build-release" 0
make_build "$POOL/pool-1/build" 0
mkdir -p "$POOL/pool-1/build/demo/save_files"
echo old > "$POOL/pool-1/build/demo/old.prof"
echo old > "$POOL/pool-1/build/demo/save_files/old.png"
echo new > "$POOL/pool-1/build/demo/new.prof"
echo new > "$POOL/pool-1/build/demo/save_files/new.png"
set_age 30 "$POOL/pool-1/build/demo/old.prof" "$POOL/pool-1/build/demo/save_files/old.png"

# pool-8: idle, with a stale build/ and a stale build dir under another name.
make_build "$POOL/pool-8/build" 30
make_build "$POOL/pool-8/build-asan" 30

# Pools 2-7 are kept, each for a different reason.
for n in 2 3 4 5 6 7; do make_build "$POOL/pool-$n/build-game" 30; done
mkdir -p "$HOME/.fleet/reservations" "$HOME/.fleet/claims/issue-42" \
    "$HOME/.fleet/state/dispatch" "$HOME/.fleet/heartbeats"
echo '{"task_id": "42"}' > "$HOME/.fleet/reservations/pool-2.json"
echo untracked > "$POOL/pool-3/scratch.txt"
echo pool-5 > "$HOME/.fleet/claims/issue-42/owner"
echo '{"role":"worker","pane":"%6","agent":"pool-6"}' > "$HOME/.fleet/state/dispatch/pane-6.json"
touch "$HOME/.fleet/heartbeats/pool-7"
touch "$HOME/.fleet/heartbeats/pool-1"
set_age 3 "$HOME/.fleet/heartbeats/pool-1"

# Engine-root build dirs: the main clone's own, and game worktrees' builds.
make_build "$ENGINE/build" 30
make_build "$ENGINE/build-game-pool-1" 30
make_build "$ENGINE/build-game-pool-2" 30
make_build "$ENGINE/build-game-gone" 2
make_build "$ENGINE/build-game-game" 0
make_build "$ENGINE/build-launcher" 30
make_build "$ENGINE/build-other" 30
make_build "$ENGINE/cmake-build-debug" 0

# Orphans: registered, then their admin dirs pruned away.
make_orphan() {
    git -C "$ENGINE" worktree add -q --detach "$POOL/$1"
    rm -rf "$ENGINE/.git/worktrees/$1"
}
make_orphan worker-1
make_build "$POOL/worker-1/build" 30
set_age 2 "$POOL/worker-1"
make_orphan worker-2
echo "unsaved work" > "$POOL/worker-2/notes.txt"
set_age 2 "$POOL/worker-2"
make_orphan worker-3

# Temp worktrees outside the clone.
mkdir -p "$TMPROOT/bisect"
git -C "$ENGINE" worktree add -q --detach "$TMPROOT/bisect/bwt"
git -C "$ENGINE" worktree add -q --detach "$TMPROOT/bisect/bwt-dirty"
echo edit >> "$TMPROOT/bisect/bwt-dirty/readme.txt"
git -C "$ENGINE" worktree add -q --detach "$TMPROOT/bisect/bwt-unref"
echo work > "$TMPROOT/bisect/bwt-unref/work.txt"
git -C "$TMPROOT/bisect/bwt-unref" add work.txt
git -C "$TMPROOT/bisect/bwt-unref" commit -q -m "detached work"

# Worktrees outside the pool layout and outside the temp dir: one clean on a
# feature branch, one dirty.
mkdir -p "$TMPROOT/leaks"
git -C "$ENGINE" worktree add -q -b codex/merged "$TMPROOT/leaks/lk-idle"
make_build "$TMPROOT/leaks/lk-idle/build" 30
make_build "$TMPROOT/leaks/lk-idle/build-asan" 0
git -C "$ENGINE" worktree add -q --detach "$TMPROOT/leaks/lk-dirty"
make_build "$TMPROOT/leaks/lk-dirty/build" 30
echo wip > "$TMPROOT/leaks/lk-dirty/wip.txt"

# Git garbage: one leftover, one a fetch is writing now.
echo junk > "$ENGINE/.git/objects/pack/tmp_pack_old"
echo junk > "$ENGINE/.git/objects/pack/tmp_pack_live"
set_age 30 "$ENGINE/.git/objects/pack/tmp_pack_old"

# scratch_clone <dir> — a clone of the engine origin outside the fleet clones.
scratch_clone() {
    git clone -q "$TMPROOT/engine-origin.git" "$1" 2>/dev/null
    git -C "$1" config commit.gpgsign false
}

# local_commit <repo> — a commit only <repo> holds.
local_commit() {
    echo local > "$1/local.txt"
    git -C "$1" add local.txt
    git -C "$1" commit -q -m "a commit no other repository holds"
}

# Scratch under ~/.fleet. A throwaway clone, dirty and one commit ahead, with a
# build dir in every state; a dir that is named like a build and is a checkout;
# a worktree of the engine clone in fleet-rebase's scratch.
FLEET="$HOME/.fleet"
SCRATCH="$FLEET/irreden-77.AbCdEfGh"
CONTROL="$SCRATCH/control"
mkdir -p "$SCRATCH"
scratch_clone "$CONTROL"
local_commit "$CONTROL"
echo wip > "$CONTROL/wip.txt"
printf '!build-keep/\n' >> "$CONTROL/.gitignore"
make_build "$CONTROL/build-asan" 30
make_build "$CONTROL/build" -39
make_build "$CONTROL/tools/deep/cmake-build-x" 30
make_build "$CONTROL/build-keep" 30
set_age 30 "$CONTROL/build-release"
git init -q "$SCRATCH/build-tools"
set_age 30 "$SCRATCH/build-tools"
mkdir -p "$FLEET/rebase-scratch"
git -C "$ENGINE" worktree add -q --detach "$FLEET/rebase-scratch/rb-1"
make_build "$FLEET/rebase-scratch/rb-1/build" 30

# The husk a retired worktree leaves: no checkout, ignored leftovers only.
HUSK="$FLEET/platform-catchup/cleanup/retired-20260101"
make_cmake_build "$HUSK/win15/build" 30
make_build "$HUSK/win15/build-notes" 30
make_cmake_build "$HUSK/win16/build" -39
echo draft > "$HUSK/win15/.pr-body.md"
echo heads > "$HUSK/retired.txt"

# Build-named dirs git cannot vouch for: one inside a bare repository, one
# under a .git link that names no repository.
git init -q --bare "$FLEET/mirror.git"
make_cmake_build "$FLEET/mirror.git/refs/heads/build" 30
mkdir -p "$FLEET/lost"
echo "gitdir: $TMPROOT/nowhere" > "$FLEET/lost/.git"
make_cmake_build "$FLEET/lost/build" 30

# Platform-catchup run logs: run dirs and loose files, old and new.
LOGS="$FLEET/platform-catchup/logs/test-host"
mkdir -p "$LOGS/run-old" "$LOGS/run-new"
echo log > "$LOGS/run-old/build.log"
echo log > "$LOGS/run-new/build.log"
echo log > "$LOGS/old.log"
echo log > "$LOGS/new.log"
set_age 30 "$LOGS/run-old" "$LOGS/old.log"

run_clean() {
    set +e
    out=$(bash "$CLEAN" "$@" 2>&1 | tr -d '\r')
    rc=${PIPESTATUS[0]}
    set -e
}

# report_has <regex> [<text>...] — one line of $out matches <regex> and holds
# every <text>. No grep here may stop early on a pipe: under pipefail the
# writer's broken pipe would read as "no such line".
report_has() {
    local lines text
    lines=$(grep -E -- "$1" <<<"$out") || return 1
    shift
    for text in "$@"; do
        lines=$(grep -F -- "$text" <<<"$lines") || return 1
    done
}

# assert_line <kind> <path-suffix> <msg> — a report line of <kind> whose path
# ends in <path-suffix>.
assert_line() {
    if report_has "^  $1 " "$2  ("; then
        ok "$3"
    else
        bad "$3"
        printf '%s\n' "$out" | sed 's/^/        /'
    fi
}
assert_exists() { [[ -e "$1" ]] && ok "$2" || bad "$2"; }
assert_gone() { [[ ! -e "$1" ]] && ok "$2" || bad "$2"; }

# --- T0: the report matcher ----------------------------------------------------
# Every line of a report far larger than a pipe buffer matches the regex, and
# only its first line holds the text.
echo "T0: report matcher"
out="  kept  -  /first  (busy: reserved)
$(seq -f '  kept  -  /padding/worktree-%.0f  (locked)' 1 20000)"
report_has "^  kept " "/first  (" "reserved" \
    && ok "T0 a match at the top of a long report is found" \
    || bad "T0 a match at the top of a long report is found"
report_has "^  kept " "/first  (" "locked" \
    && bad "T0 texts on different lines are not one match" \
    || ok "T0 texts on different lines are not one match"

# --- T1: dry run ---------------------------------------------------------------
echo "T1: dry run"
run_clean
assert_eq "$rc" "0" "T1 dry run exits 0"
assert_line stale-build "pool-1/build-game" "T1 a stale build-game/ in an idle pool is reclaimable"
assert_absent "$out" "pool-1/build-release" "T1 a fresh build-release/ is not listed"
assert_line old-capture "pool-1/build" "T1 old captures in a kept build/ are reclaimable"
assert_contains "$out" "2 file(s) older than 14d" "T1 only the old .prof and save_files file are counted"
assert_line kept "pool-2" "T1 a reserved pool is kept"
assert_contains "$out" "busy: reserved" "T1 the reservation is named"
assert_contains "$out" "1 dirty file(s)" "T1 a dirty pool is kept"
assert_contains "$out" "holds branch claude/feature-x" "T1 a pool on a feature branch is kept"
assert_contains "$out" "busy: claim issue-42" "T1 a pool owning a claim is kept"
assert_contains "$out" "busy: in-flight dispatch" "T1 a pool named by a dispatch record is kept"
assert_contains "$out" "busy: heartbeat within the hour" "T1 a heartbeating pool is kept"
assert_line stale-build "pool-8/build" "T1 a stale build/ in an idle pool is reclaimable"
assert_line stale-build "pool-8/build-asan" "T1 a stale build dir under any build-* name is reclaimable"
assert_contains "$out" "IrredenEngine/build  (the main clone's installed builds stay at any age)" \
    "T1 the main clone's stale build/ is kept, and says why"
assert_contains "$out" "IrredenEngine/build-launcher  (the main clone's installed builds stay at any age)" \
    "T1 the installed launcher's stale build tree is kept, and says why"
assert_line stale-build "IrredenEngine/build-other" "T1 a stale root build dir under any other build-* name is reclaimable"
assert_absent "$out" "cmake-build-debug" "T1 a fresh root build dir is not listed"
assert_line kept "IrredenEngine/build-release" "T1 a build dir holding a tracked file is kept"
assert_line stale-build "build-game-pool-1" "T1 an idle game worktree's stale root build is reclaimable"
assert_line kept "build-game-pool-2" "T1 a busy game worktree's root build is kept"
assert_line stale-build "build-game-gone" "T1 a root build whose game worktree is gone is reclaimable"
assert_absent "$out" "build-game-game" "T1 the game main clone's fresh build is not listed"
assert_line orphan "worktrees/worker-1" "T1 a clean orphan is reclaimable"
assert_contains "$out" "worker-2  (1 file(s) hold content the clone has no object for)" \
    "T1 an orphan holding unsaved work is kept"
assert_contains "$out" "worker-3  (created within the hour)" "T1 a just-created orphan is kept"
assert_line temp-worktree "bisect/bwt" "T1 a clean temp worktree is reclaimable"
assert_contains "$out" "bwt-dirty  (1 dirty file(s))" "T1 a dirty temp worktree is kept"
assert_contains "$out" "is on no ref" "T1 a temp worktree whose HEAD is on no ref is kept"
assert_line leak "leaks/lk-idle" "T1 a worktree outside the pool layout is reported"
assert_contains "$out" "fleet-worktree-sweep --prune" "T1 the leak line names the tool that removes it"
assert_line stale-build "lk-idle/build" "T1 a clean leak's stale build is reclaimable"
assert_absent "$out" "lk-idle/build-asan" "T1 a clean leak's fresh build is not listed"
assert_line leak "leaks/lk-dirty" "T1 a dirty leak is reported"
assert_contains "$out" "lk-dirty  (1 dirty file(s))" "T1 a dirty leak's builds are kept"
assert_eq "$(printf '%s\n' "$out" | grep -E '^  temp-worktree ' | grep -c 'leaks/' || true)" "0" \
    "T1 a leak outside the temp dir is not a temp worktree"
assert_line git-garbage ".git/objects" "T1 old git garbage is reclaimable"
assert_absent "$out" "scratch-build" \
    "T1 a scratch build whose files say 30 days but which arrived minutes ago is not stale"
assert_line old-log "test-host/run-old" "T1 an old platform-catchup run dir is reclaimable"
assert_absent "$out" "run-new" "T1 a new run dir is not listed"
assert_contains "$out" "test-host  (1 file(s) older than 14d)" "T1 only the old loose log is counted"
assert_contains "$out" "rerun with --apply" "T1 the dry run says how to apply"
assert_exists "$POOL/pool-1/build-game" "T1 the dry run deletes nothing (build)"
assert_exists "$POOL/worker-1" "T1 the dry run deletes nothing (orphan)"
assert_exists "$TMPROOT/bisect/bwt" "T1 the dry run deletes nothing (temp worktree)"
assert_exists "$ENGINE/.git/objects/pack/tmp_pack_old" "T1 the dry run deletes nothing (garbage)"
assert_exists "$LOGS/run-old" "T1 the dry run deletes nothing (run log)"

run_clean --days=60
assert_absent "$out" "pool-1/build-game" "T1 --days=60 keeps a 30-day-old build"
assert_line stale-build "build-game-gone" "T1 a gone worktree's build goes at any age"
assert_absent "$out" "old-log" "T1 --days=60 keeps a 30-day-old run log"

# --- T2: apply -----------------------------------------------------------------
echo "T2: apply"
run_clean --apply
assert_eq "$rc" "0" "T2 apply exits 0"
assert_contains "$out" "reclaimed:" "T2 apply reports what it reclaimed"
assert_gone "$POOL/pool-1/build-game" "T2 stale pool build removed"
assert_gone "$POOL/pool-1/build/demo/old.prof" "T2 old .prof removed"
assert_gone "$POOL/pool-1/build/demo/save_files/old.png" "T2 old save_files output removed"
assert_exists "$POOL/pool-1/build/demo/new.prof" "T2 new .prof kept"
assert_exists "$POOL/pool-1/build/demo/save_files/new.png" "T2 new save_files output kept"
assert_exists "$POOL/pool-1/build/bin/app.exe" "T2 a pool's fresh build/ is kept without --wipe-builds"
assert_exists "$POOL/pool-1/build-release" "T2 fresh build-release/ kept"
assert_gone "$POOL/pool-8/build" "T2 an idle pool's stale build/ removed"
assert_gone "$POOL/pool-8/build-asan" "T2 an idle pool's stale build-asan/ removed"
assert_exists "$ENGINE/build-launcher/bin/app.exe" "T2 the stale root build-launcher/ kept"
assert_gone "$ENGINE/build-other" "T2 the stale root build-other/ removed"
assert_exists "$ENGINE/cmake-build-debug" "T2 the fresh root cmake-build-debug/ kept"
assert_gone "$TMPROOT/leaks/lk-idle/build" "T2 a clean leak's stale build removed"
assert_exists "$TMPROOT/leaks/lk-idle/build-asan" "T2 a clean leak's fresh build kept"
assert_exists "$TMPROOT/leaks/lk-idle/readme.txt" "T2 the leak's tree is left for fleet-worktree-sweep"
assert_exists "$TMPROOT/leaks/lk-dirty/build/bin/app.exe" "T2 a dirty leak's build untouched"
assert_contains "$out" "pool-1/build (2 file(s))" "T2 a file-list removal reports its file count"
dir_line=$(printf '%s\n' "$out" | grep -n -F "removed: $ENGINE/build-other" | cut -d: -f1 | head -n 1 || true)
list_line=$(printf '%s\n' "$out" | grep -n -F "pool-1/build (2 file(s))" | cut -d: -f1 | head -n 1 || true)
if [[ -n "$dir_line" && -n "$list_line" ]] && (( dir_line < list_line )); then
    ok "T2 whole directories are deleted before file lists"
else
    bad "T2 whole directories are deleted before file lists"
fi
for n in 2 3 4 5 6 7; do
    assert_exists "$POOL/pool-$n/build-game" "T2 kept pool-$n's build untouched"
done
assert_exists "$POOL/pool-3/scratch.txt" "T2 the dirty pool's file untouched"
assert_exists "$ENGINE/build/bin/app.exe" "T2 the main clone's stale build/ kept"
assert_exists "$ENGINE/build-release/keep.txt" "T2 the tracked file untouched"
assert_eq "$(git -C "$ENGINE" status --porcelain | wc -l | tr -d ' ')" "0" "T2 the main clone is still clean"
assert_gone "$ENGINE/build-game-pool-1" "T2 idle game worktree's root build removed"
assert_exists "$ENGINE/build-game-pool-2" "T2 busy game worktree's root build kept"
assert_gone "$ENGINE/build-game-gone" "T2 gone game worktree's root build removed"
assert_exists "$ENGINE/build-game-game" "T2 the game main clone's fresh build kept"
assert_gone "$POOL/worker-1" "T2 clean orphan removed"
assert_exists "$POOL/worker-2/notes.txt" "T2 the orphan's unsaved work kept"
assert_exists "$POOL/worker-3" "T2 the just-created orphan kept"
assert_gone "$TMPROOT/bisect/bwt" "T2 clean temp worktree removed"
assert_exists "$TMPROOT/bisect/bwt-dirty" "T2 dirty temp worktree kept"
assert_exists "$TMPROOT/bisect/bwt-unref/work.txt" "T2 the HEAD-on-no-ref temp worktree kept"
registered=$(git -C "$ENGINE" worktree list --porcelain | tr -d '\r')
assert_eq "$(printf '%s\n' "$registered" | grep -c '/bisect/bwt$' || true)" "0" \
    "T2 the removed temp worktree is unregistered"
assert_contains "$registered" "pool-1" "T2 pool registrations survive"
assert_gone "$ENGINE/.git/objects/pack/tmp_pack_old" "T2 old git garbage removed"
assert_exists "$ENGINE/.git/objects/pack/tmp_pack_live" "T2 live git garbage kept"
assert_exists "$CONTROL/build-asan/bin/app.exe" "T2 a scratch build that arrived minutes ago is untouched"
assert_exists "$HUSK/win15/build/CMakeCache.txt" "T2 a husk build that arrived minutes ago is untouched"
assert_gone "$LOGS/run-old" "T2 the old run dir removed"
assert_exists "$LOGS/run-new/build.log" "T2 the new run dir kept"
assert_gone "$LOGS/old.log" "T2 the old loose log removed"
assert_exists "$LOGS/new.log" "T2 the new loose log kept"
run_line=$(printf '%s\n' "$out" | grep -n -F "removed: $LOGS/run-old" | cut -d: -f1 | head -n 1 || true)
loose_line=$(printf '%s\n' "$out" | grep -n -F "removed: $LOGS (1 file(s))" | cut -d: -f1 | head -n 1 || true)
if [[ -n "$run_line" && -n "$loose_line" ]] && (( run_line < loose_line )); then
    ok "T2 a run dir is deleted before the loose log list"
else
    bad "T2 a run dir is deleted before the loose log list"
fi

run_clean
assert_absent "$out" "stale-build" "T2 a second dry run finds no stale builds"

# --- T3: --wipe-builds ---------------------------------------------------------
echo "T3: --wipe-builds"
printf '!build-keep/\n' >> "$ENGINE/.gitignore"
make_build "$ENGINE/build-keep" 30
run_clean --wipe-builds --apply
assert_eq "$rc" "0" "T3 wipe exits 0"
assert_contains "$out" "build-keep  (not git-ignored)" "T3 a build-named dir git does not ignore is kept"
assert_exists "$ENGINE/build-keep/bin/app.exe" "T3 the un-ignored build-named dir untouched"
rm -rf "$ENGINE/build-keep"
git -C "$ENGINE" checkout -q -- .gitignore
assert_gone "$POOL/pool-1/build" "T3 the idle pool's build/ wiped"
assert_gone "$POOL/pool-1/build-release" "T3 the idle pool's fresh build-release/ wiped"
assert_gone "$TMPROOT/leaks/lk-idle/build-asan" "T3 a clean leak's fresh build wiped"
assert_exists "$TMPROOT/leaks/lk-dirty/build/bin/app.exe" "T3 a dirty leak's build survives the wipe"
assert_exists "$ENGINE/cmake-build-debug" "T3 the main clone's fresh build is not wiped"
assert_exists "$POOL/pool-2/build-game" "T3 a busy pool's build survives the wipe"
assert_exists "$POOL/pool-3/build-game" "T3 a dirty pool's build survives the wipe"
assert_exists "$ENGINE/build-game-game" "T3 the game main clone's build is not a pool build"

# --- T5: state that changes between discovery and deletion ---------------------
# Every target below is reclaimable when discovery runs. FLEET_CLEAN_APPLY_HOOK
# fires before the first --apply re-check and changes all of them at once, so
# each later deletion has to see a change made after discovery and after
# earlier deletions; race-idle and old2.prof are the untouched controls.
echo "T5: apply-time re-check"
for n in busy claim hb dirty branch lock unreg idle cap; do
    add_pool "$ENGINE" "race-$n"
    make_build "$POOL/race-$n/build-game" 30
done
make_build "$POOL/race-cap/build" 0
echo old > "$POOL/race-cap/build/old.prof"
echo old > "$POOL/race-cap/build/old2.prof"
set_age 30 "$POOL/race-cap/build/old.prof" "$POOL/race-cap/build/old2.prof"
git -C "$ENGINE" worktree add -q --detach "$TMPROOT/leaks/race-leak"
make_build "$TMPROOT/leaks/race-leak/build" 30
make_orphan race-orphan
set_age 2 "$POOL/race-orphan"
git -C "$ENGINE" worktree add -q --detach "$TMPROOT/bisect/bwt-race"
make_build "$ENGINE/build-race" 30
make_build "$ENGINE/build-game-race-gone" 2
add_pool "$GAME" race-game claude/game-race-game-scratch
make_build "$ENGINE/build-game-race-game" 30

HOOK="$TMPROOT/apply-hook.sh"
cat > "$HOOK" <<EOF
[[ -e "$TMPROOT/hook-fired" ]] && exit 0
touch "$TMPROOT/hook-fired"
echo '{"task_id": "77"}' > "$HOME/.fleet/reservations/race-busy.json"
mkdir -p "$HOME/.fleet/claims/issue-77"
echo race-claim > "$HOME/.fleet/claims/issue-77/owner"
touch "$HOME/.fleet/heartbeats/race-hb"
echo wip > "$POOL/race-dirty/wip.txt"
git -C "$POOL/race-branch" checkout -q -b claude/race-feature
git -C "$ENGINE" worktree lock "$POOL/race-lock"
rm -rf "$ENGINE/.git/worktrees/race-unreg"
touch "$POOL/race-cap/build/old.prof"
echo "fresh unsaved work" > "$POOL/race-orphan/notes.txt"
echo edit >> "$TMPROOT/bisect/bwt-race/readme.txt"
echo wip > "$TMPROOT/leaks/race-leak/wip.txt"
echo fresh > "$ENGINE/build-race/bin/new.o"
git -C "$GAME" worktree add -q --detach "$GAME/.claude/worktrees/race-gone"
git -C "$GAME/.claude/worktrees/race-game" checkout -q -b claude/game-race-feature
EOF
FLEET_CLEAN_APPLY_HOOK="$HOOK" run_clean --apply
assert_exists "$TMPROOT/hook-fired" "T5 the apply hook ran"
# assert_skipped <path-suffix> <reason> <msg> — discovery listed the item, then
# --apply skipped it for <reason> and left it on disk.
assert_skipped() {
    if report_has "." "$1  (" && report_has "skipped: " "$1 (" "$2"; then
        ok "$3"
    else
        bad "$3"
        printf '%s\n' "$out" | sed 's/^/        /'
    fi
}
assert_skipped "race-busy/build-game" "busy: reserved" "T5 a pool reserved after discovery is skipped"
assert_skipped "race-claim/build-game" "busy: claim issue-77" "T5 a pool that took a claim is skipped"
assert_skipped "race-hb/build-game" "busy: heartbeat within the hour" "T5 a pool that heartbeat is skipped"
assert_skipped "race-dirty/build-game" "1 dirty file(s)" "T5 a pool that went dirty is skipped"
assert_skipped "race-branch/build-game" "holds branch claude/race-feature" "T5 a pool that left its scratch branch is skipped"
assert_skipped "race-lock/build-game" "locked" "T5 a pool locked after discovery is skipped"
assert_skipped "race-unreg/build-game" "is no longer registered" "T5 a pool unregistered after discovery is skipped"
assert_skipped "race-orphan" "created within the hour" "T5 an orphan written after discovery is skipped"
assert_skipped "bisect/bwt-race" "1 dirty file(s)" "T5 a temp worktree that went dirty is skipped"
assert_skipped "race-leak/build" "1 dirty file(s)" "T5 a leak that went dirty is skipped"
assert_exists "$TMPROOT/leaks/race-leak/build/bin/app.exe" "T5 the dirty leak's build untouched"
assert_skipped "IrredenEngine/build-race" "written since discovery" "T5 a stale build written after discovery is skipped"
assert_skipped "build-game-race-gone" "game worktree 'race-gone' exists now" \
    "T5 a gone worktree's build is skipped once the worktree is back"
assert_skipped "build-game-race-game" "holds branch claude/game-race-feature" \
    "T5 a root game build is skipped when its game worktree leaves its scratch branch"
for n in busy claim hb dirty branch lock unreg; do
    assert_exists "$POOL/race-$n/build-game/bin/app.exe" "T5 race-$n's build untouched"
done
assert_exists "$POOL/race-orphan/notes.txt" "T5 the orphan's new work untouched"
assert_exists "$TMPROOT/bisect/bwt-race/readme.txt" "T5 the dirty temp worktree untouched"
assert_exists "$ENGINE/build-race/bin/new.o" "T5 the rewritten root build untouched"
assert_exists "$ENGINE/build-game-race-gone" "T5 the reclaimed worktree's root build untouched"
assert_exists "$ENGINE/build-game-race-game" "T5 the busy game worktree's root build untouched"
assert_exists "$POOL/race-cap/build/old.prof" "T5 a capture rewritten after discovery is kept"
assert_gone "$POOL/race-cap/build/old2.prof" "T5 the untouched capture beside it is removed"
assert_gone "$POOL/race-idle/build-game" "T5 the untouched idle pool's build is removed"
assert_eq "$rc" "0" "T5 skips are not failures"

# --- T6: the default temp dirs -------------------------------------------------
# With no FLEET_CLEAN_TEMP_ROOT the fixture's own temp dir counts, so the leaks
# under it are temp worktrees.
echo "T6: default temp dirs"
FLEET_CLEAN_TEMP_ROOT="" run_clean
assert_line temp-worktree "leaks/lk-idle" "T6 a clean worktree under a default temp dir is a temp worktree"
assert_eq "$(printf '%s\n' "$out" | grep -cE '^  leak ' || true)" "0" \
    "T6 nothing under a default temp dir is reported as a leak"

# --- T7: scratch-build and --temp-scratch, dry run -----------------------------
# An agents' temp dir whose top-level entries cover every verdict.
echo "T7: scratch dry run"
TS="$TMPROOT/agents/tmp"
mkdir -p "$TS/p100/sub" "$TS/.hidden-old" "$TS/fleet-pool-1" "$TS/fleet-pool-2" \
    "$TS/irreden-test/locks" "$TS/pipes" "$TS/wt-holder" "$TS/lost-wt" "$TS/p200/work" \
    "$TS/fresh" "$TS/mixed/deep"
echo x > "$TS/p100/sub/f"
echo x > "$TS/tmp.aaaaaa"
echo x > "$TS/.hidden-old/f"
echo x > "$TS/irreden-test/locks/gpu"
echo old > "$TS/mixed/old"
mkfifo "$TS/pipes/fifo"
make_cmake_build "$TS/fresh/build" 30
scratch_clone "$TS/clone-clean"
make_build "$TS/clone-clean/build" 30
git init -q "$TS/clone-clean/build/_deps/dep-src"
echo patched > "$TS/clone-clean/build/_deps/dep-src/patched.c"
scratch_clone "$TS/clone-dirty"
echo wip > "$TS/clone-dirty/wip.txt"
make_build "$TS/clone-dirty/build" 30
scratch_clone "$TS/p200/work/clone-ahead"
local_commit "$TS/p200/work/clone-ahead"
git init -q "$TS/p300/build/repo"
git -C "$TS/p300/build/repo" config commit.gpgsign false
local_commit "$TS/p300/build/repo"
git init -q --bare "$TS/bare-holder/origin.git"
# Three trees with one commit no remote holds, under a name that is no build
# name: fetched by CMake, in a _deps/ with no cache beside it, beside _deps/.
for shape in deps-cache/head/_deps/example-src deps-bare/head/_deps/example-src deps-beside/head/example-src; do
    git init -q "$TS/$shape"
    git -C "$TS/$shape" config commit.gpgsign false
    local_commit "$TS/$shape"
done
mkdir -p "$TS/deps-beside/head/_deps"
echo cache > "$TS/deps-cache/head/CMakeCache.txt"
echo cache > "$TS/deps-beside/head/CMakeCache.txt"
if ln -s "$TS/deps-cache/head/CMakeCache.txt" "$TS/deps-bare/head/CMakeCache.txt" 2>/dev/null \
    && [[ -L "$TS/deps-bare/head/CMakeCache.txt" ]]; then
    :   # deps-bare then also proves that a linked cache does not count
else
    rm -f "$TS/deps-bare/head/CMakeCache.txt"
fi
# What no fetch leaves in a _deps/ beside a cache: a bare repository, a linked
# checkout, a checkout below the clones' level, one under another name.
for shape in linked nested named; do
    mkdir -p "$TS/deps-$shape/head/_deps"
    echo cache > "$TS/deps-$shape/head/CMakeCache.txt"
done
git init -q --bare "$TS/deps-bare-repo/head/_deps/example-src"
echo cache > "$TS/deps-bare-repo/head/CMakeCache.txt"
git -C "$ENGINE" worktree add -q --detach "$TS/deps-linked/head/_deps/example-src"
rm -rf "$ENGINE/.git/worktrees/example-src"
for shape in deps-nested/head/_deps/mine/example-src deps-named/head/_deps/example; do
    git init -q "$TS/$shape"
    git -C "$TS/$shape" config commit.gpgsign false
    local_commit "$TS/$shape"
done
git -C "$ENGINE" worktree add -q --detach "$TS/wt-holder/wt-reg"
git -C "$ENGINE" worktree add -q --detach "$TS/lost-wt/wt-lost"
rm -rf "$ENGINE/.git/worktrees/wt-lost"
set_age 30 "$TS/p100"
# A symlink entry, where the host makes real ones (MSYS copies the target).
mkdir -p "$TMPROOT/link-target"
echo keep > "$TMPROOT/link-target/f"
have_link=0
if ln -s "$TMPROOT/link-target" "$TS/link" 2>/dev/null && [[ -L "$TS/link" ]]; then
    have_link=1
else
    rm -rf "$TS/link"
fi

# Under the wall clock every entry arrived minutes ago, the ones whose files
# say 30 days included.
run_clean --temp-scratch "$TS"
assert_eq "$rc" "0" "T7 dry run exits 0"
assert_contains "$out" "temp scratch in $TS" "T7 the header names the temp dir"
assert_absent "$out" "temp-scratch" "T7 an entry whose files say 30 days but which arrived minutes ago is not stale"
assert_absent "$out" "scratch-build" "T7 nor is a build dir inside one"

sleep 2
EDGE=$(( $(date +%s) + 14 * 86400 ))
run_edge() { FLEET_CLEAN_NOW="$EDGE" run_clean "$@"; }
echo new > "$TS/fresh/f"
echo new > "$TS/mixed/deep/new"

run_edge
assert_absent "$out" "temp-scratch" "T7 without --temp-scratch no temp dir entry is reclaimable"
assert_absent "$out" "tmp/p100" "T7 without --temp-scratch no temp dir entry is listed"
assert_line scratch-build "control/build-asan" "T7 a throwaway clone's stale ignored build is reclaimable"
assert_line scratch-build "tools/deep/cmake-build-x" "T7 a stale ignored build deep in a throwaway clone is reclaimable"
assert_absent "$out" "control/build  (" "T7 a throwaway clone's fresh build is not listed"
assert_contains "$out" "control/build-keep  (not git-ignored)" "T7 a scratch build git does not ignore is kept"
assert_contains "$out" "control/build-release  (git tracks files in it)" "T7 a scratch build holding a tracked file is kept"
assert_contains "$out" "build-tools  (a checkout of its own)" "T7 a build-named dir that is a checkout is kept"
assert_absent "$out" "rb-1" "T7 a fleet clone's worktree under ~/.fleet is left to the worktree rules"
assert_line scratch-build "win15/build" "T7 a husk's stale CMake build is reclaimable"
assert_contains "$out" "win15/build-notes  (in no checkout and holds no CMakeCache.txt)" \
    "T7 a build-named husk dir with no CMake cache is kept"
assert_absent "$out" "win16" "T7 a husk's fresh build is not listed"
assert_contains "$out" "refs/heads/build  (inside the bare repository" "T7 a build-named dir inside a bare repository is kept"
assert_contains "$out" "lost/build  (git cannot read its checkout" "T7 a build under an unreadable checkout is kept"

run_edge --temp-scratch "$TS"
assert_eq "$rc" "0" "T7 dry run with a temp dir exits 0"
assert_line temp-scratch "tmp/p100" "T7 a stale plain dir is reclaimable"
assert_line temp-scratch "tmp/tmp.aaaaaa" "T7 a stale file is reclaimable"
assert_line temp-scratch "tmp/.hidden-old" "T7 a stale dot-entry is reclaimable"
assert_line temp-scratch "tmp/clone-clean" \
    "T7 a clean clone with every commit on a remote is reclaimable, a dirty checkout in its build aside"
assert_line temp-scratch "tmp/deps-cache" "T7 a dependency clone in a _deps/ beside a CMake cache does not keep its entry"
assert_contains "$out" "tmp/deps-bare  (checkout $TS/deps-bare/head/_deps/example-src: 1 commit(s)" \
    "T7 a clone in a _deps/ with no CMake cache beside it keeps its entry"
assert_contains "$out" "tmp/deps-beside  (checkout $TS/deps-beside/head/example-src: 1 commit(s)" \
    "T7 a clone beside _deps/ keeps its entry"
assert_contains "$out" "tmp/deps-bare-repo  ($TS/deps-bare-repo/head/_deps/example-src is a bare repository)" \
    "T7 a bare repository in a fetched clone's place keeps its entry"
assert_contains "$out" "tmp/deps-linked  ($TS/deps-linked/head/_deps/example-src is a linked checkout)" \
    "T7 a linked checkout in a fetched clone's place keeps its entry"
assert_contains "$out" "tmp/deps-nested  (checkout $TS/deps-nested/head/_deps/mine/example-src: 1 commit(s)" \
    "T7 a checkout deeper in a _deps/ keeps its entry"
assert_contains "$out" "tmp/deps-named  (checkout $TS/deps-named/head/_deps/example: 1 commit(s)" \
    "T7 a checkout in a _deps/ under no fetched name keeps its entry"
assert_line temp-scratch "tmp/fleet-pool-1" "T7 an idle pane's stale scratch dir is reclaimable"
assert_absent "$out" "tmp/fresh  (" "T7 an entry written after the others is not listed"
assert_absent "$out" "tmp/mixed" "T7 an entry with one new file deep inside is not listed"
assert_contains "$out" "tmp/clone-dirty  (checkout $TS/clone-dirty: 1 dirty file(s))" "T7 a dirty clone is kept"
assert_contains "$out" "tmp/p200  (checkout $TS/p200/work/clone-ahead: 1 commit(s) on no remote-tracking ref)" \
    "T7 an entry holding a clone with an unpushed commit is kept"
assert_contains "$out" "tmp/p300  (checkout $TS/p300/build/repo: 1 commit(s) on no remote-tracking ref)" \
    "T7 a checkout in a build-named dir that is not build output still counts"
assert_contains "$out" "wt-reg lives in it)" "T7 an entry a registered worktree lives in is kept"
assert_contains "$out" "wt-lost is a linked checkout)" "T7 an entry holding an unregistered linked checkout is kept"
assert_contains "$out" "origin.git is a bare repository)" "T7 an entry holding a bare repository is kept"
assert_contains "$out" "tmp/pipes  (holds a socket, pipe or device" "T7 an entry holding a pipe is kept"
assert_contains "$out" "tmp/irreden-test  (holds a lock root (locks/))" "T7 an entry holding a locks dir is kept"
assert_contains "$out" "tmp/fleet-pool-2  (busy: reserved)" "T7 a busy pane's scratch dir is kept"
assert_line scratch-build "clone-dirty/build" "T7 a kept entry gives up its stale ignored build"
assert_line scratch-build "fresh/build" "T7 a fresh entry gives up its stale CMake build"
assert_contains "$out" "p300/build  (in no checkout and holds no CMakeCache.txt)" \
    "T7 a kept entry's build-named dir with no CMake cache is kept"
assert_eq "$(printf '%s\n' "$out" | grep -c 'clone-clean/build' || true)" "0" \
    "T7 a build inside an entry that goes whole is not listed twice"
if (( have_link )); then
    assert_line temp-scratch "tmp/link" "T7 a stale symlink entry is reclaimable"
fi
assert_exists "$TS/p100/sub/f" "T7 the dry run deletes nothing (temp entry)"
assert_exists "$CONTROL/build-asan" "T7 the dry run deletes nothing (scratch build)"

run_edge --days=60 --temp-scratch="$TS"
assert_absent "$out" "temp-scratch" "T7 --days=60 keeps every entry (and --temp-scratch= is accepted)"
assert_absent "$out" "scratch-build" "T7 --days=60 keeps every scratch build"

mkdir -p "$TMPROOT/second/Temp/p500"
set_age 30 "$TMPROOT/second/Temp/p500"
run_edge --temp-scratch="$TS" --temp-scratch "$TMPROOT/second/Temp"
assert_absent "$out" "Temp/p500" "T7 an entry made after the pinned moment is fresh, whatever its files say"
FLEET_CLEAN_NOW=$((EDGE + 86400)) run_clean --temp-scratch="$TS" --temp-scratch "$TMPROOT/second/Temp"
assert_line temp-scratch "tmp/p100" "T7 the first of two temp dirs is swept"
assert_line temp-scratch "Temp/p500" "T7 the second of two temp dirs is swept"

mkdir -p "$TMPROOT/broken/.git"
FLEET_GAME_ROOT="$TMPROOT/broken" run_edge --temp-scratch "$TS"
assert_eq "$rc" "1" "T7 an unlistable clone fails the run"
assert_contains "$out" "tmp  (a clone's worktrees could not be listed" \
    "T7 no temp entry is judged while a clone's worktrees are unknown"
assert_absent "$out" "temp-scratch" "T7 nothing in the temp dir is reclaimable then"

# --- T8: scratch-build and --temp-scratch, apply -------------------------------
echo "T8: scratch apply"
run_edge --apply --temp-scratch "$TS"
assert_eq "$rc" "0" "T8 apply exits 0"
assert_gone "$CONTROL/build-asan" "T8 the throwaway clone's stale build removed"
assert_gone "$CONTROL/tools/deep/cmake-build-x" "T8 the deep stale build removed"
assert_exists "$CONTROL/build/bin/app.exe" "T8 the throwaway clone's fresh build kept"
assert_exists "$CONTROL/build-keep/bin/app.exe" "T8 the un-ignored scratch build kept"
assert_exists "$CONTROL/build-release/keep.txt" "T8 the scratch clone's tracked file kept"
assert_exists "$CONTROL/wip.txt" "T8 the throwaway clone's dirty file kept"
assert_eq "$(git -C "$CONTROL" log -1 --format=%s)" "a commit no other repository holds" \
    "T8 the throwaway clone's own commit kept"
assert_exists "$SCRATCH/build-tools/.git" "T8 the build-named checkout kept"
assert_exists "$FLEET/rebase-scratch/rb-1/build/bin/app.exe" "T8 the rebase-scratch worktree's build untouched"
assert_gone "$HUSK/win15/build" "T8 the husk's stale CMake build removed"
assert_exists "$HUSK/win15/build-notes/bin/app.exe" "T8 the husk dir with no CMake cache kept"
assert_exists "$HUSK/win15/.pr-body.md" "T8 the husk's draft kept"
assert_exists "$HUSK/retired.txt" "T8 the husk manifest kept"
assert_exists "$HUSK/win16/build/CMakeCache.txt" "T8 the husk's fresh build kept"
assert_exists "$FLEET/mirror.git/refs/heads/build/CMakeCache.txt" "T8 the bare repository untouched"
assert_exists "$FLEET/lost/build/CMakeCache.txt" "T8 the unreadable checkout's build untouched"
assert_gone "$TS/p100" "T8 the stale plain dir removed"
assert_gone "$TS/tmp.aaaaaa" "T8 the stale file removed"
assert_gone "$TS/.hidden-old" "T8 the stale dot-entry removed"
assert_gone "$TS/deps-cache" "T8 the entry holding only a fetched dependency removed"
assert_exists "$TS/deps-bare/head/_deps/example-src/local.txt" "T8 the clone with no CMake cache kept"
assert_exists "$TS/deps-beside/head/example-src/local.txt" "T8 the clone beside _deps/ kept"
assert_exists "$TS/deps-bare-repo/head/_deps/example-src/HEAD" "T8 the bare repository in a _deps/ kept"
assert_exists "$TS/deps-linked/head/_deps/example-src/.git" "T8 the linked checkout in a _deps/ kept"
assert_gone "$TS/clone-clean" "T8 the clean pushed clone removed"
assert_gone "$TS/fleet-pool-1" "T8 the idle pane's scratch dir removed"
assert_gone "$TS/clone-dirty/build" "T8 the kept clone's stale build removed"
assert_gone "$TS/fresh/build" "T8 the fresh entry's stale build removed"
assert_exists "$TS/fresh/f" "T8 the fresh entry kept"
assert_exists "$TS/mixed/old" "T8 the entry with one new file kept whole"
assert_exists "$TS/clone-dirty/wip.txt" "T8 the dirty clone kept"
assert_exists "$TS/p200/work/clone-ahead/local.txt" "T8 the clone with an unpushed commit kept"
assert_exists "$TS/p300/build/repo/local.txt" "T8 the checkout in an unproven build dir kept"
assert_exists "$TS/wt-holder/wt-reg/readme.txt" "T8 the registered worktree kept"
assert_exists "$TS/lost-wt/wt-lost/readme.txt" "T8 the unregistered linked checkout kept"
assert_exists "$TS/bare-holder/origin.git/HEAD" "T8 the bare repository kept"
assert_exists "$TS/pipes/fifo" "T8 the pipe kept"
assert_exists "$TS/irreden-test/locks/gpu" "T8 the lock root kept"
assert_exists "$TS/fleet-pool-2" "T8 the busy pane's scratch dir kept"
assert_contains "$(git -C "$ENGINE" worktree list --porcelain | tr -d '\r')" "wt-reg" \
    "T8 the worktree in the temp dir is still registered"
if (( have_link )); then
    assert_gone "$TS/link" "T8 the stale symlink removed"
    assert_exists "$TMPROOT/link-target/f" "T8 the symlink's target untouched"
fi

# --- T9: scratch state that changes between discovery and deletion -------------
# As T5: every target is reclaimable at discovery, and the hook changes each
# one before the first re-check. Two of the changes leave modification times
# alone and move only change time. The *-ok entries are the untouched controls.
echo "T9: apply-time re-check of scratch"
make_build "$CONTROL/build-race-ign" 30
make_cmake_build "$HUSK/race-cache/build" 30
make_cmake_build "$HUSK/race-retime/build" 30
make_cmake_build "$HUSK/race-ok/build" 30
mkdir -p "$LOGS/run-race" "$LOGS/run-race-ok"
echo log > "$LOGS/run-race/build.log"
echo log > "$LOGS/run-race-ok/build.log"
echo log > "$LOGS/race-a.log"
echo log > "$LOGS/race-b.log"
scratch_clone "$TS/race-clone"
mkdir -p "$TS/race-retime" "$TS/race-wt" "$TS/race-ok" "$TS/fleet-race-pane"
echo x > "$TS/race-retime/f"
sleep 2
EDGE=$(( $(date +%s) + 14 * 86400 ))

HOOK9="$TMPROOT/apply-hook-9.sh"
cat > "$HOOK9" <<EOF
[[ -e "$TMPROOT/hook9-fired" ]] && exit 0
touch "$TMPROOT/hook9-fired"
printf '!build-race-ign/\n' >> "$CONTROL/.gitignore"
rm -f "$HUSK/race-cache/build/CMakeCache.txt"
TZ=UTC touch -t "$(age_stamp 30)" "$HUSK/race-retime/build/bin/app.exe"
echo fresh > "$LOGS/run-race/late.log"
touch "$LOGS/race-a.log"
echo wip > "$TS/race-clone/wip.txt"
TZ=UTC touch -t "$(age_stamp 30)" "$TS/race-retime/f"
git -C "$ENGINE" worktree add -q --detach "$TS/race-wt/wt-late"
echo '{"task_id": "99"}' > "$HOME/.fleet/reservations/race-pane.json"
EOF
FLEET_CLEAN_APPLY_HOOK="$HOOK9" run_edge --apply --temp-scratch "$TS"
assert_exists "$TMPROOT/hook9-fired" "T9 the apply hook ran"
assert_skipped "control/build-race-ign" "not git-ignored" "T9 a scratch build git stopped ignoring is skipped"
assert_skipped "race-cache/build" "in no checkout and holds no CMakeCache.txt" \
    "T9 a husk build that lost its CMake cache is skipped"
assert_skipped "race-retime/build" "written since discovery" \
    "T9 a husk build whose change time alone moved is skipped"
assert_skipped "test-host/run-race" "written since discovery" "T9 a run dir written after discovery is skipped"
assert_skipped "tmp/race-clone" "1 dirty file(s)" "T9 a temp clone that went dirty is skipped"
assert_skipped "tmp/race-retime" "written since discovery" "T9 a temp entry whose change time alone moved is skipped"
assert_skipped "tmp/race-wt" "wt-late is a linked checkout" "T9 a temp entry that gained a worktree is skipped"
assert_skipped "tmp/fleet-race-pane" "busy: reserved" "T9 a pane's scratch dir is skipped once the pane is busy"
assert_exists "$CONTROL/build-race-ign/bin/app.exe" "T9 the un-ignored scratch build untouched"
assert_exists "$HUSK/race-cache/build/bin/app.exe" "T9 the husk build with no cache untouched"
assert_exists "$HUSK/race-retime/build/bin/app.exe" "T9 the retimed husk build untouched"
assert_exists "$LOGS/run-race/late.log" "T9 the rewritten run dir untouched"
assert_exists "$LOGS/race-a.log" "T9 a loose log rewritten after discovery is kept"
assert_gone "$LOGS/race-b.log" "T9 the untouched loose log beside it is removed"
assert_exists "$TS/race-clone/wip.txt" "T9 the dirty temp clone untouched"
assert_exists "$TS/race-retime/f" "T9 the retimed temp entry untouched"
assert_exists "$TS/race-wt/wt-late/readme.txt" "T9 the late worktree untouched"
assert_exists "$TS/fleet-race-pane" "T9 the busy pane's scratch dir untouched"
assert_gone "$HUSK/race-ok/build" "T9 the untouched husk build is removed"
assert_gone "$LOGS/run-race-ok" "T9 the untouched run dir is removed"
assert_gone "$TS/race-ok" "T9 the untouched temp entry is removed"
assert_eq "$rc" "0" "T9 skips are not failures"

# --- T4: arguments -------------------------------------------------------------
echo "T4: arguments"
mkdir -p "$ENGINE/tmp"
for args in "--days" "--days=" "--days abc" "--root" "--root=" "--bogus" "--root $TMPROOT/nowhere" \
    "--temp-scratch" "--temp-scratch=" "--temp-scratch $TMPROOT/nowhere" "--temp-scratch $HOME" \
    "--temp-scratch $ENGINE/tmp" "--temp-only" "--temp-only --days 0 --temp-scratch $TS" \
    "--temp-only --wipe-builds --temp-scratch $TS" "--temp-id 1:2" "--temp-id 1:2 --temp-scratch $TS" \
    "--temp-only --temp-scratch $TS --temp-id" "--temp-only --temp-scratch $TS --temp-id=" \
    "--temp-only --temp-scratch $TS --temp-id 12" \
    "--temp-only --temp-scratch $TS --temp-scratch $TS --temp-id=1:2"; do
    # shellcheck disable=SC2086
    run_clean $args
    assert_eq "$rc" "2" "T4 '$args' is a usage error"
done
FLEET_CLEAN_NOW=soon run_clean
assert_eq "$rc" "2" "T4 a non-numeric FLEET_CLEAN_NOW is a usage error"
run_clean --temp-scratch "$HOME"
assert_contains "$out" "is not a temp dir" "T4 a dir not named tmp or temp is refused as a temp dir"
run_clean --temp-scratch "$ENGINE/tmp"
assert_contains "$out" "is inside the git checkout" "T4 a temp dir inside a checkout is refused"
run_clean --help
assert_eq "$rc" "0" "T4 --help exits 0"
assert_contains "$out" "fleet-clean [--days N]" "T4 --help prints the usage block"
for class in scratch-build old-log temp-scratch; do
    assert_contains "$out" "  $class " "T4 --help lists the $class class"
done
assert_absent "$out" "set -euo pipefail" "T4 --help stops at the header"

summarize "fleet-clean tests"
