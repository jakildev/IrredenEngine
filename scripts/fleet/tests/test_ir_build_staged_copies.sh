#!/usr/bin/env bash
# A program is recorded only with what the build staged for it as it is now, in whatever
# order the build ran its targets (engine/tools/py/ir_build_record.py, _Copied and
# _flaws). Runs real cmake, make and a C compiler.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

# shellcheck source=lib_hidden_edit_fixture.sh
source "$(dirname "$0")/lib_hidden_edit_fixture.sh"

case "$(uname -s)" in
    Darwin) MAP=-map ;;
    *)      MAP=-Map ;;
esac

# writer writes a map, and each other program stages it its own way as staged/map.txt in its
# own creation. No program depends on writer unless it says so.
cd "$FIXTURE"
rm -r "$BUILD"
echo "add_subdirectory(creations/writer)" >> CMakeLists.txt
mkdir -p creations/writer "$BUILD/creations/writer/out"
round() {
    echo "int $1_marker(void) { return 0; } int main(void) { return $1_marker(); }" \
        > creations/writer/writer.c
}
round first
cat > creations/writer/CMakeLists.txt <<CMAKE_EOF
add_executable(writer writer.c)
target_link_options(writer PRIVATE "-Wl,$MAP,\${CMAKE_CURRENT_BINARY_DIR}/out/map.txt")
# writer is current without this copy, as building it again would not renew that.
add_executable(copier writer.c)
add_custom_command(TARGET copier POST_BUILD
    COMMAND \${CMAKE_COMMAND} -E copy out/map.txt copied.txt)
CMAKE_EOF

PROGRAMS=()
# program <name>: the creation of one program; its staging comes on stdin.
program() {
    PROGRAMS+=("$1")
    mkdir -p "creations/$1" "$BUILD/creations/$1/staged"
    echo "add_subdirectory(creations/$1)" >> CMakeLists.txt
    echo "int main(void) { return 0; }" > "creations/$1/main.c"
    {
        echo 'set(copy ${CMAKE_COMMAND} -E copy)'
        echo 'set(from "${CMAKE_BINARY_DIR}/creations/writer/out")'
        echo "add_executable($1 main.c)"
        cat
    } > "creations/$1/CMakeLists.txt"
}
program declared <<'CMAKE_EOF'
add_custom_command(OUTPUT staged/map.txt DEPENDS "${from}/map.txt"
    COMMAND ${copy} "${from}/map.txt" staged/map.txt)
add_custom_target(declared_stage DEPENDS staged/map.txt)
add_dependencies(declared declared_stage)
CMAKE_EOF
program undeclared <<'CMAKE_EOF'
add_custom_command(OUTPUT staged/map.txt COMMAND ${copy} "${from}/map.txt" staged/map.txt)
add_custom_target(undeclared_stage DEPENDS staged/map.txt)
add_dependencies(undeclared undeclared_stage)
CMAKE_EOF
program directory <<'CMAKE_EOF'
add_custom_target(directory_stage COMMAND ${copy}_directory "${from}" staged)
add_dependencies(directory directory_stage)
# Changes the directory after the copy, but not the copy.
add_custom_target(directory_later COMMAND ${CMAKE_COMMAND} -E rm -f staged/later.txt
    COMMAND ${CMAKE_COMMAND} -E touch staged/later.txt)
CMAKE_EOF
program elsewhere <<'CMAKE_EOF'
add_custom_target(elsewhere_stage COMMAND ${copy} "${from}/map.txt" map.txt
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/staged")
add_dependencies(elsewhere elsewhere_stage)
CMAKE_EOF
program after_link <<'CMAKE_EOF'
add_custom_command(TARGET after_link POST_BUILD
    COMMAND ${copy} "${from}/map.txt" staged/map.txt)
CMAKE_EOF
program in_order <<'CMAKE_EOF'
add_custom_command(TARGET in_order POST_BUILD COMMAND ${copy} "${from}/map.txt" staged/map.txt)
add_dependencies(in_order writer)
CMAKE_EOF
program by_library <<'CMAKE_EOF'
add_library(staging STATIC main.c)
target_link_libraries(by_library staging)
add_custom_command(TARGET staging POST_BUILD COMMAND ${copy} "${from}/map.txt" staged/map.txt)
CMAKE_EOF
program by_link <<'CMAKE_EOF'
add_custom_target(by_link_link
    COMMAND ${CMAKE_COMMAND} -E create_symlink "${from}/map.txt" link.txt)
add_custom_command(TARGET by_link POST_BUILD COMMAND ${copy} link.txt staged/map.txt)
add_dependencies(by_link by_link_link)
CMAKE_EOF
program scripted <<'CMAKE_EOF'
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/stage.cmake"
    "file(READ \"${from}/map.txt\" text)\nfile(WRITE staged/map.txt \"\${text}\")\n")
