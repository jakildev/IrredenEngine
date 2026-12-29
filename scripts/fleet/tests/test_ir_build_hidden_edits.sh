#!/usr/bin/env bash
# A build that ir-build records must have brought every earlier edit in, also
# one that make alone would miss (engine/tools/py/ir_build_record.py, begin).
# Runs real cmake, make and a C compiler, and compares what the built program
# prints with the sources.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

# shellcheck source=lib_hidden_edit_fixture.sh
source "$(dirname "$0")/lib_hidden_edit_fixture.sh"

round=0
for when in during second; do
    while IFS='|' read -r file output; do
        round=$(( round + 1 ))
        label="$file, $when"
        hide_edit "$file" "round$round-first" "$output" "$when"
        assert_contains "$(verdict)" "${file#../}" "$label: refused by name"
        expect_held "$label" "round$round-first"
    done <<ROWS_EOF
main.c|$OBJECT
with space/plain header.h|$OBJECT
lib.c|$LIB_OBJECT
note.text|note.c
beside.txt|$(basename "$EXE")
../apart/table.text|$OBJECT
placed.text|placed.txt
ROWS_EOF
    # CMake compares its own inputs with the file its last generate wrote.
    for file in CMakeLists.txt ../../assets/options.cmake ../apart/CMakeLists.txt \
        ../shared/CMakeLists.txt; do
        round=$(( round + 1 ))
        label="$file, $when"
        hide_edit "$file" "round$round-first" "../../CMakeFiles/cmake.check_cache" "$when"
        assert_contains "$(verdict)" "${file##*../}" "$label: refused by name"
        expect_held "$label" "round$round-first"
    done
done

# A creation that the target has nothing to do with stays out of its record.
mkdir "$FIXTURE/creations/unrelated"
echo 'int unrelated;' > "$FIXTURE/creations/unrelated/unrelated.c"
assert_eq "$(verdict)" "current" "an edit in an unrelated creation leaves the target current"

# What a recipe line copies, in each form that CMake and make give it.
assert_eq "$(python3 - "$(dirname "$IR_BUILD_RECORD")" <<'PY_EOF' | tr -d '\r'
import sys
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import ir_build_record as record

for line, expected in {
    "cmake -E copy a b out": "a b",
    "cmake -E copy_if_different a out && cmake -E touch c": "a",
    "cmake -E copy a out > log": "a",
    "cmake -E copy a out 2>log": "a",
    "cmake -E copy -t out a b": "a b",
    "cmake -E copy_directory_if_different dir out": "dir",
    "cmake -E copy 'one file' out": "one file",
    "cmake -E copy one\\ file out": "one file",
    'cmake -E copy "one $$file \\#1" out': "one $file #1",
    "cmake -E copy one\u00a0file out": "one\u00a0file",
    "cmake -E touch a out": "",
}.items():
    for start, here in {"": "top", "cd /else && ": "/else", 'cd "/else where" && ': "/else where"}.items():
        found = " ".join(str(path.relative_to(here)) for path in record._copied(f"\t{start}{line}", Path("top")))
        if found != expected:
            print(f"{start}{line}: {found!r}")
PY_EOF
)" "" "every copied file is read from its recipe line"

summarize "ir-build hidden edit tests (real cmake)"
