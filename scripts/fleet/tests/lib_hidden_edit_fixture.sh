# A real CMake tree whose program prints what each of its inputs held when it
# was compiled, for the suites that hide edits from make. Sourced, never
# executed: the suite sets IR_BUILD and IR_BUILD_RECORD first.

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
source "$(dirname "${BASH_SOURCE[0]}")/lib_assert.sh"

FIXTURE="$(cd "$(mktemp -d)" && pwd -P)"
trap 'rm -rf "${FIXTURE:?}" "${IR_LOCK_ROOT%/locks}"' EXIT

# git-inited so ir_worktree_root resolves here.
git -C "$FIXTURE" init -q
SOURCE="$FIXTURE/creations/late"
BUILD="$FIXTURE/build"
BINARY="$BUILD/creations/late"
BUILD_LOG="$FIXTURE/build.log"
mkdir -p "$SOURCE/headers" "$SOURCE/old" "$SOURCE/with space" "$FIXTURE/creations/apart" \
    "$FIXTURE/creations/shared" "$FIXTURE/assets"
cat > "$FIXTURE/CMakeLists.txt" <<'CMAKE_EOF'
cmake_minimum_required(VERSION 3.20)
project(probe C)
file(WRITE "${CMAKE_BINARY_DIR}/other.c" "int main(void) { return 0; }\n")
add_executable(other "${CMAKE_BINARY_DIR}/other.c")
add_custom_target(broken COMMAND ${CMAKE_COMMAND} -E false)
include(assets/options.cmake)
include(creations/apart/CMakeLists.txt)
add_subdirectory(creations/shared)
add_subdirectory(creations/late)
CMAKE_EOF
cat > "$SOURCE/CMakeLists.txt" <<'CMAKE_EOF'
set(ROUND first-cmake)
add_custom_command(OUTPUT note.c DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/note.text
    COMMAND ${CMAKE_COMMAND} -D "IN=${CMAKE_CURRENT_SOURCE_DIR}/note.text" -D OUT=note.c
        -P ${CMAKE_CURRENT_SOURCE_DIR}/embed.cmake)
add_library(latelib STATIC lib.c)
# Its recipe names what it copies only from the source directory, and its rule not at all.
add_custom_command(OUTPUT placed.txt WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy placed.text ${CMAKE_CURRENT_BINARY_DIR}/placed.txt)
add_executable(late main.c note.c placed.txt)
target_include_directories(late PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/with space")
target_compile_definitions(late PRIVATE ROUND="${ROUND}" OPTION="${OPTION}"
    INCLUDED="${INCLUDED}")
target_link_libraries(late latelib shared)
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
#include "../apart/table.text"
extern const char *const note;
const char *from_lib(void);
int main(void) {
    puts("first-source"); puts(ROUND); puts(OPTION); puts(INCLUDED); puts(SHARED);
    puts(PLAIN); puts(VALUE);
    puts(FILE_LINK); puts(APART); puts(note); puts(from_lib());
    return 0;
}
C_EOF
echo 'set(OPTION first-option)' > "$FIXTURE/assets/options.cmake"
# Two ways for another creation's CMakeLists.txt to reach the program.
echo 'set(INCLUDED first-included)' > "$FIXTURE/creations/apart/CMakeLists.txt"
cat > "$FIXTURE/creations/shared/CMakeLists.txt" <<'CMAKE_EOF'
add_library(shared INTERFACE)
target_compile_definitions(shared INTERFACE SHARED="first-shared")
CMAKE_EOF
echo '#define PLAIN "first-plain"' > "$SOURCE/with space/plain header.h"
echo '#define VALUE "first-value"' > "$SOURCE/headers/value.h"
echo '#define VALUE "second-value"' > "$SOURCE/old/value.h"
echo '#define FILE_LINK "first-link"' > "$SOURCE/link_one.h"
echo '#define FILE_LINK "second-link"' > "$SOURCE/link_two.h"
echo 'const char *from_lib(void) { return "first-lib"; }' > "$SOURCE/lib.c"
# In another creation, and with a suffix that no list of code suffixes has.
echo '#define APART "first-apart"' > "$FIXTURE/creations/apart/table.text"
echo "first-note" > "$SOURCE/note.text"
echo "first-placed" > "$SOURCE/placed.text"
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

# What the built program and the files copied beside it hold.
late_holds() { "$EXE" | tr -d '\r'; cat "$BINARY/beside.txt" "$BINARY/placed.txt"; }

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