add_custom_target(scripted_stage DEPENDS "${from}/map.txt"
    COMMAND ${CMAKE_COMMAND} -P stage.cmake)
add_dependencies(scripted scripted_stage)
CMAKE_EOF
# These change or move the copy, so that it never equals the map.
program edited <<'CMAKE_EOF'
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/edit.cmake" "file(APPEND staged/map.txt \"more\\n\")\n")
add_custom_command(TARGET edited POST_BUILD COMMAND ${copy} "${from}/map.txt" staged/map.txt
    COMMAND ${CMAKE_COMMAND} -P edit.cmake)
CMAKE_EOF
program renamed <<'CMAKE_EOF'
add_custom_command(TARGET renamed POST_BUILD COMMAND ${copy} "${from}/map.txt" staged/new.txt
    COMMAND ${CMAKE_COMMAND} -E rename staged/new.txt staged/map.txt)
CMAKE_EOF
STAGED=("${PROGRAMS[@]}")
# Each target writes below both directories without a word on the other's work: adder what
# gains copies, and touches the directories that hold the copies.
program gains <<'CMAKE_EOF'
set(from "${CMAKE_CURRENT_BINARY_DIR}/payload")
file(WRITE "${from}/old.txt" "old\n")
file(MAKE_DIRECTORY "${from}/deep")
add_custom_target(gains_stage COMMAND ${copy}_directory "${from}" staged)
add_dependencies(gains gains_stage)
add_custom_target(adder DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/added"
    COMMAND ${copy}_directory "${CMAKE_CURRENT_SOURCE_DIR}/added" "${from}"
    COMMAND ${CMAKE_COMMAND} -E touch staged/unrelated.txt staged/deep/unrelated.txt)
CMAKE_EOF
# Its copy is never where the command puts it, and its source is written by each build.
program moves <<'CMAKE_EOF'
set(from "${CMAKE_CURRENT_BINARY_DIR}/payload")
add_custom_target(moves_write COMMAND ${copy}
    "${CMAKE_CURRENT_SOURCE_DIR}/text.txt" "${from}/text.txt")
file(MAKE_DIRECTORY "${from}")
add_custom_target(moves_stage COMMAND ${copy}_directory "${from}" staged
    COMMAND ${CMAKE_COMMAND} -E rename staged/text.txt staged/moved.txt)
add_dependencies(moves_stage moves_write)
add_dependencies(moves moves_stage)
CMAKE_EOF
# Apart from the rest, as its first build is not recorded.
unset 'PROGRAMS[${#PROGRAMS[@]}-1]'
mkdir -p creations/gains/added/deep
echo one > creations/moves/text.txt

# shared stages what beside finds in the directory, and beside does not depend on it.
program beside <<'CMAKE_EOF'
add_executable(shared main.c)
add_custom_command(TARGET shared POST_BUILD COMMAND ${copy} "${from}/map.txt" staged/map.txt)
CMAKE_EOF
# idle would do so for alone, but is never built.
program alone <<'CMAKE_EOF'
add_executable(idle main.c)
add_custom_command(TARGET idle POST_BUILD COMMAND ${copy} "${from}/map.txt" staged/map.txt)
CMAKE_EOF
# Its generator runs after each new map, and leaves an output alone that stays the same.
program unchanged <<'CMAKE_EOF'
add_custom_command(OUTPUT same.txt DEPENDS "${from}/map.txt"
    COMMAND ${copy}_if_different "${CMAKE_CURRENT_SOURCE_DIR}/main.c" same.txt)
add_custom_target(unchanged_stage DEPENDS same.txt)
add_dependencies(unchanged_stage writer)
add_dependencies(unchanged unchanged_stage)
CMAKE_EOF
cmake -S "$FIXTURE" -B "$BUILD" -G "$GENERATOR" >"$FIXTURE/configure.log" 2>&1 ||
    { cat "$FIXTURE/configure.log"; exit 1; }

