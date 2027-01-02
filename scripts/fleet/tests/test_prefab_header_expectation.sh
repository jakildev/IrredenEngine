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

# Logs every source it is handed. The dummy compiles; a header TU prints a line
# and exits STUB_HEADER_RC.
STUB=./stub-compiler
cat >"$STUB" <<'STUB_EOF'
#!/usr/bin/env bash
source_arg="${!#}"
printf '%s\n' "$source_arg" >>"$STUB_LOG"
[[ "$source_arg" == *prefab_header_dummy.cpp ]] && exit 0
echo "stub compiler output"
exit "$STUB_HEADER_RC"
STUB_EOF
chmod +x "$STUB"
export STUB_LOG="$WORKDIR/stub.log"
export STUB_HEADER_RC=1

backslash_path() {
    local spelled=${1//\//\\}
    [[ -e "$spelled" ]] || cp "$1" "$spelled"
    printf '%s\n' "$spelled"
}

run_wrapper() {
    local source_tu=$1 mode=${2:-fail} strict=${3:-1}
    : >"$STUB_LOG"
    rc=0
    output=$(bash "$WRAPPER" "$mode" "$strict" "$DUMMY_TU" 0 "$STUB" -c "$source_tu" 2>&1) || rc=$?
}

record_state() {
    if [[ -e "$TU_DIR/0123abcd.stale" ]]; then echo present; else echo absent; fi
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

# --- a baselined header that compiles is an improvement -----------------------
for spelling in forward backslash; do
    source_tu=$HEADER_TU
    [[ "$spelling" == backslash ]] && source_tu=$(backslash_path "$HEADER_TU")
    rm -f "$TU_DIR/0123abcd.stale"
    STUB_HEADER_RC=0 run_wrapper "$source_tu"
    assert_eq "$rc" 0 "$spelling source path: a baselined header that compiles exits 0"
    assert_eq "$output" \
        "engine/prefabs/irreden/example/example.hpp now compiles; master tightening will delete its line from cmake/prefab_header_compile_baseline.txt." \
        "$spelling source path: one line names the header and its baseline file"
    assert_eq "$(record_state)" present "$spelling source path: the stale entry is recorded"
done

run_wrapper "$HEADER_TU"
assert_eq "$rc" 0 "a header that fails again is confirmed"
assert_eq "$(record_state)" absent "a header that fails again clears its record"

STUB_HEADER_RC=0 run_wrapper "$HEADER_TU" fail 0
assert_eq "$rc" 0 "non-GNU: a baselined header that compiles exits 0"
assert_contains "$output" "baseline differs on this non-GNU compiler" \
    "non-GNU: the difference is a warning"
assert_eq "$(record_state)" absent "non-GNU: no stale entry is recorded"

# --- an unlisted header that stops compiling is a regression ------------------
STUB_HEADER_RC=3 run_wrapper "$HEADER_TU" pass
assert_eq "$rc" 3 "pass mode: a compile failure exits with the compiler's status"
assert_contains "$output" "stub compiler output" \
    "pass mode: a compile failure prints the compiler's output"
assert_eq "$(cat "$STUB_LOG")" "$HEADER_TU" "pass mode: the dummy does not stand in"

STUB_HEADER_RC=0 run_wrapper "$HEADER_TU" pass
assert_eq "$rc" 0 "pass mode: a header that compiles exits 0"
assert_eq "$(record_state)" absent "pass mode: a header that compiles records nothing"

cat >launch <<'EOF'
#!/usr/bin/env bash
echo "$1" >>"$STUB_LOG"
shift
exec "$@"
EOF
chmod +x launch
: >"$STUB_LOG"
IRREDEN_PREFAB_HEADER_STRICT=0 bash "$WRAPPER" pass 0 "$DUMMY_TU" 2 ./launch setting \
    "$STUB" -c "$HEADER_TU"
assert_eq "$(cat "$STUB_LOG")" "setting"$'\n'"$HEADER_TU"$'\n'"$DUMMY_TU" \
    "pass mode: the launcher sees the real compile and the compiler alone sees the dummy"

summarize "prefab-header expectation wrapper tests"
