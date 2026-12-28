#!/usr/bin/env bash
# A new source file that a clean build would use reaches the executable, although
# no list of what the last compile read names it (engine/tools/py/ir_build_record.py,
# begin). Runs real cmake, make and a C compiler, and compares what the built
# program prints with the sources.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

# shellcheck source=lib_hidden_edit_fixture.sh
source "$(dirname "$0")/lib_hidden_edit_fixture.sh"

# `front` is searched before `back`, and `installed` lies outside the source tree.
INSTALLED="$(cd "$(mktemp -d)" && pwd -P)"
trap 'rm -rf "${FIXTURE:?}" "${IR_LOCK_ROOT%/locks}" "${INSTALLED:?}"' EXIT
PARKED="$FIXTURE/parked"
mkdir -p "$SOURCE/front" "$SOURCE/back/nested" "$SOURCE/globbed" "$PARKED" \
    "$INSTALLED/one" "$INSTALLED/two"
cat > "$SOURCE/CMakeLists.txt" <<CMAKE_EOF
file(GLOB globbed "\${CMAKE_CURRENT_SOURCE_DIR}/globbed/*.c")
add_executable(late main.c \${globbed})
target_include_directories(late PRIVATE front back)
target_include_directories(late SYSTEM PRIVATE "$INSTALLED/one" "$INSTALLED/two")
add_custom_command(TARGET late POST_BUILD COMMAND \${CMAKE_COMMAND} -E copy
    \${CMAKE_CURRENT_SOURCE_DIR}/beside.txt \${CMAKE_CURRENT_BINARY_DIR}/beside.txt)
CMAKE_EOF
cat > "$SOURCE/main.c" <<'C_EOF'
#include <stdio.h>
#include "beside.h"
#include <nested/item.h>
#include <linked.h>
#include <system.h>
#include <loose.h>
#include <retried.h>
#if __has_include("optional.h")
#include "optional.h"
#else
#define OPTIONAL "back-optional"
#endif
__attribute__((weak)) const char *globbed(void) { return "back-globbed"; }
int main(void) {
    puts(BESIDE); puts(ITEM); puts(LINKED); puts(SYSTEM); puts(LOOSE); puts(RETRIED);
    puts(OPTIONAL); puts(globbed());
    return 0;
}
C_EOF
echo '#define BESIDE "back-beside"' > "$SOURCE/back/beside.h"
echo '#define ITEM "back-item"' > "$SOURCE/back/nested/item.h"
echo '#define LINKED "back-linked"' > "$SOURCE/back/linked.h"
echo '#define LOOSE "back-loose"' > "$SOURCE/back/loose.h"
echo '#define RETRIED "back-retried"' > "$SOURCE/back/retried.h"
echo '#define SYSTEM "back-system"' > "$INSTALLED/two/system.h"
build zero "the tree under test" --target late
assert_contains "$(late_holds)" "back-globbed" "the program starts without the new files"

# Longer than a second, so that no case depends on how finely make tells times.
later() { sleep 1.1; }
# park <file> <text>: a file written long ago, elsewhere in the source tree.
park() {
    mkdir -p "$(dirname "$PARKED/$1")"
    echo "$2" > "$PARKED/$1"
    touch -t 200101010000 "$PARKED/$1"
}

later
echo '#define BESIDE "front-beside"' > "$SOURCE/beside.h"
assert_contains "$(verdict)" "beside.h" "a header beside the source: refused by name"
expect_held "a header beside the source" "front-beside"

park loose.txt '#define LOOSE "front-loose"'
build zero "with a parked file" --target late
later
mv "$PARKED/loose.txt" "$SOURCE/front/loose.h"
expect_held "an old file moved to an earlier directory" "front-loose"

park box/item.h '#define ITEM "front-item"'
build zero "with a parked directory" --target late
later
mv "$PARKED/box" "$SOURCE/front/nested"
expect_held "an old directory moved to an earlier directory" "front-item"

if [[ -L "$SOURCE/file_link.h" ]]; then
    rm -r "$SOURCE/front/nested"
    expect_held "the directory is gone again" "back-item"
    park pool/item.h '#define ITEM "linked-item"'
    mkdir "$PARKED/empty"
    ln -s "$PARKED/empty" "$SOURCE/front/nested"
    build zero "with a link to an empty directory" --target late
    later
    ln -sfn "$PARKED/pool" "$SOURCE/front/nested"
    expect_held "a directory link that leads elsewhere" "linked-item"

    ln -s "$INSTALLED/later.h" "$SOURCE/front/linked.h"
    build zero "with a link to nothing" --target late
    later
    echo '#define LINKED "front-linked"' > "$INSTALLED/later.h"
    touch -t 200101010000 "$INSTALLED/later.h"
    expect_held "a link that led to nothing" "front-linked"
fi

later
echo '#define OPTIONAL "front-optional"' > "$SOURCE/front/optional.h"
expect_held "a header the source only asked for" "front-optional"

later
echo '#define SYSTEM "front-system"' > "$INSTALLED/one/system.h"
touch -t 200101010000 "$INSTALLED/one/system.h"
expect_held "an old header installed outside the source tree" "front-system"

later
echo 'const char *globbed(void) { return "front-globbed"; }' > "$SOURCE/globbed/more.c"
expect_held "a source that CMake lists by a glob" "front-globbed"

later
echo '#define RETRIED "front-retried"' > "$SOURCE/front/retried.h"
build nonzero "a build that fails" --target broken
expect_held "a new header, then a failed build" "front-retried"

later
before="$(mtime "$EXE") $(mtime "$BINARY/$OBJECT")"
echo '#define UNUSED' > "$SOURCE/front/unused.h"
assert_contains "$(verdict)" "unused.h" "a header nothing includes: refused by name"
build zero "a header nothing includes" --target late
assert_eq "$(verdict)" "current" "a header nothing includes: the build is accepted"
assert_eq "$(mtime "$EXE") $(mtime "$BINARY/$OBJECT")" "$before" \
    "a header nothing includes: nothing is compiled or linked"

summarize "ir-build new file tests (real cmake)"