# expect <current|text of the refusal> <label> <target...>
expect() {
    local wanted="$1" label="$2" target verdicts
    shift 2
    verdicts="$(python3 "$IR_BUILD_RECORD" check --build-dir "$BUILD" "$@" 2>&1 |
        tr -d '\r')" || true
    for target in "$@"; do
        assert_contains "$(grep "^$target: " <<<"$verdicts")" "$wanted" "$label: $target"
    done
}
# expect_staged <marker> <label> <target...>
expect_staged() {
    local marker="$1" label="$2" target
    shift 2
    for target in "$@"; do
        grep -q "$marker" "$BUILD/creations/$target/staged/map.txt" &&
            ok "$label: $target" || bad "$label: $target"
    done
}
link_times() {
    local name
    for name in "${PROGRAMS[@]}"; do
        mtime "$(find "$BUILD/creations/$name" -maxdepth 1 -type f \
            \( -name "$name" -o -name "$name.exe" \))"
    done
}
CURRENT=": current ("
UNRECORDED="no completed build of the target is recorded"

build zero "the map" --target writer copier
build zero "every program" --target "${PROGRAMS[@]}" shared
expect "$CURRENT" "after its first build" writer "${PROGRAMS[@]}"
# This build wrote what it copies, and only a second one shows that the copy is moved.
build zero "a program that moves its copy" --target moves
expect "$UNRECORDED" "after its first build" moves
expect_staged first_marker "holds the first map" "${STAGED[@]}"

sleep 1.1
round second
build zero "every program, then a new map" --target "${PROGRAMS[@]}" shared writer \
    directory_later
assert_contains "$(cat "$BUILD_LOG")" "no build record written for directory" "says what to do"
expect "$UNRECORDED" "with the earlier map" \
    declared undeclared directory elsewhere after_link by_library by_link scripted edited \
    renamed beside
expect "$CURRENT" "the program that wrote the map" writer
expect "$CURRENT" "a program for which nothing changed" unchanged alone
build zero "every program again" --target "${PROGRAMS[@]}" shared
expect "$CURRENT" "after one more build" "${PROGRAMS[@]}"
expect_staged second_marker "holds the second map" "${STAGED[@]}" beside

before="$(link_times)"
build zero "every program with nothing to do" --target "${PROGRAMS[@]}" shared writer
expect "$CURRENT" "with nothing to do" writer "${PROGRAMS[@]}"
after="$(link_times)"
assert_eq "$after" "$before" "and links nothing"

sleep 1.1
round third
build zero "only a new map" --target writer
expect "$UNRECORDED" "with the earlier map, not asked for" "${STAGED[@]}" beside
expect "$CURRENT" "after its own build" writer
sleep 1.1
round fourth
build zero "each program after the map" --target writer "${PROGRAMS[@]}" shared
expect "$CURRENT" "staged after the map in the same build" writer declared directory elsewhere \
    unchanged alone
expect_staged fourth_marker "holds the fourth map" declared directory elsewhere
build zero "each program again" --target writer "${PROGRAMS[@]}" shared
expect "$CURRENT" "after one more build in order" "${PROGRAMS[@]}"
expect_staged fourth_marker "holds the fourth map" "${STAGED[@]}" beside

sleep 1.1
round fifth
build zero "only the program that depends on writer" --target in_order
grep -q fifth_marker "$BUILD/creations/in_order/staged/map.txt" ||
    expect "$UNRECORDED" "linked before the map was new" in_order
build zero "that program again" --target in_order
expect "$CURRENT" "after its second build" in_order
expect_staged fifth_marker "holds the fifth map" in_order

# A file that is new after the copy has none, and a later change of the directory where that
# would lie hides nothing.
expect_added() {
    local name
    for name in "$@"; do
        cmp -s "$FIXTURE/creations/gains/added/$name" "$BUILD/creations/gains/staged/$name" &&
            ok "holds the added $name" || bad "holds the added $name"
    done
}
sleep 1.1
echo new > creations/gains/added/new.txt
echo new > creations/gains/added/deep/new.txt
build zero "a program, then new files for it" --target gains adder
expect "$UNRECORDED" "without the new files" gains
assert_contains "$(cat "$BUILD_LOG")" "/new.txt was written after" "names a new file"
build zero "that program again" --target gains
expect "$CURRENT" "after one more build" gains
expect_added new.txt deep/new.txt
echo newer > creations/gains/added/newer.txt
build zero "only a new file" --target adder
expect "$UNRECORDED" "with a new file, not asked for" gains
build zero "that program alone" --target gains
expect "$CURRENT" "after its own build" gains
expect_added newer.txt
rm "$BUILD/creations/gains/payload/newer.txt"
build zero "that program with a file less" --target gains
expect "$CURRENT" "with a file less" gains

echo two > creations/moves/text.txt
build zero "a program that moves its copy, with new text" --target moves
build zero "that program again" --target moves
expect "$CURRENT" "though its copy is moved and its source written each time" moves
assert_eq "$(cat "$BUILD/creations/moves/staged/moved.txt" | tr -d '\r')" "two" "and holds the text"

summarize "ir-build staged copy tests (real cmake)"
