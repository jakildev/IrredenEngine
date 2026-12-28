#!/usr/bin/env bash
# A header that a build generates after it compiled a file which would include it
# leaves that build without a record, and the next one brings the header in. A
# first build, in which every generated file is new, is recorded at once when each
# header came first
# (engine/tools/py/ir_build_record.py, publish). Runs real cmake, make and a C
# compiler.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

# shellcheck source=lib_hidden_edit_fixture.sh
source "$(dirname "$0")/lib_hidden_edit_fixture.sh"

# ir-build configures this tree itself. `late` and `twin` each generate a header
# of the same name, and `twin` does so well after `late` is compiled.
rm -r "$BUILD"
# shellcheck source=../../../engine/tools/lib/concurrency_helpers.sh
PRESET="$(source "$SCRIPT_DIR/engine/tools/lib/concurrency_helpers.sh"; ir_build_preset debug)"
cat > "$FIXTURE/CMakePresets.json" <<JSON_EOF
{"version": 3, "configurePresets": [{"name": "$PRESET", "generator": "$GENERATOR",
  "binaryDir": "\${sourceDir}/build"}]}
JSON_EOF
mkdir -p "$SOURCE/back" "$SOURCE/parked" "$FIXTURE/creations/twin"
cat > "$FIXTURE/make_twin.cmake" <<'CMAKE_EOF'
foreach(i RANGE 300)
    if(EXISTS "${AFTER}")
        file(WRITE "${OUT}" "#define MADE \"twin-made\"\n")
        return()
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.1)
endforeach()
message(FATAL_ERROR "the other target was never compiled")
CMAKE_EOF
cat > "$SOURCE/CMakeLists.txt" <<'CMAKE_EOF'
set(gen ${CMAKE_CURRENT_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${gen})
add_custom_command(OUTPUT ${gen}/made.h COMMAND ${CMAKE_COMMAND} -E echo
    "#define MADE \"late-made\"" > ${gen}/made.h VERBATIM)
add_executable(late main.c ${gen}/made.h)
target_include_directories(late PRIVATE ${gen} back)
add_custom_command(TARGET late POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy
    ${CMAKE_CURRENT_SOURCE_DIR}/beside.txt ${CMAKE_CURRENT_BINARY_DIR}/beside.txt)
CMAKE_EOF
cat > "$SOURCE/main.c" <<'C_EOF'
#include <stdio.h>
#include <made.h>
#include "configured.h"
#include <ruled.h>
int main(void) { puts(MADE); puts(CONFIGURED); puts(RULED); return 0; }
C_EOF
echo '#define CONFIGURED "back-configured"' > "$SOURCE/back/configured.h"
echo '#define RULED "back-ruled"' > "$SOURCE/back/ruled.h"
cat > "$FIXTURE/creations/twin/CMakeLists.txt" <<'CMAKE_EOF'
set(gen ${CMAKE_CURRENT_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${gen})
add_custom_command(OUTPUT ${gen}/made.h COMMAND ${CMAKE_COMMAND} -D OUT=${gen}/made.h
    -D AFTER=$<TARGET_FILE:late> -P ${PROJECT_SOURCE_DIR}/make_twin.cmake)
add_executable(twin twin.c ${gen}/made.h)
target_include_directories(twin PRIVATE ${gen})
CMAKE_EOF
cat > "$FIXTURE/creations/twin/twin.c" <<'C_EOF'
#include <stdio.h>
#include <made.h>
int main(void) { puts(MADE); return 0; }
C_EOF
echo "add_subdirectory(creations/twin)" >> "$FIXTURE/CMakeLists.txt"
echo '#define CONFIGURED "moved-configured"' > "$SOURCE/parked/configured.text"
touch -t 200101010000 "$SOURCE/parked/configured.text"
echo '#define RULED "front-ruled"' > "$SOURCE/parked/ruled.text"

check_twin() {
    python3 "$IR_BUILD_RECORD" check --build-dir "$BUILD" twin 2>&1 | tr -d '\r' || true
}

build zero "a first build that configures" --target late twin -- -j2
assert_eq "$(verdict)" "current" "a first build: late is recorded"
assert_contains "$(check_twin)" "twin: current" "a first build: twin is recorded"
assert_contains "$(late_holds)" "late-made" "a first build: late has its own header"
before="$(mtime "$BINARY/$OBJECT")"
build zero "the build after it" --target late twin
assert_eq "$(mtime "$BINARY/$OBJECT")" "$before" "the build after it compiles nothing"

rm -r "$BUILD"
build zero "a first build again" --target late
mv "$SOURCE/parked/configured.text" "$SOURCE/configured.h"
sleep 1.1
expect_held "an old header moved in after the first build" "moved-configured"
rm "$SOURCE/configured.h"
expect_held "and gone again" "back-configured"

# expect_late_header <label> <text>: this build generates the header, too late.
expect_late_header() {
    sleep 1.1
    build zero "$1" --target late
    if [[ "$(late_holds)" != *"$2"* ]]; then
        assert_contains "$(verdict)" "no completed build" "$1: not recorded without the header"
        assert_contains "$(cat "$BUILD_LOG")" "build the target again" "$1: and says what to do"
    fi
    expect_held "$1, the next build" "$2"
}
cat >> "$SOURCE/CMakeLists.txt" <<'CMAKE_EOF'
file(WRITE ${gen}/configured.h "#define CONFIGURED \"front-configured\"\n")
CMAKE_EOF
expect_late_header "a header written by the configure step" "front-configured"
cat >> "$SOURCE/CMakeLists.txt" <<'CMAKE_EOF'
add_custom_command(TARGET late POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_CURRENT_SOURCE_DIR}/parked/ruled.text ${gen}/ruled.h)
CMAKE_EOF
echo '// a reason to link again' >> "$SOURCE/main.c"
expect_late_header "a header written after the compile" "front-ruled"

# From here on the program asks for headers that no earlier compile found.
mkdir -p "$SOURCE/linked"
cat > "$SOURCE/main.c" <<'C_EOF'
#include <stdio.h>
#include <made.h>
#include "configured.h"
#include <ruled.h>
#include "asks.h"
#define HAS(name) __has_include(name)
#if HAS(<handed/on.h>)
#include <handed/on.h>
#else
#define HANDED "no-handed"
#endif
#include "computed.h"
#if __has_include(<through.h>)
#include <through.h>
#else
#define THROUGH "no-through"
#endif
int main(void) {
    puts(MADE); puts(CONFIGURED); puts(RULED);
    puts(ASKED); puts(HANDED); puts(NAMED_TEXT); puts(THROUGH);
    return 0;
}
C_EOF
cat > "$SOURCE/asks.h" <<'C_EOF'
#if defined(__has_include) && \
    __has_include(<asked.h>)
#include <asked.h>
#else
#define ASKED "no-asked"
#endif
C_EOF
echo '#define NAMED_TEXT "no-computed"' > "$SOURCE/computed.h"
cat >> "$SOURCE/CMakeLists.txt" <<'CMAKE_EOF'
target_compile_definitions(late PRIVATE "NAMED=<named.h>")
target_include_directories(late PRIVATE linked)
CMAKE_EOF
sleep 1.1
expect_held "a program that asks for headers nothing has written" "no-asked"
assert_contains "$(late_holds)" "no-handed" "it holds each fallback"

# expect_withheld <label> <text>: the build that writes the header after the
# compile is not recorded, and the next one brings the header in.
expect_withheld() {
    echo '// a reason to link again' >> "$SOURCE/main.c"
    sleep 1.1
    build zero "$1" --target late
    assert_contains "$(verdict)" "no completed build" "$1: not recorded"
    assert_contains "$(cat "$BUILD_LOG")" "build the target again" "$1: and says what to do"
    build zero "$1, the next build" --target late
    assert_eq "$(verdict)" "current" "$1, the next build: recorded"
    assert_contains "$(late_holds)" "$2" "$1, the next build: holds the header"
}
# write_after <command> <parked file> <header>: copies the header after each link.
write_after() {
    echo "add_custom_command(TARGET late POST_BUILD COMMAND \${CMAKE_COMMAND} -E $1" \
        "\${CMAKE_CURRENT_SOURCE_DIR}/parked/$2 \${gen}/$3)" >> "$SOURCE/CMakeLists.txt"
}
echo '#define ASKED "yes-asked"' > "$SOURCE/parked/asked.text"
echo '#define HANDED "yes-handed"' > "$SOURCE/parked/handed.text"
echo '#define NAMED_TEXT "yes-named"' > "$SOURCE/parked/named.text"
echo '#define THROUGH "yes-through"' > "$SOURCE/parked/through.text"
mkdir -p "$BINARY/gen/handed"
# `copy` writes its output at every link, so only its content settles.
write_after copy asked.text asked.h
expect_withheld "a header an included file asks for" "yes-asked"
write_after copy_if_different handed.text handed/on.h
expect_withheld "a header asked for through a macro" "yes-handed"

# The search finds it by a link from the source tree, not where it lies.
if ln -s "$BINARY/elsewhere/through.h" "$SOURCE/linked/through.h" 2>/dev/null &&
        [[ -L "$SOURCE/linked/through.h" ]]; then
    mkdir -p "$BINARY/elsewhere"
    write_after copy_if_different through.text ../elsewhere/through.h
    expect_withheld "a header that a link leads to" "yes-through"
fi

# The compile reads the header, and the same build then writes another content.
echo '#define ASKED "again-asked"' > "$SOURCE/parked/asked.text"
expect_withheld "a header written again after the compile" "again-asked"

# A copy that keeps an old time is no older for the compile that missed it.
rm "$BINARY/gen/asked.h"
sed -i.bak '/asked.text/d' "$SOURCE/CMakeLists.txt"
sleep 1.1
expect_held "the header is gone again" "no-asked"
touch -t 200101010000 "$SOURCE/parked/asked.text"
cat > "$SOURCE/keep_time.cmake" <<'CMAKE_EOF'
file(COPY "${IN}" DESTINATION "${OUT}.dir")
get_filename_component(name "${IN}" NAME)
file(RENAME "${OUT}.dir/${name}" "${OUT}")
CMAKE_EOF
cat >> "$SOURCE/CMakeLists.txt" <<'CMAKE_EOF'
add_custom_command(TARGET late POST_BUILD COMMAND ${CMAKE_COMMAND}
    -D IN=${CMAKE_CURRENT_SOURCE_DIR}/parked/asked.text -D OUT=${gen}/asked.h
    -P ${CMAKE_CURRENT_SOURCE_DIR}/keep_time.cmake)
CMAKE_EOF
expect_withheld "a header that keeps an old time" "again-asked"

# Last, as a computed name can be that of any file and so covers the cases above.
cat > "$SOURCE/computed.h" <<'C_EOF'
#if __has_include(NAMED)
#include NAMED
#else
#define NAMED_TEXT "no-named"
#endif
C_EOF
sleep 1.1
expect_held "a source that asks for a computed name" "no-named"
write_after copy_if_different named.text named.h
expect_withheld "a header asked for by a computed name" "yes-named"

# In a fresh tree all of them are missing at the compile, as in a clean build.
rm -r "$BUILD"
build zero "a first build that writes headers too late" --target late
assert_contains "$(verdict)" "no completed build" "a first build that writes headers too late: not recorded"
build zero "the second build" --target late
assert_eq "$(verdict)" "current" "the second build: recorded"
assert_contains "$(late_holds)" "again-asked" "the second build holds them"

summarize "ir-build generated file tests (real cmake)"
