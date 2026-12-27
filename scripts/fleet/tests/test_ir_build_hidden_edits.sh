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

for subject in "$IR_BUILD" "$IR_BUILD_RECORD"; do
    if [[ ! -f "$subject" ]]; then
        echo "SKIP: $subject not found" >&2
        exit 3
    fi
done

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) GENERATOR="MinGW Makefiles"; BUILD_TOOL="mingw32-make"; COMPILER="gcc" ;;
    *)                    GENERATOR="Unix Makefiles";  BUILD_TOOL="make";         COMPILER="cc" ;;
esac
for tool in cmake "$BUILD_TOOL" "$COMPILER"; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "SKIP: $tool not on PATH" >&2
        exit 3
    fi
done

# Keeps the wrappers' lock files away from the host's live ones.
IR_LOCK_ROOT="$(mktemp -d)/locks"
export IR_LOCK_ROOT
unset IRREDEN_BUILD_DIR MAKEFLAGS GNUMAKEFLAGS

# shellcheck source=lib_assert.sh
source "$(dirname "$0")/lib_assert.sh"

FIXTURE="$(cd "$(mktemp -d)" && pwd -P)"
trap 'rm -rf "${FIXTURE:?}" "${IR_LOCK_ROOT%/locks}"' EXIT

# git-inited so ir_worktree_root resolves here.
git -C "$FIXTURE" init -q
SOURCE="$FIXTURE/creations/late"
BUILD="$FIXTURE/build"
BINARY="$BUILD/creations/late"
BUILD_LOG="$FIXTURE/build.log"
mkdir -p "$SOURCE/headers" "$SOURCE/old" "$SOURCE/with space"
cat > "$FIXTURE/CMakeLists.txt" <<'CMAKE_EOF'
cmake_minimum_required(VERSION 3.20)
project(probe C)
file(WRITE "${CMAKE_BINARY_DIR}/other.c" "int main(void) { return 0; }\n")
add_executable(other "${CMAKE_BINARY_DIR}/other.c")
add_custom_target(broken COMMAND ${CMAKE_COMMAND} -E false)
add_subdirectory(creations/late)
CMAKE_EOF
cat > "$SOURCE/CMakeLists.txt" <<'CMAKE_EOF'
set(ROUND first-cmake)
add_custom_command(OUTPUT note.c DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/note.text
    COMMAND ${CMAKE_COMMAND} -D "IN=${CMAKE_CURRENT_SOURCE_DIR}/note.text" -D OUT=note.c
        -P ${CMAKE_CURRENT_SOURCE_DIR}/embed.cmake)
