#!/usr/bin/env bash
# What another target of the creation reads does not make a program out of date, and what
# a build changes makes only the programs that are made from it so
# (engine/tools/py/ir_build_record.py, _Dependencies). Runs real cmake, make and a C
# compiler.

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")/../../.." && pwd)
# shellcheck source=lib_preflight.sh
source "$(dirname "$0")/lib_preflight.sh"
IR_BUILD="$SCRIPT_DIR/engine/tools/bin/ir-build"
IR_BUILD_RECORD="$SCRIPT_DIR/engine/tools/py/ir_build_record.py"

# shellcheck source=lib_hidden_edit_fixture.sh
source "$(dirname "$0")/lib_hidden_edit_fixture.sh"

OUTSIDE="$(cd "$(mktemp -d)" && pwd -P)"
trap 'rm -rf "${FIXTURE:?}" "${IR_LOCK_ROOT%/locks}" "${OUTSIDE:?}"' EXIT

case "$(uname -s)" in
    Darwin)
        MAP=-map
        EMBED="-Wl,-sectcreate,__TEXT,-map,$OUTSIDE/writer.map" ;;
    *)
        MAP=-Map
        EMBED="-Wl,-b,binary,-rpath,-Map,$OUTSIDE/writer.map,-b,default" ;;
esac

# writer writes a map outside the build directory and copies it; inner writes one in it,
# and links an object that no source of the tree is compiled to. No other program depends
# on these two, whatever it does with the maps.
rm -r "$BUILD"
echo 'int main(void) { return 0; }' > "$SOURCE/main.c"
echo 'int first_marker(void) { return 0; } int main(void) { return first_marker(); }' \
    > "$SOURCE/writer.c"
printf '#include "outside.h"\nint part(void) { return PART; }\n' > "$SOURCE/part.c"
echo '#define PART 1' > "$OUTSIDE/outside.h"
echo "zeroth_marker" > "$OUTSIDE/writer.map"
echo "first" > "$OUTSIDE/table.txt"
given() {
    echo "int $1_given(void) { return 0; }" > "$OUTSIDE/given.c"
    "$COMPILER" -c "$OUTSIDE/given.c" -o "$OUTSIDE/given.o"
}
given first
cat > "$SOURCE/CMakeLists.txt" <<CMAKE_EOF
set(inner_map "\${CMAKE_CURRENT_BINARY_DIR}/inner.map")
add_executable(writer writer.c)
target_link_options(writer PRIVATE "-Wl,$MAP,$OUTSIDE/writer.map")
add_custom_command(TARGET writer POST_BUILD
    COMMAND \${CMAKE_COMMAND} -E copy "$OUTSIDE/writer.map" own_copy.map)
add_executable(inner main.c)
target_link_options(inner PRIVATE "-Wl,$MAP,\${inner_map}" "$OUTSIDE/given.o")

add_executable(embeds main.c)
target_link_options(embeds PRIVATE "$EMBED")
add_executable(copies main.c)
add_custom_command(TARGET copies POST_BUILD
    COMMAND \${CMAKE_COMMAND} -E copy "$OUTSIDE/writer.map" other_copy.map)
add_custom_command(OUTPUT listed.txt DEPENDS "$OUTSIDE/writer.map" "$OUTSIDE/table.txt"
    COMMAND \${CMAKE_COMMAND} -E touch listed.txt)
add_custom_target(listed DEPENDS listed.txt)

add_executable(relinked main.c)
set_target_properties(relinked PROPERTIES LINK_DEPENDS "\${inner_map}")
configure_file(main.c recompiled.c COPYONLY)
add_executable(recompiled "\${CMAKE_CURRENT_BINARY_DIR}/recompiled.c")
set_source_files_properties("\${CMAKE_CURRENT_BINARY_DIR}/recompiled.c" PROPERTIES
    OBJECT_DEPENDS "\${inner_map}")
add_custom_command(OUTPUT generated.txt DEPENDS "\${inner_map}"
    COMMAND \${CMAKE_COMMAND} -E touch generated.txt)
add_custom_target(generated DEPENDS generated.txt)
add_executable(runs_generated main.c)
add_dependencies(runs_generated generated)

