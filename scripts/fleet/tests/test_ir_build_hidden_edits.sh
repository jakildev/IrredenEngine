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
        assert_contains "$(verdict)" "$file" "$label: refused by name"
        expect_held "$label" "round$round-first"
    done <<ROWS_EOF
main.c|$OBJECT
with space/plain header.h|$OBJECT
lib.c|$LIB_OBJECT
note.text|note.c
beside.txt|$(basename "$EXE")
ROWS_EOF
    # CMake compares its own inputs with the file its last generate wrote.
    round=$(( round + 1 ))
    hide_edit CMakeLists.txt "round$round-first" "../../CMakeFiles/cmake.check_cache" "$when"
    expect_held "CMakeLists.txt, $when" "round$round-first"
done

summarize "ir-build hidden edit tests (real cmake)"