add_library(latelib STATIC lib.c)
add_executable(late main.c note.c)
target_include_directories(late PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/with space")
target_compile_definitions(late PRIVATE ROUND="${ROUND}")
target_link_libraries(late latelib)
add_custom_command(TARGET late POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy
    ${CMAKE_CURRENT_SOURCE_DIR}/beside.txt ${CMAKE_CURRENT_BINARY_DIR}/beside.txt)
CMAKE_EOF
cat > "$SOURCE/embed.cmake" <<'CMAKE_EOF'
file(READ "${IN}" text)
string(STRIP "${text}" text)
file(WRITE "${OUT}" "const char *const note = \"${text}\";\n")
CMAKE_EOF
cat > "$SOURCE/main.c" <<'C_EOF'
#include <stdio.h>
#include "plain header.h"
#include "headers/value.h"
#include "file_link.h"
extern const char *const note;
const char *from_lib(void);
int main(void) {
    puts("first-source"); puts(ROUND); puts(PLAIN); puts(VALUE);
    puts(FILE_LINK); puts(note); puts(from_lib());
    return 0;
}
C_EOF
echo '#define PLAIN "first-plain"' > "$SOURCE/with space/plain header.h"
echo '#define VALUE "first-value"' > "$SOURCE/headers/value.h"
echo '#define VALUE "second-value"' > "$SOURCE/old/value.h"
echo '#define FILE_LINK "first-link"' > "$SOURCE/link_one.h"
echo '#define FILE_LINK "second-link"' > "$SOURCE/link_two.h"
echo 'const char *from_lib(void) { return "first-lib"; }' > "$SOURCE/lib.c"
echo "first-note" > "$SOURCE/note.text"
echo "first-beside" > "$SOURCE/beside.txt"
touch -t 200101010000 "$SOURCE/old/value.h" "$SOURCE/link_two.h"
ln -s "$SOURCE/link_one.h" "$SOURCE/file_link.h"

rc=0
cmake -S "$FIXTURE" -B "$BUILD" -G "$GENERATOR" >"$FIXTURE/configure.log" 2>&1 || rc=$?
assert_eq "$rc" "0" "fixture configures"

# build <zero|nonzero> <label> <ir-build args...>
build() {
    local expected="$1" label="$2" status=zero
    shift 2
    (cd "$FIXTURE" && "$IR_BUILD" "$@") >"$BUILD_LOG" 2>&1 || status=nonzero
    assert_eq "$status" "$expected" "$label: ir-build exit status"
}

# "current", or why the check refuses the target.
verdict() {
    local out
    if out="$(python3 "$IR_BUILD_RECORD" check --build-dir "$BUILD" late 2>&1 | tr -d '\r')"; then
        echo "current"
    else
        echo "$out"
    fi
}

mtime() {
    python3 -c 'import os,sys; print(os.stat(sys.argv[1]).st_mtime_ns)' "$1" | tr -d '\r'
}

build zero "first build" --target late
EXE="$BINARY/late"
[[ -f "$EXE" ]] || EXE="$EXE.exe"
OBJECT="CMakeFiles/late.dir/main.c.o"
[[ -f "$BINARY/$OBJECT" ]] || OBJECT="${OBJECT}bj"
LIB_OBJECT="CMakeFiles/latelib.dir/lib.c.${OBJECT##*.}"

# What the built program and the file its link step copies hold.
late_holds() { "$EXE" | tr -d '\r'; cat "$BINARY/beside.txt"; }

# hide_edit <file> <text> <output> <during|second>: puts the text before
# "first" and gives the file a time at which make can take it for older than the
# output: after the build started and before the output was written, as an edit
# during the compile leaves it, or later in the second of that write.
#
# The output is written first by a build of its own: any later build start
# would notice a time from before it.
hide_edit() {
    touch "$SOURCE/$1"
    build zero "$1 written again" --target late
    move_edit "$@"
}
move_edit() {
    python3 - "$SOURCE/$1" "$2" "$BINARY/$3" "$4" "$BUILD/.ir-build/generation" <<'PY_EOF'
import os
import re
import sys

path, text, output, when, start = sys.argv[1:]
with open(path, encoding="utf-8") as stream:
    old = stream.read()
with open(path, "w", encoding="utf-8") as stream:
    stream.write(re.sub(r"(round\d+-)?first", text, old))
written = os.stat(output).st_mtime_ns
second_end = (written // 10**9 + 1) * 10**9
moment = {"during": (os.stat(start).st_mtime_ns + written) // 2,
          "second": (written + second_end) // 2}[when]
os.utime(path, ns=(moment, moment))
PY_EOF
}

# expect_held <label> <text>: the next build brings the text in, and settles.
expect_held() {
    local before
    build zero "$1" --target late
    assert_eq "$(verdict)" "current" "$1: the build is accepted"
    assert_contains "$(late_holds)" "$2" "$1: and holds the edit"
    before="$(mtime "$EXE")"
    build zero "$1, again" --target late
    assert_eq "$(mtime "$EXE")" "$before" "$1: a second build has nothing to do"
}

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

# after <what> <command...>: an edit is hidden, something else happens to the
# tree, and the next build still brings the edit in.
after() {
    local label="a hidden edit, then $1"
    shift
    round=$(( round + 1 ))
    hide_edit "with space/plain header.h" "round$round-first" "$OBJECT" during
    "$@"
    expect_held "$label" "round$round-first"
}
fail_build() {
    build nonzero "broken" --target broken
}
build_other() { build zero "other" --target other; }
STUBS="$FIXTURE/stubs"
mkdir -p "$STUBS"
printf '#!/usr/bin/env bash\nexit 1\n' > "$STUBS/python3"
chmod +x "$STUBS/python3"
build_without_python() { PATH="$STUBS:$PATH" build zero "no python" --target other; }
interrupt_begin() {
    python3 - "$(dirname "$IR_BUILD_RECORD")" "$BUILD" <<'PY_EOF' || bad "nothing was interrupted"
import sys
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import ir_build_record as record


def stop(_):
    raise KeyboardInterrupt


record._make_old = stop
try:
    record.begin(Path(sys.argv[2]).resolve())
except KeyboardInterrupt:
    sys.exit(0)
sys.exit(1)
PY_EOF
}
drop_depfile() { rm "$BINARY/$OBJECT.d"; }
after "a failed build" fail_build
after "a build of another target" build_other
after "a build that could not start a record" build_without_python
after "a start that was interrupted" interrupt_begin
after "the list of its headers is lost" drop_depfile

# An edit during a build ir-build did not start.
round=$(( round + 1 ))
echo "// touched" >> "$SOURCE/main.c"
cmake --build "$BUILD" --target late >"$BUILD_LOG" 2>&1 || bad "the raw build failed"
move_edit main.c "round$round-first" "$OBJECT" second
expect_held "an edit during a raw build" "round$round-first"

# An output dated in the future would hide every edit until then.
round=$(( round + 1 ))
sed "s/round[0-9]*-first/round$round-first/" "$SOURCE/main.c" > "$SOURCE/main.new"
cat "$SOURCE/main.new" > "$SOURCE/main.c"
python3 -c 'import os, sys, time; os.utime(sys.argv[1], (time.time() + 9000,) * 2)' \
    "$BINARY/$OBJECT"
expect_held "an object dated in the future" "round$round-first"

# Otherwise an object remade in the second of the last link would not relink.
assert_eq "$(python3 - "$(dirname "$IR_BUILD_RECORD")" "$BUILD" "$EXE" <<'PY_EOF' | tr -d '\r'
import os
import sys
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import ir_build_record as record

os.utime(sys.argv[3])
linked = os.stat(sys.argv[3]).st_mtime_ns
print(record.begin(Path(sys.argv[2]).resolve()) // 10**9 > linked // 10**9)
PY_EOF
)" "True" "a build starts in a later second than the last link"
build zero "after it" --target late

if [[ -L "$SOURCE/file_link.h" ]]; then
    ln -sfn "$SOURCE/link_two.h" "$SOURCE/file_link.h"
    assert_contains "$(verdict)" "file_link.h" "a link moved to an older file: refused by name"
    expect_held "a link moved to an older file" "second-link"

    # As a switch to a branch without the target and back.
    cp "$FIXTURE/CMakeLists.txt" "$FIXTURE/CMakeLists.saved"
    grep -v late "$FIXTURE/CMakeLists.saved" > "$FIXTURE/CMakeLists.txt"
    build zero "the target is gone" --target other
    rm "$SOURCE/headers/value.h"
    rmdir "$SOURCE/headers"
    ln -s "$SOURCE/old" "$SOURCE/headers"
    build zero "the target is still gone" --target other
    cp "$FIXTURE/CMakeLists.saved" "$FIXTURE/CMakeLists.txt"
    expect_held "a directory replaced by a link while the target is gone" "second-value"
fi

summarize "ir-build hidden edit tests (real cmake)"
