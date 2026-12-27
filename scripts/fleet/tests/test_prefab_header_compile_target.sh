#!/usr/bin/env bash
# Tests for the prefab-header-compile target: how
# irreden_add_quality_targets() (cmake/ir_quality_tools.cmake), the compiler
# wrapper and cmake/report_prefab_header_compile.cmake agree on a real compile.
#
# A throwaway project holds three small prefab headers and calls the real
# function. IRREDEN_PREFAB_HEADER_STRICT makes every compiler grade the way
# GCC does.

set -euo pipefail

# These paths go into generated CMake code, and native-Windows cmake does not
# open the MSYS `/c/...` spelling.
native_path() {
    if command -v cygpath >/dev/null 2>&1; then
        cygpath -m "$1"
    else
        printf '%s\n' "$1"
    fi
}

REPO_ROOT=$(native_path "$(cd "$(dirname "$0")/../../.." && pwd)")
for subject in cmake/ir_quality_tools.cmake cmake/prefab_header_expectation.sh; do
    if [[ ! -f "$REPO_ROOT/$subject" ]]; then
        echo "test setup: subject not found at $REPO_ROOT/$subject" >&2
        exit 1
    fi
done

source "$(dirname "$0")/lib_assert.sh"

WORKDIR=$(native_path "$(mktemp -d)")
trap 'rm -rf "$WORKDIR"' EXIT
export IRREDEN_PREFAB_HEADER_STRICT=1

PREFABS=engine/prefabs/irreden/example

# make_project <name> [baseline line...]: `broken.hpp` does not compile alone.
make_project() {
    PROJECT="$WORKDIR/$1"
    shift
    mkdir -p "$PROJECT/$PREFABS" "$PROJECT/cmake"
    cp "$REPO_ROOT/cmake/ir_quality_tools.cmake" \
       "$REPO_ROOT/cmake/prefab_header_expectation.sh" \
       "$REPO_ROOT/cmake/report_prefab_header_compile.cmake" "$PROJECT/cmake/"
    echo 'inline int exampleGood() { return 1; }' >"$PROJECT/$PREFABS/good.hpp"
    echo 'inline int exampleListed() { return 2; }' >"$PROJECT/$PREFABS/listed.hpp"
    echo 'inline Undeclared exampleBroken();' >"$PROJECT/$PREFABS/broken.hpp"
    write_baseline "$@"
    cat >"$PROJECT/CMakeLists.txt" <<'PROJECT_EOF'
cmake_minimum_required(VERSION 3.20)
project(prefab_header_target_test CXX)
add_library(IrredenEngine INTERFACE)
target_include_directories(IrredenEngine INTERFACE "${PROJECT_SOURCE_DIR}/engine/prefabs")
set(IRREDEN_ENABLE_QUALITY_TOOLS ON)
include("${PROJECT_SOURCE_DIR}/cmake/ir_quality_tools.cmake")
irreden_add_quality_targets()
PROJECT_EOF
    git -C "$PROJECT" init -q
}

write_baseline() {
    { echo '# fixture baseline'; printf '%s\n' "$@"; } \
        >"$PROJECT/cmake/prefab_header_compile_baseline.txt"
}

configure() {
    rc=0
    output=$(cmake -S "$PROJECT" -B "$PROJECT/build" 2>&1) || rc=$?
}

build() {
    rc=0
    output=$(cmake --build "$PROJECT/build" --target prefab-header-compile 2>&1) || rc=$?
}

# --- outgrown entries pass and are counted ------------------------------------
make_project outgrown "$PREFABS/broken.hpp" "$PREFABS/listed.hpp" "$PREFABS/gone.hpp"
configure
assert_eq "$rc" 0 "a listed header that was deleted does not stop configure"
assert_contains "$output" "$PREFABS/gone.hpp is not a tracked prefab header" \
    "configure names the deleted header"

STALE_TOTALS="Prefab header compile checked 3 header(s): 1 compiled, 1 GNU-baselined, 2 stale."
build
assert_eq "$rc" 0 "outgrown entries do not fail the target"
assert_contains "$output" "$PREFABS/listed.hpp now compiles" \
    "the wrapper names the header that compiles"
assert_contains "$output" "Stale prefab baseline entry: $PREFABS/listed.hpp (compiles)" \
    "the report names the header that compiles"
assert_contains "$output" \
    "Stale prefab baseline entry: $PREFABS/gone.hpp (not a tracked prefab header)" \
    "the report names the deleted header"
assert_contains "$output" "$STALE_TOTALS" "the closing line counts both"

build
assert_eq "$rc" 0 "a second build with nothing to compile passes"
assert_absent "$output" "now compiles" "the second build compiled nothing"
assert_contains "$output" "$STALE_TOTALS" "the second build reports the same count"

if report=$(printf '%s\n' "$output" | python3 -c '
import sys
sys.path.insert(0, sys.argv[1])
import tighten_prefab_header_baseline as subject
print(",".join(sorted(subject.stale_entries(sys.stdin.read()))))
' "$REPO_ROOT/scripts" 2>&1 | tr -d '\r'); then
    assert_eq "$report" "$PREFABS/gone.hpp,$PREFABS/listed.hpp" \
        "the tightening step reads both entries from the build output"
else
    bad "the tightening step reads both entries from the build output"
    echo "        $report"
fi

# The deleted lines leave a record behind in the reused build tree.
write_baseline "$PREFABS/broken.hpp"
build
assert_eq "$rc" 0 "the tightened baseline builds in the same tree"
assert_contains "$output" \
    "Prefab header compile checked 3 header(s): 2 compiled, 1 GNU-baselined, 0 stale." \
    "a record whose line was deleted is not counted"
assert_absent "$output" "Stale prefab baseline entry" "no entry is named once both lines are gone"

# --- an unlisted header that does not compile fails ---------------------------
# Under GCC the unlisted headers compile without the wrapper, so the compiler's
# own output is what names the header.
make_project regression
configure
build
if ((rc != 0)); then ok "an unlisted header that does not compile fails the target"
else bad "an unlisted header that does not compile fails the target"; fi
assert_contains "$output" "irreden/example/broken.hpp" "the failure names the header"
assert_absent "$output" "Prefab header compile checked" "a failed target prints no closing line"

# --- a duplicate line is malformed --------------------------------------------
make_project duplicate "$PREFABS/broken.hpp" "$PREFABS/broken.hpp"
configure
if ((rc != 0)); then ok "a duplicate baseline line stops configure"
else bad "a duplicate baseline line stops configure"; fi
assert_contains "$output" "Duplicate prefab-header baseline entry" \
    "the duplicate failure explains itself"

summarize "prefab-header-compile target tests"
