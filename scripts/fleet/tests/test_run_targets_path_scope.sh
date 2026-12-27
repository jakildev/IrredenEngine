#!/usr/bin/env bash
# Tests for fleet-run-targets' Windows /c/… vs C:/… path-scope match.
#
# On native Windows the engine root comes from `git rev-parse --show-toplevel`
# (drive spelling: C:/Users/<account>) while the scope is an MSYS2 shell's $PWD
# (POSIX drive spelling: /c/Users/<account>). resolve_scope compares them with
# a bash `case` string match, so the same directory in two spellings fails containment and
# falls back to a whole-tree scan that finds no executables, unless both are
# canonicalized first.
#
# canonicalize_path_spelling (fleet-common.sh) normalizes both spellings to one
# canonical form before the compare. These tests pin that helper against literal
# path strings — reproducing the exact Windows scenario deterministically on any
# host — plus a containment simulation mirroring resolve_scope's case block.
#
# T5 runs fleet-run-targets itself against a checkout under `mktemp -d`. On
# native Windows that directory sits under an MSYS mount point, where the two
# spellings differ by more than the drive letter (/tmp/x, C:/msys64/tmp/x).

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/.." && pwd)
source "$(dirname "$0")/lib_preflight.sh"
# shellcheck source=../fleet-common.sh
source "$SCRIPT_DIR/fleet-common.sh"

PASS=0
FAIL=0

assert_eq() {
    local actual="$1" expected="$2" msg="$3"
    if [[ "$actual" == "$expected" ]]; then
        PASS=$((PASS + 1))
        echo "  ok: $msg"
    else
        FAIL=$((FAIL + 1))
        echo "  FAIL: $msg"
        echo "        expected: $expected"
        echo "        actual:   $actual"
    fi
}