add_library(part OBJECT part.c)
target_include_directories(part PRIVATE "$OUTSIDE")
add_executable(includes main.c part.c)
target_include_directories(includes PRIVATE "$OUTSIDE")
add_executable(borrows main.c)
target_link_options(borrows PRIVATE
    "\${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/part.dir/part.c\${CMAKE_C_OUTPUT_EXTENSION}")
CMAKE_EOF
cmake -S "$FIXTURE" -B "$BUILD" -G "$GENERATOR" >"$FIXTURE/configure.log" 2>&1 ||
    { cat "$FIXTURE/configure.log"; exit 1; }

program() { [[ -f "$BINARY/$1" ]] && echo "$BINARY/$1" || echo "$BINARY/$1.exe"; }
# expect <current|text of the refusal> <label> <target...>
expect() {
    local wanted="$1" label="$2" out target
    shift 2
    for target in "$@"; do
        out="$(python3 "$IR_BUILD_RECORD" check --build-dir "$BUILD" "$target" 2>&1 |
            tr -d '\r')" || true
        assert_contains "$out" "$wanted" "$label: $target"
    done
}
CURRENT=": current ("
OUT_OF_DATE=": stale, "

for name in writer inner; do
    build zero "$name alone" --target "$name"
    expect "$CURRENT" "after its first build, with no other program built" "$name"
    before="$(mtime "$(program "$name")")"
    build zero "$name again" --target "$name"
    assert_eq "$(mtime "$(program "$name")")" "$before" "$name: a second build links nothing"
    expect "$CURRENT" "after its second build" "$name"
done

OF_WRITER=(embeds copies)
OF_INNER=(relinked recompiled runs_generated)
OF_HEADER=(includes borrows)
ALL=(writer inner "${OF_WRITER[@]}" "${OF_INNER[@]}" "${OF_HEADER[@]}")
build zero "an object that no program depends on" --target part
build zero "every program" --target listed "${ALL[@]}"
build zero "every program again" --target listed "${ALL[@]}"
expect "$CURRENT" "after a build of all" "${ALL[@]}"

sleep 1.1
sed -i.bak 's/first_marker/second_marker/g' "$SOURCE/writer.c"
build zero "only the program that writes the outside map" --target writer
expect "$CURRENT" "after its own build" writer
expect "$OUT_OF_DATE" "with the earlier outside map" "${OF_WRITER[@]}"
build zero "the programs that have the outside map" --target "${OF_WRITER[@]}"
expect "$CURRENT" "with the new outside map" "${OF_WRITER[@]}"
grep -aq second_marker "$(program embeds)" && ok "embeds: holds the new map" ||
    bad "embeds: holds the new map"

build zero "every program after the edit" --target listed "${ALL[@]}"
expect "$CURRENT" "after a build of all, again" "${ALL[@]}"
sleep 1.1
given second
expect "$CURRENT" "with a new object that only inner has" writer "${OF_WRITER[@]}" "${OF_INNER[@]}"
expect "$OUTSIDE/given.o" "with a new object" inner
build zero "only the program that writes the map in the build directory" --target inner
expect "$CURRENT" "after its own build" inner writer "${OF_WRITER[@]}" "${OF_HEADER[@]}"
expect "$OUT_OF_DATE" "with the earlier map in the build directory" "${OF_INNER[@]}"
build zero "the programs that need that map" --target "${OF_INNER[@]}"
expect "$CURRENT" "with the new map in the build directory" "${OF_INNER[@]}"

sleep 1.1
echo '#define PART 2' > "$OUTSIDE/outside.h"
expect "$OUTSIDE/outside.h" "with a new header outside the source tree" "${OF_HEADER[@]}"
expect "$CURRENT" "with a new header that it does not include" writer inner "${OF_INNER[@]}"
build zero "the object with the new header" --target part
expect "$OUT_OF_DATE" "with the earlier object" borrows
build zero "the programs with the new header" --target "${OF_HEADER[@]}"
expect "$CURRENT" "with the new header" "${OF_HEADER[@]}"

# What another target generates may lie where a program looks for it when it runs.
sleep 1.1
echo "second" > "$OUTSIDE/table.txt"
expect "$OUTSIDE/table.txt" "with a new input of a file that another target generates" writer

summarize "ir-build sibling target tests (real cmake)"
