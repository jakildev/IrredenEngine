#!/usr/bin/env bash
# Tests for cmake/prefab_header_expectation.sh, the compiler wrapper behind the
# prefab-header-compile target.
#
# The wrapper finds its source TU among the compile arguments. Windows
# makefiles spell that path with backslashes while CMake passes the dummy TU
# with forward slashes. Both spellings run on every host: the paths are relative
# to the scratch directory, and where a backslash is an ordinary filename
# character the fixture carries it in the file's name.

set -euo pipefail

REPO_ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
WRAPPER="$REPO_ROOT/cmake/prefab_header_expectation.sh"

if [[ ! -f "$WRAPPER" ]]; then
    echo "test setup: wrapper not found at $WRAPPER" >&2
    exit 1
fi

source "$(dirname "$0")/lib_assert.sh"

WORKDIR=$(mktemp -d)
trap 'rm -rf "$WORKDIR"' EXIT
cd "$WORKDIR"

TU_DIR=build/prefab-header-compile
mkdir -p "$TU_DIR"
DUMMY_TU="$TU_DIR/prefab_header_dummy.cpp"
HEADER_TU="$TU_DIR/0123abcd.cpp"
echo "namespace IRPrefabHeaderCompile {}" >"$DUMMY_TU"
echo "#include <irreden/example/example.hpp>" >"$HEADER_TU"

# Fails for a header TU and succeeds for the dummy, logging every source it is
# handed.
STUB=./stub-compiler
cat >"$STUB" <<'STUB_EOF'
#!/usr/bin/env bash
source_arg="${!#}"
printf '%s\n' "$source_arg" >>"$STUB_LOG"
[[ "$source_arg" == *prefab_header_dummy.cpp ]]
STUB_EOF
chmod +x "$STUB"
export STUB_LOG="$WORKDIR/stub.log"

backslash_path() {
    local spelled=${1//\//\\}
    [[ -e "$spelled" ]] || cp "$1" "$spelled"
    printf '%s\n' "$spelled"
}

run_wrapper() {
    : >"$STUB_LOG"
    rc=0
    output=$(bash "$WRAPPER" fail 1 "$DUMMY_TU" "$STUB" -c "$1" 2>&1) || rc=$?
}

for spelling in forward backslash; do
    source_tu=$HEADER_TU
    [[ "$spelling" == backslash ]] && source_tu=$(backslash_path "$HEADER_TU")

    run_wrapper "$source_tu"
    assert_eq "$rc" 0 "$spelling source path: wrapper exits 0"
    assert_contains "$output" \
        "Prefab baseline confirmed failing: engine/prefabs/irreden/example/example.hpp" \
        "$spelling source path: header identified"
    assert_eq "$(cat "$STUB_LOG")" "$source_tu"$'\n'"$DUMMY_TU" \
        "$spelling source path: compiles the TU, then the dummy in its place"
done

# The dummy TU sits in the same directory and is never the source, in either
# spelling.
run_wrapper "$(backslash_path "$DUMMY_TU")"
assert_eq "$rc" 2 "backslash dummy TU is not treated as a source TU"

summarize "prefab-header expectation wrapper tests"
