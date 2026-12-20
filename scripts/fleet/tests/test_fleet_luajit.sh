#!/usr/bin/env bash
# Tests for fleet-luajit: a PATH interpreter first, then the newest vendored
# one of the checkout the command runs in, then a one-line refusal.
#
# Hermetic: PATH holds only the tools the wrapper calls, so the host's own
# luajit and build trees are never reachable.

set -uo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"

TOOL="$SCRIPT_DIR/fleet-luajit"
if [[ ! -f "$TOOL" ]]; then
    echo "SKIP: $TOOL missing" >&2
    exit 3  # skip status — run_all.sh must not count this as a pass
fi

TMPROOT=$(mktemp -d "${TMPDIR:-/tmp}/fleet luajit.XXXXXX")
trap 'rm -rf -- "$TMPROOT"' EXIT
export HOME="$TMPROOT/home"
mkdir -p "$HOME"
unset GIT_DIR GIT_WORK_TREE GIT_COMMON_DIR GIT_INDEX_FILE

BASH_BIN=$(command -v bash)
TOOLS="$TMPROOT/tools"
mkdir -p "$TOOLS"
printf '#!%s\nexec "%s" "$@"\n' "$BASH_BIN" "$(command -v git)" > "$TOOLS/git"
chmod +x "$TOOLS/git"

VENDORED_REL=_deps/luajit_src-src/src

# make_stub <path> <name> [<exit status>] — prints its name and one
# bracketed line per argument, so lost quoting shows.
make_stub() {
    mkdir -p "$(dirname "$1")"
    printf '#!%s\necho "ran %s"\nfor a in "$@"; do echo "[$a]"; done\nexit %s\n' \
        "$BASH_BIN" "$2" "${3:-0}" > "$1"
    chmod +x "$1"
}

# run_tool <dir> <PATH> [args...] — sets OUT (both streams) and RC.
run_tool() {
    local dir="$1" path="$2"
    shift 2
    OUT=$(cd "$dir" && PATH="$path" "$BASH_BIN" "$TOOL" "$@" 2>&1)
    RC=$?
}

REPO="$TMPROOT/check out"
mkdir -p "$REPO/sub dir"
git init -q "$REPO"
OLD="$REPO/build/$VENDORED_REL/luajit"
NEW="$REPO/build-release/$VENDORED_REL/luajit"
make_stub "$OLD" old
make_stub "$NEW" new
touch -t 202601010000 "$OLD"
touch -t 202602010000 "$NEW"

PATH_DIR="$TMPROOT/path bin"
make_stub "$PATH_DIR/luajit" path 7

echo "T1: a luajit on PATH outranks the vendored ones"
run_tool "$REPO" "$PATH_DIR:$TOOLS" "a b.lua" --flag ""
assert_eq "$OUT" $'ran path\n[a b.lua]\n[--flag]\n[]' "PATH stub gets the exact arguments"
assert_eq "$RC" 7 "its exit status is the caller's"

echo "T2: without one, the newest vendored binary of the checkout runs"
run_tool "$REPO/sub dir" "$TOOLS" "a b.lua" --flag ""
assert_eq "$OUT" $'ran new\n[a b.lua]\n[--flag]\n[]' "newer build tree wins, from a subdirectory"
assert_eq "$RC" 0 "exits with the interpreter's status"
touch -t 202603010000 "$OLD"
run_tool "$REPO" "$TOOLS"
assert_eq "$OUT" "ran old" "swapping the mtimes swaps the choice, so age decides and not name order"

echo "T3: a newer file that is not executable is passed over"
touch -t 202604010000 "$NEW"
chmod -x "$NEW"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        echo "  SKIP: T3 — no execute bit on native Windows" >&2 ;;
    *)
        run_tool "$REPO" "$TOOLS"
        assert_eq "$OUT" "ran old" "the runnable one is used" ;;
esac

echo "T4: the .exe name is found"
WIN="$TMPROOT/win"
mkdir -p "$WIN"
git init -q "$WIN"
make_stub "$WIN/build/$VENDORED_REL/luajit.exe" exe
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        echo "  SKIP: T4 — a script named .exe cannot start on native Windows" >&2 ;;
    *)
        run_tool "$WIN" "$TOOLS"
        assert_eq "$OUT" "ran exe" "luajit.exe runs" ;;
esac

echo "T5: neither place has one"
EMPTY="$TMPROOT/empty"
mkdir -p "$EMPTY"
git init -q "$EMPTY"
run_tool "$EMPTY" "$TOOLS" x.lua
assert_eq "$RC" 2 "exits 2"
assert_eq "$(printf '%s\n' "$OUT" | wc -l | tr -d ' ')" 1 "prints exactly one line"
assert_contains "$OUT" "luajit on PATH" "names the PATH lookup"
assert_contains "$OUT" "build*/$VENDORED_REL/luajit under " "names the vendored pattern"
assert_contains "$OUT" "/empty" "names the checkout it searched"

echo "T6: outside a checkout"
run_tool "$TMPROOT" "$TOOLS" x.lua
assert_eq "$RC" 2 "exits 2"
assert_eq "$(printf '%s\n' "$OUT" | wc -l | tr -d ' ')" 1 "prints exactly one line"
assert_contains "$OUT" "not a Git checkout" "says why there is no build tree to look in"

summarize "fleet-luajit"