# Mirror of resolve_scope's containment case block (fleet-run-targets), operating
# on already-canonicalized root/build/scope. Prints the derived scope-relative
# path, or the literal "OUTSIDE" sentinel when the scope escapes the tree.
scope_rel() {
    local root build scope
    root=$(canonicalize_path_spelling "$1")
    build=$(canonicalize_path_spelling "$2")
    scope=$(canonicalize_path_spelling "$3")
    case "$scope" in
        "$build"/*) printf '%s' "${scope#"$build"/}" ;;
        "$build")   printf '' ;;
        "$root"/*)  printf '%s' "${scope#"$root"/}" ;;
        "$root")    printf '' ;;
        *)          printf 'OUTSIDE' ;;
    esac
}

WT_WIN='C:/Users/<account>/src/IrredenEngine/.claude/worktrees/opus-architect'
WT_MSYS='/c/Users/<account>/src/IrredenEngine/.claude/worktrees/opus-architect'
CANON='/c/Users/<account>/src/IrredenEngine/.claude/worktrees/opus-architect'

echo "T1: MSYS2 /c/… and Windows C:/… of the same dir canonicalize equal"
assert_eq "$(canonicalize_path_spelling "$WT_WIN")"  "$CANON" "C:/…  -> /c/…"
assert_eq "$(canonicalize_path_spelling "$WT_MSYS")" "$CANON" "/c/… -> /c/… (unchanged)"
assert_eq "$(canonicalize_path_spelling "$WT_WIN")" \
          "$(canonicalize_path_spelling "$WT_MSYS")" "both spellings compare equal"

echo "T2: backslashes, drive-letter case, and bare drive"
assert_eq "$(canonicalize_path_spelling 'c:\Users\<account>\wt')" "/c/Users/<account>/wt" "backslash + lowercase drive"
assert_eq "$(canonicalize_path_spelling 'C:\Users\<account>')"    "/c/Users/<account>"    "backslash + uppercase drive"
assert_eq "$(canonicalize_path_spelling 'C:')"            "/c"           "bare drive C: -> /c"
assert_eq "$(canonicalize_path_spelling '/C/Users/<account>')"    "/c/Users/<account>"   "uppercase POSIX drive -> lowercase"

echo "T3: real POSIX paths are returned unchanged"
assert_eq "$(canonicalize_path_spelling '/Users/<account>/src/IrredenEngine')" \
          "/Users/<account>/src/IrredenEngine" "macOS home path unchanged"
assert_eq "$(canonicalize_path_spelling '/home/<account>/wt')" "/home/<account>/wt" "linux path unchanged"
assert_eq "$(canonicalize_path_spelling '/opt/homebrew/bin')" "/opt/homebrew/bin" "multi-char top dir unchanged"
assert_eq "$(canonicalize_path_spelling '/e/data')" "/e/data" "lowercase single-letter top dir unchanged (not a drive)"

echo "T4: resolve_scope containment matches across mixed root/scope spellings"
ROOT_WIN='C:/Users/<account>/src/IrredenEngine'
SCOPE_MSYS='/c/Users/<account>/src/IrredenEngine/creations/demos/shape_debug'
assert_eq "$(scope_rel "$ROOT_WIN" "$ROOT_WIN/build" "$SCOPE_MSYS")" \
          "creations/demos/shape_debug" "win root + msys scope -> relative subpath (was OUTSIDE)"
# reverse spelling (defensive symmetry): msys root + win scope
assert_eq "$(scope_rel '/c/Users/<account>/src/IrredenEngine' '/c/Users/<account>/src/IrredenEngine/build' \
                        'C:/Users/<account>/src/IrredenEngine/creations/demos/shape_debug')" \
          "creations/demos/shape_debug" "msys root + win scope -> relative subpath"
# scope inside the build tree wins over the root branch
assert_eq "$(scope_rel "$ROOT_WIN" "$ROOT_WIN/build" "$ROOT_WIN/build/creations")" \
          "creations" "scope under build tree -> build-relative subpath"
# a genuinely outside scope still reports OUTSIDE
assert_eq "$(scope_rel "$ROOT_WIN" "$ROOT_WIN/build" 'C:/somewhere/else')" \
          "OUTSIDE" "unrelated scope still detected as outside"
# POSIX-only hosts: root == scope collapses to empty rel (whole-tree scan)
assert_eq "$(scope_rel '/Users/<account>/IrredenEngine' '/Users/<account>/IrredenEngine/build' \
                        '/Users/<account>/IrredenEngine')" \
          "" "posix root == scope -> whole tree"

echo "T5: a scope under an MSYS mount point is matched in either spelling"
TMPROOT=""
cleanup() { [[ -n "$TMPROOT" && -d "$TMPROOT" ]] && rm -rf "$TMPROOT"; }
trap cleanup EXIT
TMPROOT=$(cd "$(mktemp -d)" && pwd -P)
TREE="$TMPROOT/tree"
mkdir -p "$TREE/build/creations/demo" "$TREE/creations/demo" "$TMPROOT/elsewhere"
git -C "$TREE" init -q
: > "$TREE/CMakePresets.json"

# The drive spelling git prints; the same string on hosts with one spelling.
native() {
    if command -v cygpath >/dev/null 2>&1; then cygpath -am "$1"; else printf '%s' "$1"; fi
}

# scope_message <build-dir> <scope> — what fleet-run-targets says about a tree
# with nothing built: the scope it derived, or that the scope is outside.
scope_message() {
    (cd "$TREE" && env -u IRREDEN_SCOPE_ALL -u IRREDEN_BUILD_DIR \
        bash "$SCRIPT_DIR/fleet-run-targets" --plain --build-dir "$1" --scope "$2" 2>&1 | head -1)
}

IN_SCOPE="fleet-run-targets: no built executables under creations/demo."
assert_eq "$(scope_message "$(native "$TREE/build")" "$TREE/build/creations/demo")" \
          "$IN_SCOPE" "native build dir + shell scope inside it"
assert_eq "$(scope_message "$TREE/build" "$(native "$TREE/build/creations/demo")")" \
          "$IN_SCOPE" "shell build dir + native scope inside it"
assert_eq "$(scope_message "$(native "$TREE/build")" "$TREE/creations/demo")" \
          "$IN_SCOPE" "git's checkout root + shell scope inside it"
case "$(scope_message "$TREE/build" "$TMPROOT/elsewhere")" in
    *" is outside "*) outside=yes ;;
    *) outside=no ;;
esac
assert_eq "$outside" "yes" "a sibling of the checkout is still outside"

echo
echo "passed: $PASS  failed: $FAIL"
[[ "$FAIL" -eq 0 ]]
